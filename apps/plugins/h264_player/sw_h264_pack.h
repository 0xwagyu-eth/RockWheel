/***************************************************************************
 * Pictures for the video chip: what sw_h264.c reads from a CABAC slice of
 * any type written anew, in memory, as the CAVLC P or I slice that the chip
 * takes. Part of sw_h264.c.
 *
 * The chip predicts from one picture at a time, unweighted. What is an
 * average of two, or weighted, is made here in a picture of its own, at the
 * place it is for, and the slice copies it from there: exact, whatever the
 * weights. Only the deblocking's idea of which blocks move alike may differ
 * next to those.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/

/* the motion the chip's slice has, as a third list */
#define PK_LIST     2

/* ---- bits ---- */

SWH_INLINE void pk_word(struct pack *p, uint32_t v)
{
    if (p->out < p->end)
        *p->out++ = __builtin_bswap32(v);
    else
        p->full = true;
}

/* n: 1 to 31 bits, v has no others */
SWH_INLINE void pk_put(struct pack *p, int n, uint32_t v)
{
    if (n < p->left)
    {
        p->acc = p->acc << n | v;
        p->left -= n;
    }
    else
    {
        int over = n - p->left;
        pk_word(p, p->acc << p->left | v >> over);
        p->acc = v;
        p->left = 32 - over;
    }
}

SWH_INLINE void pk_ue(struct pack *p, unsigned v)
{
    int n = 31 - __builtin_clz(v + 1);
    if (n > 15)
        pk_put(p, n, 0), pk_put(p, n + 1, v + 1);
    else
        pk_put(p, 2 * n + 1, v + 1);
}

SWH_INLINE void pk_se(struct pack *p, int v)
{
    pk_ue(p, v > 0 ? 2 * v - 1 : -2 * v);
}

static void pk_begin(struct swh264 *d)
{
    struct pack *p = &d->pk;
    p->out = p->start;
    p->acc = 0;
    p->left = 32;
    p->full = false;
    p->skips = p->parts = p->num_jobs = p->slots = 0;
    if (d->slice_type == SLICE_P)
        p->slot[p->slots++] = d->list[0][0];
    if (d->slice_type != SLICE_I)
    {
        p->made_slot = p->slots;
        p->slot[p->slots++] = &p->made;
    }
}

/* the slice's end; its length in bytes */
static int pk_end(struct swh264 *d)
{
    struct pack *p = &d->pk;
    int n;
    if (p->skips)
        pk_ue(p, p->skips);
    pk_put(p, 1, 1);
    n = (p->out - p->start) * 4 + (32 - p->left + 7) / 8;
    if (p->left < 32)
        pk_word(p, p->acc << p->left);
    return p->full ? -1 : n;
}

/* ---- coefficients (7.3.5.3.2, 9.2) ---- */

/* The levels of a block, the last first, at the places idx, the first
 * first. */
static void SWH_ICODE pk_block(struct pack *p, int nc, int max, int total,
                               const uint8_t *idx, const int16_t *level)
{
    int ones = 0, i, k, sl, zeros;
    uint32_t signs = 0;

    while (ones < 3 && ones < total && (level[ones] == 1 || level[ones] == -1))
    {
        signs = signs << 1 | (level[ones] < 0);
        ones++;
    }
    k = 4 * total + ones;
    if (nc < 0)
        pk_put(p, vlc_ctoken_len[k], vlc_ctoken_bits[k]);
    else
    {
        int c = nc < 2 ? 0 : nc < 4 ? 1 : nc < 8 ? 2 : 3;
        pk_put(p, vlc_token_len[c][k], vlc_token_bits[c][k]);
    }
    if (!total)
        return;
    if (ones)
        pk_put(p, ones, signs);
    sl = total > 10 && ones < 3;
    for (i = ones; i < total; i++)
    {
        int v = level[i], a = v < 0 ? -v : v;
        int c = v < 0 ? 2 * a - 1 : 2 * a - 2;
        if (i == ones && ones < 3)
            c -= 2;
        if (!sl)
        {
            if (c < 14)
                pk_put(p, c + 1, 1);
            else if (c < 30)
                pk_put(p, 19, 16 | (c - 14));
            else
                c -= 30, sl = -1;
        }
        else if (c < 15 << sl)
            pk_put(p, (c >> sl) + 1 + sl, 1 << sl | (c & ((1 << sl) - 1)));
        else
            c -= 15 << sl, sl = -1 - sl;
        if (sl < 0)
        {
            sl = -1 - sl;
            /* more than Baseline has: only at the finest quantizers */
            pk_put(p, 28, 1 << 12 | (c > 4095 ? 4095 - (~c & 1) : c));
        }
        if (!sl)
            sl = 1;
        if (a > 3 << (sl - 1) && sl < 6)
            sl++;
    }
    zeros = idx[total - 1] + 1 - total;
    if (total < max)
    {
        if (nc < 0)
            pk_put(p, vlc_czeros_len[total - 1][zeros],
                   vlc_czeros_bits[total - 1][zeros]);
        else
            pk_put(p, vlc_zeros_len[total - 1][zeros],
                   vlc_zeros_bits[total - 1][zeros]);
    }
    for (i = total - 1; i > 0 && zeros; i--)
    {
        int run = idx[i] - idx[i - 1] - 1, z = zeros > 6 ? 6 : zeros - 1;
        pk_put(p, vlc_run_len[z][run], vlc_run_bits[z][run]);
        zeros -= run;
    }
}

/* a block's coefficients, if coded, from the one form to the other */
static int SWH_ICODE pk_residual(struct swh264 *d, int cat, int max, int nc,
                                 bool coded)
{
    uint8_t idx[16];
    int16_t level[16];
    int n = coded ? read_levels(d, cat, max, idx, level) : 0;
    pk_block(&d->pk, nc, max, n, idx, level);
    return n;
}

/* the count expected from the blocks left and above */
SWH_INLINE int pk_nc(struct swh264 *d, const uint8_t *nc, int x, int y)
{
    bool a = x || d->left_ok, b = y || d->top_ok;
    return a && b ? (nc[-1] + nc[-8] + 1) >> 1 : a ? nc[-1] : b ? nc[-8] : 0;
}

/* ---- macroblocks ---- */

/* what goes before a macroblock that isn't skipped; type: that of P */
static void pk_type(struct swh264 *d, int type)
{
    struct pack *p = &d->pk;
    if (d->slice_type != SLICE_I)
    {
        pk_ue(p, p->skips);
        p->skips = 0;
    }
    else
        type -= 5;
    pk_ue(p, type);
}

/* the slot of a picture, or that of those made here if there is none left */
static int SWH_ICODE pk_slot(struct pack *p, const struct pic *pic)
{
    int i;
    for (i = 0; i < p->slots; i++)
        if (p->slot[i] == pic)
            return i;
    if (i == MAX_REFS)
        return p->made_slot;
    p->slot[p->slots++] = pic;
    return i;
}

SWH_INLINE bool pk_weighted(const struct swh264 *d, int r)
{
    const struct weight *w = &d->weight[r];
    return w->on && (w->w[0] != 1 << d->weight_log2[0] || w->o[0] ||
                     w->w[1] != 1 << d->weight_log2[1] || w->o[1] ||
                     w->w[2] != 1 << d->weight_log2[1] || w->o[2]);
}

/* A partition's motion, in place of its prediction. */
static void SWH_ICODE pk_part(struct swh264 *d, int bx, int by, int w, int h,
                              int r0, int r1, mv_t m0, mv_t m1)
{
    struct pack *p = &d->pk;
    int slot = p->made_slot, l = r0 < 0;
    struct pk_part *t = &p->part[p->parts++];

    /* the average of what is the same twice is that: no work */
    if (r0 >= 0 && r1 >= 0 && !(m0 | m1) &&
        d->list[0][r0]->same[d->mbn] == d->list[1][r1]->same[d->mbn])
        r1 = -1;
    else if (p->fast && r0 >= 0 && r1 >= 0 && (m0 | m1))
    {
        if (d->implicit[r0][r1] >= 32)
            r1 = -1;
        else
        {
            r0 = -1;
            l = 1;
        }
    }

    if ((r0 < 0 || r1 < 0) &&
        !(d->slice_type == SLICE_P && pk_weighted(d, r0)))
        slot = pk_slot(p, d->list[l][l ? r1 : r0]);
    t->slot = slot;
    t->mv = l ? m1 : m0;
    if (slot == p->made_slot)
    {
        struct pk_job *j = &p->job[p->num_jobs++];
        j->x = d->mbx * 4 + bx;
        j->y = d->mby * 4 + by;
        j->w = w;
        j->h = h;
        j->r0 = r0;
        j->r1 = r1;
        j->m0 = m0;
        j->m1 = m1;
        t->mv = 0;
    }
}

SWH_INLINE void pk_mv(struct swh264 *d, int at, int w, int h, mv_t mv,
                      mv_t pred)
{
    pk_se(&d->pk, MVX(mv) - MVX(pred));
    pk_se(&d->pk, MVY(mv) - MVY(pred));
    fill_mv(d->mv_cache[PK_LIST], at, w, h, mv);
}

SWH_INLINE void pk_ref(struct swh264 *d, int slot)
{
    /* never fewer than three are given to the chip: always this code */
    pk_ue(&d->pk, slot);
}

static void pk_cbp(struct swh264 *d, bool intra)
{
    int c = d->cbp & 0x3f;
    pk_ue(&d->pk, d->pk.cbp_code[intra][c]);
}

/* one motion for all of it. True if it is skipped, with nothing written. */
static bool SWH_ICODE pk_whole(struct swh264 *d, bool coded)
{
    struct pack *p = &d->pk;
    int slot = p->part[0].slot;
    mv_t mv = p->part[0].mv, pred;
    struct around o;

    p->parts = 0;
    p->still[d->mbn] = coded || mv || slot == p->made_slot ? 0 : slot + 1;
    look_around(d, PK_LIST, &o);
    if (!coded && slot == 0)
    {
        pred = d->left_ok && d->top_ok && (o.a || o.ma) && (o.b || o.mb) ?
            pred_around(&o, 0) : 0;
        if (mv == pred)
        {
            store_one(d, PK_LIST, slot, mv);
            p->skips++;
            return true;
        }
    }
    pk_type(d, 0);
    pk_ref(d, slot);
    pred = pred_around(&o, slot);
    pk_se(p, MVX(mv) - MVX(pred));
    pk_se(p, MVY(mv) - MVY(pred));
    store_one(d, PK_LIST, slot, mv);
    return false;
}

/* shape 1: 16x8, 2: 8x16, 3: 8x8, each as sub says */
static void SWH_ICODE pk_split(struct swh264 *d, int shape, const uint8_t *sub)
{
    struct pack *p = &d->pk;
    const struct pk_part *t = p->part;
    int8_t *rc = d->ref_cache[PK_LIST];
    int i, y;

    p->still[d->mbn] = 0;
    load_mv_cache(d, PK_LIST);
    pk_type(d, shape);
    if (shape < 3)
    {
        int w = shape == 1 ? 4 : 2, h = 6 - w;
        for (i = 0; i < 2; i++)
        {
            pk_ref(d, t[i].slot);
            fill_ref(rc, shape == 1 ? SC(0, 2 * i) : SC(2 * i, 0), w, h,
                     t[i].slot);
        }
        for (i = 0; i < 2; i++)
            pk_mv(d, shape == 1 ? SC(0, 2 * i) : SC(2 * i, 0), w, h, t[i].mv,
                  shape == 1 ? pred_mv_16x8(d, PK_LIST, i, t[i].slot) :
                  pred_mv_8x16(d, PK_LIST, i, t[i].slot));
    }
    else
    {
        static const uint8_t count[4] = { 1, 2, 2, 4 };
        const struct pk_part *q[4];
        uint8_t s[4];
        for (i = 0; i < 4; i++)
        {
            q[i] = t;
            t += count[sub[i]];
            /* what was made here has no motion any more */
            s[i] = q[i]->slot == p->made_slot ? 0 : sub[i];
            pk_ue(p, s[i]);
        }
        for (i = 0; i < 4; i++)
            pk_ref(d, q[i]->slot);
        rc[SC(2, 0)] = rc[SC(2, 2)] = -2;
        for (i = 0; i < 4; i++)
        {
            int at = SC((i & 1) * 2, i & 2), r = q[i]->slot;
            fill_ref(rc, at, 2, 2, r);
            switch (s[i])
            {
            case 0:
                pk_mv(d, at, 2, 2, q[i][0].mv, pred_mv(d, PK_LIST, at, 2, r));
                break;
            case 1:
                for (y = 0; y < 2; y++)
                    pk_mv(d, at + 8 * y, 2, 1, q[i][y].mv,
                          pred_mv(d, PK_LIST, at + 8 * y, 2, r));
                break;
            case 2:
                for (y = 0; y < 2; y++)
                    pk_mv(d, at + y, 1, 2, q[i][y].mv,
                          pred_mv(d, PK_LIST, at + y, 1, r));
                break;
            default:
                for (y = 0; y < 4; y++)
                {
                    int k = at + (y & 1) + (y >> 1) * 8;
                    pk_mv(d, k, 1, 1, q[i][y].mv,
                          pred_mv(d, PK_LIST, k, 1, r));
                }
            }
        }
    }
    p->parts = 0;
    {
        int8_t *r = d->cur->ref[PK_LIST] + d->mbn * 4;
        mv_t *m = d->cur->mv[PK_LIST] + d->mbn * 16;
        const mv_t *mc = &d->mv_cache[PK_LIST][SC(0, 0)];
        r[0] = rc[SC(0, 0)];
        r[1] = rc[SC(2, 0)];
        r[2] = rc[SC(0, 2)];
        r[3] = rc[SC(2, 2)];
        /* the right and the bottom: all that others look at */
        for (y = 0; y < 3; y++)
            m[4 * y + 3] = mc[8 * y + 3];
        m[12] = mc[24];
        m[13] = mc[25];
        m[14] = mc[26];
        m[15] = mc[27];
    }
}

static void pk_pcm(struct swh264 *d, const uint8_t *s)
{
    struct pack *p = &d->pk;
    int i;
    if (p->left & 7)
        pk_put(p, p->left & 7, 0);
    for (i = 0; i < 384; i++)
        pk_put(p, 8, s[i]);
}

/* ---- the picture, to the chip ---- */

/* emulation prevention (7.4.1) */
static int pk_escape(uint8_t *dst, const uint8_t *src, int len, int size)
{
    uint8_t *o = dst;
    const uint8_t *end = src + len;
    int zeros = 0;
    size -= size / 3 + 4;
    if (len > size)
        return -1;
    while (src < end)
    {
        int c = *src++;
        if (zeros >= 2 && c <= 3)
        {
            *o++ = 3;
            zeros = 0;
        }
        *o++ = c;
        zeros = c ? 0 : zeros + 1;
    }
    return o - dst;
}

/* wait for the picture the chip is at, if there is one */
static bool chip_done(struct swh264 *d)
{
    bool good = true;
    if (d->pending)
    {
        d->pending = NULL;
        good = d->chip->finish(d->chip->arg) == 0;
    }
    return good;
}

/* what most of them are: the average of two pictures at the same place */
SWH_INLINE void pk_still(struct swh264 *d, const struct pk_job *j, int w0)
{
    const struct pic *a = d->list[0][j->r0], *b = d->list[1][j->r1];
    const struct pic *t = &d->pk.made;
    int s = d->stride, cs = d->cstride, w = j->w, h = j->h;
    int at = j->y * 4 * s + j->x * 4, c = j->y * 2 * cs + j->x * 2;

    if (w0 == 32)
        swh_mix(t->y + at, a->y + at, b->y + at, s, w, h);
    else
        swh_mixw(t->y + at, a->y + at, b->y + at, s, w, h, w0);
    if (w == 16 && w0 == 32)
    {
        swh_mix(t->cb + c, a->cb + c, b->cb + c, cs, 8, h >> 1);
        swh_mix(t->cr + c, a->cr + c, b->cr + c, cs, 8, h >> 1);
        return;
    }
    swh_mixw(t->cb + c, a->cb + c, b->cb + c, cs, w >> 1, h >> 1, w0);
    swh_mixw(t->cr + c, a->cr + c, b->cr + c, cs, w >> 1, h >> 1, w0);
}

/* One picture's, only darker or lighter, as x264 has a second of the last
 * picture with 1 less: false if there's more to it. */
static bool SWH_ICODE pk_offset(struct swh264 *d, const struct pk_job *j)
{
    const struct weight *q = &d->weight[j->r0];
    uint32_t tmp[(256 + 128) / 4];
    uint8_t *t = (uint8_t *)tmp;
    int px = (j->x & 3) * 4, py = (j->y & 3) * 4;

    if (j->w < 8 || q->w[0] != 1 << d->weight_log2[0] ||
        q->w[1] != 1 << d->weight_log2[1] ||
        q->w[2] != 1 << d->weight_log2[1] || q->o[1] || q->o[2])
        return false;
    mc_one(d, d->list[0][j->r0], j->m0, j->x * 4, j->y * 4, j->w, j->h, t, 16,
           d->dcb + py / 2 * d->cstride + px / 2,
           d->dcr + py / 2 * d->cstride + px / 2, d->cstride);
    swh_offset(d->dy + py * d->stride + px, d->stride, t, j->w, j->h,
               q->o[0]);
    return true;
}

static void SWH_ICODE pk_make(struct swh264 *d)
{
    struct pack *p = &d->pk;
    const struct pk_job *j = p->job, *end = j + p->num_jobs;
    for (; j < end; j++)
    {
        /* as after a row of the slice: some ms may go by here */
        if (((end - j) & 63) == 0 && d->row_fn)
            d->row_fn(d->row_arg);
        d->mbx = j->x >> 2;
        d->mby = j->y >> 2;
        d->dy = p->made.y + d->mby * 16 * d->stride + d->mbx * 16;
        d->dcb = p->made.cb + d->mby * 8 * d->cstride + d->mbx * 8;
        d->dcr = p->made.cr + d->mby * 8 * d->cstride + d->mbx * 8;
        if (j->r1 < 0 && pk_offset(d, j))
            continue;
        if (j->r1 >= 0 && !(j->m0 | j->m1) && j->w >= 8)
        {
            int w0 = d->implicit[j->r0][j->r1];
            if ((unsigned)w0 <= 64)
            {
                pk_still(d, j, w0);
                continue;
            }
        }
        predict(d, j->x & 3, j->y & 3, j->w, j->h, j->r0, j->r1, j->m0, j->m1);
    }
}

/* Which macroblocks are the same as in the picture they are from, to the
 * last sample: copied unmoved with nothing added, and those around them too,
 * so that the deblocking finds no edge between. */
static void SWH_ICODE pk_note_same(struct swh264 *d)
{
    struct pack *p = &d->pk;
    uint32_t *same = d->cur->same;
    const uint8_t *s = p->still;
    int w = d->sps.mbw, h = d->sps.mbh, x, y;

    if (d->slice_type == SLICE_I)
    {
        for (x = w * h; x > 0; x--)
            *same++ = p->next_same++;
        return;
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++, s++, same++)
        {
            int v = *s;
            if (v && (!x || s[-1] == v) && (x == w - 1 || s[1] == v) &&
                (!y || s[-w] == v) && (y == h - 1 || s[w] == v))
                *same = p->slot[v - 1]->same[s - p->still];
            else
                *same = p->next_same++;
        }
}

/* after the slice is written: qp is that it began with */
static bool pk_picture(struct swh264 *d, int qp)
{
    struct pack *p = &d->pk;
    struct swh264_picture c;
    int i, n = pk_end(d);
    bool good;

#ifdef PK_COUNT
    PK_COUNT(d);
#endif
    n = n < 0 ? -1 : pk_escape(p->escaped, (uint8_t *)p->start, n,
                               p->escaped_size);
    stage(d, SWH264_WAIT);
    good = chip_done(d);
    if (n < 0)
        return false;
    stage(d, SWH264_PREDICT);
    pk_make(d);
    stage(d, SWH264_REST);
    memset(&c, 0, sizeof(c));
    c.data = p->escaped;
    c.size = n;
    c.intra = d->slice_type == SLICE_I;
    c.qp = qp;
    c.chroma_qp_offset = d->pps.chroma_qp_offset;
    c.deblock_idc = d->deblock_off;
    c.alpha_div2 = d->alpha_off / 2;
    c.beta_div2 = d->beta_off / 2;
    c.width_mbs = d->sps.mbw;
    c.height_mbs = d->sps.mbh;
    c.stride = d->stride;
    c.num_refs = c.intra ? 0 : p->slots < 3 ? 3 : p->slots;
    for (i = 0; i < c.num_refs; i++)
    {
        const struct pic *r = p->slot[i < p->slots ? i : 0];
        c.ref[i][0] = r->y;
        c.ref[i][1] = r->cb;
        c.ref[i][2] = r->cr;
    }
    c.out[0] = d->cur->y;
    c.out[1] = d->cur->cb;
    c.out[2] = d->cur->cr;
    pk_note_same(d);
    if (d->chip->start(d->chip->arg, &c) != 0)
        return false;
    d->pending = d->cur;
    return good;
}
