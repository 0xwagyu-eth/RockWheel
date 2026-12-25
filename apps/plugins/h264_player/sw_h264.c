/***************************************************************************
 * Software H.264 decoder: see sw_h264.h.
 *
 * Section numbers are of ITU-T H.264. The binary arithmetic decoder's
 * arrangement is that of FFmpeg's cabac_functions.h (LGPL 2.1 or later,
 * Copyright (c) 2003 Michael Niedermayer).
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/
#ifndef SWH264_HOST
#include "plugin.h"
#endif
#include "sw_h264.h"
#include "sw_h264_dsp.h"
#include "sw_h264_tables.h"
#include "sw_h264_vlc.h"
#include <string.h>

#define PAD         32      /* luma samples around a picture */
#define MAX_REFS    16
#define MAX_MBW     40
#define MAX_MBH     30
#define MAX_LIST    (MAX_REFS + 20) /* the decoder's own */
#define MAX_PICS    (MAX_LIST + SWH264_MAX_EXTRA)

typedef uint32_t __attribute__((may_alias)) u32a;
#define RD32(p) (*(const u32a *)(const void *)(p))
#define WR32(p, v) (*(u32a *)(void *)(p) = (v))

/* a motion vector as one word: x in the low half, y in the high */
typedef uint32_t mv_t;
#define MVX(m) ((int)(int16_t)(m))
#define MVY(m) ((int)(int32_t)(m) >> 16)
#define MV(x, y) (((uint32_t)(x) & 0xffff) | (uint32_t)(y) << 16)

enum { SLICE_P = 0, SLICE_B = 1, SLICE_I = 2 };

/* mb_flags */
#define MB_I4       0x01
#define MB_I16      0x02
#define MB_PCM      0x04
#define MB_INTRA    (MB_I4 | MB_I16 | MB_PCM)
#define MB_SKIP     0x08
#define MB_DIRECT   0x10    /* B_Skip or B_Direct_16x16 */
#define MB_ONEMV    0x20    /* one motion for all of it */
#define MB_MV8      0x40    /* one motion for each 8x8 */

#define CBP_DC_Y    0x100   /* coded_block_flag of the DC blocks */
#define CBP_DC_CB   0x200
#define CBP_DC_CR   0x400

struct pic
{
    uint8_t *y, *cb, *cr;
    mv_t *mv[3];            /* 16 a macroblock, in raster order */
    int8_t *ref[3];         /* 4 a macroblock, -1 for none */
    uint32_t *same;         /* a macroblock's number: two that have the same
                               hold the same samples (pk_note_same()) */
    uint16_t ref_uid[2][MAX_REFS * 2];  /* whom its indices referred to */
    int poc;
    int frame_num, frame_num_wrap;
    int long_idx;           /* -1: short term */
    uint16_t uid;
    bool is_ref;
    bool wants_output;
    bool held;              /* by the player: swh264_hold() */
    uint32_t tag;
    int order;
};

struct sps
{
    int log2_max_frame_num, poc_type, log2_max_poc_lsb, num_refs;
    int mbw, mbh, crop_l, crop_r, crop_t, crop_b, reorder;
};

struct pps
{
    int pic_order_present, num_ref[2], weighted_pred, weighted_bipred;
    int init_qp, chroma_qp_offset, deblock_control, redundant_pic_cnt;
};

struct bits
{
    const uint8_t *p;
    unsigned pos, len;
};

struct weight
{
    int16_t w[3], o[3];
    bool on;
};

/* for the chip: see sw_h264_pack.h */
struct pk_part
{
    int slot;
    mv_t mv;
};

struct pk_job
{
    uint8_t x, y, w, h;     /* x, y: in 4 samples */
    int8_t r0, r1;
    mv_t m0, m1;
};

struct pack
{
    uint32_t acc;
    int left;               /* bits free in it */
    uint32_t *out, *end, *start;
    bool on, full;
    bool fast;              /* see SWH264_FAST_NONREF */
    int skips;
    int parts;
    struct pk_part part[16];
    const struct pic *slot[MAX_REFS];
    int slots, made_slot;
    struct pk_job *job;
    int num_jobs;
    struct pic made;
    uint8_t *still;         /* of each macroblock, 1 + the slot it is copied
                               from, unmoved and with nothing added, or 0 */
    uint32_t next_same;
    uint8_t *escaped;
    int escaped_size;
    uint8_t cbp_code[2][48];
};

struct swh264
{
    /* the arithmetic decoder first: near its base for short loads */
    int low, range;
    const uint8_t *cp, *cend;
    uint8_t state[CABAC_CONTEXTS];

    struct sps sps;
    struct pps pps;
    int nalu_len_size;
    int stride, cstride;

    /* slice */
    int slice_type;
    int num_ref[2];
    struct pic *list[2][MAX_REFS + 1];
    bool direct_spatial;
    int alpha_off, beta_off, deblock_off;
    struct weight weight[MAX_REFS];
    int weight_log2[2];
    int8_t implicit[MAX_REFS][MAX_REFS];    /* w0, 32 for the average */
    int16_t dist_scale[MAX_REFS];           /* temporal direct; -32768: long */
    int8_t col_to_l0[2][MAX_REFS];
    int8_t implicit_any;

    /* macroblock */
    int mbx, mby, mbn;
    int qp, last_dqp;
    bool left_ok, top_ok, tr_ok, tl_ok;
    int mb_flags, cbp;
    int left_cbp, top_cbp;
    uint8_t sub_direct;     /* a bit for each 8x8 */
    uint8_t *dy, *dcb, *dcr;
    int8_t i4_cache[5 * 8];
    uint8_t nnz_cache[3][5 * 8];
    int8_t ref_cache[3][5 * 8];
    mv_t mv_cache[3][5 * 8];
    uint8_t mvd_cache[2][5 * 8][2];
    int16_t coef[24][16] __attribute__((aligned(4)));
    int16_t dc[16];

    /* the picture's macroblocks, for neighbours and the deblocking */
    uint8_t *flags;         /* MB_ */
    uint16_t *cbps;
    uint8_t *qps;
    uint8_t *cmode;
    uint8_t *direct8;       /* sub_direct of each */
    uint8_t *nnz;           /* 24 each: 16 luma in raster order, 4 cb, 4 cr */
    int8_t *i4_top;         /* a row, 4 each */
    int8_t i4_left[4];
    uint8_t (*mvd_top[2])[2];   /* a row, 4 each */
    uint8_t mvd_left[2][4][2];
    uint8_t *border[3];     /* the row above's last lines, not deblocked */

    /* decoded picture buffer */
    struct pic pics[MAX_PICS];
    int num_pics;
    struct pic *cur, *out;
    uint16_t next_uid;
    int prev_poc_msb, prev_poc_lsb, prev_frame_num, frame_num_offset;
    bool have_ref;
    bool cur_nonref;
    int out_poc;
    uint32_t poc_epoch;
    uint8_t *rbsp;
    int rbsp_size;
    uint8_t chroma_qp_tab[52];
    struct swh264_times *times;
    void (*row_fn)(void *);
    void *row_arg;

    const struct swh264_chip *chip;
    struct pic *pending;    /* the chip is at it */
    struct pack pk;
};

#define SC(x, y) (12 + (x) + 8 * (y))   /* place in the caches */

static const uint8_t zigzag[16] =
    { 0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15 };
/* 4x4 blocks in decoding order, as raster numbers x + 4 * y */
static const uint8_t blk_raster[16] =
    { 0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 12, 13, 10, 11, 14, 15 };
static const uint8_t dequant_v[6][3] =
    { {10, 16, 13}, {11, 18, 14}, {13, 20, 16}, {14, 23, 18}, {16, 25, 20},
      {18, 29, 23} };
static const uint8_t dequant_cls[16] =
    { 0, 2, 0, 2, 2, 1, 2, 1, 0, 2, 0, 2, 2, 1, 2, 1 };
static const uint8_t chroma_qp_hi[22] =
    { 29, 30, 31, 32, 32, 33, 34, 34, 35, 35, 36, 36, 37, 37, 37, 38, 38, 38,
      39, 39, 39, 39 };
static uint16_t dequant[52][16] SWH_IBSS;

/* ---- bits ---- */

static unsigned get_bits(struct bits *b, int n)
{
    unsigned v = 0;
    while (n--)
    {
        v <<= 1;
        if (b->pos < b->len)
            v |= b->p[b->pos >> 3] >> (7 - (b->pos & 7)) & 1;
        b->pos++;
    }
    return v;
}

static unsigned get_ue(struct bits *b)
{
    int n = 0;
    while (n < 32 && b->pos < b->len && !get_bits(b, 1))
        n++;
    if (n >= 32)
        return 0xffffffffu;
    return (1u << n) - 1 + get_bits(b, n);
}

static int get_se(struct bits *b)
{
    unsigned v = get_ue(b);
    return v & 1 ? (int)((v + 1) >> 1) : -(int)(v >> 1);
}

static int unescape(uint8_t *dst, const uint8_t *src, int len)
{
    uint8_t *d = dst;
    const uint8_t *end = src + len;
    int zeros = 0;

    while (src < end)
    {
        int c = *src++;
        if (zeros >= 2 && c == 3)
        {
            zeros = 0;
            continue;
        }
        zeros = c ? 0 : zeros + 1;
        *d++ = c;
    }
    return d - dst;
}

static bool chip_done(struct swh264 *d);

/* ---- arithmetic decoder (9.3.1.2, 9.3.3.2) ---- */

#define CABAC_BITS 16
#define CABAC_MASK ((1 << CABAC_BITS) - 1)

/* range of the less probable symbol: by 2 * (range & 0xc0) + state */
static const uint8_t cabac_lps[512] SWH_IDATA =
{
    128, 128, 128, 128, 128, 128, 123, 123, 116, 116, 111, 111, 105, 105, 100, 100,
    95, 95, 90, 90, 85, 85, 81, 81, 77, 77, 73, 73, 69, 69, 66, 66,
    62, 62, 59, 59, 56, 56, 53, 53, 51, 51, 48, 48, 46, 46, 43, 43,
    41, 41, 39, 39, 37, 37, 35, 35, 33, 33, 32, 32, 30, 30, 29, 29,
    27, 27, 26, 26, 24, 24, 23, 23, 22, 22, 21, 21, 20, 20, 19, 19,
    18, 18, 17, 17, 16, 16, 15, 15, 14, 14, 14, 14, 13, 13, 12, 12,
    12, 12, 11, 11, 11, 11, 10, 10, 10, 10, 9, 9, 9, 9, 8, 8,
    8, 8, 7, 7, 7, 7, 7, 7, 6, 6, 6, 6, 6, 6, 2, 2,
    176, 176, 167, 167, 158, 158, 150, 150, 142, 142, 135, 135, 128, 128, 122, 122,
    116, 116, 110, 110, 104, 104, 99, 99, 94, 94, 89, 89, 85, 85, 80, 80,
    76, 76, 72, 72, 69, 69, 65, 65, 62, 62, 59, 59, 56, 56, 53, 53,
    50, 50, 48, 48, 45, 45, 43, 43, 41, 41, 39, 39, 37, 37, 35, 35,
    33, 33, 31, 31, 30, 30, 28, 28, 27, 27, 26, 26, 24, 24, 23, 23,
    22, 22, 21, 21, 20, 20, 19, 19, 18, 18, 17, 17, 16, 16, 15, 15,
    14, 14, 14, 14, 13, 13, 12, 12, 12, 12, 11, 11, 11, 11, 10, 10,
    9, 9, 9, 9, 9, 9, 8, 8, 8, 8, 7, 7, 7, 7, 2, 2,
    208, 208, 197, 197, 187, 187, 178, 178, 169, 169, 160, 160, 152, 152, 144, 144,
    137, 137, 130, 130, 123, 123, 117, 117, 111, 111, 105, 105, 100, 100, 95, 95,
    90, 90, 86, 86, 81, 81, 77, 77, 73, 73, 69, 69, 66, 66, 63, 63,
    59, 59, 56, 56, 54, 54, 51, 51, 48, 48, 46, 46, 43, 43, 41, 41,
    39, 39, 37, 37, 35, 35, 33, 33, 32, 32, 30, 30, 29, 29, 27, 27,
    26, 26, 25, 25, 23, 23, 22, 22, 21, 21, 20, 20, 19, 19, 18, 18,
    17, 17, 16, 16, 15, 15, 15, 15, 14, 14, 13, 13, 12, 12, 12, 12,
    11, 11, 11, 11, 10, 10, 10, 10, 9, 9, 9, 9, 8, 8, 2, 2,
    240, 240, 227, 227, 216, 216, 205, 205, 195, 195, 185, 185, 175, 175, 166, 166,
    158, 158, 150, 150, 142, 142, 135, 135, 128, 128, 122, 122, 116, 116, 110, 110,
    104, 104, 99, 99, 94, 94, 89, 89, 85, 85, 80, 80, 76, 76, 72, 72,
    69, 69, 65, 65, 62, 62, 59, 59, 56, 56, 53, 53, 50, 50, 48, 48,
    45, 45, 43, 43, 41, 41, 39, 39, 37, 37, 35, 35, 33, 33, 31, 31,
    30, 30, 28, 28, 27, 27, 25, 25, 24, 24, 23, 23, 22, 22, 21, 21,
    20, 20, 19, 19, 18, 18, 17, 17, 16, 16, 15, 15, 14, 14, 14, 14,
    13, 13, 12, 12, 12, 12, 11, 11, 11, 11, 10, 10, 9, 9, 2, 2,
};
/* the state after the more probable symbol, then after the less */
static const uint8_t cabac_next[256] SWH_IDATA =
{
    2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
    18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
    34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49,
    50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65,
    66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81,
    82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97,
    98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113,
    114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 124, 125, 126, 127,
    1, 0, 0, 1, 2, 3, 4, 5, 4, 5, 8, 9, 8, 9, 10, 11,
    12, 13, 14, 15, 16, 17, 18, 19, 18, 19, 22, 23, 22, 23, 24, 25,
    26, 27, 26, 27, 30, 31, 30, 31, 32, 33, 32, 33, 36, 37, 36, 37,
    38, 39, 38, 39, 42, 43, 42, 43, 44, 45, 44, 45, 46, 47, 48, 49,
    48, 49, 50, 51, 52, 53, 52, 53, 54, 55, 54, 55, 56, 57, 58, 59,
    58, 59, 60, 61, 60, 61, 60, 61, 62, 63, 64, 65, 64, 65, 66, 67,
    66, 67, 66, 67, 68, 69, 68, 69, 70, 71, 70, 71, 70, 71, 72, 73,
    72, 73, 72, 73, 74, 75, 74, 75, 74, 75, 76, 77, 76, 77, 126, 127,
};


static void cabac_start(struct swh264 *d, const uint8_t *p, const uint8_t *end)
{
    d->low = *p++ << 18;
    d->low += *p++ << 10;
    if (((uintptr_t)p & 1) == 0)
        d->low += 1 << 9;
    else
        d->low += (*p++ << 2) + 2;
    d->range = 0x1fe;
    d->cp = p;
    d->cend = end;
}

/* The decoder's registers, held in locals through a function's loops. */
struct cab
{
    int low, range;
    const uint8_t *cp;
};
#define CAB_LOAD(c, d)  ((c).low = (d)->low, (c).range = (d)->range, \
                         (c).cp = (d)->cp)
#define CAB_SAVE(c, d)  ((d)->low = (c).low, (d)->range = (c).range, \
                         (d)->cp = (c).cp)

/* cp is even: see cabac_start(). The bytes past a slice's end are zeros. */
SWH_INLINE unsigned cab_next16(struct cab *c)
{
    unsigned v = *(const uint16_t *)(const void *)c->cp;
    c->cp += 2;
    return (v & 0xff) << 9 | (v >> 8) << 1;
}

SWH_INLINE int cab_bit(struct cab *c, uint8_t *state)
{
    int s = *state;
    int lps = cabac_lps[2 * (c->range & 0xc0) + s];
    int rng = c->range - lps;
    int scaled = rng << (CABAC_BITS + 1);
    int low = c->low;

    if (low < scaled)
    {
        *state = cabac_next[s];
        /* the more probable: at most one shift */
        if (rng < 0x100)
        {
            rng <<= 1;
            low <<= 1;
            if (!(low & CABAC_MASK))
                low += (int)cab_next16(c) - CABAC_MASK;
        }
        c->range = rng;
        c->low = low;
        return s & 1;
    }
    else
    {
        int shift = __builtin_clz(lps) - 23;
        low = (low - scaled) << shift;
        *state = cabac_next[128 + s];
        c->range = lps << shift;
        if (!(low & CABAC_MASK))
        {
            int i = __builtin_ctz(low) - CABAC_BITS;
            low += ((int)cab_next16(c) - CABAC_MASK) << i;
        }
        c->low = low;
        return (s & 1) ^ 1;
    }
}

SWH_INLINE int cab_bypass(struct cab *c)
{
    int scaled = c->range << (CABAC_BITS + 1);
    c->low <<= 1;
    if (!(c->low & CABAC_MASK))
        c->low += (int)cab_next16(c) - CABAC_MASK;
    if (c->low < scaled)
        return 0;
    c->low -= scaled;
    return 1;
}

static int SWH_ICODE SWH_NOINLINE bin(struct swh264 *d, int ctx)
{
    struct cab c;
    int v;
    CAB_LOAD(c, d);
    v = cab_bit(&c, &d->state[ctx]);
    CAB_SAVE(c, d);
    return v;
}

static int terminate(struct swh264 *d)
{
    d->range -= 2;
    if (d->low < d->range << (CABAC_BITS + 1))
    {
        if (d->range < 0x100)
        {
            struct cab c;
            CAB_LOAD(c, d);
            c.range <<= 1;
            c.low <<= 1;
            if (!(c.low & CABAC_MASK))
                c.low += (int)cab_next16(&c) - CABAC_MASK;
            CAB_SAVE(c, d);
        }
        return 0;
    }
    return 1;
}

static void init_states(struct swh264 *d, int idc)
{
    const int8_t *t = cabac_init_mn + idc * CABAC_CONTEXTS * 2;
    int i, qp = d->qp;

    for (i = 0; i < CABAC_CONTEXTS; i++, t += 2)
    {
        int pre = ((t[0] * qp) >> 4) + t[1];
        if (pre < 1)
            pre = 1;
        if (pre > 126)
            pre = 126;
        d->state[i] = pre <= 63 ? 2 * (63 - pre) : 2 * (pre - 64) + 1;
    }
}

/* ---- parameter sets ---- */

static bool parse_sps(struct sps *s, const uint8_t *p, int len)
{
    struct bits b = { p, 8, len * 8 };
    int i, profile, n;

    memset(s, 0, sizeof(*s));
    profile = get_bits(&b, 8);
    get_bits(&b, 16);
    get_ue(&b);
    if (profile != 77 && profile != 66)
        return false;
    s->log2_max_frame_num = get_ue(&b) + 4;
    s->poc_type = get_ue(&b);
    if (s->poc_type == 0)
        s->log2_max_poc_lsb = get_ue(&b) + 4;
    else if (s->poc_type != 2)
        return false;
    s->num_refs = get_ue(&b);
    get_bits(&b, 1);
    s->mbw = get_ue(&b) + 1;
    s->mbh = get_ue(&b) + 1;
    if (!get_bits(&b, 1))   /* frame_mbs_only_flag */
        return false;
    get_bits(&b, 1);        /* direct_8x8_inference_flag: see below */
    if (get_bits(&b, 1))
    {
        s->crop_l = get_ue(&b) * 2;
        s->crop_r = get_ue(&b) * 2;
        s->crop_t = get_ue(&b) * 2;
        s->crop_b = get_ue(&b) * 2;
    }
    s->reorder = -1;
    if (get_bits(&b, 1))    /* VUI */
    {
        if (get_bits(&b, 1) && get_bits(&b, 8) == 255)
            get_bits(&b, 32);
        if (get_bits(&b, 1))
            get_bits(&b, 1);
        if (get_bits(&b, 1))
        {
            get_bits(&b, 4);
            if (get_bits(&b, 1))
                get_bits(&b, 24);
        }
        if (get_bits(&b, 1))
        {
            get_ue(&b);
            get_ue(&b);
        }
        if (get_bits(&b, 1))
        {
            get_bits(&b, 32);
            get_bits(&b, 32);
            get_bits(&b, 1);
        }
        n = 0;
        for (i = 0; i < 2; i++)
        {
            if (get_bits(&b, 1))    /* hrd_parameters() */
            {
                int cpb = get_ue(&b) + 1;
                if (cpb < 1 || cpb > 32)
                    return false;
                n = 1;
                get_bits(&b, 8);
                while (cpb--)
                {
                    get_ue(&b);
                    get_ue(&b);
                    get_bits(&b, 1);
                }
                get_bits(&b, 20);
            }
        }
        if (n)
            get_bits(&b, 1);
        get_bits(&b, 1);
        if (get_bits(&b, 1))
        {
            get_bits(&b, 1);
            get_ue(&b);
            get_ue(&b);
            get_ue(&b);
            get_ue(&b);
            s->reorder = get_ue(&b);
            get_ue(&b);
        }
    }
    if (s->reorder < 0 || s->reorder > 16)
        s->reorder = s->poc_type == 2 ? 0 : s->num_refs;
    return b.pos <= b.len && s->num_refs <= MAX_REFS &&
        s->log2_max_frame_num <= 16 && s->log2_max_poc_lsb <= 16 &&
        s->mbw > 0 && s->mbw <= MAX_MBW && s->mbh > 0 && s->mbh <= MAX_MBH &&
        s->crop_l >= 0 && s->crop_r >= 0 && s->crop_t >= 0 && s->crop_b >= 0 &&
        s->crop_l < 512 && s->crop_r < 512 && s->crop_t < 512 &&
        s->crop_b < 512 &&
        s->crop_l + s->crop_r < s->mbw * 16 &&
        s->crop_t + s->crop_b < s->mbh * 16;
}

static bool parse_pps(struct pps *s, const uint8_t *p, int len)
{
    struct bits b = { p, 8, len * 8 };

    get_ue(&b);
    get_ue(&b);
    if (!get_bits(&b, 1))   /* CAVLC: the hardware's */
        return false;
    s->pic_order_present = get_bits(&b, 1);
    if (get_ue(&b))         /* slice groups */
        return false;
    s->num_ref[0] = get_ue(&b) + 1;
    s->num_ref[1] = get_ue(&b) + 1;
    s->weighted_pred = get_bits(&b, 1);
    s->weighted_bipred = get_bits(&b, 2);
    s->init_qp = 26 + get_se(&b);
    get_se(&b);
    s->chroma_qp_offset = get_se(&b);
    s->deblock_control = get_bits(&b, 1);
    if (get_bits(&b, 1))    /* constrained_intra_pred_flag */
        return false;
    s->redundant_pic_cnt = get_bits(&b, 1);
    return b.pos <= b.len && s->num_ref[0] > 0 && s->num_ref[0] <= MAX_REFS &&
        s->num_ref[1] > 0 && s->num_ref[1] <= MAX_REFS &&
        s->weighted_bipred != 1 && s->init_qp >= 0 && s->init_qp <= 51 &&
        s->chroma_qp_offset >= -12 && s->chroma_qp_offset <= 12;
}

static bool parse_avcc(const uint8_t *a, int len, struct sps *sps,
                       struct pps *pps, int *nalu_len_size)
{
    uint8_t buf[256];
    const uint8_t *end = a + len;
    int n, size, k;

    if (len < 7 || a[0] != 1)
        return false;
    *nalu_len_size = (a[4] & 3) + 1;
    k = a[5] & 31;
    a += 6;
    for (n = 0; n < 2; n++)
    {
        if (k != 1 || end - a < 2)      /* one of each */
            return false;
        size = a[0] << 8 | a[1];
        a += 2;
        if (size < 4 - 2 * n || size > (int)sizeof(buf) || size > end - a)
            return false;
        size = unescape(buf, a, size);
        a += a[-2] << 8 | a[-1];
        if (n == 0 ? !parse_sps(sps, buf, size) : !parse_pps(pps, buf, size))
            return false;
        if (n == 0)
        {
            if (a >= end)
                return false;
            k = *a++;
        }
    }
    return true;
}

/* ---- memory ---- */

struct pool
{
    uint8_t *p;
    size_t used;
};

static void *take(struct pool *m, size_t size)
{
    size_t at = m->used;
    m->used = (at + size + 31) & ~(size_t)31;
    return m->p ? m->p + at : NULL;
}

/* the memory of picture i; with d NULL only its size */
static void layout_pic(struct pool *m, const struct sps *s, struct swh264 *d,
                       int i, bool chip)
{
    int mbs = s->mbw * s->mbh, k;
    int stride = s->mbw * 16 + 2 * PAD, rows = s->mbh * 16 + 2 * PAD;
    uint8_t *y = take(m, stride * rows);
    uint8_t *cb = take(m, stride * rows / 4);
    uint8_t *cr = take(m, stride * rows / 4);
    void *v[5];
    struct pic *p;

    for (k = 0; k < 2; k++)
    {
        v[k] = take(m, mbs * 16 * sizeof(mv_t));
        v[2 + k] = take(m, mbs * 4);
    }
    if (chip)
        v[4] = take(m, mbs * 4);
    if (!d)
        return;
    p = &d->pics[i];
    p->y = y + PAD * stride + PAD;
    p->cb = cb + PAD / 2 * (stride / 2) + PAD / 2;
    p->cr = cr + PAD / 2 * (stride / 2) + PAD / 2;
    for (k = 0; k < 2; k++)
    {
        p->mv[k] = v[k];
        p->ref[k] = v[2 + k];
    }
    if (chip)
    {
        p->mv[2] = d->pk.made.mv[2];
        p->ref[2] = d->pk.made.ref[2];
        p->same = v[4];
        for (k = 0; k < mbs; k++)
            p->same[k] = d->pk.next_same++;
    }
    /* a picture that a damaged stream refers to first is grey */
    memset(y, 128, stride * rows);
    memset(cb, 128, stride * rows / 4);
    memset(cr, 128, stride * rows / 4);
    memset(p->ref[0], -1, mbs * 4);
    memset(p->ref[1], -1, mbs * 4);
}

/* lay the decoder out from m; with m->p NULL only its size */
static struct swh264 *layout(struct pool *m, const struct sps *s,
                             const struct swh264_chip *chip)
{
    int mbs = s->mbw * s->mbh, i;
    int stride = s->mbw * 16 + 2 * PAD, rows = s->mbh * 16 + 2 * PAD;
    int pics = s->num_refs + s->reorder + (chip ? 4 : 3);
    int rbsp = mbs * 400 + 1024;
    struct swh264 *d = take(m, sizeof(*d));
    void *t[14], *pk[8];

    if (pics > MAX_LIST)
        pics = MAX_LIST;
    if (d)
        memset(d, 0, sizeof(*d));
    t[0] = take(m, mbs);
    t[1] = take(m, mbs * 2);
    t[2] = take(m, mbs);
    t[3] = take(m, mbs);
    t[4] = take(m, mbs);
    t[5] = take(m, mbs * 24);
    t[6] = take(m, s->mbw * 4);
    t[7] = take(m, s->mbw * 8);
    t[8] = take(m, s->mbw * 8);
    t[9] = take(m, stride);
    t[10] = take(m, stride);
    t[11] = take(m, stride);
    t[12] = take(m, rbsp);
    if (chip)
    {
        pk[0] = take(m, rbsp);
        pk[1] = take(m, rbsp + rbsp / 2 + 16);
        pk[2] = take(m, mbs * 16 * sizeof(struct pk_job));
        pk[3] = take(m, mbs * 16 * sizeof(mv_t));
        pk[4] = take(m, mbs * 4);
        pk[5] = take(m, stride * rows);
        pk[6] = take(m, stride * rows / 2 + 32);
        pk[7] = take(m, mbs);
    }
    if (d && chip)
    {
        struct pack *p = &d->pk;
        p->on = true;
        p->start = pk[0];
        p->end = p->start + rbsp / 4;
        p->escaped = pk[1];
        p->escaped_size = rbsp + rbsp / 2;
        p->job = pk[2];
        p->still = pk[7];
        p->made.y = (uint8_t *)pk[5] + PAD * stride + PAD;
        p->made.cb = (uint8_t *)pk[6] + PAD / 2 * (stride / 2) + PAD / 2;
        p->made.cr = p->made.cb + (stride * rows / 4 + 31) / 32 * 32;
        for (i = 0; i < 48; i++)
        {
            p->cbp_code[0][vlc_cbp_inter[i]] = i;
            p->cbp_code[1][vlc_cbp_intra[i]] = i;
        }
        d->chip = chip;
    }
    if (d)
    {
        d->sps = *s;
        d->stride = stride;
        d->cstride = stride / 2;
        d->num_pics = pics;
        d->flags = t[0];
        d->cbps = t[1];
        d->qps = t[2];
        d->cmode = t[3];
        d->direct8 = t[4];
        d->nnz = t[5];
        d->i4_top = t[6];
        d->mvd_top[0] = t[7];
        d->mvd_top[1] = t[8];
        for (i = 0; i < 3; i++)
            d->border[i] = (uint8_t *)t[9 + i] + 8;
        d->rbsp = t[12];
        d->rbsp_size = rbsp;
    }
    if (d && chip)
    {
        d->pk.made.mv[2] = pk[3];
        d->pk.made.ref[2] = (int8_t *)pk[4];
    }
    for (i = 0; i < pics; i++)
        layout_pic(m, s, d, i, chip != NULL);
    return d;
}

bool swh264_probe(const uint8_t *avcc, int len, const struct swh264_chip *chip,
                  size_t *size)
{
    struct sps s;
    struct pps p;
    struct pool m = { NULL, 0 };
    int n;

    if (!parse_avcc(avcc, len, &s, &p, &n))
        return false;
    layout(&m, &s, chip);
    *size = m.used + 32;
    return true;
}

struct swh264 *swh264_open(void *buf, size_t size, const uint8_t *avcc,
                           int len, const struct swh264_chip *chip)
{
    struct sps s;
    struct pps p;
    struct pool m;
    struct swh264 *d;
    int n, i, k;
    size_t need;

    if (!swh264_probe(avcc, len, chip, &need) || size < need ||
        !parse_avcc(avcc, len, &s, &p, &n))
        return NULL;
    m.p = (uint8_t *)(((uintptr_t)buf + 31) & ~(uintptr_t)31);
    m.used = 0;
    d = layout(&m, &s, chip);
    d->pps = p;
    d->nalu_len_size = n;
    for (i = 0; i < 52; i++)
    {
        int q = i + p.chroma_qp_offset;
        q = q < 0 ? 0 : q > 51 ? 51 : q;
        d->chroma_qp_tab[i] = q < 30 ? q : chroma_qp_hi[q - 30];
        for (k = 0; k < 16; k++)
            dequant[i][k] = dequant_v[i % 6][dequant_cls[k]] << (i / 6);
    }
    swh264_reset(d);
    return d;
}

size_t swh264_extra_size(const struct swh264 *d)
{
    struct pool m = { NULL, 0 };
    layout_pic(&m, &d->sps, NULL, 0, d->chip != NULL);
    return m.used;
}

void swh264_add_extra(struct swh264 *d, void *buf, int count)
{
    struct pool m = { buf, 0 };
    while (count-- > 0 && d->num_pics < MAX_PICS)
    {
        struct pic *p = &d->pics[d->num_pics];
        memset(p, 0, sizeof(*p));
        layout_pic(&m, &d->sps, d, d->num_pics++, d->chip != NULL);
    }
}

void swh264_hold(const struct swh264_frame *f, bool held)
{
    f->pic->held = held;
}

void swh264_set_row_callback(struct swh264 *d, void (*fn)(void *), void *arg)
{
    d->row_fn = fn;
    d->row_arg = arg;
}

void swh264_reset(struct swh264 *d)
{
    int i;
    chip_done(d);
    for (i = 0; i < d->num_pics; i++)
        d->pics[i].is_ref = d->pics[i].wants_output = false;
    d->cur = d->out = NULL;
    d->prev_poc_msb = d->prev_poc_lsb = d->prev_frame_num = 0;
    d->frame_num_offset = 0;
    d->have_ref = false;
}

void swh264_set_times(struct swh264 *d, struct swh264_times *t)
{
    d->times = t;
}

static void SWH_NOINLINE to_stage(struct swh264_times *t, int stage)
{
    uint32_t now = *t->timer;
    t->us[t->stage] += now - t->last;
    t->last = now;
    t->stage = stage;
}

SWH_INLINE void stage(struct swh264 *d, int n)
{
    if (__builtin_expect(d->times != NULL, 0))
        to_stage(d->times, n);
}

/* ---- neighbours ---- */

static void SWH_ICODE load_mv_cache(struct swh264 *d, int list)
{
    int8_t *rc = d->ref_cache[list];
    mv_t *mc = d->mv_cache[list];
    const int8_t *refs = d->cur->ref[list];
    const mv_t *mvs = d->cur->mv[list];
    int n = d->mbn, w = d->sps.mbw, i;

    if (d->top_ok)
    {
        const int8_t *r = refs + (n - w) * 4;
        const mv_t *m = mvs + (n - w) * 16 + 12;
        int a = r[2], b = r[3];
        rc[4] = rc[5] = a;
        rc[6] = rc[7] = b;
        if (a >= 0)
            mc[4] = m[0], mc[5] = m[1];
        else
            mc[4] = mc[5] = 0;
        if (b >= 0)
            mc[6] = m[2], mc[7] = m[3];
        else
            mc[6] = mc[7] = 0;
    }
    else
    {
        rc[4] = rc[5] = rc[6] = rc[7] = -2;
        mc[4] = mc[5] = mc[6] = mc[7] = 0;
    }
    rc[8] = -2;
    mc[8] = 0;
    if (d->tr_ok)
    {
        rc[8] = refs[(n - w + 1) * 4 + 2];
        if (rc[8] >= 0)
            mc[8] = mvs[(n - w + 1) * 16 + 12];
    }
    rc[3] = -2;
    mc[3] = 0;
    if (d->tl_ok)
    {
        rc[3] = refs[(n - w - 1) * 4 + 3];
        if (rc[3] >= 0)
            mc[3] = mvs[(n - w - 1) * 16 + 15];
    }
    if (d->left_ok)
    {
        const int8_t *r = refs + (n - 1) * 4;
        const mv_t *m = mvs + (n - 1) * 16 + 3;
        for (i = 0; i < 2; i++)
        {
            int a = r[1 + 2 * i];
            rc[11 + 16 * i] = rc[19 + 16 * i] = a;
            if (a >= 0)
            {
                mc[11 + 16 * i] = m[8 * i];
                mc[19 + 16 * i] = m[8 * i + 4];
            }
            else
                mc[11 + 16 * i] = mc[19 + 16 * i] = 0;
        }
    }
    else
        for (i = 11; i < 40; i += 8)
        {
            rc[i] = -2;
            mc[i] = 0;
        }
    /* not decoded yet, right of the macroblock and in it */
    rc[16] = rc[24] = rc[32] = -2;
    rc[SC(2, 0)] = rc[SC(2, 2)] = -2;
}

static void load_mvd_cache(struct swh264 *d, int list)
{
    uint8_t (*c)[2] = d->mvd_cache[list];
    int i;

    /* the edges hold zeros where there is no neighbour */
    memcpy(c[4], d->mvd_top[list][d->mbx * 4], 8);
    for (i = 0; i < 4; i++)
    {
        c[11 + 8 * i][0] = d->mvd_left[list][i][0];
        c[11 + 8 * i][1] = d->mvd_left[list][i][1];
    }
}

static void save_mvd_cache(struct swh264 *d, int list)
{
    uint8_t (*c)[2] = d->mvd_cache[list];
    int i;

    memcpy(d->mvd_top[list][d->mbx * 4], c[SC(0, 3)], 8);
    for (i = 0; i < 4; i++)
    {
        d->mvd_left[list][i][0] = c[SC(3, i)][0];
        d->mvd_left[list][i][1] = c[SC(3, i)][1];
    }
}

SWH_INLINE void clear_mvd_edges(struct swh264 *d)
{
    int l;
    for (l = 0; l <= (d->slice_type == SLICE_B); l++)
    {
        uint32_t *t = (uint32_t *)(void *)d->mvd_top[l][d->mbx * 4];
        t[0] = t[1] = 0;
        memset(d->mvd_left[l], 0, 8);
    }
}

SWH_INLINE void fill_ref(int8_t *rc, int at, int w, int h, int v)
{
    int x;
    for (; h > 0; h--, at += 8)
        for (x = 0; x < w; x++)
            rc[at + x] = v;
}

SWH_INLINE void fill_mv(mv_t *mc, int at, int w, int h, mv_t v)
{
    for (; h > 0; h--, at += 8)
    {
        mc[at] = v;
        if (w > 1)
            mc[at + 1] = v;
        if (w > 2)
            mc[at + 2] = mc[at + 3] = v;
    }
}

SWH_INLINE void fill_mvd(uint8_t (*c)[2], int at, int w, int h, int x, int y)
{
    int i;
    for (; h > 0; h--, at += 8)
        for (i = 0; i < w; i++)
        {
            c[at + i][0] = x;
            c[at + i][1] = y;
        }
}

/* ---- motion vector prediction (8.4.1.3) ---- */

SWH_INLINE int median(int a, int b, int c)
{
    if (a > b)
    {
        int t = a;
        a = b;
        b = t;
    }
    if (b > c)
        b = c;
    return a > b ? a : b;
}

static mv_t SWH_ICODE pred_mv(struct swh264 *d, int list, int at, int w,
                              int ref)
{
    const int8_t *rc = d->ref_cache[list];
    const mv_t *mc = d->mv_cache[list];
    int a = rc[at - 1], b = rc[at - 8], ci = at - 8 + w, c = rc[ci];
    int match;
    mv_t ma, mb, m;

    if (c == -2)
    {
        ci = at - 9;
        c = rc[ci];
    }
    match = (a == ref) + (b == ref) + (c == ref);
    ma = mc[at - 1];
    if (match == 1)
        return a == ref ? ma : b == ref ? mc[at - 8] : mc[ci];
    if (match == 0 && b == -2 && c == -2 && a != -2)
        return ma;
    mb = mc[at - 8];
    m = mc[ci];
    if (ma == mb || ma == m)
        return ma;
    if (mb == m)
        return mb;
    return MV(median(MVX(ma), MVX(mb), MVX(m)),
              median(MVY(ma), MVY(mb), MVY(m)));
}

static mv_t pred_mv_16x8(struct swh264 *d, int list, int part, int ref)
{
    const int8_t *rc = d->ref_cache[list];
    if (part == 0)
    {
        if (rc[SC(0, -1)] == ref)
            return d->mv_cache[list][SC(0, -1)];
    }
    else if (rc[SC(-1, 2)] == ref)
        return d->mv_cache[list][SC(-1, 2)];
    return pred_mv(d, list, SC(0, 2 * part), 4, ref);
}

static mv_t pred_mv_8x16(struct swh264 *d, int list, int part, int ref)
{
    const int8_t *rc = d->ref_cache[list];
    if (part == 0)
    {
        if (rc[SC(-1, 0)] == ref)
            return d->mv_cache[list][SC(-1, 0)];
    }
    else
    {
        int ci = rc[8] == -2 ? SC(1, -1) : 8;
        if (rc[ci] == ref)
            return d->mv_cache[list][ci];
    }
    return pred_mv(d, list, SC(2 * part, 0), 2, ref);
}

/* ---- direct prediction (8.4.1.2), with direct_8x8_inference_flag ---- */

/* Motion of the 8x8 blocks in mask to the caches. True when all four are the
 * same. */
static bool SWH_ICODE pred_direct(struct swh264 *d, int mask)
{
    static const uint8_t corner[4] = { 0, 3, 12, 15 };
    const struct pic *col = d->list[1][0];
    const int8_t *cref0 = col->ref[0] + d->mbn * 4;
    const int8_t *cref1 = col->ref[1] + d->mbn * 4;
    const mv_t *cmv0 = col->mv[0] + d->mbn * 16;
    const mv_t *cmv1 = col->mv[1] + d->mbn * 16;
    int i, l;

    if (d->direct_spatial)
    {
        int ref[2];
        mv_t mv[2];
        int zeroed = 0;
        for (l = 0; l < 2; l++)
        {
            const int8_t *rc = d->ref_cache[l];
            int c = rc[8] == -2 ? rc[3] : rc[8];
            unsigned r = (unsigned)(int)rc[SC(-1, 0)];
            if ((unsigned)(int)rc[SC(0, -1)] < r)
                r = (unsigned)(int)rc[SC(0, -1)];
            if ((unsigned)c < r)
                r = (unsigned)c;
            ref[l] = (int)r < 0 ? -1 : (int)r;
            mv[l] = ref[l] >= 0 ? pred_mv(d, l, SC(0, 0), 4, ref[l]) : 0;
        }
        if (ref[0] < 0 && ref[1] < 0)
        {
            ref[0] = ref[1] = 0;
            zeroed = mask;  /* and mv is 0: no matter what col is */
        }
        else if (col->long_idx < 0 && ((ref[0] == 0 && mv[0]) ||
                                       (ref[1] == 0 && mv[1])))
        {
            for (i = 0; i < 4; i++)
            {
                mv_t m;
                if (!(mask & 1 << i))
                    continue;
                if (cref0[i] == 0)
                    m = cmv0[corner[i]];
                else if (cref0[i] < 0 && cref1[i] == 0)
                    m = cmv1[corner[i]];
                else
                    continue;
                if ((unsigned)(MVX(m) + 1) <= 2 && (unsigned)(MVY(m) + 1) <= 2)
                    zeroed |= 1 << i;
            }
        }
        if (mask == 15 && (zeroed == 0 || zeroed == 15))
        {
            for (l = 0; l < 2; l++)
            {
                fill_ref(d->ref_cache[l], SC(0, 0), 4, 4, ref[l]);
                fill_mv(d->mv_cache[l], SC(0, 0), 4, 4,
                        zeroed && ref[l] == 0 ? 0 : mv[l]);
            }
            return true;
        }
        for (i = 0; i < 4; i++)
        {
            int at = SC((i & 1) * 2, i & 2);
            if (!(mask & 1 << i))
                continue;
            for (l = 0; l < 2; l++)
            {
                fill_ref(d->ref_cache[l], at, 2, 2, ref[l]);
                fill_mv(d->mv_cache[l], at, 2, 2,
                        (zeroed >> i & 1) && ref[l] == 0 ? 0 : mv[l]);
            }
        }
        return false;
    }
    else
    {
        bool same = mask == 15;
        for (i = 0; i < 4; i++)
        {
            int at = SC((i & 1) * 2, i & 2), r0 = 0;
            mv_t m0 = 0, m1 = 0, c = 0;
            if (!(mask & 1 << i))
                continue;
            if (cref0[i] >= 0)
            {
                r0 = d->col_to_l0[0][cref0[i]];
                c = cmv0[corner[i]];
            }
            else if (cref1[i] >= 0)
            {
                r0 = d->col_to_l0[1][cref1[i]];
                c = cmv1[corner[i]];
            }
            if (c)
            {
                int s = d->dist_scale[r0];
                if (s == -32768)
                    m0 = c;
                else
                {
                    int x = (s * MVX(c) + 128) >> 8;
                    int y = (s * MVY(c) + 128) >> 8;
                    m0 = MV(x, y);
                    m1 = MV(x - MVX(c), y - MVY(c));
                }
            }
            fill_ref(d->ref_cache[0], at, 2, 2, r0);
            fill_ref(d->ref_cache[1], at, 2, 2, 0);
            fill_mv(d->mv_cache[0], at, 2, 2, m0);
            fill_mv(d->mv_cache[1], at, 2, 2, m1);
            if (i && (r0 != d->ref_cache[0][SC(0, 0)] ||
                      m0 != d->mv_cache[0][SC(0, 0)] ||
                      m1 != d->mv_cache[1][SC(0, 0)]))
                same = false;
        }
        return same;
    }
}

/* ---- motion compensation ---- */

/* a block of the picture, its samples beyond the edge those at it */
static void copy_clamped(uint8_t *dst, int ds, const uint8_t *src, int ss,
                         int pw, int ph, int x, int y, int w, int h)
{
    int left = x < 0 ? -x : 0, right = x + w > pw ? x + w - pw : 0, mid, k;

    if (left > w)
        left = w;
    if (right > w)
        right = w;
    mid = w - left - right;
    for (k = 0; k < h; k++, dst += ds)
    {
        int v = y + k, i;
        const uint8_t *s = src + (v < 0 ? 0 : v >= ph ? ph - 1 : v) * ss;
        for (i = 0; i < left; i++)
            dst[i] = s[0];
        if (mid > 0)
            memcpy(dst + left, s + x + left, mid);
        for (i = w - right; i < w; i++)
            dst[i] = s[pw - 1];
    }
}

/* mc_one() where the reference has no margins and they would be read */
static void SWH_NOINLINE mc_at_edge(struct swh264 *d, const struct pic *p,
                                    int xi, int yi, int fx, int fy, int w,
                                    int h, uint8_t *dy, int dys, uint8_t *dcb,
                                    uint8_t *dcr, int dcs)
{
    uint32_t tmp[24 * 21 / 4];
    uint8_t *t = (uint8_t *)tmp;
    int pw = d->sps.mbw * 16, ph = d->sps.mbh * 16, k;
    int cx = (xi & 1) * 4 + fx, cy = (yi & 1) * 4 + fy;

    copy_clamped(t, 24, p->y, d->stride, pw, ph, xi - 2, yi - 2, w + 5, h + 5);
    swh_mc_luma(dy, dys, t + 2 * 24 + 2, 24, w, h, fx, fy);
    for (k = 0; k < 2; k++)
    {
        copy_clamped(t, 24, k ? p->cr : p->cb, d->cstride, pw / 2, ph / 2,
                     xi >> 1, yi >> 1, w / 2 + 1, h / 2 + 1);
        swh_mc_chroma(k ? dcr : dcb, dcs, t, 24, w >> 1, h >> 1, cx, cy);
    }
}

/* one prediction of a w x h block at x, y of the picture */
SWH_INLINE void mc_one(struct swh264 *d, const struct pic *p, mv_t mv,
                       int x, int y, int w, int h, uint8_t *dy, int dys,
                       uint8_t *dcb, uint8_t *dcr, int dcs)
{
    int mx = MVX(mv) + x * 4, my = MVY(mv) + y * 4;
    int xi = mx >> 2, yi = my >> 2;
    int xmax = d->sps.mbw * 16 + 5, ymax = d->sps.mbh * 16 + 5;
    int cs = d->cstride;
    const uint8_t *cb, *cr;

    /* Beyond the edge every sample is the edge's: nearer is the same, and
     * the padding covers it. Chroma keeps its fraction, as it is flat too. */
    if (xi < -(16 + 5))
        xi = -(16 + 5);
    else if (xi > xmax)
        xi = xmax;
    if (yi < -(16 + 5))
        yi = -(16 + 5);
    else if (yi > ymax)
        yi = ymax;
    if (d->pk.on && (xi < 2 || yi < 2 || xi + w + 3 > xmax - 5 ||
                     yi + h + 3 > ymax - 5))
    {
        mc_at_edge(d, p, xi, yi, mx & 3, my & 3, w, h, dy, dys, dcb, dcr, dcs);
        return;
    }
    swh_mc_luma(dy, dys, p->y + yi * d->stride + xi, d->stride, w, h,
                mx & 3, my & 3);
    mx = (xi * 4) | (mx & 3);
    my = (yi * 4) | (my & 3);
    cb = p->cb + (my >> 3) * cs + (mx >> 3);
    cr = cb + (p->cr - p->cb);
    swh_mc_chroma(dcb, dcs, cb, cs, w >> 1, h >> 1, mx & 7, my & 7);
    swh_mc_chroma(dcr, dcs, cr, cs, w >> 1, h >> 1, mx & 7, my & 7);
}

static void SWH_ICODE predict(struct swh264 *d, int bx, int by, int w,
                              int h, int r0, int r1, mv_t m0, mv_t m1)
{
    int px = bx * 4, py = by * 4;
    int x = d->mbx * 16 + px, y = d->mby * 16 + py;
    uint8_t *dy = d->dy + py * d->stride + px;
    uint8_t *dcb = d->dcb + py / 2 * d->cstride + px / 2;
    uint8_t *dcr = d->dcr + py / 2 * d->cstride + px / 2;

    if (r0 >= 0 && r1 >= 0)
    {
        /* both to the cache first: the picture is only written */
        uint32_t tmp[2][(256 + 128) / 4];
        uint8_t *s = (uint8_t *)tmp[0], *t = (uint8_t *)tmp[1];
        int w0 = d->implicit[r0][r1], w1 = 64 - w0;
        mc_one(d, d->list[0][r0], m0, x, y, w, h,
               s, 16, s + 256, s + 264, 16);
        mc_one(d, d->list[1][r1], m1, x, y, w, h,
               t, 16, t + 256, t + 264, 16);
        swh_bipred(dy, d->stride, s, t, w, h, w0, w1);
        swh_bipred(dcb, d->cstride, s + 256, t + 256, w >> 1, h >> 1, w0, w1);
        swh_bipred(dcr, d->cstride, s + 264, t + 264, w >> 1, h >> 1, w0, w1);
        return;
    }
    if (r0 >= 0)
        mc_one(d, d->list[0][r0], m0, x, y, w, h,
               dy, d->stride, dcb, dcr, d->cstride);
    if (r1 >= 0)
        mc_one(d, d->list[1][r1], m1, x, y, w, h,
               dy, d->stride, dcb, dcr, d->cstride);
    else if (d->slice_type == SLICE_P && d->weight[r0].on)
    {
        const struct weight *q = &d->weight[r0];
        if (q->w[0] != 1 << d->weight_log2[0] || q->o[0])
            swh_weight(dy, d->stride, w, h, d->weight_log2[0], q->w[0],
                       q->o[0]);
        if (q->w[1] != 1 << d->weight_log2[1] || q->o[1])
            swh_weight(dcb, d->cstride, w >> 1, h >> 1, d->weight_log2[1],
                       q->w[1], q->o[1]);
        if (q->w[2] != 1 << d->weight_log2[1] || q->o[2])
            swh_weight(dcr, d->cstride, w >> 1, h >> 1, d->weight_log2[1],
                       q->w[2], q->o[2]);
    }
}

static void SWH_ICODE pk_part(struct swh264 *d, int bx, int by, int w, int h,
                              int r0, int r1, mv_t m0, mv_t m1);

static void SWH_ICODE mc_motion(struct swh264 *d, int bx, int by, int w,
                                int h, int r0, int r1, mv_t m0, mv_t m1)
{
    if (d->pk.on)
    {
        pk_part(d, bx, by, w, h, r0, r1, m0, m1);
        return;
    }
    stage(d, SWH264_PREDICT);
    predict(d, bx, by, w, h, r0, r1, m0, m1);
    stage(d, SWH264_REST);
}

static void SWH_ICODE SWH_NOINLINE mc_part(struct swh264 *d, int bx, int by,
                                           int w, int h)
{
    int at = SC(bx, by);
    mc_motion(d, bx, by, w, h, d->ref_cache[0][at],
              d->slice_type == SLICE_B ? d->ref_cache[1][at] : -1,
              d->mv_cache[0][at], d->mv_cache[1][at]);
}

SWH_INLINE void fill16(mv_t *m, mv_t v)
{
#ifdef CPU_ARM
    register mv_t a asm("r4") = v;
    register mv_t b asm("r5") = v;
    register mv_t c asm("r6") = v;
    register mv_t e asm("r7") = v;
    asm volatile("stmia %0!, {r4-r7}\n\tstmia %0!, {r4-r7}\n\t"
                 "stmia %0!, {r4-r7}\n\tstmia %0!, {r4-r7}"
                 : "+r"(m) : "r"(a), "r"(b), "r"(c), "r"(e) : "memory");
#else
    int i;
    for (i = 0; i < 16; i++)
        m[i] = v;
#endif
}

/* the motion of the caches to the picture, for its neighbours, the
 * deblocking and direct prediction */
static void SWH_ICODE store_motion(struct swh264 *d)
{
    int l, y;
    for (l = 0; l < 2; l++)
    {
        int8_t *r = d->cur->ref[l] + d->mbn * 4;
        mv_t *m = d->cur->mv[l] + d->mbn * 16;
        const int8_t *rc = d->ref_cache[l];
        const mv_t *mc = &d->mv_cache[l][SC(0, 0)];
        if (l && d->slice_type != SLICE_B)
        {
            WR32(r, 0xffffffffu);
            break;
        }
        r[0] = rc[SC(0, 0)];
        r[1] = rc[SC(2, 0)];
        r[2] = rc[SC(0, 2)];
        r[3] = rc[SC(2, 2)];
        for (y = 0; y < 4; y++, m += 4, mc += 8)
        {
            m[0] = mc[0];
            m[1] = mc[1];
            m[2] = mc[2];
            m[3] = mc[3];
        }
    }
}

/* ---- intra prediction (8.3) ---- */

static void SWH_ICODE pred_i4(uint8_t *p, int s, int mode, bool left, bool top,
                              const uint8_t *tr)
{
    /* e[4] is the corner; above it the row above, below the column left */
    int e_[13], *e = e_ + 4;
    int i, v;

#define P(x, y) p[(x) + (y) * s]
#define F3(a, b, c) (((a) + 2 * (b) + (c) + 2) >> 2)
#define F2(a, b) (((a) + (b) + 1) >> 1)
    switch (mode)
    {
    case 0:
        v = RD32(p - s);
        for (i = 0; i < 4; i++)
            WR32(p + i * s, v);
        return;
    case 1:
        for (i = 0; i < 4; i++, p += s)
            WR32(p, p[-1] * 0x01010101u);
        return;
    case 2:
        v = 0;
        if (top)
            v += p[-s] + p[1 - s] + p[2 - s] + p[3 - s];
        if (left)
            v += p[-1] + p[s - 1] + p[2 * s - 1] + p[3 * s - 1];
        v = top && left ? (v + 4) >> 3 : top || left ? (v + 2) >> 2 : 128;
        v = (int)(v * 0x01010101u);
        for (i = 0; i < 4; i++)
            WR32(p + i * s, v);
        return;
    case 3:
    case 7:
        for (i = 0; i < 4; i++)
        {
            e[1 + i] = p[i - s];
            e[5 + i] = tr[i];
        }
        break;
    case 8:
        break;
    default:
        for (i = 0; i < 5; i++)
            e[i] = p[i - 1 - s];
        for (i = 0; i < 4; i++)
            e[-1 - i] = p[i * s - 1];
    }
    switch (mode)
    {
    case 3:
        P(0,0) = F3(e[1], e[2], e[3]);
        P(1,0) = P(0,1) = F3(e[2], e[3], e[4]);
        P(2,0) = P(1,1) = P(0,2) = F3(e[3], e[4], e[5]);
        P(3,0) = P(2,1) = P(1,2) = P(0,3) = F3(e[4], e[5], e[6]);
        P(3,1) = P(2,2) = P(1,3) = F3(e[5], e[6], e[7]);
        P(3,2) = P(2,3) = F3(e[6], e[7], e[8]);
        P(3,3) = F3(e[7], e[8], e[8]);
        break;
    case 4:
        P(0,3) = F3(e[-4], e[-3], e[-2]);
        P(0,2) = P(1,3) = F3(e[-3], e[-2], e[-1]);
        P(0,1) = P(1,2) = P(2,3) = F3(e[-2], e[-1], e[0]);
        P(0,0) = P(1,1) = P(2,2) = P(3,3) = F3(e[-1], e[0], e[1]);
        P(1,0) = P(2,1) = P(3,2) = F3(e[0], e[1], e[2]);
        P(2,0) = P(3,1) = F3(e[1], e[2], e[3]);
        P(3,0) = F3(e[2], e[3], e[4]);
        break;
    case 5:
        P(0,0) = P(1,2) = F2(e[0], e[1]);
        P(1,0) = P(2,2) = F2(e[1], e[2]);
        P(2,0) = P(3,2) = F2(e[2], e[3]);
        P(3,0) = F2(e[3], e[4]);
        P(0,1) = P(1,3) = F3(e[-1], e[0], e[1]);
        P(1,1) = P(2,3) = F3(e[0], e[1], e[2]);
        P(2,1) = P(3,3) = F3(e[1], e[2], e[3]);
        P(3,1) = F3(e[2], e[3], e[4]);
        P(0,2) = F3(e[-2], e[-1], e[0]);
        P(0,3) = F3(e[-3], e[-2], e[-1]);
        break;
    case 6:
        P(0,0) = P(2,1) = F2(e[0], e[-1]);
        P(0,1) = P(2,2) = F2(e[-1], e[-2]);
        P(0,2) = P(2,3) = F2(e[-2], e[-3]);
        P(0,3) = F2(e[-3], e[-4]);
        P(1,0) = P(3,1) = F3(e[-1], e[0], e[1]);
        P(1,1) = P(3,2) = F3(e[0], e[-1], e[-2]);
        P(1,2) = P(3,3) = F3(e[-1], e[-2], e[-3]);
        P(1,3) = F3(e[-2], e[-3], e[-4]);
        P(2,0) = F3(e[0], e[1], e[2]);
        P(3,0) = F3(e[1], e[2], e[3]);
        break;
    case 7:
        P(0,0) = F2(e[1], e[2]);
        P(1,0) = P(0,2) = F2(e[2], e[3]);
        P(2,0) = P(1,2) = F2(e[3], e[4]);
        P(3,0) = P(2,2) = F2(e[4], e[5]);
        P(3,2) = F2(e[5], e[6]);
        P(0,1) = F3(e[1], e[2], e[3]);
        P(1,1) = P(0,3) = F3(e[2], e[3], e[4]);
        P(2,1) = P(1,3) = F3(e[3], e[4], e[5]);
        P(3,1) = P(2,3) = F3(e[4], e[5], e[6]);
        P(3,3) = F3(e[5], e[6], e[7]);
        break;
    case 8:
    {
        int l0 = p[-1], l1 = p[s - 1], l2 = p[2 * s - 1], l3 = p[3 * s - 1];
        P(0,0) = F2(l0, l1);
        P(1,0) = F3(l0, l1, l2);
        P(2,0) = P(0,1) = F2(l1, l2);
        P(3,0) = P(1,1) = F3(l1, l2, l3);
        P(2,1) = P(0,2) = F2(l2, l3);
        P(3,1) = P(1,2) = F3(l2, l3, l3);
        P(2,2) = P(3,2) = P(0,3) = P(1,3) = P(2,3) = P(3,3) = l3;
        break;
    }
    }
#undef P
#undef F3
#undef F2
}

static void pred_plane(uint8_t *p, int s, int n)
{
    int half = n / 2, h = 0, v = 0, i, x, a, b, c;

    for (i = 1; i <= half; i++)
    {
        h += i * (p[half - 1 + i - s] - p[half - 1 - i - s]);
        v += i * (p[(half - 1 + i) * s - 1] - p[(half - 1 - i) * s - 1]);
    }
    if (n == 16)
    {
        b = (5 * h + 32) >> 6;
        c = (5 * v + 32) >> 6;
    }
    else
    {
        b = (34 * h + 32) >> 6;
        c = (34 * v + 32) >> 6;
    }
    a = 16 * (p[(n - 1) * s - 1] + p[n - 1 - s]) + 16 -
        (half - 1) * (b + c);
    for (i = 0; i < n; i++, p += s, a += c)
    {
        int t = a;
        for (x = 0; x < n; x++, t += b)
            p[x] = swh_clip8(t >> 5);
    }
}

static void fill_block(uint8_t *p, int s, int w, int h, int v)
{
    uint32_t q = v * 0x01010101u;
    int x;
    for (; h > 0; h--, p += s)
        for (x = 0; x < w; x += 4)
            WR32(p + x, q);
}

static void pred_i16(uint8_t *p, int s, int mode, bool left, bool top)
{
    int i, v = 0;
    switch (mode)
    {
    case 0:
        for (i = 0; i < 16; i++)
            memcpy(p + i * s, p - s, 16);
        break;
    case 1:
        for (i = 0; i < 16; i++, p += s)
            fill_block(p, s, 16, 1, p[-1]);
        break;
    case 2:
        for (i = 0; i < 16; i++)
            v += (top ? p[i - s] : 0) + (left ? p[i * s - 1] : 0);
        v = top && left ? (v + 16) >> 5 : top || left ? (v + 8) >> 4 : 128;
        fill_block(p, s, 16, 16, v);
        break;
    default:
        pred_plane(p, s, 16);
    }
}

static void pred_chroma(uint8_t *p, int s, int mode, bool left, bool top)
{
    int i, t0 = 0, t1 = 0, l0 = 0, l1 = 0;
    switch (mode)
    {
    case 0:
        for (i = 0; i < 4; i++)
        {
            if (top)
            {
                t0 += p[i - s];
                t1 += p[4 + i - s];
            }
            if (left)
            {
                l0 += p[i * s - 1];
                l1 += p[(4 + i) * s - 1];
            }
        }
        if (top && left)
        {
            fill_block(p, s, 4, 4, (t0 + l0 + 4) >> 3);
            fill_block(p + 4, s, 4, 4, (t1 + 2) >> 2);
            fill_block(p + 4 * s, s, 4, 4, (l1 + 2) >> 2);
            fill_block(p + 4 * s + 4, s, 4, 4, (t1 + l1 + 4) >> 3);
        }
        else if (top)
        {
            fill_block(p, s, 4, 8, (t0 + 2) >> 2);
            fill_block(p + 4, s, 4, 8, (t1 + 2) >> 2);
        }
        else if (left)
        {
            fill_block(p, s, 8, 4, (l0 + 2) >> 2);
            fill_block(p + 4 * s, s, 8, 4, (l1 + 2) >> 2);
        }
        else
            fill_block(p, s, 8, 8, 128);
        break;
    case 1:
        for (i = 0; i < 8; i++, p += s)
            fill_block(p, s, 8, 1, p[-1]);
        break;
    case 2:
        for (i = 0; i < 8; i++)
            memcpy(p + i * s, p - s, 8);
        break;
    default:
        pred_plane(p, s, 8);
    }
}

/* The row above is deblocked already, but prediction is from what it was:
 * swap that in, and out again. */
static void swap_border(struct swh264 *d)
{
    int k, i, n = 16 + (d->tr_ok ? 4 : 0);
    uint8_t *a = d->dy - d->stride, *b = d->border[0] + d->mbx * 16;
    for (i = d->tl_ok ? -1 : 0; i < n; i++)
    {
        uint8_t t = a[i];
        a[i] = b[i];
        b[i] = t;
    }
    for (k = 1; k < 3; k++)
    {
        a = (k == 1 ? d->dcb : d->dcr) - d->cstride;
        b = d->border[k] + d->mbx * 8;
        for (i = d->tl_ok ? -1 : 0; i < 8; i++)
        {
            uint8_t t = a[i];
            a[i] = b[i];
            b[i] = t;
        }
    }
}

/* ---- residual (9.3.3.1.3, 7.3.5.3.3) ---- */

enum { CAT_I16DC, CAT_I16AC, CAT_LUMA, CAT_CDC, CAT_CAC };

/* The coefficients of a block whose coded_block_flag is 1, dequantized by q
 * (NULL: not). Returns how many. */
static int SWH_ICODE residual(struct swh264 *d, int cat, int16_t *coef,
                              const uint16_t *q, int max)
{
    static const uint8_t sig_base[5] SWH_IDATA =
        { 105 + 0, 105 + 15, 105 + 29, 105 + 44, 105 + 47 };
    static const uint8_t abs_base[5] SWH_IDATA =
        { 0, 10, 20, 30, 39 };
    static const uint8_t one_ctx[8] SWH_IDATA = { 1, 2, 3, 4, 0, 0, 0, 0 };
    static const uint8_t gt1_ctx[2][8] SWH_IDATA =
        { { 5, 5, 5, 5, 6, 7, 8, 9 }, { 5, 5, 5, 5, 6, 7, 8, 8 } };
    static const uint8_t next_node[2][8] SWH_IDATA =
        { { 1, 2, 3, 3, 4, 5, 6, 7 }, { 4, 4, 4, 4, 5, 6, 7, 7 } };
    struct cab c;
    uint8_t idx[16];
    uint8_t *sig = d->state + sig_base[cat];
    uint8_t *last = sig + 61;
    uint8_t *lev = d->state + 227 + abs_base[cat];
    const uint8_t *gt1 = gt1_ctx[cat == CAT_CDC];
    const uint8_t *scan = zigzag + (max == 15);
    int n = 0, i, node = 0, total;

    CAB_LOAD(c, d);
    for (i = 0; i < max - 1; i++)
    {
        if (cab_bit(&c, sig + i))
        {
            idx[n++] = i;
            if (cab_bit(&c, last + i))
                goto levels;
        }
    }
    idx[n++] = i;
levels:
    total = n;
    do
    {
        int at = idx[--n], v;
        if (cat != CAT_CDC)
            at = scan[at];
        if (!cab_bit(&c, lev + one_ctx[node]))
        {
            v = 1;
            node = next_node[0][node];
        }
        else
        {
            uint8_t *s = lev + gt1[node];
            v = 2;
            node = next_node[1][node];
            while (v < 15 && cab_bit(&c, s))
                v++;
            if (v == 15)
            {
                int j = 0;
                while (j < 16 && cab_bypass(&c))
                    j++;
                v = 1;
                while (j--)
                    v += v + cab_bypass(&c);
                v += 14;
            }
        }
        if (cab_bypass(&c))
            v = -v;
        coef[at] = q ? v * q[at] : v;
    } while (n);
    CAB_SAVE(c, d);
    return total;
}

/* the same as residual(), as they are: the places in the order they are read,
 * and the levels, the last's first */
static int SWH_ICODE read_levels(struct swh264 *d, int cat, int max,
                                 uint8_t *idx, int16_t *level)
{
    static const uint8_t sig_base[5] SWH_IDATA =
        { 105 + 0, 105 + 15, 105 + 29, 105 + 44, 105 + 47 };
    static const uint8_t abs_base[5] SWH_IDATA =
        { 0, 10, 20, 30, 39 };
    static const uint8_t one_ctx[8] SWH_IDATA = { 1, 2, 3, 4, 0, 0, 0, 0 };
    static const uint8_t gt1_ctx[2][8] SWH_IDATA =
        { { 5, 5, 5, 5, 6, 7, 8, 9 }, { 5, 5, 5, 5, 6, 7, 8, 8 } };
    static const uint8_t next_node[2][8] SWH_IDATA =
        { { 1, 2, 3, 3, 4, 5, 6, 7 }, { 4, 4, 4, 4, 5, 6, 7, 7 } };
    struct cab c;
    uint8_t *sig = d->state + sig_base[cat];
    uint8_t *last = sig + 61;
    uint8_t *lev = d->state + 227 + abs_base[cat];
    const uint8_t *gt1 = gt1_ctx[cat == CAT_CDC];
    int n = 0, i, node = 0, total;

    CAB_LOAD(c, d);
    for (i = 0; i < max - 1; i++)
    {
        if (cab_bit(&c, sig + i))
        {
            idx[n++] = i;
            if (cab_bit(&c, last + i))
                goto levels;
        }
    }
    idx[n++] = i;
levels:
    total = n;
    do
    {
        int v;
        n--;
        if (!cab_bit(&c, lev + one_ctx[node]))
        {
            v = 1;
            node = next_node[0][node];
        }
        else
        {
            uint8_t *s = lev + gt1[node];
            v = 2;
            node = next_node[1][node];
            while (v < 15 && cab_bit(&c, s))
                v++;
            if (v == 15)
            {
                int j = 0;
                while (j < 16 && cab_bypass(&c))
                    j++;
                v = 1;
                while (j--)
                    v += v + cab_bypass(&c);
                v += 14;
            }
        }
        if (cab_bypass(&c))
            v = -v;
        *level++ = v;
    } while (n);
    CAB_SAVE(c, d);
    return total;
}

static int pk_residual(struct swh264 *d, int cat, int max, int nc,
                       bool coded);
SWH_INLINE int pk_nc(struct swh264 *d, const uint8_t *nc, int x, int y);

/* nnz places: luma in cache 0, cb 1, cr 2 */
SWH_INLINE int block_flag(struct swh264 *d, int cat, const uint8_t *nc)
{
    static const uint8_t base[5] = { 85, 89, 93, 97, 101 };
    return bin(d, base[cat] + (nc[-1] != 0) + 2 * (nc[-8] != 0));
}

static void SWH_ICODE load_nnz_cache(struct swh264 *d)
{
    const uint8_t *z = d->nnz + d->mbn * 24;
    int none = d->mb_flags & MB_INTRA ? 1 : 0;
    uint8_t *a = d->nnz_cache[0], *b = d->nnz_cache[1], *c = d->nnz_cache[2];

    memset(d->nnz_cache, 0, sizeof(d->nnz_cache));
    if (d->top_ok)
    {
        const uint8_t *t = z - d->sps.mbw * 24;
        WR32(a + 4, RD32(t + 12));
        b[4] = t[18];
        b[5] = t[19];
        c[4] = t[22];
        c[5] = t[23];
    }
    else
    {
        a[4] = a[5] = a[6] = a[7] = none;
        b[4] = b[5] = c[4] = c[5] = none;
    }
    if (d->left_ok)
    {
        const uint8_t *t = z - 24;
        a[11] = t[3];
        a[19] = t[7];
        a[27] = t[11];
        a[35] = t[15];
        b[11] = t[17];
        b[19] = t[19];
        c[11] = t[21];
        c[19] = t[23];
    }
    else
    {
        a[11] = a[19] = a[27] = a[35] = none;
        b[11] = b[19] = c[11] = c[19] = none;
    }
}

static void save_nnz_cache(struct swh264 *d)
{
    uint8_t *z = d->nnz + d->mbn * 24;
    const uint8_t *a = d->nnz_cache[0], *b = d->nnz_cache[1];
    const uint8_t *c = d->nnz_cache[2];
    WR32(z, RD32(a + 12));
    WR32(z + 4, RD32(a + 20));
    WR32(z + 8, RD32(a + 28));
    WR32(z + 12, RD32(a + 36));
    z[16] = b[12];
    z[17] = b[13];
    z[18] = b[20];
    z[19] = b[21];
    z[20] = c[12];
    z[21] = c[13];
    z[22] = c[20];
    z[23] = c[21];
}

/* 4x4 luma blocks of cbp to coef */
static void SWH_ICODE luma_residual(struct swh264 *d, int cat, int max)
{
    const uint16_t *q = dequant[d->qp];
    int i;
    for (i = 0; i < 16; i++)
    {
        int r = blk_raster[i];
        uint8_t *nc = &d->nnz_cache[0][SC(r & 3, r >> 2)];
        if (!(d->cbp >> (i >> 2) & 1))
        {
            i |= 3;
            continue;
        }
        if (d->pk.on)
        {
            bool coded = block_flag(d, cat, nc);
            *nc = pk_residual(d, cat, max, pk_nc(d, nc, r & 3, r >> 2),
                              coded);
        }
        else if (block_flag(d, cat, nc))
            *nc = residual(d, cat, d->coef[r], q, max);
    }
}

static void chroma_residual(struct swh264 *d)
{
    int qp = d->chroma_qp_tab[d->qp];
    const uint16_t *q = dequant[qp];
    int k, i;

    if (!(d->cbp & 0x30))
        return;
    for (k = 0; k < 2; k++)
    {
        int bit = CBP_DC_CB << k;
        int16_t *c = d->coef[16 + 4 * k];
        int16_t *dc = d->dc;
        if (!bin(d, 97 + !!(d->left_cbp & bit) + 2 * !!(d->top_cbp & bit)))
        {
            if (d->pk.on)
                pk_residual(d, CAT_CDC, 4, -1, false);
            continue;
        }
        d->cbp |= bit;
        if (d->pk.on)
        {
            pk_residual(d, CAT_CDC, 4, -1, true);
            continue;
        }
        dc[0] = dc[1] = dc[2] = dc[3] = 0;
        residual(d, CAT_CDC, dc, NULL, 4);
        {
            int a = dc[0] + dc[1], b = dc[0] - dc[1];
            int e = dc[2] + dc[3], f = dc[2] - dc[3];
            /* 16 * dequant >> 5 */
            c[0] = ((a + e) * q[0]) >> 1;
            c[16] = ((b + f) * q[0]) >> 1;
            c[32] = ((a - e) * q[0]) >> 1;
            c[48] = ((b - f) * q[0]) >> 1;
        }
    }
    if (!(d->cbp & 0x20))
        return;
    for (k = 0; k < 2; k++)
        for (i = 0; i < 4; i++)
        {
            uint8_t *nc = &d->nnz_cache[1 + k][SC(i & 1, i >> 1)];
            if (d->pk.on)
            {
                bool coded = block_flag(d, CAT_CAC, nc);
                *nc = pk_residual(d, CAT_CAC, 15,
                                  pk_nc(d, nc, i & 1, i >> 1), coded);
            }
            else if (block_flag(d, CAT_CAC, nc))
                *nc = residual(d, CAT_CAC, d->coef[16 + 4 * k + i], q, 15);
        }
}

static void SWH_ICODE add_chroma(struct swh264 *d)
{
    int k, i;
    if (!(d->cbp & 0x30))
        return;
    for (k = 0; k < 2; k++)
    {
        uint8_t *p = k ? d->dcr : d->dcb;
        for (i = 0; i < 4; i++)
        {
            int16_t *c = d->coef[16 + 4 * k + i];
            uint8_t *q = p + (i & 1) * 4 + (i >> 1) * 4 * d->cstride;
            if (d->nnz_cache[1 + k][SC(i & 1, i >> 1)])
                swh_idct4_add(q, d->cstride, c);
            else if (c[0])
                swh_idct4_dc_add(q, d->cstride, c);
        }
    }
}

/* ---- macroblock ---- */

static int read_intra_type(struct swh264 *d, int ctx, bool islice)
{
    int t;
    if (islice)
    {
        int c = 0;
        if (d->left_ok && !(d->flags[d->mbn - 1] & MB_I4))
            c++;
        if (d->top_ok && !(d->flags[d->mbn - d->sps.mbw] & MB_I4))
            c++;
        if (!bin(d, ctx + c))
            return 0;
        ctx += 2;
    }
    else if (!bin(d, ctx))
        return 0;
    if (terminate(d))
        return 25;
    t = 1 + 12 * bin(d, ctx + 1);
    if (bin(d, ctx + 2))
        t += 4 + 4 * bin(d, ctx + 2 + islice);
    t += 2 * bin(d, ctx + 3 + islice);
    t += bin(d, ctx + 3 + 2 * islice);
    return t;
}

static int read_b_type(struct swh264 *d)
{
    int c = 0, b;
    if (d->left_ok && !(d->flags[d->mbn - 1] & MB_DIRECT))
        c++;
    if (d->top_ok && !(d->flags[d->mbn - d->sps.mbw] & MB_DIRECT))
        c++;
    if (!bin(d, 27 + c))
        return 0;
    if (!bin(d, 27 + 3))
        return 1 + bin(d, 27 + 5);
    b = bin(d, 27 + 4) << 3;
    b |= bin(d, 27 + 5) << 2;
    b |= bin(d, 27 + 5) << 1;
    b |= bin(d, 27 + 5);
    if (b < 8)
        return b + 3;
    if (b == 13)
        return 23 + read_intra_type(d, 32, false);
    if (b == 14)
        return 11;
    if (b == 15)
        return 22;
    return (b << 1 | bin(d, 27 + 5)) - 4;
}

static int read_b_sub(struct swh264 *d)
{
    int t = 3;
    if (!bin(d, 36))
        return 0;
    if (!bin(d, 37))
        return 1 + bin(d, 39);
    if (bin(d, 38))
    {
        if (bin(d, 39))
            return 11 + bin(d, 39);
        t += 4;
    }
    t += 2 * bin(d, 39);
    return t + bin(d, 39);
}

static int read_p_sub(struct swh264 *d)
{
    if (bin(d, 21))
        return 0;
    if (!bin(d, 22))
        return 1;
    return bin(d, 23) ? 2 : 3;
}

/* ref_idx > 0 of the neighbours, but not of direct ones: those are in the
 * cache of 8x8 blocks dir, a bit for each of left 0, 1 and top 0, 1 */
static int read_ref(struct swh264 *d, int list, int i8, int nb_direct)
{
    int at = SC((i8 & 1) * 2, i8 & 2);
    const int8_t *rc = d->ref_cache[list];
    int a = rc[at - 1] > 0, b = rc[at - 8] > 0, c, r = 0;

    if (d->slice_type == SLICE_B)
    {
        if (i8 & 1 ? d->sub_direct >> (i8 - 1) & 1 : nb_direct >> (i8 >> 1) & 1)
            a = 0;
        if (i8 & 2 ? d->sub_direct >> (i8 - 2) & 1 : nb_direct >> (2 + i8) & 1)
            b = 0;
    }
    c = a + 2 * b;
    while (bin(d, 54 + c))
    {
        r++;
        c = (c >> 2) + 4;
        if (r >= 32)
            return -1;
    }
    return r;
}

static int SWH_ICODE read_mvd1(struct swh264 *d, int ctx, int sum, int *mag)
{
    struct cab c;
    uint8_t *s = d->state + ctx;
    int v;

    CAB_LOAD(c, d);
    if (!cab_bit(&c, s + (sum > 2) + (sum > 32)))
    {
        CAB_SAVE(c, d);
        *mag = 0;
        return 0;
    }
    v = 1;
    s += 3;
    while (v < 9 && cab_bit(&c, s))
    {
        if (v < 4)
            s++;
        v++;
    }
    if (v >= 9)
    {
        int k = 3;
        while (k < 24 && cab_bypass(&c))
            v += 1 << k++;
        while (k--)
            v += cab_bypass(&c) << k;
    }
    *mag = v < 70 ? v : 70;
    if (cab_bypass(&c))
        v = -v;
    CAB_SAVE(c, d);
    return v;
}

/* the difference, added to pred; both to the caches */
SWH_INLINE void read_mv(struct swh264 *d, int list, int at, int w, int h,
                        mv_t pred)
{
    uint8_t (*c)[2] = d->mvd_cache[list];
    int ax, ay, x, y;
    x = read_mvd1(d, 40, c[at - 1][0] + c[at - 8][0], &ax);
    y = read_mvd1(d, 47, c[at - 1][1] + c[at - 8][1], &ay);
    fill_mvd(c, at, w, h, ax, ay);
    fill_mv(d->mv_cache[list], at, w, h, MV(MVX(pred) + x, MVY(pred) + y));
}

static int read_cbp(struct swh264 *d)
{
    int a = d->left_cbp, b = d->top_cbp, v, c;
    v = bin(d, 73 + !(a & 2) + 2 * !(b & 4));
    v |= bin(d, 73 + !(v & 1) + 2 * !(b & 8)) << 1;
    v |= bin(d, 73 + !(a & 8) + 2 * !(v & 1)) << 2;
    v |= bin(d, 73 + !(v & 4) + 2 * !(v & 2)) << 3;
    a = a >> 4 & 3;
    b = b >> 4 & 3;
    c = (a > 0) + 2 * (b > 0);
    if (bin(d, 77 + c))
        v |= (1 + bin(d, 81 + (a == 2) + 2 * (b == 2))) << 4;
    return v;
}

static bool read_dqp(struct swh264 *d)
{
    int c = d->last_dqp != 0, v = 0;
    while (bin(d, 60 + c))
    {
        c = 2 + (c >> 1);
        if (++v > 104)
            return false;
    }
    v = v & 1 ? (v + 1) >> 1 : -(v >> 1);
    d->last_dqp = v;
    d->qp += v;
    if (d->qp < 0)
        d->qp += 52;
    else if (d->qp > 51)
        d->qp -= 52;
    return (unsigned)d->qp <= 51;
}

static void pk_type(struct swh264 *d, int type);
static void pk_cbp(struct swh264 *d, bool intra);
static void pk_pcm(struct swh264 *d, const uint8_t *s);
SWH_INLINE void pk_put(struct pack *p, int n, uint32_t v);
SWH_INLINE void pk_ue(struct pack *p, unsigned v);
SWH_INLINE void pk_se(struct pack *p, int v);

static bool decode_pcm(struct swh264 *d)
{
    const uint8_t *p = d->cp;
    int y;

    if (d->low & 1)
        p--;
    if (d->cend - p < 384)
        return false;
    if (d->pk.on)
    {
        pk_pcm(d, p);
        p += 384;
    }
    else
    {
        for (y = 0; y < 16; y++, p += 16)
            memcpy(d->dy + y * d->stride, p, 16);
        for (y = 0; y < 8; y++, p += 8)
            memcpy(d->dcb + y * d->cstride, p, 8);
        for (y = 0; y < 8; y++, p += 8)
            memcpy(d->dcr + y * d->cstride, p, 8);
    }
    cabac_start(d, p, d->cend);
    memset(d->nnz + d->mbn * 24, 16, 24);
    d->cbps[d->mbn] = 0x72f;
    d->qps[d->mbn] = 0;
    d->cmode[d->mbn] = 0;
    d->last_dqp = 0;
    return true;
}

static void intra_motion(struct swh264 *d)
{
    WR32(d->cur->ref[0] + d->mbn * 4, 0xffffffffu);
    WR32(d->cur->ref[1] + d->mbn * 4, 0xffffffffu);
    d->direct8[d->mbn] = 0;
    if (d->slice_type != SLICE_I)
        clear_mvd_edges(d);
}

static void load_cbps(struct swh264 *d)
{
    int none = d->mb_flags & MB_INTRA ? 0x70f : 0x00f;
    d->left_cbp = d->left_ok ? d->cbps[d->mbn - 1] : none;
    d->top_cbp = d->top_ok ? d->cbps[d->mbn - d->sps.mbw] : none;
}

static bool decode_intra(struct swh264 *d, int type)
{
    int n = d->mbn, w = d->sps.mbw, i, k, cm, i16mode = 0;
    int8_t *m = d->i4_cache;
    int flags = type == 0 ? MB_I4 : type == 25 ? MB_PCM : MB_I16;

    d->mb_flags = d->flags[n] = flags;
    intra_motion(d);
    if (flags != MB_I4)
    {
        WR32(d->i4_top + d->mbx * 4, 0x02020202u);
        WR32(d->i4_left, 0x02020202u);
    }
    if (d->pk.on)
    {
        pk_type(d, 5 + type);
        d->pk.still[n] = 0;
        WR32(d->cur->ref[2] + n * 4, 0xffffffffu);
    }
    if (flags == MB_PCM)
        return decode_pcm(d);
    if (flags == MB_I4)
    {
        for (i = 0; i < 4; i++)
        {
            m[4 + i] = d->top_ok ? d->i4_top[d->mbx * 4 + i] : -1;
            m[11 + 8 * i] = d->left_ok ? d->i4_left[i] : -1;
        }
        for (i = 0; i < 16; i++)
        {
            int r = blk_raster[i], at = SC(r & 3, r >> 2);
            int p = m[at - 1] < m[at - 8] ? m[at - 1] : m[at - 8];
            if (p < 0)
                p = 2;
            if (!bin(d, 68))
            {
                int v = bin(d, 69);
                v |= bin(d, 69) << 1;
                v |= bin(d, 69) << 2;
                p = v + (v >= p);
                if (d->pk.on)
                    pk_put(&d->pk, 4, v);
            }
            else if (d->pk.on)
                pk_put(&d->pk, 1, 1);
            m[at] = p;
        }
        WR32(d->i4_top + d->mbx * 4, RD32(m + SC(0, 3)));
        for (i = 0; i < 4; i++)
            d->i4_left[i] = m[SC(3, i)];
    }
    else
    {
        i16mode = (type - 1) & 3;
        d->cbp = ((type - 1) / 4 % 3) << 4 | (type >= 13 ? 15 : 0);
    }
    k = (d->left_ok && d->cmode[n - 1]) + (d->top_ok && d->cmode[n - w]);
    cm = 0;
    if (bin(d, 64 + k))
        cm = !bin(d, 67) ? 1 : !bin(d, 67) ? 2 : 3;
    d->cmode[n] = cm;
    load_cbps(d);
    if (d->pk.on)
        pk_ue(&d->pk, cm);
    if (flags == MB_I4)
    {
        d->cbp = read_cbp(d);
        if (d->pk.on)
            pk_cbp(d, true);
    }
    load_nnz_cache(d);
    if (d->cbp || flags == MB_I16)
    {
        if (!read_dqp(d))
            return false;
        if (d->pk.on)
            pk_se(&d->pk, d->last_dqp);
        if (flags == MB_I16)
        {
            bool coded = bin(d, 85 + !!(d->left_cbp & CBP_DC_Y) +
                             2 * !!(d->top_cbp & CBP_DC_Y));
            if (d->pk.on)
            {
                pk_residual(d, CAT_I16DC, 16,
                            pk_nc(d, &d->nnz_cache[0][SC(0, 0)], 0, 0), coded);
                if (coded)
                    d->cbp |= CBP_DC_Y;
            }
            else if (coded)
            {
                int16_t *dc = d->dc;
                int q = dequant[d->qp][0];
                d->cbp |= CBP_DC_Y;
                memset(dc, 0, 32);
                residual(d, CAT_I16DC, dc, NULL, 16);
                for (i = 0; i < 4; i++)
                {
                    int a = dc[4 * i] + dc[4 * i + 1];
                    int b = dc[4 * i] - dc[4 * i + 1];
                    int e = dc[4 * i + 2] + dc[4 * i + 3];
                    int f = dc[4 * i + 2] - dc[4 * i + 3];
                    dc[4 * i] = a + e;
                    dc[4 * i + 1] = a - e;
                    dc[4 * i + 2] = b - f;
                    dc[4 * i + 3] = b + f;
                }
                for (i = 0; i < 4; i++)
                {
                    int a = dc[i] + dc[4 + i], b = dc[i] - dc[4 + i];
                    int e = dc[8 + i] + dc[12 + i], f = dc[8 + i] - dc[12 + i];
                    d->coef[i][0] = ((a + e) * q + 2) >> 2;
                    d->coef[4 + i][0] = ((a - e) * q + 2) >> 2;
                    d->coef[8 + i][0] = ((b - f) * q + 2) >> 2;
                    d->coef[12 + i][0] = ((b + f) * q + 2) >> 2;
                }
            }
            if (d->cbp & 15)
                luma_residual(d, CAT_I16AC, 15);
        }
        else
            luma_residual(d, CAT_LUMA, 16);
        chroma_residual(d);
    }
    else
        d->last_dqp = 0;
    save_nnz_cache(d);
    d->cbps[n] = d->cbp;
    d->qps[n] = d->qp;
    if (d->pk.on)
        return true;

    if (d->top_ok)
        swap_border(d);
    if (flags == MB_I4)
    {
        for (i = 0; i < 16; i++)
        {
            int r = blk_raster[i], x = r & 3, y = r >> 2, nz;
            uint8_t *p = d->dy + y * 4 * d->stride + x * 4;
            const uint8_t *tr = p - d->stride + 4;
            uint8_t rep[4];
            bool top = y || d->top_ok;
            /* above right: not decoded yet for these */
            if (y ? (0xa8a0 >> r & 1) : x == 3 ? !d->tr_ok : !d->top_ok)
            {
                if (top)
                    memset(rep, p[3 - d->stride], 4);
                tr = rep;
            }
            pred_i4(p, d->stride, m[SC(x, y)], x || d->left_ok, top, tr);
            nz = d->nnz_cache[0][SC(x, y)];
            if (nz)
                swh_idct4_add(p, d->stride, d->coef[r]);
        }
    }
    else
    {
        pred_i16(d->dy, d->stride, i16mode, d->left_ok, d->top_ok);
        if (d->cbp & (15 | CBP_DC_Y))
            for (i = 0; i < 16; i++)
            {
                uint8_t *p = d->dy + (i >> 2) * 4 * d->stride + (i & 3) * 4;
                if (d->nnz_cache[0][SC(i & 3, i >> 2)])
                    swh_idct4_add(p, d->stride, d->coef[i]);
                else if (d->coef[i][0])
                    swh_idct4_dc_add(p, d->stride, d->coef[i]);
            }
    }
    pred_chroma(d->dcb, d->cstride, cm, d->left_ok, d->top_ok);
    pred_chroma(d->dcr, d->cstride, cm, d->left_ok, d->top_ok);
    if (d->top_ok)
        swap_border(d);
    add_chroma(d);
    return true;
}

static void inter_edges(struct swh264 *d)
{
    /* for the intra ones after it */
    WR32(d->i4_top + d->mbx * 4, 0x02020202u);
    WR32(d->i4_left, 0x02020202u);
    d->cmode[d->mbn] = 0;
}

/* the motion left (a), above (b) and above right or left (c) of the whole
 * macroblock: what pred_mv() has from the caches */
struct around
{
    int a, b, c;
    mv_t ma, mb, mc;
};

SWH_INLINE void look_around(struct swh264 *d, int l, struct around *o)
{
    int n = d->mbn, w = d->sps.mbw;
    const int8_t *r = d->cur->ref[l] + n * 4;
    const mv_t *m = d->cur->mv[l] + n * 16;

    o->a = o->b = o->c = -2;
    o->ma = o->mb = o->mc = 0;
    if (d->left_ok && (o->a = r[-4 + 1]) >= 0)
        o->ma = m[-16 + 3];
    if (d->top_ok)
    {
        int k = d->tr_ok ? 1 : -1;
        r -= w * 4;
        m -= w * 16;
        if ((o->b = r[2]) >= 0)
            o->mb = m[12];
        if (d->tr_ok || d->tl_ok)
        {
            o->c = r[k * 4 + (k > 0 ? 2 : 3)];
            if (o->c >= 0)
                o->mc = m[k * 16 + (k > 0 ? 12 : 15)];
        }
    }
}

SWH_INLINE mv_t pred_around(const struct around *o, int ref)
{
    int match = (o->a == ref) + (o->b == ref) + (o->c == ref);
    if (match == 1)
        return o->a == ref ? o->ma : o->b == ref ? o->mb : o->mc;
    if (match == 0 && o->b == -2 && o->c == -2 && o->a != -2)
        return o->ma;
    if (o->ma == o->mb || o->ma == o->mc)
        return o->ma;
    if (o->mb == o->mc)
        return o->mb;
    return MV(median(MVX(o->ma), MVX(o->mb), MVX(o->mc)),
              median(MVY(o->ma), MVY(o->mb), MVY(o->mc)));
}

/* one motion to all of the macroblock in the picture */
SWH_INLINE void store_one(struct swh264 *d, int l, int r, mv_t m)
{
    WR32(d->cur->ref[l] + d->mbn * 4, (r & 0xff) * 0x01010101u);
    if (r >= 0)
        fill16(d->cur->mv[l] + d->mbn * 16, m);
}

#include "sw_h264_pack.h"

/* spatial direct prediction of a whole macroblock with one motion; false
 * when its 8x8 blocks differ, for pred_direct() */
static bool SWH_ICODE skip_spatial(struct swh264 *d, int ref[2], mv_t mv[2])
{
    const struct pic *col = d->list[1][0];
    int l, i;

    for (l = 0; l < 2; l++)
    {
        struct around o;
        unsigned r;
        look_around(d, l, &o);
        r = (unsigned)o.a;
        if ((unsigned)o.b < r)
            r = (unsigned)o.b;
        if ((unsigned)o.c < r)
            r = (unsigned)o.c;
        ref[l] = (int)r < 0 ? -1 : (int)r;
        mv[l] = ref[l] >= 0 ? pred_around(&o, ref[l]) : 0;
    }
    if (ref[0] < 0 && ref[1] < 0)
    {
        ref[0] = ref[1] = 0;
        return true;
    }
    if (col->long_idx < 0 && ((ref[0] == 0 && mv[0]) ||
                              (ref[1] == 0 && mv[1])))
    {
        static const uint8_t corner[4] = { 0, 3, 12, 15 };
        const int8_t *cref0 = col->ref[0] + d->mbn * 4;
        const int8_t *cref1 = col->ref[1] + d->mbn * 4;
        const mv_t *cmv0 = col->mv[0] + d->mbn * 16;
        const mv_t *cmv1 = col->mv[1] + d->mbn * 16;
        int zeroed = 0;
        for (i = 0; i < 4; i++)
        {
            mv_t m;
            if (cref0[i] == 0)
                m = cmv0[corner[i]];
            else if (cref0[i] < 0 && cref1[i] == 0)
                m = cmv1[corner[i]];
            else
                continue;
            if ((unsigned)(MVX(m) + 1) <= 2 && (unsigned)(MVY(m) + 1) <= 2)
                zeroed++;
        }
        if (zeroed == 4)
        {
            if (ref[0] == 0)
                mv[0] = 0;
            if (ref[1] == 0)
                mv[1] = 0;
        }
        else if (zeroed)
            return false;
    }
    return true;
}

static void SWH_ICODE decode_skip(struct swh264 *d)
{
    int n = d->mbn, flags = MB_SKIP;
    int ref[2] = { 0, -1 };
    mv_t mv[2] = { 0, 0 };
    bool one = true;

    if (d->slice_type == SLICE_B)
    {
        flags |= MB_DIRECT;
        if (!d->direct_spatial || !skip_spatial(d, ref, mv))
        {
            if (d->direct_spatial)
            {
                load_mv_cache(d, 0);
                load_mv_cache(d, 1);
            }
            one = pred_direct(d, 15);
            if (one)
            {
                ref[0] = d->ref_cache[0][SC(0, 0)];
                ref[1] = d->ref_cache[1][SC(0, 0)];
                mv[0] = d->mv_cache[0][SC(0, 0)];
                mv[1] = d->mv_cache[1][SC(0, 0)];
            }
        }
        d->direct8[n] = 15;
    }
    else
    {
        struct around o;
        look_around(d, 0, &o);
        if (d->left_ok && d->top_ok && (o.a || o.ma) && (o.b || o.mb))
            mv[0] = pred_around(&o, 0);
        d->direct8[n] = 0;
    }
    if (one)
    {
        mc_motion(d, 0, 0, 16, 16, ref[0], ref[1], mv[0], mv[1]);
        if (d->pk.on && !pk_whole(d, false))
            pk_ue(&d->pk, 0);       /* coded_block_pattern: none */
        store_one(d, 0, ref[0], mv[0]);
        store_one(d, 1, ref[1], mv[1]);
    }
    else
    {
        mc_part(d, 0, 0, 8, 8);
        mc_part(d, 2, 0, 8, 8);
        mc_part(d, 0, 2, 8, 8);
        mc_part(d, 2, 2, 8, 8);
        if (d->pk.on)
        {
            static const uint8_t whole[4];
            pk_split(d, 3, whole);
            pk_ue(&d->pk, 0);
        }
        store_motion(d);
    }
    clear_mvd_edges(d);
    inter_edges(d);
    {
        uint32_t *z = (uint32_t *)(void *)(d->nnz + n * 24);
        z[0] = z[1] = z[2] = z[3] = z[4] = z[5] = 0;
    }
    d->flags[n] = flags | (one ? MB_ONEMV : MB_MV8);
    d->cbps[n] = 0;
    d->qps[n] = d->qp;
    d->last_dqp = 0;
}

static bool SWH_ICODE decode_inter(struct swh264 *d, int type)
{
    /* what the two partitions of B types 4 to 21 use: lists as bits */
    static const uint8_t b_parts[9][2] =
        { {1, 1}, {2, 2}, {1, 2}, {2, 1}, {1, 3}, {2, 3}, {3, 1}, {3, 2},
          {3, 3} };
    static const uint8_t b_sub_lists[13] =
        { 0, 1, 2, 3, 1, 1, 2, 2, 3, 3, 1, 2, 3 };
    static const uint8_t b_sub_shape[13] =
        { 0, 0, 0, 0, 1, 2, 1, 2, 1, 2, 3, 3, 3 };
    int n = d->mbn, w = d->sps.mbw, i, l, lists = 1;
    bool b = d->slice_type == SLICE_B;
    int shape;              /* 0: 16x16, 1: 16x8, 2: 8x16, 3: 8x8 */
    uint8_t use[4], sub[4];
    int nb_direct = 0;
    int flags = 0;
    bool one = false;

    d->sub_direct = 0;
    use[0] = use[1] = 1;
    load_mv_cache(d, 0);
    if (b)
    {
        load_mv_cache(d, 1);
        lists = 2;
        if (type == 0)
        {
            flags = MB_DIRECT;
            shape = -1;
        }
        else if (type <= 3)
        {
            shape = 0;
            use[0] = type;
        }
        else if (type == 22)
            shape = 3;
        else
        {
            shape = 1 + (type & 1);
            use[0] = b_parts[(type - 4) >> 1][0];
            use[1] = b_parts[(type - 4) >> 1][1];
        }
        if (d->left_ok)
        {
            int v = d->direct8[n - 1];
            nb_direct = (v >> 1 & 1) | (v >> 3 & 1) << 1;
        }
        if (d->top_ok)
            nb_direct |= (d->direct8[n - w] >> 2 & 3) << 2;
    }
    else
        shape = type;

    if (shape == -1)
    {
        one = pred_direct(d, 15);
        d->sub_direct = 15;
        clear_mvd_edges(d);
        sub[0] = sub[1] = sub[2] = sub[3] = 0;
    }
    else
    {
        for (l = 0; l < lists; l++)
            load_mvd_cache(d, l);
    }
    if (shape == 0)
    {
        for (l = 0; l < lists; l++)
        {
            int r = -1;
            if (use[0] >> l & 1)
            {
                r = d->num_ref[l] > 1 ? read_ref(d, l, 0, nb_direct) : 0;
                if ((unsigned)r >= (unsigned)d->num_ref[l])
                    return false;
            }
            fill_ref(d->ref_cache[l], SC(0, 0), 4, 4, r);
        }
        for (l = 0; l < lists; l++)
        {
            if (use[0] >> l & 1)
                read_mv(d, l, SC(0, 0), 4, 4,
                        pred_mv(d, l, SC(0, 0), 4,
                                d->ref_cache[l][SC(0, 0)]));
            else
            {
                fill_mv(d->mv_cache[l], SC(0, 0), 4, 4, 0);
                fill_mvd(d->mvd_cache[l], SC(0, 0), 4, 4, 0, 0);
            }
        }
        one = true;
    }
    else if (shape == 1 || shape == 2)
    {
        int pw = shape == 1 ? 4 : 2, ph = shape == 1 ? 2 : 4;
        int8_t refs[2][2];
        for (l = 0; l < lists; l++)
            for (i = 0; i < 2; i++)
            {
                int at = shape == 1 ? SC(0, 2 * i) : SC(2 * i, 0), r = -1;
                if (use[i] >> l & 1)
                {
                    r = d->num_ref[l] > 1 ?
                        read_ref(d, l, shape == 1 ? 2 * i : i, nb_direct) : 0;
                    if ((unsigned)r >= (unsigned)d->num_ref[l])
                        return false;
                }
                refs[l][i] = r;
                fill_ref(d->ref_cache[l], at, pw, ph, r);
            }
        for (l = 0; l < lists; l++)
        {
            /* the second is not there yet for the first's prediction */
            for (i = 0; i < 2; i++)
            {
                int at = shape == 1 ? SC(0, 2 * i) : SC(2 * i, 0);
                if (use[i] >> l & 1)
                    read_mv(d, l, at, pw, ph, shape == 1 ?
                            pred_mv_16x8(d, l, i, refs[l][i]) :
                            pred_mv_8x16(d, l, i, refs[l][i]));
                else
                {
                    fill_mv(d->mv_cache[l], at, pw, ph, 0);
                    fill_mvd(d->mvd_cache[l], at, pw, ph, 0, 0);
                }
            }
        }
    }
    else if (shape == 3)
    {
        int8_t refs[2][4];
        for (i = 0; i < 4; i++)
        {
            int t = b ? read_b_sub(d) : read_p_sub(d);
            use[i] = b ? b_sub_lists[t] : 1;
            sub[i] = b ? b_sub_shape[t] : t;
            if (b && t == 0)
                d->sub_direct |= 1 << i;
        }
        if (d->sub_direct)
        {
            pred_direct(d, d->sub_direct);
            for (l = 0; l < 2; l++)
                for (i = 0; i < 4; i++)
                    if (d->sub_direct >> i & 1)
                        refs[l][i] = d->ref_cache[l][SC((i & 1) * 2, i & 2)];
        }
        for (l = 0; l < lists; l++)
            for (i = 0; i < 4; i++)
            {
                int r = -1;
                if (d->sub_direct >> i & 1)
                    continue;
                if (use[i] >> l & 1)
                {
                    r = d->num_ref[l] > 1 ? read_ref(d, l, i, nb_direct) : 0;
                    if ((unsigned)r >= (unsigned)d->num_ref[l])
                        return false;
                }
                refs[l][i] = r;
                fill_ref(d->ref_cache[l], SC((i & 1) * 2, i & 2), 2, 2, r);
            }
        for (l = 0; l < lists; l++)
        {
            int8_t *rc = d->ref_cache[l];
            /* blocks 1 and 3 aren't there yet, for those below and left */
            rc[SC(2, 0)] = rc[SC(2, 2)] = -2;
            for (i = 0; i < 4; i++)
            {
                int at = SC((i & 1) * 2, i & 2), r = refs[l][i];
                rc[at] = r;
                if (d->sub_direct >> i & 1)
                {
                    fill_mvd(d->mvd_cache[l], at, 2, 2, 0, 0);
                    continue;
                }
                if (!(use[i] >> l & 1))
                {
                    fill_mv(d->mv_cache[l], at, 2, 2, 0);
                    fill_mvd(d->mvd_cache[l], at, 2, 2, 0, 0);
                    continue;
                }
                switch (sub[i])
                {
                case 0:
                    read_mv(d, l, at, 2, 2, pred_mv(d, l, at, 2, r));
                    break;
                case 1:
                    read_mv(d, l, at, 2, 1, pred_mv(d, l, at, 2, r));
                    read_mv(d, l, at + 8, 2, 1, pred_mv(d, l, at + 8, 2, r));
                    break;
                case 2:
                    read_mv(d, l, at, 1, 2, pred_mv(d, l, at, 1, r));
                    read_mv(d, l, at + 1, 1, 2, pred_mv(d, l, at + 1, 1, r));
                    break;
                default:
                    read_mv(d, l, at, 1, 1, pred_mv(d, l, at, 1, r));
                    read_mv(d, l, at + 1, 1, 1, pred_mv(d, l, at + 1, 1, r));
                    read_mv(d, l, at + 8, 1, 1, pred_mv(d, l, at + 8, 1, r));
                    read_mv(d, l, at + 9, 1, 1, pred_mv(d, l, at + 9, 1, r));
                }
            }
        }
    }
    if (shape != -1)
        for (l = 0; l < lists; l++)
            save_mvd_cache(d, l);

    /* prediction */
    if (one)
        mc_part(d, 0, 0, 16, 16);
    else if (shape == 1)
    {
        mc_part(d, 0, 0, 16, 8);
        mc_part(d, 0, 2, 16, 8);
    }
    else if (shape == 2)
    {
        mc_part(d, 0, 0, 8, 16);
        mc_part(d, 2, 0, 8, 16);
    }
    else
        for (i = 0; i < 4; i++)
        {
            int x = (i & 1) * 2, y = i & 2;
            switch (sub[i])
            {
            case 0:
                mc_part(d, x, y, 8, 8);
                break;
            case 1:
                mc_part(d, x, y, 8, 4);
                mc_part(d, x, y + 1, 8, 4);
                break;
            case 2:
                mc_part(d, x, y, 4, 8);
                mc_part(d, x + 1, y, 4, 8);
                break;
            default:
                mc_part(d, x, y, 4, 4);
                mc_part(d, x + 1, y, 4, 4);
                mc_part(d, x, y + 1, 4, 4);
                mc_part(d, x + 1, y + 1, 4, 4);
            }
        }
    store_motion(d);
    inter_edges(d);
    if (one)
        flags |= MB_ONEMV;
    else if (shape != 3 || !(sub[0] | sub[1] | sub[2] | sub[3]))
        flags |= MB_MV8;
    d->mb_flags = d->flags[n] = flags;
    d->direct8[n] = d->sub_direct;

    load_cbps(d);
    d->cbp = read_cbp(d);
    if (d->pk.on)
    {
        bool skipped = false;
        if (one)
            skipped = pk_whole(d, d->cbp != 0);
        else
            pk_split(d, shape < 0 ? 3 : shape, sub);
        if (!skipped)
            pk_cbp(d, false);
    }
    if (d->cbp)
    {
        load_nnz_cache(d);
        if (!read_dqp(d))
            return false;
        if (d->pk.on)
            pk_se(&d->pk, d->last_dqp);
        if (d->cbp & 15)
            luma_residual(d, CAT_LUMA, 16);
        chroma_residual(d);
        save_nnz_cache(d);
        if (d->pk.on)
            ;
        else if (d->cbp & 15)
            for (i = 0; i < 16; i++)
                if (d->nnz_cache[0][SC(i & 3, i >> 2)])
                {
                    uint8_t *p = d->dy + (i >> 2) * 4 * d->stride +
                                 (i & 3) * 4;
                    if (d->nnz_cache[0][SC(i & 3, i >> 2)] == 1 &&
                        d->coef[i][0])
                        swh_idct4_dc_add(p, d->stride, d->coef[i]);
                    else
                        swh_idct4_add(p, d->stride, d->coef[i]);
                }
        if (!d->pk.on)
            add_chroma(d);
    }
    else
    {
        memset(d->nnz + n * 24, 0, 24);
        d->last_dqp = 0;
    }
    d->cbps[n] = d->cbp;
    d->qps[n] = d->qp;
    return true;
}

/* ---- deblocking (8.7) ---- */

/* whether the motion at p and q differs so an edge between shows */
SWH_INLINE bool mv_far(mv_t a, mv_t b)
{
    return (unsigned)(MVX(a) - MVX(b) + 3) > 6 ||
           (unsigned)(MVY(a) - MVY(b) + 3) > 6;
}

SWH_INLINE int uid_of(const struct pic *c, int l, int r)
{
    return r < 0 ? -1 : c->ref_uid[l][r];
}

/* p, q: numbers of 4x4 blocks in the picture */
static int SWH_ICODE motion_bs(const struct swh264 *d, int p, int q)
{
    const struct pic *c = d->cur;
    int p8 = (p >> 4) * 4 + ((p >> 1 & 1) | (p >> 2 & 2));
    int q8 = (q >> 4) * 4 + ((q >> 1 & 1) | (q >> 2 & 2));
    int p0 = uid_of(c, 0, c->ref[0][p8]), q0 = uid_of(c, 0, c->ref[0][q8]);
    int p1, q1;
    const mv_t *m0 = c->mv[0], *m1 = c->mv[1];

    if (d->slice_type != SLICE_B)
        return p0 != q0 || mv_far(m0[p], m0[q]);
    p1 = uid_of(c, 1, c->ref[1][p8]);
    q1 = uid_of(c, 1, c->ref[1][q8]);
    if (p0 == q0 && p1 == q1)
    {
        bool same = !((p0 >= 0 && mv_far(m0[p], m0[q])) ||
                      (p1 >= 0 && mv_far(m1[p], m1[q])));
        if (same)
            return 0;
        if (p0 != p1)
            return 1;
        return mv_far(m0[p], m1[q]) || mv_far(m1[p], m0[q]);
    }
    if (p0 == q1 && p1 == q0)
        return (p0 >= 0 && mv_far(m0[p], m1[q])) ||
               (p1 >= 0 && mv_far(m1[p], m0[q]));
    return 1;
}

static void SWH_ICODE edge(struct swh264 *d, int dir, int e, int qp, int qpc,
                           const uint8_t bs[4])
{
    int xs = dir ? d->stride : 1, ys = dir ? 1 : d->stride;
    int a = qp + d->alpha_off, b = qp + d->beta_off, i;
    uint8_t *y = d->dy + e * 4 * xs;
    int8_t tc[4];

    a = a < 0 ? 0 : a > 51 ? 51 : a;
    b = b < 0 ? 0 : b > 51 ? 51 : b;
    if (alpha_tab[a] && beta_tab[b])
    {
        if (bs[0] == 4)
            swh_deblock_luma_intra(y, xs, ys, alpha_tab[a], beta_tab[b]);
        else
        {
            for (i = 0; i < 4; i++)
                tc[i] = tc0_tab[a * 4 + bs[i]];
            swh_deblock_luma(y, xs, ys, alpha_tab[a], beta_tab[b], tc);
        }
    }
    if (e & 1)
        return;
    a = qpc + d->alpha_off;
    b = qpc + d->beta_off;
    a = a < 0 ? 0 : a > 51 ? 51 : a;
    b = b < 0 ? 0 : b > 51 ? 51 : b;
    if (!alpha_tab[a] || !beta_tab[b])
        return;
    xs = dir ? d->cstride : 1;
    ys = dir ? 1 : d->cstride;
    if (bs[0] == 4)
    {
        swh_deblock_chroma_intra(d->dcb + e * 2 * xs, xs, ys, alpha_tab[a],
                                 beta_tab[b]);
        swh_deblock_chroma_intra(d->dcr + e * 2 * xs, xs, ys, alpha_tab[a],
                                 beta_tab[b]);
        return;
    }
    for (i = 0; i < 4; i++)
        tc[i] = tc0_tab[a * 4 + bs[i]];
    swh_deblock_chroma(d->dcb + e * 2 * xs, xs, ys, alpha_tab[a], beta_tab[b],
                       tc);
    swh_deblock_chroma(d->dcr + e * 2 * xs, xs, ys, alpha_tab[a], beta_tab[b],
                       tc);
}

static void SWH_ICODE deblock_mb(struct swh264 *d)
{
    int n = d->mbn, dir, e, i;
    int flags = d->flags[n], qp = d->qps[n];
    int qpc = d->chroma_qp_tab[qp];
    const uint8_t *nz = d->nnz + n * 24;
    bool coded = d->cbps[n] & 15;

    for (dir = 0; dir < 2; dir++)
    {
        int step = dir ? 4 : 1;     /* across the edge, in blocks */
        int along = dir ? 1 : 4;
        for (e = 0; e < 4; e++)
        {
            uint8_t bs[4] __attribute__((aligned(4)));
            int q = qp, qc = qpc;
            if (e == 0)
            {
                int m = dir ? n - d->sps.mbw : n - 1;
                if (dir ? !d->mby : !d->mbx)
                    continue;
                q = (qp + d->qps[m] + 1) >> 1;
                qc = (qpc + d->chroma_qp_tab[d->qps[m]] + 1) >> 1;
                if ((flags | d->flags[m]) & MB_INTRA)
                    WR32(bs, 0x04040404u);
                else
                {
                    const uint8_t *mz = d->nnz + m * 24 + 3 * step;
                    int pb = m * 16 + 3 * step, qb = n * 16;
                    /* one motion along the whole edge: one comparison */
                    int all = -1;
                    if (flags & d->flags[m] & MB_ONEMV)
                        all = motion_bs(d, pb, qb);
                    for (i = 0; i < 4; i++)
                    {
                        if (nz[i * along] | mz[i * along])
                            bs[i] = 2;
                        else if (all >= 0)
                            bs[i] = all;
                        else
                            bs[i] = motion_bs(d, pb + i * along,
                                              qb + i * along);
                    }
                }
            }
            else if (flags & MB_INTRA)
                WR32(bs, 0x03030303u);
            else
            {
                bool still = (flags & MB_ONEMV) || ((flags & MB_MV8) && e != 2);
                if (still && !coded)
                    continue;
                for (i = 0; i < 4; i++)
                {
                    int qb = e * step + i * along;
                    if (nz[qb] | nz[qb - step])
                        bs[i] = 2;
                    else if (still)
                        bs[i] = 0;
                    else
                        bs[i] = motion_bs(d, n * 16 + qb - step, n * 16 + qb);
                }
            }
            if (RD32(bs))
                edge(d, dir, e, q, qc, bs);
        }
    }
}

static void deblock_row(struct swh264 *d, int y)
{
    int x;
    d->mby = y;
    d->dy = d->cur->y + y * 16 * d->stride;
    d->dcb = d->cur->cb + y * 8 * d->cstride;
    d->dcr = d->cur->cr + y * 8 * d->cstride;
    for (x = 0; x < d->sps.mbw; x++)
    {
        d->mbx = x;
        d->mbn = y * d->sps.mbw + x;
        deblock_mb(d);
        d->dy += 16;
        d->dcb += 8;
        d->dcr += 8;
    }
}

/* ---- picture edges ---- */

static void extend_plane(uint8_t *p, int stride, int w, int h, int pad)
{
    int y, x;
    uint8_t *row = p;
    for (y = 0; y < h; y++, row += stride)
    {
        uint32_t a = row[0] * 0x01010101u, b = row[w - 1] * 0x01010101u;
        for (x = 0; x < pad; x += 4)
        {
            WR32(row - pad + x, a);
            WR32(row + w + x, b);
        }
    }
    for (y = 1; y <= pad; y++)
    {
        memcpy(p - pad - y * stride, p - pad, w + 2 * pad);
        memcpy(p - pad + (h - 1 + y) * stride, p - pad + (h - 1) * stride,
               w + 2 * pad);
    }
}

/* ---- slice data ---- */

static bool SWH_ICODE decode_slice_data(struct swh264 *d, bool deblock)
{
    int w = d->sps.mbw, h = d->sps.mbh, x, y, n = 0;
    bool good = true;

    d->last_dqp = 0;
    memset(d->mvd_top[0], 0, w * 8);
    memset(d->mvd_top[1], 0, w * 8);
    for (y = 0; y < h && good; y++)
    {
        uint8_t *py = d->cur->y + y * 16 * d->stride;
        uint8_t *pcb = d->cur->cb + y * 8 * d->cstride;
        uint8_t *pcr = d->cur->cr + y * 8 * d->cstride;
        memset(d->mvd_left, 0, sizeof(d->mvd_left));
        for (x = 0; x < w; x++, n++)
        {
            int type;
            d->mbx = x;
            d->mby = y;
            d->mbn = n;
            d->left_ok = x > 0;
            d->top_ok = y > 0;
            d->tr_ok = y > 0 && x < w - 1;
            d->tl_ok = y > 0 && x > 0;
            d->dy = py + x * 16;
            d->dcb = pcb + x * 8;
            d->dcr = pcr + x * 8;
            d->mb_flags = 0;
            if (d->slice_type != SLICE_I)
            {
                int c = d->slice_type == SLICE_P ? 11 : 24;
                if (x && !(d->flags[n - 1] & MB_SKIP))
                    c++;
                if (y && !(d->flags[n - w] & MB_SKIP))
                    c++;
                if (bin(d, c))
                {
                    decode_skip(d);
                    goto next;
                }
            }
            if (d->slice_type == SLICE_I)
                good = decode_intra(d, read_intra_type(d, 3, true));
            else if (d->slice_type == SLICE_P)
            {
                if (bin(d, 14))
                    good = decode_intra(d, read_intra_type(d, 17, false));
                else
                {
                    if (!bin(d, 15))
                        type = 3 * bin(d, 16);
                    else
                        type = 2 - bin(d, 17);
                    good = decode_inter(d, type);
                }
            }
            else
            {
                type = read_b_type(d);
                good = type >= 23 ? decode_intra(d, type - 23) :
                    decode_inter(d, type);
            }
next:
            if (!good || d->cp > d->cend + 8)
            {
                good = false;
                break;
            }
            if (terminate(d) != (n == w * h - 1))
            {
                good = false;
                break;
            }
        }
        if (good && y < h - 1 && !d->pk.on)
        {
            memcpy(d->border[0], py + 15 * d->stride, w * 16);
            memcpy(d->border[1], pcb + 7 * d->cstride, w * 8);
            memcpy(d->border[2], pcr + 7 * d->cstride, w * 8);
        }
        if (good && deblock)
        {
            stage(d, SWH264_DEBLOCK);
            deblock_row(d, y);
            stage(d, SWH264_REST);
        }
        if (d->row_fn)
            d->row_fn(d->row_arg);
    }
    return good;
}

/* ---- references (8.2.4, 8.2.5) ---- */

SWH_INLINE int iabs_(int v) { return v < 0 ? -v : v; }

static void sort_refs(struct pic **v, int n, int key, int poc)
{
    /* key 0: frame_num_wrap down, 1: long_idx up, 2: poc down, 3: poc up */
    int i, k;
    (void)poc;
    for (i = 1; i < n; i++)
    {
        struct pic *p = v[i];
        for (k = i; k > 0; k--)
        {
            struct pic *q = v[k - 1];
            bool before = key == 0 ? p->frame_num_wrap > q->frame_num_wrap :
                key == 1 ? p->long_idx < q->long_idx :
                key == 2 ? p->poc > q->poc : p->poc < q->poc;
            if (!before)
                break;
            v[k] = q;
        }
        v[k] = p;
    }
}

/* out: MAX_LIST at most, which only a damaged stream could go over */
static int init_list(struct swh264 *d, struct pic **out, int list)
{
    int i, n = 0, a, pass;
    int poc = d->cur->poc;

    if (d->slice_type == SLICE_P)
    {
        for (i = 0; i < d->num_pics && n < MAX_LIST; i++)
            if (d->pics[i].is_ref && d->pics[i].long_idx < 0)
                out[n++] = &d->pics[i];
        sort_refs(out, n, 0, 0);
    }
    else
        for (pass = 0; pass < 2; pass++)
        {
            bool before = (pass == 0) == (list == 0);
            a = n;
            for (i = 0; i < d->num_pics && n < MAX_LIST; i++)
                if (d->pics[i].is_ref && d->pics[i].long_idx < 0 &&
                    (d->pics[i].poc < poc) == before)
                    out[n++] = &d->pics[i];
            sort_refs(out + a, n - a, before ? 2 : 3, poc);
        }
    a = n;
    for (i = 0; i < d->num_pics && n < MAX_LIST; i++)
        if (d->pics[i].is_ref && d->pics[i].long_idx >= 0)
            out[n++] = &d->pics[i];
    sort_refs(out + a, n - a, 1, 0);
    return n;
}

static bool modify_list(struct swh264 *d, struct bits *b, int list)
{
    struct pic **v = d->list[list];
    int n = d->num_ref[list], at = 0, i, k;
    int maxn = 1 << d->sps.log2_max_frame_num;
    int pred = d->cur->frame_num;

    if (!get_bits(b, 1))
        return true;
    for (;;)
    {
        unsigned op = get_ue(b), v1;
        struct pic *p = NULL;
        if (op == 3)
            return true;
        if (op > 3 || at >= n)
            return false;
        v1 = get_ue(b);
        if (op < 2)
        {
            int num;
            if (op == 0)
                pred -= v1 + 1;
            else
                pred += v1 + 1;
            pred &= maxn - 1;
            num = pred > d->cur->frame_num ? pred - maxn : pred;
            for (i = 0; i < d->num_pics; i++)
                if (d->pics[i].is_ref && d->pics[i].long_idx < 0 &&
                    d->pics[i].frame_num_wrap == num)
                    p = &d->pics[i];
        }
        else
            for (i = 0; i < d->num_pics; i++)
                if (d->pics[i].is_ref && d->pics[i].long_idx == (int)v1)
                    p = &d->pics[i];
        if (!p)
            continue;       /* lost: what the list has does */
        for (i = n; i > at; i--)
            v[i] = v[i - 1];
        v[at++] = p;
        for (i = k = at; i <= n; i++)
            if (v[i] != p)
                v[k++] = v[i];
    }
}

static bool parse_weights(struct swh264 *d, struct bits *b)
{
    int i, k;
    d->weight_log2[0] = get_ue(b);
    d->weight_log2[1] = get_ue(b);
    if ((unsigned)d->weight_log2[0] > 7 || (unsigned)d->weight_log2[1] > 7)
        return false;
    for (i = 0; i < d->num_ref[0]; i++)
    {
        struct weight *w = &d->weight[i];
        w->w[0] = 1 << d->weight_log2[0];
        w->w[1] = w->w[2] = 1 << d->weight_log2[1];
        w->o[0] = w->o[1] = w->o[2] = 0;
        w->on = false;
        if (get_bits(b, 1))
        {
            w->on = true;
            w->w[0] = get_se(b);
            w->o[0] = get_se(b);
        }
        if (get_bits(b, 1))
        {
            w->on = true;
            for (k = 1; k < 3; k++)
            {
                w->w[k] = get_se(b);
                w->o[k] = get_se(b);
            }
        }
    }
    return true;
}

static int dist_scale_factor(const struct pic *p0, const struct pic *p1,
                             int poc)
{
    int tb = poc - p0->poc, td = p1->poc - p0->poc, tx, s;
    tb = tb < -128 ? -128 : tb > 127 ? 127 : tb;
    td = td < -128 ? -128 : td > 127 ? 127 : td;
    if (td == 0 || p0->long_idx >= 0)
        return -32768;
    tx = (16384 + iabs_(td / 2)) / td;
    s = (tb * tx + 32) >> 6;
    return s < -1024 ? -1024 : s > 1023 ? 1023 : s;
}

/* tables of a B slice */
static void init_b(struct swh264 *d)
{
    const struct pic *col = d->list[1][0];
    int i, k, l;

    for (i = 0; i < d->num_ref[0]; i++)
    {
        d->dist_scale[i] = dist_scale_factor(d->list[0][i], col, d->cur->poc);
        for (k = 0; k < d->num_ref[1]; k++)
        {
            int s, w1 = 32;
            if (d->pps.weighted_bipred == 2)
            {
                s = dist_scale_factor(d->list[0][i], d->list[1][k],
                                      d->cur->poc);
                if (s != -32768 && d->list[1][k]->long_idx < 0 &&
                    (s >> 2) >= -64 && (s >> 2) <= 128)
                    w1 = s >> 2;
            }
            d->implicit[i][k] = 64 - w1;
        }
    }
    for (l = 0; l < 2; l++)
        for (i = 0; i < MAX_REFS; i++)
        {
            d->col_to_l0[l][i] = 0;
            for (k = d->num_ref[0] - 1; k >= 0; k--)
                if (d->list[0][k]->uid == col->ref_uid[l][i])
                    d->col_to_l0[l][i] = k;
        }
}

static void unref(struct pic *p) { p->is_ref = false; }

static void slide_window(struct swh264 *d)
{
    int i, n = 0;
    struct pic *old = NULL;
    for (i = 0; i < d->num_pics; i++)
    {
        struct pic *p = &d->pics[i];
        if (!p->is_ref || p == d->cur)
            continue;
        n++;
        if (p->long_idx < 0 &&
            (!old || p->frame_num_wrap < old->frame_num_wrap))
            old = p;
    }
    if (n >= (d->sps.num_refs ? d->sps.num_refs : 1) && old)
        unref(old);
}

struct mmco
{
    uint8_t op;
    int a, b;
};

static void run_mmco(struct swh264 *d, const struct mmco *m, int n)
{
    struct pic *cur = d->cur;
    int i, k;
    for (k = 0; k < n; k++)
    {
        int num = cur->frame_num - (m[k].a + 1);
        for (i = 0; i < d->num_pics; i++)
        {
            struct pic *p = &d->pics[i];
            if (!p->is_ref || p == cur)
                continue;
            switch (m[k].op)
            {
            case 1:
                if (p->long_idx < 0 && p->frame_num_wrap == num)
                    unref(p);
                break;
            case 2:
                if (p->long_idx == m[k].a)
                    unref(p);
                break;
            case 3:
                if (p->long_idx == m[k].b)
                    unref(p);
                else if (p->long_idx < 0 && p->frame_num_wrap == num)
                    p->long_idx = m[k].b;
                break;
            case 4:
                if (p->long_idx >= m[k].a)
                    unref(p);
                break;
            case 5:
                unref(p);
                break;
            case 6:
                if (p->long_idx == m[k].a)
                    unref(p);
                break;
            }
        }
        if (m[k].op == 6)
            cur->long_idx = m[k].a;
    }
}

static struct pic *free_pic(struct swh264 *d)
{
    int i;
    struct pic *old = NULL;
    for (i = 0; i < d->num_pics; i++)
    {
        struct pic *p = &d->pics[i];
        if (!p->is_ref && !p->wants_output && !p->held && p != d->out)
            return p;
    }
    /* only a damaged stream gets here: the oldest goes */
    for (i = 0; i < d->num_pics; i++)
    {
        struct pic *p = &d->pics[i];
        if (p != d->out && !p->held &&
            (!old || (int16_t)(p->uid - old->uid) < 0))
            old = p;
    }
    old->is_ref = old->wants_output = false;
    return old;
}

/* ---- slice (7.3.3) ---- */

static int decode_slice(struct swh264 *d, const uint8_t *nal, int len,
                        uint32_t tag, int flags)
{
    struct bits b;
    int type, frame_num, poc = 0, i, l, n, idc = 0;
    int nal_ref = nal[0] >> 5 & 3;
    bool idr = (nal[0] & 31) == 5, b_slice;
    int maxn = 1 << d->sps.log2_max_frame_num;
    struct mmco mmco[34];
    int num_mmco = -1;      /* sliding window */
    bool long_idr = false, good, deblock;
    int poc_msb = 0, poc_lsb = 0;
    struct pic *cur;

    if (!nal_ref && (flags & SWH264_SKIP_NONREF))
        return 0;
    if (len + 16 > d->rbsp_size)
        return -1;
    len = unescape(d->rbsp, nal, len);
    memset(d->rbsp + len, 0, 16);
    b.p = d->rbsp;
    b.pos = 8;
    b.len = len * 8;
    if (get_ue(&b))         /* first_mb_in_slice: one slice a picture */
        return -1;
    type = get_ue(&b);
    if (type >= 5)
        type -= 5;
    if ((unsigned)type > 2)
        return -1;
    d->slice_type = type;
    b_slice = type == SLICE_B;
    get_ue(&b);
    frame_num = get_bits(&b, d->sps.log2_max_frame_num);
    if (idr)
        get_ue(&b);
    if (!idr && !d->have_ref)
        return -1;          /* nothing to start from */

    if (idr)
    {
        d->prev_poc_msb = d->prev_poc_lsb = 0;
        d->frame_num_offset = 0;
    }
    else if (d->prev_frame_num > frame_num)
        d->frame_num_offset += maxn;
    if (d->sps.poc_type == 0)
    {
        int max = 1 << d->sps.log2_max_poc_lsb;
        poc_lsb = get_bits(&b, d->sps.log2_max_poc_lsb);
        poc_msb = d->prev_poc_msb;
        if (poc_lsb < d->prev_poc_lsb && d->prev_poc_lsb - poc_lsb >= max / 2)
            poc_msb += max;
        else if (poc_lsb > d->prev_poc_lsb &&
                 poc_lsb - d->prev_poc_lsb > max / 2)
            poc_msb -= max;
        poc = poc_msb + poc_lsb;
        if (d->pps.pic_order_present)
        {
            int delta = get_se(&b);
            if (delta < 0)
                poc += delta;
        }
    }
    else
        poc = 2 * (d->frame_num_offset + frame_num) - !nal_ref;
    if (d->pps.redundant_pic_cnt && get_ue(&b))
        return 0;

    if (idr)
    {
        /* those before are all shown before it */
        for (i = 0; i < d->num_pics; i++)
        {
            struct pic *p = &d->pics[i];
            unref(p);
            if (p->wants_output)
                p->poc -= 1 << 28;
        }
    }
    cur = free_pic(d);
    d->cur = cur;
    cur->poc = poc;
    cur->frame_num = cur->frame_num_wrap = frame_num;
    cur->long_idx = -1;
    cur->uid = d->next_uid++;
    cur->tag = tag;
    cur->order = poc >> 1;
    for (i = 0; i < d->num_pics; i++)
    {
        struct pic *p = &d->pics[i];
        if (p->is_ref && p->long_idx < 0)
            p->frame_num_wrap = p->frame_num > frame_num ?
                p->frame_num - maxn : p->frame_num;
    }

    if (b_slice)
        d->direct_spatial = get_bits(&b, 1);
    d->num_ref[0] = d->pps.num_ref[0];
    d->num_ref[1] = d->pps.num_ref[1];
    if (type != SLICE_I)
    {
        if (get_bits(&b, 1))
        {
            d->num_ref[0] = get_ue(&b) + 1;
            if (b_slice)
                d->num_ref[1] = get_ue(&b) + 1;
        }
        if (d->num_ref[0] < 1 || d->num_ref[0] > MAX_REFS ||
            d->num_ref[1] < 1 || d->num_ref[1] > MAX_REFS)
            return -1;
        n = 0;
        for (l = 0; l <= b_slice; l++)
        {
            struct pic *v[MAX_LIST];
            n = init_list(d, v, l);
            if (!n)
                return -1;
            if (l == 1 && n > 1)
            {
                for (i = 0; i < n && i < d->num_ref[0]; i++)
                    if (v[i] != d->list[0][i])
                        break;
                /* the whole lists are compared: the first is as long */
                if (i == n || (i == d->num_ref[0] && i < n))
                {
                    struct pic *full[MAX_LIST];
                    init_list(d, full, 0);
                    for (i = 0; i < n && v[i] == full[i]; i++)
                        ;
                    if (i == n)
                    {
                        struct pic *t = v[0];
                        v[0] = v[1];
                        v[1] = t;
                    }
                }
            }
            for (i = 0; i < d->num_ref[l]; i++)
                d->list[l][i] = v[i < n ? i : 0];
        }
        for (l = 0; l <= b_slice; l++)
            if (!modify_list(d, &b, l))
                return -1;
        for (i = 0; i < d->num_ref[0]; i++)
            d->weight[i].on = false;
        if (type == SLICE_P && d->pps.weighted_pred && !parse_weights(d, &b))
            return -1;
        if (b_slice)
            init_b(d);
    }
    for (l = 0; l < 2; l++)
        for (i = 0; i < MAX_REFS; i++)
            cur->ref_uid[l][i] = type != SLICE_I && l <= b_slice &&
                i < d->num_ref[l] ? d->list[l][i]->uid : cur->uid;
    if (nal_ref)
    {
        if (idr)
        {
            get_bits(&b, 1);
            long_idr = get_bits(&b, 1);
        }
        else if (get_bits(&b, 1))
        {
            num_mmco = 0;
            for (;;)
            {
                struct mmco *m = &mmco[num_mmco];
                m->op = get_ue(&b);
                m->a = m->b = 0;
                if (!m->op)
                    break;
                if (m->op > 6 || num_mmco > 32)
                    return -1;
                if (m->op != 5)
                    m->a = get_ue(&b);
                if (m->op == 3)
                    m->b = get_ue(&b);
                num_mmco++;
            }
        }
    }
    if (type != SLICE_I)
    {
        idc = get_ue(&b) + 1;
        if ((unsigned)idc > 3)
            return -1;
    }
    d->qp = d->pps.init_qp + get_se(&b);
    if ((unsigned)d->qp > 51)
        return -1;
    d->deblock_off = d->alpha_off = d->beta_off = 0;
    if (d->pps.deblock_control)
    {
        d->deblock_off = get_ue(&b);
        if (d->deblock_off != 1)
        {
            d->alpha_off = get_se(&b) * 2;
            d->beta_off = get_se(&b) * 2;
        }
    }
    if (b.pos > b.len)
        return -1;
    init_states(d, idc);
    cabac_start(d, d->rbsp + ((b.pos + 7) >> 3), d->rbsp + len);

    deblock = d->deblock_off != 1 &&
        !(!nal_ref && (flags & SWH264_FAST_NONREF));
    if (d->pk.on)
    {
        int qp = d->qp;
        d->pk.fast = !nal_ref && (flags & SWH264_FAST_NONREF);
        pk_begin(d);
        good = decode_slice_data(d, false);
        /* a damaged one is left as the picture there was */
        good = good && pk_picture(d, qp);
    }
    else
        good = decode_slice_data(d, deblock);
    if (!good)
        memset(d->coef, 0, sizeof(d->coef));

    if (nal_ref)
    {
        int w = d->sps.mbw * 16, h = d->sps.mbh * 16;
        stage(d, SWH264_EDGES);
        if (!d->pk.on)
        {
            extend_plane(cur->y, d->stride, w, h, PAD);
            extend_plane(cur->cb, d->cstride, w / 2, h / 2, PAD / 2);
            extend_plane(cur->cr, d->cstride, w / 2, h / 2, PAD / 2);
        }
        stage(d, SWH264_REST);
        d->prev_poc_msb = poc_msb;
        d->prev_poc_lsb = poc_lsb;
        if (idr)
            cur->long_idx = long_idr ? 0 : -1;
        else if (num_mmco < 0)
            slide_window(d);
        else
        {
            run_mmco(d, mmco, num_mmco);
            for (i = 0; i < num_mmco; i++)
                if (mmco[i].op == 5)
                {
                    int k;
                    for (k = 0; k < d->num_pics; k++)
                        if (d->pics[k].wants_output)
                            d->pics[k].poc -= 1 << 28;
                    cur->poc = 0;
                    cur->frame_num = cur->frame_num_wrap = 0;
                    frame_num = 0;
                    d->prev_poc_msb = d->prev_poc_lsb = 0;
                }
        }
        cur->is_ref = true;
        d->have_ref = true;
    }
    d->prev_frame_num = frame_num;
    cur->wants_output = true;
    return good ? 1 : -1;
}

int swh264_decode(struct swh264 *d, const uint8_t *sample, int len,
                  uint32_t tag, int flags)
{
    int at = 0, result = 0;

    while (at + d->nalu_len_size <= len)
    {
        uint32_t n = 0;
        int i, type;
        for (i = 0; i < d->nalu_len_size; i++)
            n = n << 8 | sample[at++];
        if (n == 0 || n > (uint32_t)(len - at))
            return -1;
        type = sample[at] & 31;
        if (type == 1 || type == 5)
            result = decode_slice(d, sample + at, n, tag, flags);
        at += n;
    }
    return result;
}

bool swh264_get_frame(struct swh264 *d, bool flush, struct swh264_frame *f)
{
    int i, n = 0;
    struct pic *p = NULL;

    for (i = 0; i < d->num_pics; i++)
        if (d->pics[i].wants_output)
        {
            n++;
            if (!p || d->pics[i].poc < p->poc)
                p = &d->pics[i];
        }
    /* those before an IDR are all there, the lowest by 1 << 28 */
    if (!p || (!flush && n <= d->sps.reorder && p->poc > -(1 << 27)))
        return false;
    /* the chip's still at it: after the next is read, not to wait here */
    if (p == d->pending)
    {
        if (!flush)
            return false;
        chip_done(d);
    }
    p->wants_output = false;
    d->out = p;
    f->stride = d->stride;
    f->width = d->sps.mbw * 16 - d->sps.crop_l - d->sps.crop_r;
    f->height = d->sps.mbh * 16 - d->sps.crop_t - d->sps.crop_b;
    f->y = p->y + d->sps.crop_t * d->stride + d->sps.crop_l;
    f->cb = p->cb + d->sps.crop_t / 2 * d->cstride + d->sps.crop_l / 2;
    f->cr = p->cr + d->sps.crop_t / 2 * d->cstride + d->sps.crop_l / 2;
    f->tag = p->tag;
    f->order = p->order;
    f->pic = p;
    return true;
}
