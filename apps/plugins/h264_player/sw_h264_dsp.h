/***************************************************************************
 * Pixel routines of the software H.264 Main profile decoder (sw_h264.c).
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/
#ifndef SW_H264_DSP_H
#define SW_H264_DSP_H

#include <stdint.h>
#ifndef SWH264_HOST
#include "config.h"     /* CPU_ARM: without it the slow C is what's used */
#endif
#if defined(__arm__) && !defined(CPU_ARM)
#error "CPU_ARM is missing: the assembly would go unused"
#endif

/* Not in IRAM: the AAC codec, which plays beside this, fills all of it. */
#define SWH_ICODE
#define SWH_IDATA
#define SWH_IBSS

#define SWH_INLINE static inline __attribute__((always_inline))
#define SWH_NOINLINE __attribute__((noinline))

SWH_INLINE int swh_clip8(int v)
{
    if (v & ~255)
        v = (~v >> 31) & 255;
    return v;
}

/* w is 4, 8 or 16 (luma) and 2, 4 or 8 (chroma). fx, fy: quarter samples of
 * luma, eighths of chroma. The source is readable 2 before, 3 after. */
void swh_mc_luma(uint8_t *dst, int ds, const uint8_t *src, int ss,
                 int w, int h, int fx, int fy);
void swh_mc_chroma(uint8_t *dst, int ds, const uint8_t *src, int ss,
                   int w, int h, int fx, int fy);
/* The two predictions of a block, both aligned and 16 a row, to dst: the
 * average, or (a * w0 + b * w1 + 32) >> 6. */
void swh_bipred(uint8_t *dst, int ds, const uint8_t *a, const uint8_t *b,
                int w, int h, int w0, int w1);
void swh_weight(uint8_t *dst, int ds, int w, int h, int log2wd, int weight,
                int offset);
/* The same of blocks in pictures, at the same place in each: the average, or
 * with weights w0 and 64 - w0, from 0 to 64. w: 16 or 8, h: even. */
void swh_mix(uint8_t *dst, const uint8_t *a, const uint8_t *b, int stride,
             int w, int h);
void swh_mixw(uint8_t *dst, const uint8_t *a, const uint8_t *b, int stride,
              int w, int h, int w0);
/* a block, aligned and 16 a row, to dst, with offset added to each sample */
void swh_offset(uint8_t *dst, int ds, const uint8_t *src, int w, int h,
                int offset);

/* add the residual of 16 dequantized coefficients, and clear them */
void swh_idct4_add(uint8_t *dst, int stride, int16_t *coef);
void swh_idct4_dc_add(uint8_t *dst, int stride, int16_t *coef);

/* Edges: pix is q0. xs steps across the edge, ys along it. tc0 holds one per
 * quarter of the edge, -1 for none. */
void swh_deblock_luma(uint8_t *pix, int xs, int ys, int alpha, int beta,
                      const int8_t *tc0);
void swh_deblock_luma_intra(uint8_t *pix, int xs, int ys, int alpha, int beta);
void swh_deblock_chroma(uint8_t *pix, int xs, int ys, int alpha, int beta,
                        const int8_t *tc0);
void swh_deblock_chroma_intra(uint8_t *pix, int xs, int ys, int alpha,
                              int beta);

#endif /* SW_H264_DSP_H */
