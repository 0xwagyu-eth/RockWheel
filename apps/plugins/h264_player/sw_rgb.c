/***************************************************************************
 * A decoded picture to the screen's RGB565, scaled to fit it.
 *
 * The coefficients are lcd_blit_yuv()'s. A pixel is a word of three sums,
 * green from bit 21, red from 11 and blue from 0, of one from a table by
 * luma and one by chroma, shared by its four. A value below or above its
 * range sets one of the bits of OUT_OF_RANGE, next to it, and then the three
 * are put in range together (green's lowest bit as it comes).
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/
#include <string.h>
#include "sw_rgb.h"

#define WORD(r, g, b)   (((uint32_t)(g) << 21) + ((uint32_t)(r) << 11) + \
                         (uint32_t)(b))
#define OUT_OF_RANGE    0x18030060u     /* 0xc0 << 21 | 0x60 << 11 | 0x60 */

static uint32_t luma[256], chroma[2][256];    /* cb, cr */
/* The same by the sum of two samples, for their rounded up average: or by
 * twice the one. An add for each average less, of the whole picture. */
static uint32_t luma2[512], chroma2[2][512];

void sw_rgb_init(void)
{
    int i;
    for (i = 0; i < 256; i++)
    {
        int y = (i < 16 ? 0 : i > 235 ? 219 : i - 16) * 74, c = i - 128;
        luma[i] = WORD(y >> 9, y >> 8, y >> 9);
        /* green's of the two is rounded in one of them */
        chroma[0][i] = WORD(0, (-24 * c + 128) >> 8, (128 * c + 256) >> 9);
        chroma[1][i] = WORD((101 * c + 256) >> 9, (-51 * c + 128) >> 8, 0);
    }
    for (i = 0; i < 511; i++)
    {
        luma2[i] = luma[(i + 1) >> 1];
        chroma2[0][i] = chroma[0][(i + 1) >> 1];
        chroma2[1][i] = chroma[1][(i + 1) >> 1];
    }
}

#ifdef CPU_ARM
void sw_rgb_row(uint32_t *out, const uint8_t *y, const uint32_t *uv,
                const uint32_t *table, int width);
void sw_rgb_row_3_2(uint32_t *out, const uint8_t *y, const uint32_t *uv,
                    const uint32_t *table, int width);
void sw_rgb_uv(uint32_t *uv, const uint8_t *cb, const uint8_t *cr,
               const uint32_t *table, int n);
void sw_rgb_average(uint32_t *d, const uint8_t *a, const uint8_t *b, int n);
void sw_rgb_uv_3_2(uint32_t *uv, const uint8_t *cb, const uint8_t *cr,
                   const uint32_t *table, int n);
#else
static uint32_t pixel(uint32_t w)
{
    if (w & OUT_OF_RANGE)
    {
        const uint32_t one = WORD(1, 2, 1);
        uint32_t high, low;
        /* those too low have neither of the bits then, too high the upper */
        w += WORD(32, 64, 32);
        high = one & w >> 6;
        low = one & ~(w >> 5 | w >> 6);
        w |= (high << 5) - high;
        w &= ~((low << 5) - low);
        w &= ~OUT_OF_RANGE;
    }
    return (w | w >> 16) & 0xffff;
}

static void sw_rgb_row(uint32_t *out, const uint8_t *y, const uint32_t *uv,
                       const uint32_t *table, int width)
{
    for (; width > 0; width -= 2, y += 2, uv++)
        *out++ = pixel(table[y[0]] + *uv) | pixel(table[y[1]] + *uv) << 16;
}

static void sw_rgb_row_3_2(uint32_t *out, const uint8_t *y,
                           const uint32_t *uv, const uint32_t *table,
                           int width)
{
    for (; width > 0; width -= 2, y += 3, uv++)
        *out++ = pixel(table[y[0] * 2] + *uv) |
            pixel(table[y[1] + y[2]] + *uv) << 16;
}

static void sw_rgb_uv(uint32_t *uv, const uint8_t *cb, const uint8_t *cr,
                      const uint32_t *table, int n)
{
    for (; n > 0; n--)
        *uv++ = table[*cb++] + table[256 + *cr++];
}

static void sw_rgb_uv_3_2(uint32_t *uv, const uint8_t *cb, const uint8_t *cr,
                          const uint32_t *table, int n)
{
    for (; n > 0; n -= 2, cb += 3, cr += 3)
    {
        *uv++ = table[cb[0] * 2] + table[512 + cr[0] * 2];
        *uv++ = table[cb[1] + cb[2]] + table[512 + cr[1] + cr[2]];
    }
}

/* the average of two rows, n bytes, a multiple of 32 */
static void sw_rgb_average(uint32_t *d, const uint8_t *a, const uint8_t *b,
                           int n)
{
    const uint32_t *p = (const uint32_t *)(const void *)a;
    const uint32_t *q = (const uint32_t *)(const void *)b;
    int x;
    for (x = 0; x < n / 4; x++)
    {
        uint32_t v = p[x], w = q[x];
        d[x] = (v | w) - (((v ^ w) & 0xfefefefeu) >> 1);
    }
}
#endif

/* 2 / 3 of the size: 480x360 to the whole screen */
static void frame_3_2(uint16_t *out, const struct swh264_frame *f)
{
    uint32_t line[SW_RGB_WIDTH * 3 / 2 / 4], uv[SW_RGB_WIDTH / 2];
    int cs = f->stride / 2, row;

    for (row = 0; row < SW_RGB_HEIGHT / 2; row++, out += 2 * SW_RGB_WIDTH)
    {
        const uint8_t *y = f->y + row * 3 * f->stride;
        const uint8_t *cb = f->cb + row * 3 / 2 * cs;
        const uint8_t *cr = f->cr + row * 3 / 2 * cs;

        /* across as luma is; down the nearest row: chroma is that soft */
        sw_rgb_uv_3_2(uv, cb, cr, chroma2[0], SW_RGB_WIDTH / 2);
        sw_rgb_row_3_2((uint32_t *)(void *)out, y, uv, luma2, SW_RGB_WIDTH);
        sw_rgb_average(line, y + f->stride, y + 2 * f->stride,
                       SW_RGB_WIDTH * 3 / 2);
        sw_rgb_row_3_2((uint32_t *)(void *)(out + SW_RGB_WIDTH),
                       (const uint8_t *)line, uv, luma2, SW_RGB_WIDTH);
    }
}

void sw_rgb_frame(uint16_t *out, const struct swh264_frame *f)
{
    uint8_t line[SW_RGB_WIDTH + 8];
    uint32_t uv[SW_RGB_WIDTH / 2 + 4];
    int dw = SW_RGB_WIDTH, dh = f->height * SW_RGB_WIDTH / f->width;
    int left, top, row, x, step_x, step_y;

    if (f->width == SW_RGB_WIDTH * 3 / 2 &&
        f->height == SW_RGB_HEIGHT * 3 / 2 && !((uintptr_t)f->y & 3))
    {
        frame_3_2(out, f);
        return;
    }
    if (dh > SW_RGB_HEIGHT)
    {
        dh = SW_RGB_HEIGHT;
        dw = f->width * SW_RGB_HEIGHT / f->height;
    }
    dw &= ~7;
    dh &= ~1;
    if (dw != SW_RGB_WIDTH || dh != SW_RGB_HEIGHT)
        memset(out, 0, SW_RGB_WIDTH * SW_RGB_HEIGHT * 2);
    left = ((SW_RGB_WIDTH - dw) / 2) & ~1;
    top = (SW_RGB_HEIGHT - dh) / 2;
    step_x = (f->width << 16) / dw;
    step_y = (f->height << 16) / dh;
    out += top * SW_RGB_WIDTH + left;
    for (row = 0; row < dh; row++, out += SW_RGB_WIDTH)
    {
        int from = (row * step_y) >> 16;
        const uint8_t *y = f->y + from * f->stride;

        if (!(row & 1))
        {
            const uint8_t *cb = f->cb + from / 2 * (f->stride / 2);
            const uint8_t *cr = f->cr + from / 2 * (f->stride / 2);
            if (dw == f->width)
                sw_rgb_uv(uv, cb, cr, chroma[0], dw / 2);
            else
                for (x = 0; x < dw / 2; x++)
                {
                    int at = (x * step_x) >> 16;
                    uv[x] = chroma[0][cb[at]] + chroma[1][cr[at]];
                }
        }
        if (dw != f->width)
        {
            for (x = 0; x < dw; x++)
                line[x] = y[(x * step_x) >> 16];
            y = line;
        }
        sw_rgb_row((uint32_t *)(void *)out, y, uv, luma, dw);
    }
}
