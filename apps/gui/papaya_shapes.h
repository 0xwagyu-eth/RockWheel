/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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
#ifndef _PAPAYA_SHAPES_H_
#define _PAPAYA_SHAPES_H_

/* Papaya's shapes, smooth at their edges, straight into rows of the screen's
   pixels (16 bits, RGB565): rectangles rounded at any radius, discs, rings, a
   scalloped disc and a wave. In a header, as Cover Flow's plugin draws with
   them too and has a memory of its own */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "lcd.h"

/* where to draw: pixel (0, 0) of it, a row's length, and what may be drawn
   in, the last column and row not in it */
struct papaya_canvas {
    fb_data *pixels;
    int stride;
    int x0, y0, x1, y1;
};

enum papaya_shape { PAPAYA_ROUND, PAPAYA_COOKIE };

static inline uint32_t papaya_sqrt(uint32_t n)
{
    uint32_t root = 0, bit = 1u << 30;
    while (bit > n)
        bit >>= 2;
    while (bit)
    {
        if (n >= root + bit)
        {
            n -= root + bit;
            root = (root >> 1) + bit;
        }
        else
            root >>= 1;
        bit >>= 2;
    }
    return root;
}

/* share of 64 of colour over ground */
static inline unsigned papaya_mix(unsigned ground, unsigned colour, int share)
{
    if (share >= 63)
        return colour;
    if (share <= 0)
        return ground;
    const uint32_t a = share >> 1;
    const uint32_t g = (ground | (ground << 16)) & 0x07e0f81f;
    const uint32_t c = (colour | (colour << 16)) & 0x07e0f81f;
    const uint32_t m = (g + (((c - g) * a) >> 5)) & 0x07e0f81f;
    return (m | (m >> 16)) & 0xffff;
}

/* sin(2 pi a / 256) * 256 */
static inline int papaya_sin(int a)
{
    static const short quarter[65] = {
        0, 6, 13, 19, 25, 31, 38, 44, 50, 56, 62, 68, 74, 80, 86, 92, 98, 104,
        109, 115, 121, 126, 132, 137, 142, 147, 152, 157, 162, 167, 172, 177,
        181, 185, 190, 194, 198, 202, 206, 209, 213, 216, 220, 223, 226, 229,
        231, 234, 237, 239, 241, 243, 245, 247, 248, 250, 251, 252, 253, 254,
        255, 255, 256, 256, 256,
    };
    a &= 255;
    const int part = a & 63;
    switch (a >> 6)
    {
        case 0: return quarter[part];
        case 1: return quarter[64 - part];
        case 2: return -quarter[part];
        default: return -quarter[64 - part];
    }
}

/* How far in from its side a rounded corner starts, in 16ths of a pixel, at
   four heights of each row from the corner's own top: a table for a radius,
   the last few kept */
#define PAPAYA_RADIUS_MAX 110
static inline const uint16_t *papaya_insets(int r)
{
    static uint16_t table[3][PAPAYA_RADIUS_MAX * 4];
    static short made[3];
    static unsigned char next;
    r = MIN(r, PAPAYA_RADIUS_MAX);
    for (int i = 0; i < 3; i++)
        if (made[i] == r)
            return table[i];
    uint16_t *const t = table[next];
    made[next] = r;
    next = next == 2 ? 0 : next + 1;
    for (int k = 0; k < r * 4; k++)
    {
        /* in 8ths of a pixel, the middle of each quarter */
        const int dy = r * 8 - (2 * k + 1);
        t[k] = r * 16 - papaya_sqrt((uint32_t)(r * r * 64 - dy * dy) * 4);
    }
    return t;
}

/* of 64, how much of column x is inside four insets */
static inline int papaya_inside(const uint16_t *in, int x)
{
    int sum = 0;
    for (int k = 0; k < 4; k++)
        sum += MIN(MAX((x + 1) * 16 - in[k], 0), 16);
    return sum;
}

/* a rectangle rounded at r, blended with what is there */
static inline void papaya_fill(const struct papaya_canvas *c, int x, int y, int w, int h,
                               int r, unsigned colour)
{
    r = MIN(r, MIN(w, h) / 2);
    const uint16_t *const insets = r > 0 ? papaya_insets(r) : NULL;
    for (int row = MAX(0, c->y0 - y); row < h && y + row < c->y1; row++)
    {
        fb_data *const line = c->pixels + (y + row) * c->stride;
        const int edge = MIN(row, h - 1 - row);
        int in = 0;
        if (edge < r)
        {
            const uint16_t *const t = insets + edge * 4;
            in = (t[0] + 15) / 16;
            for (int i = t[3] / 16; i < in; i++)
            {
                const int share = papaya_inside(t, i);
                if (x + i >= c->x0 && x + i < c->x1)
                    line[x + i] = papaya_mix(line[x + i], colour, share);
                const int right = x + w - 1 - i;
                if (right >= c->x0 && right < c->x1 && right != x + i)
                    line[right] = papaya_mix(line[right], colour, share);
            }
        }
        const int from = MAX(x + in, c->x0), to = MIN(x + w - in, c->x1);
        for (int i = from; i < to; i++)
            line[i] = colour;
    }
}

/* The radius of the scalloped disc, of 1024, at an angle of 4096 to the turn:
   twelve soft lobes, as a cookie's */
static inline int papaya_lobe(int angle)
{
    return 964 + papaya_sin(angle * 12 / 16 + 64) * 60 / 256;
}

/* the angle of (x, y), of 4096 to the turn, to a quarter of a degree */
static inline int papaya_angle(int x, int y)
{
    const int ax = abs(x), ay = abs(y);
    if (!ax && !ay)
        return 0;
    const int low = MIN(ax, ay), high = MAX(ax, ay);
    const int t = (low << 10) / high;
    int a = (t * (512 * 1024 + 178 * (1024 - t)) + (1 << 19)) >> 20;
    if (ay > ax)
        a = 1024 - a;
    if (x < 0)
        a = 2048 - a;
    return y < 0 ? 4096 - a : a;
}

/* of 64, how much of the pixel x, y from the middle in half pixels is in the
   scalloped disc of radius r in pixels */
static inline int papaya_cookie_inside(int x, int y, int r)
{
    const int32_t d = papaya_sqrt((uint32_t)(x * x + y * y) << 8); /* 32nds */
    if (d < r * 32 * 87 / 100)
        return 64;
    const int32_t edge = r * papaya_lobe(papaya_angle(x, y)) / 32;
    return MIN(MAX((edge - d) * 2 + 32, 0), 64);
}

/* what is outside the shape in a rectangle, in colour: a picture's corners */
static inline void papaya_outside(const struct papaya_canvas *c, int x, int y, int w, int h,
                                  enum papaya_shape shape, int r, unsigned colour)
{
    r = MIN(r, MIN(w, h) / 2);
    if (r <= 0)
        return;
    const uint16_t *const insets = shape == PAPAYA_ROUND ? papaya_insets(r) : NULL;
    for (int row = MAX(0, c->y0 - y); row < h && y + row < c->y1; row++)
    {
        fb_data *const line = c->pixels + (y + row) * c->stride;
        if (shape == PAPAYA_COOKIE)
        {
            const int dy = 2 * row + 1 - h;
            for (int i = 0; i < w; i++)
            {
                const int share = papaya_cookie_inside(2 * i + 1 - w, dy, r);
                if (share < 64 && x + i >= c->x0 && x + i < c->x1)
                    line[x + i] = papaya_mix(colour, line[x + i], share);
            }
            continue;
        }
        const int edge = MIN(row, h - 1 - row);
        if (edge >= r)
            continue;
        const uint16_t *const t = insets + edge * 4;
        const int in = (t[0] + 15) / 16;
        for (int i = 0; i < in; i++)
        {
            const int share = papaya_inside(t, i);
            const int left = x + i, right = x + w - 1 - i;
            if (left >= c->x0 && left < c->x1)
                line[left] = papaya_mix(colour, line[left], share);
            if (right >= c->x0 && right < c->x1 && right != left)
                line[right] = papaya_mix(colour, line[right], share);
        }
    }
}

/* A ring's part from the top clockwise to share of 256, its ends round, and
   the rest of it in the track's colour; middle cx, cy in half pixels, its
   radius to the middle of the stroke and the stroke's half in 16ths */
static inline void papaya_ring(const struct papaya_canvas *c, int cx, int cy, int r16,
                               int half16, int share, unsigned colour, unsigned track,
                               unsigned ground)
{
    const int reach = (r16 + half16) / 16 + 2;
    /* the end of the arc, in 16ths from the middle */
    const int ex = papaya_sin(share) * r16 / 256, ey = -papaya_sin(share + 64) * r16 / 256;
    for (int y = MAX(cy / 2 - reach, c->y0); y < MIN(cy / 2 + reach + 1, c->y1); y++)
    {
        fb_data *const line = c->pixels + y * c->stride;
        const int dy = (2 * y + 1 - cy) * 8;
        for (int x = MAX(cx / 2 - reach, c->x0); x < MIN(cx / 2 + reach + 1, c->x1); x++)
        {
            const int dx = (2 * x + 1 - cx) * 8;
            const int32_t d2 = dx * dx + dy * dy;
            const int32_t out = r16 + half16 + 8, low = r16 - half16 - 8;
            if (d2 > out * out || d2 < low * low)
                continue;
            const int d = papaya_sqrt(d2);
            const int on = MIN(MAX((half16 + 8 - abs(d - r16)) * 4, 0), 64);
            if (!on)
                continue;
            line[x] = papaya_mix(ground, track, on);
            int lit = 0;
            const int angle = papaya_angle(-dy, dx); /* 0 at the top, clockwise */
            if (share >= 256 || (share > 0 && angle < share * 16))
                lit = on;
            if (share > 0 && share < 256)
            {
                const int sx = dx, sy = dy + r16;
                const int px = dx - ex, py = dy - ey;
                const int32_t near = MIN(sx * sx + sy * sy, px * px + py * py);
                if (near < (half16 + 8) * (half16 + 8))
                    lit = MAX(lit, MIN(MAX((half16 + 8 - (int)papaya_sqrt(near)) * 4, 0), 64));
            }
            line[x] = papaya_mix(line[x], colour, lit);
        }
    }
}

/* A wave from x to x + w about the row cy: its height each way and half its
   stroke in 16ths of a pixel, a turn of it length pixels wide */
static inline void papaya_wave(const struct papaya_canvas *c, int x, int w, int cy,
                               int high16, int half16, int length, int phase,
                               unsigned colour)
{
    for (int i = MAX(0, c->x0 - x); i < w && x + i < c->x1; i++)
    {
        const int a = i * 256 / length + phase;
        const int mid = cy * 16 + 8 + papaya_sin(a) * high16 / 256;
        /* thicker up and down where it is steep, as a stroke is */
        const int slope = papaya_sin(a + 64) * high16 / 41 / length; /* of 1/256 * 6.28 */
        int half = half16 + half16 * slope / 256 * slope / 512;
        /* round ends */
        const int end = MIN(i, w - 1 - i) * 16 + 8;
        if (end < half16)
            half = half * (int)papaya_sqrt((uint32_t)(half16 * half16
                              - (half16 - end) * (half16 - end)) * 256) / (half16 * 16);
        for (int y = MAX((mid - half) / 16, c->y0); y <= (mid + half) / 16 && y < c->y1; y++)
        {
            const int top = MAX(mid - half, y * 16), foot = MIN(mid + half, y * 16 + 16);
            fb_data *const p = c->pixels + y * c->stride + x + i;
            if (foot > top)
                *p = papaya_mix(*p, colour, (foot - top) * 4);
        }
    }
}

#endif /* _PAPAYA_SHAPES_H_ */
