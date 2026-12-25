/***************************************************************************
 * Pixel routines of the software H.264 Main profile decoder (sw_h264.c):
 * ITU-T H.264 8.4.2.2 (interpolation), 8.4.2.3 (weights), 8.5.12 (transform)
 * and 8.7 (deblocking).
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/
#include "sw_h264_dsp.h"
#include <string.h>

typedef uint32_t __attribute__((may_alias)) u32a;
#define RD32(p) (*(const u32a *)(const void *)(p))
#define WR32(p, v) (*(u32a *)(void *)(p) = (v))

/* four bytes from any address: two aligned loads, as ARMv5 has no other */
SWH_INLINE uint32_t load4(const uint8_t *p)
{
    unsigned sh = ((uintptr_t)p & 3) * 8;
    const uint8_t *a = p - (sh >> 3);
    if (!sh)
        return RD32(a);
    return RD32(a) >> sh | RD32(a + 4) << (32 - sh);
}

/* rounded up average of four bytes */
SWH_INLINE uint32_t avg4(uint32_t a, uint32_t b)
{
    return (a | b) - (((a ^ b) & 0xfefefefeu) >> 1);
}

#ifdef CPU_ARM
void swh_copy16(uint8_t *dst, int ds, const uint8_t *src, int ss, int h);
void swh_copy8(uint8_t *dst, int ds, const uint8_t *src, int ss, int h);
void swh_avg16(uint8_t *dst, int ds, const uint8_t *a, const uint8_t *b,
               int h);
void swh_avg8(uint8_t *dst, int ds, const uint8_t *a, const uint8_t *b, int h);
void swh_biw(uint8_t *dst, int ds, const uint8_t *a, const uint8_t *b, int w,
             int h, int w0, int w1);
#endif

static void SWH_ICODE copy_block(uint8_t *dst, int ds, const uint8_t *src,
                                 int ss, int w, int h)
{
    unsigned sh = ((uintptr_t)src & 3) * 8;
#ifdef CPU_ARM
    if (w == 16)
    {
        swh_copy16(dst, ds, src, ss, h);
        return;
    }
    if (w == 8)
    {
        swh_copy8(dst, ds, src, ss, h);
        return;
    }
#endif
    if (!sh)
    {
        do
        {
            int x = 0;
            do
                WR32(dst + x, RD32(src + x));
            while ((x += 4) < w);
            dst += ds;
            src += ss;
        } while (--h);
        return;
    }
    src -= sh >> 3;
    do
    {
        uint32_t a = RD32(src);
        int x = 0;
        do
        {
            uint32_t b = RD32(src + x + 4);
            WR32(dst + x, a >> sh | b << (32 - sh));
            a = b;
        } while ((x += 4) < w);
        dst += ds;
        src += ss;
    } while (--h);
}

/* dst = avg(a, b), a at any address, b aligned */
static void SWH_ICODE avg2_block(uint8_t *dst, int ds, const uint8_t *a,
                                 int as, const uint8_t *b, int bs,
                                 int w, int h)
{
    do
    {
        int x = 0;
        do
            WR32(dst + x, avg4(load4(a + x), RD32(b + x)));
        while ((x += 4) < w);
        dst += ds;
        a += as;
        b += bs;
    } while (--h);
}

void swh_bipred(uint8_t *dst, int ds, const uint8_t *a, const uint8_t *b,
                int w, int h, int w0, int w1)
{
    int x;
#ifdef CPU_ARM
    if (w >= 4 && w0 >= 0 && w1 >= 0)
    {
        if (w0 != w1)
            swh_biw(dst, ds, a, b, w, h, w0, w1);
        else if (w == 16)
            swh_avg16(dst, ds, a, b, h);
        else if (w == 8)
            swh_avg8(dst, ds, a, b, h);
        else
            do
            {
                WR32(dst, avg4(RD32(a), RD32(b)));
                dst += ds;
                a += 16;
                b += 16;
            } while (--h);
        return;
    }
#endif
    do
    {
        for (x = 0; x < w; x++)
            dst[x] = swh_clip8((a[x] * w0 + b[x] * w1 + 32) >> 6);
        dst += ds;
        a += 16;
        b += 16;
    } while (--h);
}

#define TAP6(a, b, c, d, e, f) \
    ((a) + (f) - 5 * ((b) + (e)) + 20 * ((c) + (d)))

/* Half samples, two a word: the sum of a sample's six is linear, so whole
 * words of two do it at once, if each ends up between 0 and 8191: then the
 * result needs no clipping. Any other sets one of the bits of NOCLIP, in it
 * or the one above, and the block is done over sample by sample. */
#define NOCLIP 0xe000e000u
#define EVEN   0x00ff00ffu
#define PAIR(t, a, b, c, d, e, f) do { \
        t = (c) + (d); \
        t = t * 4 - (b) - (e); \
        t = t * 5 + (a) + (f) + 0x00100010u; \
        any |= t; \
    } while (0)

static void SWH_NOINLINE filt_h_clip(uint8_t *dst, int ds, const uint8_t *src,
                                     int ss, int w, int h)
{
    do
    {
        const uint8_t *s = src + 3;
        uint8_t *d = dst, *end = dst + w;
        int a = src[-2], b = src[-1], c = src[0], e = src[1], f = src[2];
        do
        {
            int g = *s++;
            *d++ = swh_clip8((TAP6(a, b, c, e, f, g) + 16) >> 5);
            a = b; b = c; c = e; e = f; f = g;
        } while (d < end);
        dst += ds;
        src += ss;
    } while (--h);
}

/* half samples between columns */
static void SWH_ICODE filt_h(uint8_t *dst, int ds, const uint8_t *src, int ss,
                             int w, int h)
{
    do
    {
        const uint8_t *s = src - 2;
        unsigned sh = ((uintptr_t)s & 3) * 8;
        const u32a *q = (const u32a *)(const void *)(s - (sh >> 3));
        uint32_t any = 0, word = *q++, next, v, p0, p1;
        int x = 0;
#define NEXT() do { \
            if (sh) \
            { \
                next = *q++; \
                v = word >> sh | next << (32 - sh); \
                word = next; \
            } \
            else \
            { \
                v = word; \
                word = *q++; \
            } } while (0)
        NEXT();
        p0 = v & EVEN;
        p1 = v >> 8 & EVEN;
        NEXT();
        do
        {
            uint32_t r0 = v & EVEN, r1 = v >> 8 & EVEN, c, d, t, u;
            c = p0 >> 16 | r0 << 16;
            d = p1 >> 16 | r1 << 16;
            PAIR(t, p0, p1, c, d, r0, r1);
            NEXT();
            p0 = r0 >> 16 | v << 16;
            p0 &= EVEN;
            PAIR(u, p1, c, d, r0, r1, p0);
            WR32(dst + x, (t >> 5 & EVEN) | (u >> 5 & EVEN) << 8);
            p0 = r0;
            p1 = r1;
        } while ((x += 4) < w);
#undef NEXT
        if (any & NOCLIP)
            filt_h_clip(dst, ds, src, ss, w, 1);
        dst += ds;
        src += ss;
    } while (--h);
}

static void SWH_NOINLINE filt_v_clip(uint8_t *dst, int ds, const uint8_t *src,
                                     int ss, int w, int h)
{
    do
    {
        const uint8_t *s = src + 3 * ss;
        uint8_t *d = dst;
        int a = src[-2 * ss], b = src[-ss], c = src[0], e = src[ss];
        int f = src[2 * ss], n = h;
        do
        {
            int g = *s;
            s += ss;
            *d = swh_clip8((TAP6(a, b, c, e, f, g) + 16) >> 5);
            d += ds;
            a = b; b = c; c = e; e = f; f = g;
        } while (--n);
        dst++;
        src++;
    } while (--w);
}

/* one of the two pairs of a column of four; src is aligned, 16 a row */
SWH_INLINE uint32_t vert_pairs(uint8_t *dst, int ds, const uint8_t *src,
                               int h, int odd)
{
    uint32_t any = 0, a, b, c, d, e, f, t;
#define GET(v) do { \
        v = RD32(src); \
        src += 16; \
        v = odd ? v >> 8 & EVEN : v & EVEN; } while (0)
#define STEP(a, b, c, d, e, f) \
        GET(f); \
        PAIR(t, a, b, c, d, e, f); \
        t = t >> 5 & EVEN; \
        if (odd) \
            t = RD32(dst) | t << 8; \
        WR32(dst, t); \
        dst += ds; \
        if (!--h) \
            break
    GET(a);
    GET(b);
    GET(c);
    GET(d);
    GET(e);
    for (;;)
    {
        STEP(a, b, c, d, e, f);
        STEP(b, c, d, e, f, a);
        STEP(c, d, e, f, a, b);
        STEP(d, e, f, a, b, c);
        STEP(e, f, a, b, c, d);
        STEP(f, a, b, c, d, e);
    }
#undef STEP
#undef GET
    return any;
}

static uint32_t SWH_NOINLINE vert_even(uint8_t *dst, const uint8_t *src, int h)
{
    return vert_pairs(dst, 16, src, h, 0);
}

static uint32_t SWH_NOINLINE vert_odd(uint8_t *dst, const uint8_t *src, int h)
{
    return vert_pairs(dst, 16, src, h, 1);
}

/* half samples between rows, to 16 a row */
static void SWH_ICODE filt_v(uint8_t *dst, const uint8_t *src, int ss,
                             int w, int h)
{
    uint32_t tmp[21 * 4];
    const uint8_t *t = (const uint8_t *)tmp;
    int x = 0;

    copy_block((uint8_t *)tmp, 16, src - 2 * ss, ss, w, h + 5);
    do
        if ((vert_even(dst + x, t + x, h) | vert_odd(dst + x, t + x, h)) &
            NOCLIP)
            filt_v_clip(dst + x, 16, src + x, ss, 4, h);
    while ((x += 4) < w);
}

/* half samples between both */
static void SWH_ICODE filt_hv(uint8_t *dst, int ds, const uint8_t *src, int ss,
                              int w, int h)
{
    int16_t tmp[21 * 16];
    int16_t *t = tmp;
    int n = h + 5;

    src -= 2 * ss;
    do
    {
        const uint8_t *s = src + 3;
        int16_t *end = t + w;
        int a = src[-2], b = src[-1], c = src[0], e = src[1], f = src[2];
        do
        {
            int g = *s++;
            *t++ = TAP6(a, b, c, e, f, g);
            a = b; b = c; c = e; e = f; f = g;
        } while (t < end);
        src += ss;
    } while (--n);
    t = tmp;
    n = w;
    do
    {
        const int16_t *s = t + 5 * w;
        uint8_t *d = dst;
        int a = t[0], b = t[w], c = t[2 * w], e = t[3 * w], f = t[4 * w];
        int k = h;
        do
        {
            int g = *s;
            s += w;
            *d = swh_clip8((TAP6(a, b, c, e, f, g) + 512) >> 10);
            d += ds;
            a = b; b = c; c = e; e = f; f = g;
        } while (--k);
        dst++;
        t++;
    } while (--n);
}

void SWH_ICODE swh_mc_luma(uint8_t *dst, int ds, const uint8_t *src, int ss,
                           int w, int h, int fx, int fy)
{
    /* dst may be the picture: written once, from these, and not read */
    uint32_t tmpbuf[2][64];
    uint8_t *t0 = (uint8_t *)tmpbuf[0], *t1 = (uint8_t *)tmpbuf[1];

    if (!(fx | fy))
        copy_block(dst, ds, src, ss, w, h);
    else if (!fy)
    {
        if (fx == 2)
        {
            filt_h(dst, ds, src, ss, w, h);
            return;
        }
        filt_h(t0, 16, src, ss, w, h);
        avg2_block(dst, ds, src + (fx >> 1), ss, t0, 16, w, h);
    }
    else if (!fx)
    {
        filt_v(t0, src, ss, w, h);
        if (fy == 2)
            copy_block(dst, ds, t0, 16, w, h);
        else
            avg2_block(dst, ds, src + (fy >> 1) * ss, ss, t0, 16, w, h);
    }
    else if (fx == 2 && fy == 2)
        filt_hv(dst, ds, src, ss, w, h);
    else
    {
        if (fx == 2 || fy == 2)
            filt_hv(t0, 16, src, ss, w, h);
        else
            filt_h(t0, 16, src + (fy >> 1) * ss, ss, w, h);
        if (fx == 2)
            filt_h(t1, 16, src + (fy >> 1) * ss, ss, w, h);
        else
            filt_v(t1, src + (fx >> 1), ss, w, h);
        swh_bipred(dst, ds, t0, t1, w, h, 32, 32);
    }
}

void SWH_ICODE swh_mc_chroma(uint8_t *dst, int ds, const uint8_t *src, int ss,
                             int w, int h, int fx, int fy)
{
    if (!(fx | fy))
    {
        if (w >= 4)
        {
            copy_block(dst, ds, src, ss, w, h);
            return;
        }
        do
        {
            dst[0] = src[0];
            dst[1] = src[1];
            dst += ds;
            src += ss;
        } while (--h);
        return;
    }
    /* Two samples a multiply: along the row first, (8 - fx) * s0 + fx * s1,
     * then between rows. Each product fits 16 bits (255 * 64). */
    if (w == 2)
    {
        unsigned A = 8 - fx, B = fx, C = 8 - fy, D = fy;
        unsigned p = (src[0] | src[1] << 16) * A + (src[1] | src[2] << 16) * B;
        do
        {
            unsigned q, v;
            src += ss;
            q = (src[0] | src[1] << 16) * A + (src[1] | src[2] << 16) * B;
            v = p * C + q * D + 0x00200020u;
            dst[0] = (v >> 6) & 0xff;
            dst[1] = v >> 22;
            dst += ds;
            p = q;
        } while (--h);
        return;
    }
    {
        unsigned A = 8 - fx, B = fx, C = 8 - fy, D = fy;
        const uint32_t m = 0x00ff00ffu, r = 0x00200020u;
        do      /* columns of four */
        {
            const uint8_t *s = src;
            uint8_t *d = dst;
            int n = h;
            uint32_t a, e, o, pe, po;
#define ROW(e_, o_) do { \
            a = load4(s); \
            e_ = a & m; \
            o_ = a >> 8 & m; \
            if (B) \
            { \
                uint32_t e2 = e_ >> 16 | (uint32_t)s[4] << 16; \
                e_ = e_ * A + o_ * B; \
                o_ = o_ * A + e2 * B; \
            } \
            else \
            { \
                e_ <<= 3; \
                o_ <<= 3; \
            } \
            s += ss; } while (0)
            ROW(pe, po);
            if (!D)
                do
                {
                    WR32(d, ((pe + 0x00040004u) >> 3 & m) |
                         ((po + 0x00040004u) >> 3 & m) << 8);
                    d += ds;
                    if (n > 1)
                        ROW(pe, po);
                } while (--n);
            else
                do
                {
                    ROW(e, o);
                    pe = pe * C + e * D + r;
                    po = po * C + o * D + r;
                    WR32(d, (pe >> 6 & m) | (po >> 6 & m) << 8);
                    d += ds;
                    pe = e;
                    po = o;
                } while (--n);
#undef ROW
            src += 4;
            dst += 4;
        } while ((w -= 4) > 0);
    }
}

#ifndef CPU_ARM
void swh_mix(uint8_t *dst, const uint8_t *a, const uint8_t *b, int stride,
             int w, int h)
{
    int x;
    for (; h > 0; h--, dst += stride, a += stride, b += stride)
        for (x = 0; x < w; x += 4)
            WR32(dst + x, avg4(RD32(a + x), RD32(b + x)));
}

void swh_mixw(uint8_t *dst, const uint8_t *a, const uint8_t *b, int stride,
              int w, int h, int w0)
{
    int x;
    for (; h > 0; h--, dst += stride, a += stride, b += stride)
        for (x = 0; x < w; x++)
            dst[x] = (a[x] * w0 + b[x] * (64 - w0) + 32) >> 6;
}
#endif

void SWH_ICODE swh_offset(uint8_t *dst, int ds, const uint8_t *src, int w,
                          int h, int offset)
{
    uint32_t add = (offset < 0 ? -offset : offset) * 0x01010101u;
    int x;
    do
    {
        x = 0;
        do
        {
            uint32_t v = RD32(src + x);
            if (offset == -1 && !((v - add) & ~v & 0x80808080u))
                v -= add;       /* none is 0 */
            else
            {
                int i;
                uint32_t t = 0;
                for (i = 0; i < 32; i += 8)
                    t |= (uint32_t)swh_clip8((int)(v >> i & 255) + offset)
                        << i;
                v = t;
            }
            WR32(dst + x, v);
        } while ((x += 4) < w);
        dst += ds;
        src += 16;
    } while (--h);
}

void swh_weight(uint8_t *dst, int ds, int w, int h, int log2wd, int weight,
                int offset)
{
    int round = log2wd ? 1 << (log2wd - 1) : 0;
    do
    {
        int x = 0;
        do
            dst[x] = swh_clip8(((dst[x] * weight + round) >> log2wd) + offset);
        while (++x < w);
        dst += ds;
    } while (--h);
}

void SWH_ICODE swh_idct4_add(uint8_t *dst, int stride, int16_t *c)
{
    int i, t[16];

    for (i = 0; i < 4; i++)
    {
        int a = c[4 * i], b = c[4 * i + 1], d = c[4 * i + 2], e = c[4 * i + 3];
        int z0 = a + d, z1 = a - d, z2 = (b >> 1) - e, z3 = b + (e >> 1);
        t[4 * i] = z0 + z3;
        t[4 * i + 1] = z1 + z2;
        t[4 * i + 2] = z1 - z2;
        t[4 * i + 3] = z0 - z3;
    }
    for (i = 0; i < 4; i++)
    {
        int a = t[i] + 32, b = t[4 + i], d = t[8 + i], e = t[12 + i];
        int z0 = a + d, z1 = a - d, z2 = (b >> 1) - e, z3 = b + (e >> 1);
        uint8_t *p = dst + i;
        p[0] = swh_clip8(p[0] + ((z0 + z3) >> 6));
        p[stride] = swh_clip8(p[stride] + ((z1 + z2) >> 6));
        p[2 * stride] = swh_clip8(p[2 * stride] + ((z1 - z2) >> 6));
        p[3 * stride] = swh_clip8(p[3 * stride] + ((z0 - z3) >> 6));
    }
    memset(c, 0, 32);
}

void SWH_ICODE swh_idct4_dc_add(uint8_t *dst, int stride, int16_t *c)
{
    int dc = (c[0] + 32) >> 6, i;

    c[0] = 0;
    if (!dc)
        return;
    for (i = 0; i < 4; i++)
    {
        dst[0] = swh_clip8(dst[0] + dc);
        dst[1] = swh_clip8(dst[1] + dc);
        dst[2] = swh_clip8(dst[2] + dc);
        dst[3] = swh_clip8(dst[3] + dc);
        dst += stride;
    }
}

SWH_INLINE int iabs(int v) { return v < 0 ? -v : v; }
SWH_INLINE int clip3(int lo, int hi, int v)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Flat areas are most of a cartoon and stay as they are: seen from whole
 * words at once, four samples along an edge or across it. */
SWH_INLINE uint32_t ror8(uint32_t v) { return v >> 8 | v << 24; }

/* one line across the edge: p2 to p0 and q0 to q2, tc_base not negative */
SWH_INLINE void luma_line(uint8_t *pix, int xs, int alpha, int beta,
                          int tc_base, int p2, int p1, int p0, int q0, int q1,
                          int q2)
{
    int tc = tc_base, delta;

    if (iabs(p0 - q0) >= alpha || iabs(p1 - p0) >= beta ||
        iabs(q1 - q0) >= beta)
        return;
    if (iabs(p2 - p0) < beta)
    {
        if (tc_base)
        {
            delta = clip3(-tc_base, tc_base,
                          ((p2 + ((p0 + q0 + 1) >> 1)) >> 1) - p1);
            if (delta)
                pix[-2 * xs] = p1 + delta;
        }
        tc++;
    }
    if (iabs(q2 - q0) < beta)
    {
        if (tc_base)
        {
            delta = clip3(-tc_base, tc_base,
                          ((q2 + ((p0 + q0 + 1) >> 1)) >> 1) - q1);
            if (delta)
                pix[xs] = q1 + delta;
        }
        tc++;
    }
    delta = clip3(-tc, tc, (((q0 - p0) * 4) + (p1 - q1) + 4) >> 3);
    if (delta)
    {
        pix[-xs] = swh_clip8(p0 + delta);
        pix[0] = swh_clip8(q0 - delta);
    }
}

void SWH_ICODE swh_deblock_luma(uint8_t *pix, int xs, int ys, int alpha,
                                int beta, const int8_t *tc0)
{
    int i, d;

    if (xs == 1)
    {
        for (i = 0; i < 4; i++)
        {
            int tc = tc0[i];
            if (tc < 0)
            {
                pix += 4 * ys;
                continue;
            }
            for (d = 0; d < 4; d++, pix += ys)
            {
                uint32_t p = RD32(pix - 4), q = RD32(pix);
                if (p == q && p == ror8(p))
                    continue;
                luma_line(pix, 1, alpha, beta, tc, p >> 8 & 255,
                          p >> 16 & 255, p >> 24, q & 255, q >> 8 & 255,
                          q >> 16 & 255);
            }
        }
        return;
    }
    for (i = 0; i < 4; i++, pix += 4)
    {
        uint32_t p2, p1, p0, q0, q1, q2;
        int tc = tc0[i];
        if (tc < 0)
            continue;
        p1 = RD32(pix - 2 * xs);
        p0 = RD32(pix - xs);
        q0 = RD32(pix);
        q1 = RD32(pix + xs);
        p2 = RD32(pix - 3 * xs);
        q2 = RD32(pix + 2 * xs);
        if (!((p0 ^ q0) | (p1 ^ p0) | (q1 ^ q0) | (p2 ^ p0) | (q2 ^ q0)))
            continue;
        for (d = 0; d < 4; d++)
        {
            luma_line(pix + d, xs, alpha, beta, tc, p2 & 255, p1 & 255,
                      p0 & 255, q0 & 255, q1 & 255, q2 & 255);
            p2 >>= 8;
            p1 >>= 8;
            p0 >>= 8;
            q0 >>= 8;
            q1 >>= 8;
            q2 >>= 8;
        }
    }
}

void SWH_ICODE swh_deblock_luma_intra(uint8_t *pix, int xs, int ys, int alpha,
                                      int beta)
{
    int d;

    for (d = 0; d < 16; d++, pix += ys)
    {
        int p0, q0, p1, q1;
        if (xs == 1)
        {
            uint32_t p = RD32(pix - 4), q = RD32(pix);
            if (p == q && p == ror8(p))
                continue;
        }
        p0 = pix[-xs];
        q0 = pix[0];
        p1 = pix[-2 * xs];
        q1 = pix[xs];
        if (iabs(p0 - q0) >= alpha || iabs(p1 - p0) >= beta ||
            iabs(q1 - q0) >= beta)
            continue;
        if (iabs(p0 - q0) < (alpha >> 2) + 2)
        {
            int p2 = pix[-3 * xs], q2 = pix[2 * xs];
            if (iabs(p2 - p0) < beta)
            {
                int p3 = pix[-4 * xs];
                pix[-xs] = (p2 + 2 * p1 + 2 * p0 + 2 * q0 + q1 + 4) >> 3;
                pix[-2 * xs] = (p2 + p1 + p0 + q0 + 2) >> 2;
                pix[-3 * xs] = (2 * p3 + 3 * p2 + p1 + p0 + q0 + 4) >> 3;
            }
            else
                pix[-xs] = (2 * p1 + p0 + q1 + 2) >> 2;
            if (iabs(q2 - q0) < beta)
            {
                int q3 = pix[3 * xs];
                pix[0] = (p1 + 2 * p0 + 2 * q0 + 2 * q1 + q2 + 4) >> 3;
                pix[xs] = (p0 + q0 + q1 + q2 + 2) >> 2;
                pix[2 * xs] = (2 * q3 + 3 * q2 + q1 + q0 + p0 + 4) >> 3;
            }
            else
                pix[0] = (2 * q1 + q0 + p1 + 2) >> 2;
        }
        else
        {
            pix[-xs] = (2 * p1 + p0 + q1 + 2) >> 2;
            pix[0] = (2 * q1 + q0 + p1 + 2) >> 2;
        }
    }
}

SWH_INLINE void chroma_line(uint8_t *pix, int xs, int alpha, int beta, int tc,
                            int p1, int p0, int q0, int q1)
{
    int delta;
    if (iabs(p0 - q0) >= alpha || iabs(p1 - p0) >= beta ||
        iabs(q1 - q0) >= beta)
        return;
    delta = clip3(-tc, tc, (((q0 - p0) * 4) + (p1 - q1) + 4) >> 3);
    if (delta)
    {
        pix[-xs] = swh_clip8(p0 + delta);
        pix[0] = swh_clip8(q0 - delta);
    }
}

void SWH_ICODE swh_deblock_chroma(uint8_t *pix, int xs, int ys, int alpha,
                                  int beta, const int8_t *tc0)
{
    int i, d;

    if (xs == 1)
    {
        for (i = 0; i < 4; i++)
        {
            int tc = tc0[i] + 1;
            if (tc <= 0)
            {
                pix += 2 * ys;
                continue;
            }
            for (d = 0; d < 2; d++, pix += ys)
            {
                /* the edge is at a word's start, or in its middle */
                int p0 = pix[-1], q0 = pix[0], p1, q1;
                if (iabs(p0 - q0) >= alpha)
                    continue;
                p1 = pix[-2];
                q1 = pix[1];
                chroma_line(pix, 1, alpha, beta, tc, p1, p0, q0, q1);
            }
        }
        return;
    }
    for (i = 0; i < 4; i += 2, pix += 4)
    {
        uint32_t p1, p0, q0, q1;
        if (tc0[i] < 0 && tc0[i + 1] < 0)
            continue;
        p1 = RD32(pix - 2 * xs);
        p0 = RD32(pix - xs);
        q0 = RD32(pix);
        q1 = RD32(pix + xs);
        /* no change: a step of nothing between them */
        if (p0 == q0 && p1 == q1)
            continue;
        for (d = 0; d < 4; d++)
        {
            int tc = tc0[i + (d >> 1)] + 1;
            if (tc > 0)
                chroma_line(pix + d, xs, alpha, beta, tc, p1 & 255, p0 & 255,
                            q0 & 255, q1 & 255);
            p1 >>= 8;
            p0 >>= 8;
            q0 >>= 8;
            q1 >>= 8;
        }
    }
}

void SWH_ICODE swh_deblock_chroma_intra(uint8_t *pix, int xs, int ys,
                                        int alpha, int beta)
{
    int d;

    for (d = 0; d < 8; d++, pix += ys)
    {
        int p0 = pix[-xs], q0 = pix[0], p1 = pix[-2 * xs], q1 = pix[xs];
        if (iabs(p0 - q0) >= alpha || iabs(p1 - p0) >= beta ||
            iabs(q1 - q0) >= beta)
            continue;
        pix[-xs] = (2 * p1 + p0 + q1 + 2) >> 2;
        pix[0] = (2 * q1 + q0 + p1 + 2) >> 2;
    }
}
