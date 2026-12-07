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

/* Classic's charging, USB and low-battery screens in the iPod classic's
   form, our own art (the mockups of charge-classic, round 3): a slate
   ground under a dark bar of the status bar's height, a glass battery
   between chrome caps with its reflection, an amber warning triangle, an
   orange disc with a dock connector. The same in light and dark Classic, as
   stock's are dark. Classic (7G)'s are these, with a stock iPod classic's
   sync arrows on the disc while the computer moves data, and its bar on
   the eject's, the car's and Updating Library's screens. Updating Library
   has those arrows on its disc, turning as its work goes on, in Classic
   and Classic (5G) too, and Classic's has that bar.

   All of it is drawn here into the frame buffer from classic_charge_art.h
   (themes/tools/make_classic_charge.py) but the bolt and the plug, its only
   masks: nothing is allocated, as these screens show while music plays,
   and the art reads nothing from the disk. Their text may read a glyph
   missing from a font's cache, but for the USB session, whose callers read
   each one in before the computer takes the disk, and Connect to Power,
   which reads none. A reflection reads back the rows just drawn. The
   triangle's, the "!"'s and the disc's edges are anti-aliased by their
   distance from a pixel's middle, the caps' and the terminal's corners by
   sampled tables. */

#include "config.h"

#ifdef USB_IPOD_IDENTITY
#include <stdbool.h>
#include <limits.h>
#include "system.h"
#include "lcd.h"
#include "font.h"
#include "lang.h"
#include "language.h"
#include "settings.h"
#include "viewport.h"
#include "ui_theme.h"
#include "usb_screen.h"
#include "classic_power.h"
#include "classic_charge_art.h"
#include "fixedpoint.h"

extern void lcd_alpha_bitmap_part(const unsigned char *src, int src_x,
                                  int src_y, int stride, int x, int y,
                                  int width, int height);

/* a colour in sixteenths of its 8-bit levels, 0..4080 */
struct col { int r, g, b; };

static const struct col WHITE = { 4080, 4080, 4080 };
static const struct col BLACK = { 0, 0, 0 };

static struct col rgb(unsigned long v)
{
    return (struct col){ (int)((v >> 16) & 0xff) * 16, (int)((v >> 8) & 0xff) * 16,
                         (int)(v & 0xff) * 16 };
}

static inline int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static inline int iabs(int v)
{
    return v < 0 ? -v : v;
}

/* t of 4096 of the way from a to b */
static struct col mix(struct col a, struct col b, int t)
{
    t = clamp(t, 0, 4096);
    return (struct col){ (a.r * (4096 - t) + b.r * t + 2048) >> 12,
                         (a.g * (4096 - t) + b.g * t + 2048) >> 12,
                         (a.b * (4096 - t) + b.b * t + 2048) >> 12 };
}

/* c darkened to k of 256 */
static struct col darker(struct col c, int k)
{
    return (struct col){ (c.r * k + 128) >> 8, (c.g * k + 128) >> 8, (c.b * k + 128) >> 8 };
}

/* the colour at p of 4096 down a table of stops, linear between them */
static struct col stop_at(const struct cc_stop *s, int n, int p)
{
    const int x = clamp(p, 0, 4096) * 255; /* of 255 * 4096 */
    if (x <= s[0].p * 4096)
        return (struct col){ s[0].r * 16, s[0].g * 16, s[0].b * 16 };
    for (int i = 1; i < n; i++)
    {
        if (x <= s[i].p * 4096)
        {
            const struct col a = { s[i - 1].r * 16, s[i - 1].g * 16, s[i - 1].b * 16 };
            const struct col b = { s[i].r * 16, s[i].g * 16, s[i].b * 16 };
            return mix(a, b, (x - s[i - 1].p * 4096) / (s[i].p - s[i - 1].p));
        }
    }
    return (struct col){ s[n - 1].r * 16, s[n - 1].g * 16, s[n - 1].b * 16 };
}
#define STOP(table, p) stop_at(table, ARRAYLEN(table), p)

/* x of 4096 to one of cc_pow's powers, of 4096 */
static int power(int which, int x)
{
    const unsigned short *t = cc_pow[which];
    x = clamp(x, 0, 4096);
    const int i = x >> 8;
    if (i >= 16)
        return t[16];
    return t[i] + (((t[i + 1] - t[i]) * (x & 255) + 128) >> 8);
}

static unsigned int isqrt(unsigned int v)
{
    unsigned int r = 0, bit = 1u << 30;
    while (bit > v)
        bit >>= 2;
    while (bit)
    {
        if (v >= r + bit)
        {
            v -= r + bit;
            r = (r >> 1) + bit;
        }
        else
            r >>= 1;
        bit >>= 2;
    }
    return r;
}

/* the screen's colour nearest */
static fb_data near565(struct col c)
{
    return FB_RGBPACK_LCD(clamp((c.r * 31 + 2040) / 4080, 0, 31),
                          clamp((c.g * 63 + 2040) / 4080, 0, 63),
                          clamp((c.b * 31 + 2040) / 4080, 0, 31));
}

/* or by a 4x4 ordered dither, a slow gradient without bands */
static const unsigned char bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6,
                                         3, 11, 1, 9, 15, 7, 13, 5 };

static fb_data dither565(struct col c, int x, int y)
{
    const int d = (2 * bayer[((y & 3) << 2) | (x & 3)] + 1) * 4080;
    return FB_RGBPACK_LCD(clamp((c.r * 992 + d) / 130560, 0, 31),
                          clamp((c.g * 2016 + d) / 130560, 0, 63),
                          clamp((c.b * 992 + d) / 130560, 0, 31));
}

static struct col pixel(int x, int y)
{
    const fb_data p = *FBADDR(x, y);
    return (struct col){ FB_UNPACK_RED(p) * 16, FB_UNPACK_GREEN(p) * 16,
                         FB_UNPACK_BLUE(p) * 16 };
}

/* c over the pixel, a of 4096 of it */
static void blend(int x, int y, struct col c, int a)
{
    if (a <= 0 || x < 0 || y < 0 || x >= LCD_WIDTH || y >= LCD_HEIGHT)
        return;
    *FBADDR(x, y) = near565(a >= 4096 ? c : mix(pixel(x, y), c, a));
}

static void fill(int x, int y, int w, int h, struct col c)
{
    const fb_data v = near565(c);
    for (int r = y; r < y + h; r++)
    {
        fb_data *p = FBADDR(x, r);
        for (int i = 0; i < w; i++)
            p[i] = v;
    }
}

/* ---------------------------------------------------------------- frame */

/* The slate ground of the rectangle, under a bar of top rows or none: the
   middle column's colour, the sides darker toward the top, by up to 25
   levels there and 3 at the foot, the more the nearer the edge; dithered */
static void ground(int top, int x0, int y0, int w, int h)
{
    /* 1 - (1 - d^2)^1.5 of 4096, d a column's distance from the middle */
    short side[LCD_WIDTH / 2];
    const int half = LCD_WIDTH - 1; /* the distance's unit, in half columns */
    for (int i = 0; i < LCD_WIDTH / 2; i++)
    {
        const int a = 2 * i + 1;
        side[i] = 4096 - power(CC_POW_1_5, 4096 - a * a * 4096 / (half * half));
    }
    for (int y = y0; y < y0 + h; y++)
    {
        const int v = (y - top) * 4096 / (LCD_HEIGHT - 1 - top);
        const struct col mid = STOP(cc_ground, v);
        const int levels = 16 * CC_GROUND_SIDE_FOOT
            + ((16 * (CC_GROUND_SIDE_TOP - CC_GROUND_SIDE_FOOT)
                * power(CC_POW_1_6, 4096 - v) + 2048) >> 12);
        fb_data *p = FBADDR(x0, y);
        for (int x = x0; x < x0 + w; x++)
        {
            const int k = (levels * side[(iabs(2 * x - half) - 1) >> 1] + 2048) >> 12;
            const struct col c = { mid.r - ((k * 243 + 128) >> 8), mid.g - k,
                                   mid.b - ((k * 269 + 128) >> 8) };
            *p++ = dither565(c, x, y);
        }
    }
}

/* the bar's rows across the columns given: a light top row, a gradient
   down to a dark foot row */
static void bar(int x0, int w)
{
    for (int y = 0; y < CC_BAR_H; y++)
    {
        const struct col c = y == 0 ? rgb(CC_BAR_TOP)
            : y == CC_BAR_H - 1 ? rgb(CC_BAR_FOOT)
            : mix(rgb(CC_BAR_FROM), rgb(CC_BAR_TO), (y - 1) * 4096 / MAX(1, CC_BAR_H - 3));
        fill(x0, y, w, 1, c);
    }
}

/* at x, y as given in every language: the whole screen's viewport is
   aligned right in Arabic and Hebrew, which would mirror x, and the art
   isn't mirrored */
static void text(const char *s, int font, int x, int y, unsigned long ink)
{
    struct viewport *vp = lcd_current_viewport;
    const unsigned int flags = vp->flags;
    vp->flags &= ~VP_FLAG_ALIGNMENT_MASK;
    lcd_setfont(font);
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(LCD_RGBPACK((ink >> 16) & 0xff, (ink >> 8) & 0xff, ink & 0xff));
    lcd_putsxy(x, y, (const unsigned char *)s);
    lcd_set_drawmode(DRMODE_SOLID);
    vp->flags = flags;
}

/* about the screen's middle, as the mockups placed it */
static void text_centred(const char *s, int font, int y, unsigned long ink)
{
    int width;
    font_getstringsize(s, &width, NULL, font);
    text(s, font, LCD_WIDTH / 2 - width / 2, y, ink);
}

/* a reflection's row: the source row's pixels from x0 to x1 over the
   destination row's, a of 4096 of them */
static void mirror_row(int src, int dst, int x0, int x1, int a)
{
    if (dst >= LCD_HEIGHT)
        return;
    for (int x = MAX(0, x0); x <= MIN(LCD_WIDTH - 1, x1); x++)
        *FBADDR(x, dst) = dither565(mix(pixel(x, dst), pixel(x, src), a), x, dst);
}

/* the strength of a reflection's row k of rows: from a0 of 4096 to none */
static int fade(int a0, int k, int rows)
{
    return (a0 * power(CC_POW_1_25, 4096 - (2 * k + 1) * 2048 / rows) + 2048) >> 12;
}

/* -------------------------------------------------------------- battery */

enum sign { SIGN_NONE, SIGN_BOLT, SIGN_PLUG };

#define GLASS_X0 (CC_BX + CC_CAP)            /* the glass seen between the caps */
#define GLASS_X1 (CC_BX + CC_BW - CC_CAP - 1)
#define TERM_Y   (CC_BY + (CC_BH - CC_TH) / 2)
#define REFL_END (CC_BY + CC_BH + CC_REFL_GAP + CC_REFL_ROWS) /* the row under it */

/* the first column past the fill, of 3 columns at least; a full one green
   under the caps too, an empty one grey */
static int fill_end(int level, bool low)
{
    const int room = GLASS_X1 - GLASS_X0 + 1;
    int end = GLASS_X0 + (low ? CC_SLIVER
                          : level > 0 ? MAX(3, (MIN(level, 100) * room + 50) / 100) : 0);
    end = MIN(end, GLASS_X1 + 1);
    if (end == GLASS_X1 + 1)
        return CC_BX + CC_BW;
    if (end == GLASS_X0)
        return CC_BX;
    return end;
}

int classic_charge_fill(int level)
{
    return fill_end(level, false);
}

/* coverage, of 64, of pixel lx, ly of a w x h box, its corners rounded by
   the table's radius r; its left ones square where left is false */
static int rounded(int lx, int ly, int w, int h, int r, const unsigned char *corner, bool left)
{
    int cx, cy;
    if (lx < r && left)
        cx = lx;
    else if (lx >= w - r)
        cx = w - 1 - lx;
    else
        return 64;
    if (ly < r)
        cy = ly;
    else if (ly >= h - r)
        cy = h - 1 - ly;
    else
        return 64;
    return corner[cy * r + cx];
}

/* The battery: the glass a row at a time, green or the red sliver to end
   with a lit edge and its shadow, then grey; chrome caps, their columns
   shaded and corners rounded, and the terminal; its reflection, then the
   sign, which isn't reflected */
static void battery(int end, bool red, enum sign sign)
{
    const int X = CC_BX, Y = CC_BY, BW = CC_BW, BH = CC_BH;
    const bool edge = GLASS_X0 < end && end <= GLASS_X1;
    for (int i = 0; i < BH; i++)
    {
        const int p = i * 4096 / (BH - 1);
        const struct col g = red ? STOP(cc_red_glass, p) : STOP(cc_green, p);
        const struct col e = STOP(cc_grey, p);
        fb_data *row = FBADDR(0, Y + i);
        for (int x = X + 2; x < X + BW - 2; x++)
        {
            struct col c = x < end ? g : e;
            if (edge && x == end - 1)
                c = mix(c, WHITE, 901);    /* 0.22 toward white */
            else if (edge && x == end)
                c = darker(c, 189);        /* 0.74 */
            row[x] = near565(c);
        }
    }
    const int cy0 = Y + 1, ch = BH - 2;
    for (int i = 0; i < ch; i++)
    {
        const struct col c = STOP(cc_chrome, i * 4096 / (ch - 1));
        for (int k = 0; k < CC_CAP; k++)
        {
            /* the left cap's column k and the right's mirrored */
            const int a = rounded(k, i, CC_CAP, ch, CC_CAP_R, cc_cap_corner, true) << 6;
            const struct col s = darker(c, cc_cap_shade[k]);
            blend(X + k, cy0 + i, s, a);
            blend(X + BW - 1 - k, cy0 + i, s, a);
        }
    }
    for (int i = 0; i < CC_TH; i++)
    {
        const struct col c = STOP(cc_chrome, i * 4096 / (CC_TH - 1));
        for (int k = 0; k < CC_TW; k++)
            blend(X + BW + k, TERM_Y + i, darker(c, cc_term_shade[k]),
                  rounded(k, i, CC_TW, CC_TH, CC_TERM_R, cc_term_corner, false) << 6);
    }
    const int foot = Y + BH - 1;
    for (int k = 0; k < CC_REFL_ROWS; k++)
    {
        const int src = foot - k;
        const bool term = src >= TERM_Y && src < TERM_Y + CC_TH;
        mirror_row(src, foot + 1 + CC_REFL_GAP + k, X, X + BW - 1 + (term ? CC_TW : 0),
                   fade(CC_REFL_A, k, CC_REFL_ROWS));
    }
    if (sign == SIGN_NONE)
        return;
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(LCD_BLACK);
    if (sign == SIGN_BOLT)
        lcd_alpha_bitmap_part(cc_bolt_alpha, 0, 0, CC_BOLT_W, CC_BOLT_X, CC_BOLT_Y,
                              CC_BOLT_W, CC_BOLT_H);
    else
        lcd_alpha_bitmap_part(cc_plug_alpha, 0, 0, CC_PLUG_W, CC_PLUG_X, CC_PLUG_Y,
                              CC_PLUG_W, CC_PLUG_H);
    lcd_set_drawmode(DRMODE_SOLID);
}

/* -------------------------------------------------------------- warning */

/* The distance, in 64ths of a pixel, from a point's to a triangle grown
   by r, negative inside: t its corners (Q6) each with its edge's outward
   normal (of 16384) to the next */
static int tri_distance(const int *t, int r, int px, int py)
{
    int d[3];
    bool out = false;
    for (int i = 0; i < 3; i++)
    {
        const int *e = t + 4 * i;
        d[i] = (e[2] * (px - e[0]) + e[3] * (py - e[1])) / 16384;
        out |= d[i] > 0;
    }
    if (!out)
        return MAX(MAX(d[0], d[1]), d[2]) - r;
    int best = INT_MAX;
    for (int i = 0; i < 3; i++)
    {
        const int *e = t + 4 * i, *f = t + 4 * ((i + 1) % 3);
        const int ex = f[0] - e[0], ey = f[1] - e[1], wx = px - e[0], wy = py - e[1];
        const int along = ex * wx + ey * wy;
        int dist;
        if (along <= 0)
            dist = isqrt(wx * wx + wy * wy);
        else if (along >= ex * ex + ey * ey)
            dist = isqrt((px - f[0]) * (px - f[0]) + (py - f[1]) * (py - f[1]));
        else
            dist = iabs(d[i]);
        best = MIN(best, dist);
    }
    return best - r;
}

/* the "!": a bar narrowing down with round ends, and a dot */
static int mark_distance(int px, int py)
{
    const int dx = iabs(px - CC_TRI_CX), bar_top = CC_MARK_TOP - CC_MARK_WT / 2;
    int s;
    if (py < CC_MARK_TOP)
        s = (int)isqrt(dx * dx + (py - CC_MARK_TOP) * (py - CC_MARK_TOP)) - CC_MARK_WT / 2;
    else if (py > CC_MARK_FOOT)
        s = (int)isqrt(dx * dx + (py - CC_MARK_FOOT) * (py - CC_MARK_FOOT)) - CC_MARK_WB / 2;
    else
    {
        const int f = (py - bar_top) * 4096 / (CC_MARK_FOOT - bar_top);
        s = dx - (CC_MARK_WT * 4096 + (CC_MARK_WB - CC_MARK_WT) * f) / 8192;
    }
    const int dy = py - CC_MARK_DOT_Y;
    return MIN(s, (int)isqrt(dx * dx + dy * dy) - CC_MARK_DOT_R);
}

/* a pixel's coverage, of 64, by what is d (Q6) from its middle */
static inline int covered(int d)
{
    return clamp(32 - d, 0, 64);
}

/* The amber warning triangle in front of the battery's left end: a dark
   outline round it, a pale gloss over its upper left, golden yellow under
   it to a dark gold base, a light bevel down its left side, a white "!"
   over a golden-brown halo; then its reflection, ending before the row
   limit */
static void warning(int limit)
{
    const int x0 = (CC_TRI_CX - CC_TRI_W / 2) / 64 - 3, x1 = (CC_TRI_CX + CC_TRI_W / 2) / 64 + 3;
    const int y0 = CC_TRI_APEX / 64 - 2, y1 = CC_TRI_BASE + 2;
    const int foot = CC_TRI_BASE + 1; /* the reflection's first source row */
    const int rows = MAX(0, MIN(CC_TRI_REFL_ROWS, limit - (foot + 1)));
    short left[CC_TRI_REFL_ROWS], right[CC_TRI_REFL_ROWS];
    const struct col outline = rgb(CC_TRI_OUTLINE), bevel = rgb(CC_TRI_BEVEL);
    for (int i = 0; i < CC_TRI_REFL_ROWS; i++)
        left[i] = right[i] = -1;
    for (int y = y0; y <= y1; y++)
    {
        const int py = y * 64 + 32;
        const int p = (py - CC_TRI_TOP) * 4096 / CC_TRI_HEIGHT;
        const struct col gloss = STOP(cc_tri_gloss, p), body = STOP(cc_tri_body, p);
        const int k = foot - y; /* this row's in the reflection */
        for (int x = x0; x <= x1; x++)
        {
            const int px = x * 64 + 32;
            const int ao = covered(tri_distance(cc_tri_outer, CC_TRI_OUTER_R, px, py));
            if (!ao)
                continue;
            if (k >= 0 && k < CC_TRI_REFL_ROWS)
            {
                if (left[k] < 0)
                    left[k] = x;
                right[k] = x;
            }
            blend(x, y, outline, ao * 48); /* 0.75 */
            const int a = covered(tri_distance(cc_tri_inner, CC_TRI_INNER_R, px, py));
            if (!a)
                continue;
            /* the gloss over the line from the left side at 0.66 of the
               height to the right side at 0.33 */
            struct col c = (py - CC_GLOSS_Y0) * (CC_GLOSS_X1 - CC_GLOSS_X0)
                           < (CC_GLOSS_Y1 - CC_GLOSS_Y0) * (px - CC_GLOSS_X0) ? gloss : body;
            /* within 1.6 px of the sharp outline's left side, under its
               top 0.15 */
            if (p > 614 && ((px - CC_TRI_CX) * 2 * CC_TRI_H + (py - CC_TRI_APEX) * CC_TRI_W) * 10
                           < 1024 * 2 * CC_TRI_H)
                c = mix(c, bevel, 2253); /* 0.55 */
            blend(x, y, c, a << 6);
        }
    }
    const struct col halo = rgb(CC_MARK_HALO);
    const int mx0 = (CC_TRI_CX - CC_MARK_WT) / 64 - 3, mx1 = (CC_TRI_CX + CC_MARK_WT) / 64 + 3;
    for (int y = (CC_MARK_TOP - CC_MARK_WT) / 64 - 3;
         y <= (CC_MARK_DOT_Y + CC_MARK_DOT_R) / 64 + 3; y++)
    {
        for (int x = mx0; x <= mx1; x++)
        {
            const int s = mark_distance(x * 64 + 32, y * 64 + 32);
            blend(x, y, halo, covered(s - 64) * 24); /* grown by 1 px, 0.38 */
            blend(x, y, WHITE, covered(s) << 6);
        }
    }
    /* shortened, it fades out over its own rows */
    for (int k = 0; k < rows; k++)
    {
        if (left[k] >= 0)
            mirror_row(foot - k, foot + 1 + k, left[k], right[k],
                       fade(CC_TRI_REFL_A, k, rows));
    }
}

/* ------------------------------------------------------------ USB parts */

/* the disc's colour at p of 4096 down it: the gloss, eased into the
   orange over 0.21..0.27 */
static struct col disc_colour(int p)
{
    const int lo = 860, hi = 1106;
    if (p < lo)
        return STOP(cc_disc_gloss, p);
    if (p > hi)
        return STOP(cc_orange, p);
    return mix(STOP(cc_disc_gloss, p), STOP(cc_orange, p), (p - lo) * 4096 / (hi - lo));
}

/* row y's of the disc whose middle is at row middle */
static struct col disc_at(int middle, int y)
{
    return disc_colour((y * 64 + 32 - (middle - CC_DISC_R) * 64) * 4096
                       / (2 * CC_DISC_R * 64));
}

/* The orange disc, its middle at mx, my: a soft shadow a little low, a thin
   dark line round it, a colour a row, a light ring at its edge and a rim
   light round its lower half */
static void disc(int mx, int my)
{
    const int cx = mx * 64, cy = my * 64, r = CC_DISC_R * 64;
    const int x0 = mx - CC_DISC_R - 9, x1 = mx + CC_DISC_R + 9;
    const int y0 = my - CC_DISC_R - 4, y1 = my + CC_DISC_R + 10;
    const struct col edge = rgb(CC_DISC_EDGE), ring = rgb(CC_RING_LIGHT), rim = rgb(CC_RIM_LIGHT);
    for (int y = y0; y <= y1; y++)
    {
        for (int x = x0; x <= x1; x++)
        {
            const int dx = x * 64 + 32 - cx, dy = y * 64 + 32 - cy - CC_DISC_DROP;
            const int d = isqrt(dx * dx + dy * dy);
            if (d <= r - 128 || d >= r + CC_DISC_SPREAD)
                continue;
            const int f = 4096 - (d - r + 64) * 4096 / (CC_DISC_SPREAD + 64);
            blend(x, y, BLACK, (1393 * power(CC_POW_1_6, f) + 2048) >> 12); /* 0.34 */
        }
    }
    for (int y = y0; y <= y1; y++)
    {
        const int dy = y * 64 + 32 - cy;
        const struct col row = disc_at(my, y);
        const int low = dy * 4096 / r; /* 0 at the middle, 4096 at the foot */
        for (int x = x0; x <= x1; x++)
        {
            const int dx = x * 64 + 32 - cx;
            const int d = isqrt(dx * dx + dy * dy);
            /* the line: 1 px outside the edge */
            blend(x, y, edge, (covered(MAX(r - d, d - r - 64)) * 1843) >> 6); /* 0.45 */
            const int a = covered(d - r);
            if (!a)
                continue;
            struct col c = mix(row, ring, (2458 * power(CC_POW_1_2,
                                   4096 - (r - d) * 4096 / CC_DISC_RING) + 2048) >> 12);
            if (low > 0)
                c = mix(c, rim, (int)((2540LL * power(CC_POW_1_5, 4096 - (r - d) * 4096 / CC_DISC_RIM)
                                       * MIN(4096, low * 13 / 10)) >> 24));
            blend(x, y, c, a << 6);
        }
    }
}

static void conn_fill(int x, int y, int w, int h)
{
    fill(x, y, w, h, rgb(CC_CONN_INK));
}

/* The 30-pin dock connector seen from above, in black on the disc: its tip
   with a lit top edge and its sides drawn in, the head with its slot, the
   collar, and the cable or, once it may be unplugged, an arrow down */
static void connector(bool arrow)
{
    const struct col ink = rgb(CC_CONN_INK);
    conn_fill(CC_TIP_X, CC_TIP_Y, CC_TIP_W, CC_TIP_H);
    for (int x = CC_TIP_X + 1; x < CC_TIP_X + CC_TIP_W - 1; x++)
        blend(x, CC_TIP_Y - 1, mix(disc_at(CC_DISC_CY, CC_TIP_Y - 1), WHITE, 2253), 3277); /* .55, .8 */
    for (int y = CC_TIP_Y + 1; y < CC_TIP_Y + CC_TIP_H; y++)
    {
        const fb_data side = near565(mix(ink, disc_at(CC_DISC_CY, y), 1638)); /* 0.40 */
        *FBADDR(CC_TIP_X + CC_TIP_SIDE, y) = side;
        *FBADDR(CC_TIP_X + CC_TIP_W - 1 - CC_TIP_SIDE, y) = side;
    }
    conn_fill(CC_HEAD_X, CC_HEAD_Y, CC_HEAD_W, CC_HEAD_H);
    /* the slot: an outline without corners in the disc's colour half
       through, a line in its middle */
    const struct col line = mix(disc_at(CC_DISC_CY, CC_SLOT_Y + CC_SLOT_H / 2), ink, 1434); /* 0.35 */
    fill(CC_SLOT_X + 1, CC_SLOT_Y, CC_SLOT_W - 2, 1, line);
    fill(CC_SLOT_X + 1, CC_SLOT_Y + CC_SLOT_H - 1, CC_SLOT_W - 2, 1, line);
    fill(CC_SLOT_X, CC_SLOT_Y + 1, 1, CC_SLOT_H - 2, line);
    fill(CC_SLOT_X + CC_SLOT_W - 1, CC_SLOT_Y + 1, 1, CC_SLOT_H - 2, line);
    fill(CC_DISC_CX - CC_SLOT_MID_W / 2, CC_SLOT_Y + CC_SLOT_H / 2, CC_SLOT_MID_W, 1,
         mix(line, ink, 1229)); /* 0.3 */
    conn_fill(CC_COLLAR_X, CC_COLLAR_Y, CC_COLLAR_W, CC_COLLAR_H);
    if (!arrow)
    {
        conn_fill(CC_CABLE_X, CC_CABLE_Y, CC_CABLE_W, CC_CABLE_H);
        return;
    }
    conn_fill(CC_SHAFT_X, CC_SHAFT_Y, CC_SHAFT_W, CC_SHAFT_H);
    /* the arrow's head, 4x4 samples a pixel: its axis the middle of the
       connector's column */
    const int axis = CC_DISC_CX * 64 + 32, h6 = CC_ARROW_H * 64;
    for (int y = CC_ARROW_Y; y < CC_ARROW_Y + CC_ARROW_H; y++)
    {
        for (int x = (axis - CC_ARROW_W / 2) / 64 - 1; x <= (axis + CC_ARROW_W / 2) / 64 + 1; x++)
        {
            int n = 0;
            for (int sy = 0; sy < 4; sy++)
            {
                const int t = y * 64 + sy * 16 + 8 - CC_ARROW_Y * 64;
                for (int sx = 0; sx < 4; sx++)
                    n += iabs(x * 64 + sx * 16 + 8 - axis) * 2 * h6 <= CC_ARROW_W * (h6 - t);
            }
            blend(x, y, ink, n << 8);
        }
    }
}

/* Classic (7G)'s sync arrows, a stock iPod classic's, measured on its user
   guide's picture and the owner's video of one (2849): two arcs of a ring,
   each with its tail cut square and a right-angled head, the one the other
   turned half round, flat in the connector's black, turned clockwise by
   CLASSIC_SYNC_STEPS steps a half turn. On the Video, as the guide's disc
   of 47.5 px: the ring 20 to 28.3 px from the middle; the upper arrow's
   tail cut 2.2 px over the middle's row; its head's corner 27.5 px right
   and 5.2 px up, its legs along the row and the column, its base along a
   line 1.68 px from the middle, its normal (0.653, 0.757). In Q6, scaled
   to the disc's radius on the photo */
#define SYNC_PX(hundredths) ((hundredths) * 64 * CC_DISC_R / 4700)
#define SYNC_R_IN   SYNC_PX(2000)
#define SYNC_R_OUT  SYNC_PX(2830)
#define SYNC_TAIL   SYNC_PX(220)
#define SYNC_HEAD_U SYNC_PX(2750)
#define SYNC_HEAD_V SYNC_PX(-520)
#define SYNC_BASE   SYNC_PX(168)
#define SYNC_NU     2675 /* Q12 */
#define SYNC_NV     3101
/* the columns and rows from the middle that the arrows, and the dock
   connector, keep within, and the anti-aliasing's pixel */
#define SYNC_REACH  ((37 * CC_DISC_R + 46) / 47)

/* how far a point, Q6 from the middle in the arrows' own turn, is from the
   upper arrow (Q6, negative inside): its body a pixel past its head's base,
   which the head meets there without a seam */
static int sync_arrow_distance(int u, int v)
{
    const int rho = isqrt(u * u + v * v);
    const int across = (SYNC_NU * u + SYNC_NV * v) / 4096 - SYNC_BASE;
    const int body = MAX(MAX(SYNC_R_IN - rho, rho - SYNC_R_OUT),
                         MAX(v + SYNC_TAIL, across - 64));
    const int head = MAX(MAX(u - SYNC_HEAD_U, v - SYNC_HEAD_V), -across);
    return MIN(body, head);
}

/* both arrows turned clockwise to the step, over the middle of the disc
   whose middle is at mx, my */
static void sync_arrows(int mx, int my, int step)
{
    const int deg = step * 180 / CLASSIC_SYNC_STEPS;
    const long c = fp14_cos(deg), s = fp14_sin(deg);
    const struct col ink = rgb(CC_CONN_INK);
    for (int y = my - SYNC_REACH; y < my + SYNC_REACH; y++)
    {
        const int dy = y * 64 + 32 - my * 64;
        for (int x = mx - SYNC_REACH; x < mx + SYNC_REACH; x++)
        {
            const int dx = x * 64 + 32 - mx * 64;
            const int u = (int)((dx * c + dy * s) >> 14), v = (int)((dy * c - dx * s) >> 14);
            const int d = MIN(sync_arrow_distance(u, v), sync_arrow_distance(-u, -v));
            blend(x, y, ink, covered(d) << 6);
        }
    }
}

/* The middle of the disc whose middle is at mx, my, as disc() draws it,
   each row its colour, the ring and rim lights far from there: within
   SYNC_REACH of the middle, what the connector and the arrows draw over */
static void disc_middle(int mx, int my)
{
    const int r = SYNC_REACH * 64;
    for (int y = my - SYNC_REACH; y < my + SYNC_REACH; y++)
    {
        const int dy = y * 64 + 32 - my * 64;
        const int half = ((int)isqrt(r * r - dy * dy) + 32) / 64;
        fill(mx - half, y, 2 * half, 1, disc_at(my, y));
    }
}

/* the middle of the disc of the screen drawn last, which
   classic_usb_disc_redraw() draws again: the USB screens', or the car's
   and Updating Library's, which may be raised or Classic (5G)'s */
static int disc_mx = CC_DISC_CX, disc_my = CC_DISC_CY;

bool classic7g_power(void)
{
#ifdef UI_THEME_HAS_CLASSIC_7G
    return global_settings.ui_theme == UI_THEME_CLASSIC_7G;
#else
    return false;
#endif
}

/* the bar's light battery: its outline, its terminal, the level */
int classic_usb_icon_left(void)
{
    return CC_ICON_X;
}

int classic_usb_icon_fill(int level)
{
    return MAX(1, ((CC_ICON_W - 4) * clamp(level, 0, 100) + 50) / 100);
}

static void icon(int level)
{
    const struct col line = rgb(CC_ICON_LINE);
    fill(CC_ICON_X, CC_ICON_Y, CC_ICON_W, 1, line);
    fill(CC_ICON_X, CC_ICON_Y + CC_ICON_H - 1, CC_ICON_W, 1, line);
    fill(CC_ICON_X, CC_ICON_Y, 1, CC_ICON_H, line);
    fill(CC_ICON_X + CC_ICON_W - 1, CC_ICON_Y, 1, CC_ICON_H, line);
    fill(CC_ICON_X + CC_ICON_W, CC_ICON_Y + (CC_ICON_H - CC_ICON_TH) / 2, CC_ICON_TW,
         CC_ICON_TH, line);
    fill(CC_ICON_X + 2, CC_ICON_Y + 2, classic_usb_icon_fill(level), CC_ICON_H - 4,
         rgb(CC_ICON_FILL));
}

/* ------------------------------------------------------------- screens */

void classic_charge_draw(const char *title, int title_font, bool charging, int level,
                         bool low, const char *words, int words_font)
{
    cpu_boost(true);
    ground(CC_BAR_H, 0, CC_BAR_H, LCD_WIDTH, LCD_HEIGHT - CC_BAR_H);
    bar(0, LCD_WIDTH);
    text_centred(title, title_font, CC_TITLE_Y, CC_TITLE_INK);
    const int words_top = words ? CC_WORDS_MID - font_get(words_font)->height / 2 : LCD_HEIGHT;
    if (low)
    {
        battery(fill_end(0, true), true, SIGN_NONE);
        warning(words_top);
    }
    else if (charging)
        battery(fill_end(level, false), false, SIGN_BOLT);
    else
        battery(fill_end(100, false), false, SIGN_PLUG);
    if (words)
        text_centred(words, words_font, words_top, CC_WORDS_INK);
    cpu_boost(false);
}

void classic_charge_redraw(int level)
{
    ground(CC_BAR_H, CC_BX, CC_BY, CC_BW + CC_TW, REFL_END - CC_BY);
    battery(fill_end(level, false), false, SIGN_BOLT);
    lcd_update_rect(CC_BX, CC_BY, CC_BW + CC_TW, REFL_END - CC_BY);
}

void classic_usb_draw(const char *name, int name_font, int name_x, int level, bool ejected,
                      int arrows, const char *head, int head_font, const char *sub,
                      int sub_font)
{
    cpu_boost(true);
    ground(CC_BAR_H, 0, CC_BAR_H, LCD_WIDTH, LCD_HEIGHT - CC_BAR_H);
    bar(0, LCD_WIDTH);
    text(name, name_font, name_x, CC_TITLE_Y, CC_TITLE_INK);
    icon(level);
    disc_mx = CC_DISC_CX;
    disc_my = CC_DISC_CY;
    disc(CC_DISC_CX, CC_DISC_CY);
    if (arrows >= 0)
        sync_arrows(CC_DISC_CX, CC_DISC_CY, arrows);
    else
        connector(ejected);
    text_centred(head, head_font, CC_HEAD_TOP, CC_WORDS_INK);
    if (sub)
        text_centred(sub, sub_font, CC_SUB_TOP, CC_SUB_INK);
    cpu_boost(false);
}

void classic_usb_disc_redraw(int arrows)
{
    disc_middle(disc_mx, disc_my);
    if (arrows >= 0)
        sync_arrows(disc_mx, disc_my, arrows);
    else
        connector(false);
    lcd_update_rect(disc_mx - SYNC_REACH, disc_my - SYNC_REACH, 2 * SYNC_REACH,
                    2 * SYNC_REACH);
}

void classic_usb_icon_redraw(int level)
{
    bar(CC_ICON_X, CC_ICON_W + CC_ICON_TW);
    icon(level);
    lcd_update_rect(CC_ICON_X, 0, CC_ICON_W + CC_ICON_TW, CC_BAR_H);
}

/* -------------------------------------------------------------- the car */

/* The car's screens (usb_screen.c's car_screen_show()): Classic's, its USB
   screen with the car on the disc and a bar under the words; Classic
   (5G)'s on its USB screen's title bar and white ground
   (classic5g_power.c's classic5g_car_frame()), the battery at its level in
   that bar, the same disc and car, Now Playing's bar. The car's masks and
   Classic (5G)'s numbers are themes/tools/make_car_signs.py's.
   Updating Library's screens (usb_screen.c's library_screen_show()) are
   the same with Classic (7G)'s sync arrows on the disc, turning as the
   work goes on (owner, 2026-12-05: a stock iPod's two arrows), and, under
   the bar, the count of a step that counts covers, its room kept on every
   step */
#include "car_signs.h"
#if CLASSIC_CAR_DISC_R != CC_DISC_R
#error "car_signs.h's car is for another disc: make_car_signs.py anew"
#endif
#include "library_signs.h"
#if CLASSIC_FULL_DISC_R != CC_DISC_R
#error "library_signs.h's sign is for another disc: make_library_signs.py anew"
#endif

/* a mask's pixels over the screen at x0, y0 in c, each by its alpha; lit,
   each pixel's own colour lightened instead, as the connector's tip */
static void mask_over(const unsigned char *m, int w, int h, int x0, int y0,
                      struct col c, bool lit)
{
    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            const int i = y * w + x, px = x0 + x, py = y0 + y;
            const int a = 15 - ((m[i >> 1] >> ((i & 1) << 2)) & 15);
            if (!a || px < 0 || py < 0 || px >= LCD_WIDTH || py >= LCD_HEIGHT)
                continue;
            blend(px, py, lit ? mix(pixel(px, py), WHITE, 2253) : c, a * 4096 / 15);
        }
    }
}

/* the car on the disc whose middle is at mx, my, front on: the line of
   light over its roof, then its body in the connector's black; or the
   library's sign, the sync arrows at step arrows; or the dock connector's
   arrow, in its own place on the disc in its own. The disc's middle kept
   for classic_usb_disc_redraw() */
static void car(int mx, int my, enum classic_sign sign, int arrows)
{
    disc_mx = mx;
    disc_my = my;
    if (sign == CLASSIC_SIGN_EJECTED)
    {
        connector(true);
        return;
    }
    if (sign == CLASSIC_SIGN_LIBRARY)
    {
        sync_arrows(mx, my, arrows);
        return;
    }
    mask_over(classic_car_lit_alpha, CLASSIC_CAR_LIT_W, CLASSIC_CAR_LIT_H,
              mx + CLASSIC_CAR_LIT_DX, my + CLASSIC_CAR_LIT_DY, WHITE, true);
    mask_over(classic_car_alpha, CLASSIC_CAR_W, CLASSIC_CAR_H,
              mx + CLASSIC_CAR_DX, my + CLASSIC_CAR_DY, rgb(CC_CONN_INK), false);
}

/* Updating Library's count line as last drawn: its cell's top, the box
   its words took, which is drawn over as it changes, and whether it is on
   Classic (5G)'s screen */
static int count_y, count_x, count_w, count_h;
static bool count_5g;

/* the count under the bar in its font, in the ground's place of the last
   one: in the USB screen's line under its bold one's ink, on Classic
   (5G)'s white in its lists' values' grey */
static void count_line(const char *count, int font)
{
    if (count_w > 0)
    {
        if (count_5g)
            fill(count_x, count_y, count_w, count_h, WHITE);
        else
            ground(CC_BAR_H, count_x, count_y, count_w, count_h);
    }
    count_w = 0;
    if (!count || !*count)
        return;
    int width;
    font_getstringsize(count, &width, NULL, font);
    width = MIN(width, LCD_WIDTH);
    count_x = MAX(0, LCD_WIDTH / 2 - width / 2);
    count_w = MIN(width, LCD_WIDTH - count_x);
    count_h = font_get(font)->height;
    text_centred(count, font, count_y, count_5g ? 0x666666 : CC_SUB_INK);
}

void classic_car_count(const char *count, int font)
{
    const int x = count_x, w = count_w, h = count_h;
    count_line(count, font);
    /* the rows of both, the last and the new */
    const int x0 = w > 0 ? MIN(x, count_x) : count_x;
    const int x1 = w > 0 ? MAX(x + w, count_x + count_w) : count_x + count_w;
    if (x1 > x0)
        lcd_update_rect(x0, count_y, x1 - x0, MAX(h, count_h));
}

/* Classic's car's bar: white on a dark track, round ended; its gap from
   the words' cell */
#ifdef UI_220X176
#define CAR_BAR_W   96
#define CAR_BAR_H   3
#define CAR_BAR_GAP 8
#else
#define CAR_BAR_W   140
#define CAR_BAR_H   4
#define CAR_BAR_GAP 11
#endif
#define CAR_TRACK_INK 0x3b4047
#define CAR_BAR_X ((LCD_WIDTH - CAR_BAR_W) / 2)

static int car_bar_y;

/* Classic (7G)'s, a stock iPod classic's after an eject (measured on its
   user guide's picture): 200 x 12 with round ends at 60, 207 under its
   words' cell at 170, a glossy light fill over a dark track to the end,
   each a colour a row, its edge where the fill ends square. On the photo
   as much of the screen's width, two thirds as high, the rows' colours
   taken from those. Classic's Updating Library's too (owner, 2026-12-05:
   the bar of his photos of "OK to disconnect") */
#ifdef UI_220X176
#define STOCK_BAR_H   8
#define STOCK_BAR_GAP 9
#else
#define STOCK_BAR_H   12
#define STOCK_BAR_GAP 13
#endif
#define STOCK_BAR_W   (LCD_WIDTH * 5 / 8)
#define STOCK_BAR_X   ((LCD_WIDTH - STOCK_BAR_W) / 2)
static const unsigned long stock_bar_fill[12] = {
    0xf7feff, 0xf2f6fa, 0xeff1f4, 0xebecee, 0xe5e6e8, 0xdfdfdf,
    0xd7d7d7, 0xcdcdcc, 0xc5c5c4, 0xc0c1c1, 0xb9bcbc, 0xb3b7b9,
};
static const unsigned long stock_bar_track[12] = {
    0x2a323c, 0x323942, 0x363d45, 0x3b424a, 0x3d434b, 0x3c424a,
    0x3a4149, 0x3a4149, 0x3b424a, 0x3a4048, 0x3c434b, 0x383e46,
};
static bool car_bar_stock; /* the screen drawn last has the stock bar */

static int car_bar_h(void)
{
    return car_bar_stock ? STOCK_BAR_H : CAR_BAR_H;
}

/* the ground, then each pixel by its distance from the capsule's middle
   line, the fill's colour left of its end and the track's from there */
static void stock_bar(int percent)
{
    const int y0 = car_bar_y, r = STOCK_BAR_H * 32; /* Q6 */
    const int end = STOCK_BAR_X + (STOCK_BAR_W * clamp(percent, 0, 100) + 50) / 100;
    const int left = STOCK_BAR_X * 64 + r, right = (STOCK_BAR_X + STOCK_BAR_W) * 64 - r;
    ground(CC_BAR_H, STOCK_BAR_X, y0, STOCK_BAR_W, STOCK_BAR_H);
    for (int y = 0; y < STOCK_BAR_H; y++)
    {
        const int row = y * 12 / STOCK_BAR_H, dy = y * 64 + 32 - r;
        const struct col f = rgb(stock_bar_fill[row]), t = rgb(stock_bar_track[row]);
        for (int x = STOCK_BAR_X; x < STOCK_BAR_X + STOCK_BAR_W; x++)
        {
            const int px = x * 64 + 32;
            const int dx = px < left ? left - px : px > right ? px - right : 0;
            blend(x, y0 + y, x < end ? f : t, covered((int)isqrt(dx * dx + dy * dy) - r) << 6);
        }
    }
}

static void car_bar(int percent)
{
    if (car_bar_stock)
    {
        stock_bar(percent);
        return;
    }
    /* the ground shows only at the track's round ends: theirs anew, the
       columns between covered whole */
    const int ends = CAR_CAPSULE_ENDS(CAR_BAR_H);
    ground(CC_BAR_H, CAR_BAR_X, car_bar_y, ends, CAR_BAR_H);
    ground(CC_BAR_H, CAR_BAR_X + CAR_BAR_W - ends, car_bar_y, ends, CAR_BAR_H);
    car_capsule(CAR_BAR_X, car_bar_y, CAR_BAR_W, CAR_BAR_H, CAR_BAR_W,
                LCD_RGBPACK(CAR_TRACK_INK >> 16, (CAR_TRACK_INK >> 8) & 0xff,
                            CAR_TRACK_INK & 0xff));
    if (percent > 0)
        car_capsule(CAR_BAR_X, car_bar_y, CAR_BAR_W, CAR_BAR_H,
                    MAX(CAR_BAR_H, (CAR_BAR_W * percent + 50) / 100),
                    LCD_RGBPACK(CC_WORDS_INK >> 16, (CC_WORDS_INK >> 8) & 0xff,
                                CC_WORDS_INK & 0xff));
}

void classic_car_draw(const char *name, int name_font, int name_x, int level,
                      enum classic_sign sign, int arrows, const char *line0,
                      const char *line1, int font, int percent, const char *count,
                      int count_font)
{
    cpu_boost(true);
    car_bar_stock = classic7g_power() || sign == CLASSIC_SIGN_LIBRARY;
    ground(CC_BAR_H, 0, CC_BAR_H, LCD_WIDTH, LCD_HEIGHT - CC_BAR_H);
    bar(0, LCD_WIDTH);
    text(name, name_font, name_x, CC_TITLE_Y, CC_TITLE_INK);
    icon(level);
    /* the words in the USB screens' bold line's place, all of it raised
       where the count's room would reach the foot */
    const int h = font_get(font)->height;
    const int bar_y = CC_HEAD_TOP + (line1 ? 2 : 1) * h
                      + (car_bar_stock ? STOCK_BAR_GAP : CAR_BAR_GAP);
    const int lift = library_count_lift(bar_y + car_bar_h(), count_font);
    disc(CC_DISC_CX, CC_DISC_CY - lift);
    car(CC_DISC_CX, CC_DISC_CY - lift, sign, arrows);
    text_centred(line0, font, CC_HEAD_TOP - lift, CC_WORDS_INK);
    if (line1)
        text_centred(line1, font, CC_HEAD_TOP - lift + h, CC_WORDS_INK);
    car_bar_y = bar_y - lift;
    car_bar(percent);
    count_5g = false;
    count_w = 0;
    count_y = car_bar_y + car_bar_h() + LIBRARY_COUNT_GAP;
    if (count_font >= 0)
        count_line(count, count_font);
    cpu_boost(false);
}

void classic_car_bar(int percent)
{
    car_bar(percent);
    if (car_bar_stock)
        lcd_update_rect(STOCK_BAR_X, car_bar_y, STOCK_BAR_W, STOCK_BAR_H);
    else
        lcd_update_rect(CAR_BAR_X, car_bar_y, CAR_BAR_W, CAR_BAR_H);
}

/* Not Enough Space's sign on the disc whose middle is at mx, my: the light
   over the drive, then the drive and the full bar in the connector's
   black */
static void full_sign(int mx, int my)
{
    mask_over(classic_full_lit_alpha, CLASSIC_FULL_LIT_W, CLASSIC_FULL_LIT_H,
              mx + CLASSIC_FULL_LIT_DX, my + CLASSIC_FULL_LIT_DY, WHITE, true);
    mask_over(classic_full_alpha, CLASSIC_FULL_W, CLASSIC_FULL_H,
              mx + CLASSIC_FULL_DX, my + CLASSIC_FULL_DY, rgb(CC_CONN_INK), false);
}

/* the rows the text's foot keeps clear of the screen's */
#define FULL_FOOT 4

void classic_full_draw(const char *name, int name_font, int name_x, int level,
                       const char *line0, const char *line1, int font,
                       const char *const *body, int lines, int body_font)
{
    cpu_boost(true);
    ground(CC_BAR_H, 0, CC_BAR_H, LCD_WIDTH, LCD_HEIGHT - CC_BAR_H);
    bar(0, LCD_WIDTH);
    text(name, name_font, name_x, CC_TITLE_Y, CC_TITLE_INK);
    icon(level);
    /* the USB screens' places, all of it raised where the text would reach
       the foot */
    const int h = font_get(font)->height, th = font_get(body_font)->height;
    const int text_top = CC_SUB_TOP + (line1 ? h : 0);
    const int lift = MAX(0, text_top + lines * th - (LCD_HEIGHT - FULL_FOOT));
    disc(CC_DISC_CX, CC_DISC_CY - lift);
    full_sign(CC_DISC_CX, CC_DISC_CY - lift);
    text_centred(line0, font, CC_HEAD_TOP - lift, CC_WORDS_INK);
    if (line1)
        text_centred(line1, font, CC_HEAD_TOP - lift + h, CC_WORDS_INK);
    for (int i = 0; i < lines; i++)
        text_centred(body[i], body_font, text_top - lift + i * th, CC_SUB_INK);
    cpu_boost(false);
}

#ifdef UI_CLASSIC_5G_POWER
/* Classic (5G)'s: the block of the disc, the words and the bar in the
   middle of the rows under the title bar, as its mockup (classic-5g
   round 2) placed it; the foot of the words' capitals 17 rows under their
   cells' tops, as its rows' */
#define C5G_TOP        (C5G_BAR_ROWS + 1) /* the first row under the bar's line */
#define C5G_WORDS_GAP  14   /* from the disc's foot to the words' cell */
#define C5G_TRACK_GAP  10   /* from the words' cells to the bar */
#define C5G_CAPS_FOOT  17
#define C5G_TRACK_W    140
#define C5G_TRACK_X    ((LCD_WIDTH - C5G_TRACK_W) / 2)
#define C5G_TRACK_ROWS (ARRAYLEN(c5g_track_rows) + ARRAYLEN(c5g_shadow_rows))

static int c5g_track_y;

static void put(int x, int y, const unsigned char *c)
{
    *FBADDR(x, y) = near565((struct col){ c[0] * 16, c[1] * 16, c[2] * 16 });
}

static void put_rgb(int x, int y, unsigned long v)
{
    *FBADDR(x, y) = near565(rgb(v));
}

/* its battery at the level, 0..100, as its skin's frame for it */
static void c5g_battery(int level)
{
    const int X = C5G_BATT_X, Y = C5G_BATT_Y;
    const int frame = level < 0 ? 0 : MIN(20, 22 * MIN(level, 100) / 100);
    const int cols = frame >= 20 ? 21 : frame;
    for (int x = 0; x < 23; x++)
    {
        put(X + x, Y, &c5g_batt_top[3 * x]);
        put(X + x, Y + 11, &c5g_batt_foot[3 * x]);
    }
    for (int i = 0; i < 10; i++)
    {
        put(X, Y + 1 + i, &c5g_batt_left[3 * i]);
        put(X + 22, Y + 1 + i, &c5g_batt_right[3 * i]);
        for (int x = 0; x < 21; x++)
        {
            const unsigned char *t = x >= cols ? c5g_batt_empty
                : cols == 21 && (x == 0 || x == 20) ? c5g_batt_green_end
                : frame <= 2 ? c5g_batt_red : c5g_batt_green;
            put(X + 1 + x, Y + 1 + i, &t[3 * i]);
        }
    }
    for (int i = 0; i < 6; i++)
    {
        put(X + 23, Y + 3 + i, &c5g_batt_term[6 * i]);
        put(X + 24, Y + 3 + i, &c5g_batt_term[6 * i + 3]);
    }
    for (int x = 0; x < 24; x++)
        put_rgb(X + x, Y + 12, x > 0 && x < 23 ? C5G_BATT_UNDER : C5G_BATT_UNDER_END);
}

/* Now Playing's bar: its track, its shadow and its light ends, the fill's
   tile repeated from the left to percent */
static void c5g_track(int percent)
{
    const int x0 = C5G_TRACK_X, x1 = x0 + C5G_TRACK_W - 1, y0 = c5g_track_y;
    for (int i = 0; i < (int)C5G_TRACK_ROWS; i++)
    {
        const int v = (i < (int)ARRAYLEN(c5g_track_rows) ? c5g_track_rows[i]
                       : c5g_shadow_rows[i - ARRAYLEN(c5g_track_rows)]) * 16;
        fill(x0, y0 + i, C5G_TRACK_W, 1, (struct col){ v, MIN(4080, v + 16), v });
    }
    for (int i = 0; i < (int)ARRAYLEN(c5g_end_rows); i++)
    {
        const struct col c = { c5g_end_rows[i] * 16, c5g_end_rows[i] * 16,
                               c5g_end_rows[i] * 16 };
        fill(x0 - 1, y0 + i, 1, 1, c);
        fill(x1 + 1, y0 + i, 1, 1, c);
    }
    const int done = (C5G_TRACK_W * MIN(MAX(percent, 0), 100) + 50) / 100;
    for (int y = 0; y < C5G_FILL_ROWS; y++)
        for (int x = 0; x < done; x++)
            put(x0 + x, y0 + y, &c5g_fill_tile[3 * (y * C5G_FILL_PERIOD + x % C5G_FILL_PERIOD)]);
}

void classic5g_car_draw(int level, int arrows, const char *line0, const char *line1,
                        int font, int percent, const char *count, int count_font)
{
    cpu_boost(true);
    c5g_battery(level);
    const struct font *pf = font_get(font);
    const int lines = line1 ? 2 : 1;
    const int block = 2 * CC_DISC_R + C5G_WORDS_GAP + lines * pf->height + C5G_TRACK_GAP
                      + (int)ARRAYLEN(c5g_end_rows);
    int top = C5G_TOP + (LCD_HEIGHT - C5G_TOP - block) / 2;
    top -= library_count_lift(top + 2 * CC_DISC_R + C5G_WORDS_GAP + lines * pf->height
                      + C5G_TRACK_GAP + (int)C5G_TRACK_ROWS, count_font);
    disc(LCD_WIDTH / 2, top + CC_DISC_R);
    car(LCD_WIDTH / 2, top + CC_DISC_R, arrows >= 0 ? CLASSIC_SIGN_LIBRARY : CLASSIC_SIGN_CAR,
        arrows);
    const int words = top + 2 * CC_DISC_R + C5G_WORDS_GAP + C5G_CAPS_FOOT + 1 - pf->ascent;
    text_centred(line0, font, words, 0x000000);
    if (line1)
        text_centred(line1, font, words + pf->height, 0x000000);
    c5g_track_y = top + 2 * CC_DISC_R + C5G_WORDS_GAP + lines * pf->height + C5G_TRACK_GAP;
    c5g_track(percent);
    count_5g = true;
    count_w = 0;
    count_y = c5g_track_y + (int)C5G_TRACK_ROWS + LIBRARY_COUNT_GAP;
    if (count_font >= 0)
        count_line(count, count_font);
    cpu_boost(false);
}

void classic5g_car_bar(int percent)
{
    c5g_track(percent);
    lcd_update_rect(C5G_TRACK_X - 1, c5g_track_y, C5G_TRACK_W + 2, C5G_TRACK_ROWS);
}

void classic5g_full_draw(int level, const char *line0, const char *line1, int font,
                         const char *const *body, int lines, int body_font)
{
    cpu_boost(true);
    c5g_battery(level);
    const struct font *pf = font_get(font);
    const int th = font_get(body_font)->height;
    const int words_h = (line1 ? 2 : 1) * pf->height;
    const int block = 2 * CC_DISC_R + C5G_WORDS_GAP + words_h + LIBRARY_COUNT_GAP + lines * th;
    const int top = MAX(C5G_TOP, C5G_TOP + (LCD_HEIGHT - C5G_TOP - block) / 2);
    disc(LCD_WIDTH / 2, top + CC_DISC_R);
    full_sign(LCD_WIDTH / 2, top + CC_DISC_R);
    const int words = top + 2 * CC_DISC_R + C5G_WORDS_GAP + C5G_CAPS_FOOT + 1 - pf->ascent;
    text_centred(line0, font, words, 0x000000);
    if (line1)
        text_centred(line1, font, words + pf->height, 0x000000);
    const int text_top = top + 2 * CC_DISC_R + C5G_WORDS_GAP + words_h + LIBRARY_COUNT_GAP;
    for (int i = 0; i < lines; i++)
        text_centred(body[i], body_font, text_top + i * th, 0x666666);
    cpu_boost(false);
}
#endif /* UI_CLASSIC_5G_POWER */

void classic_power_prime(void)
{
    if (ui_theme_classic_family())
        ipod_usb_cache_letters(str(LANG_CONNECT_TO_POWER), FONT_UI);
}

bool classic_power_empty_screen(void)
{
    if (!ui_theme_classic_family())
        return false;
    /* the theme off, the whole screen this one's: nothing of the theme's,
       nor the shadow over the main menu's pane (menu_cover.c), comes over
       it. The power goes off next, the theme with it */
    struct viewport vp;
    viewportmanager_theme_enable(SCREEN_MAIN, false, &vp);
    struct viewport *last = lcd_set_viewport(&vp);
    /* no font's file read from here: each glyph looked up in memory, the
       words drawn only if every one is there */
    font_set_cache_only(true);
    const char *words = str(LANG_CONNECT_TO_POWER);
    const unsigned int missed = font_cache_misses();
    ipod_usb_cache_letters(words, FONT_UI);
    const bool all = font_cache_misses() == missed;
    const int top = CC_POWER_MID - font_get(FONT_UI)->height / 2;
    ground(0, 0, 0, LCD_WIDTH, LCD_HEIGHT);
    battery(fill_end(0, false), false, SIGN_NONE);
    warning(all ? top : LCD_HEIGHT);
    if (all)
        text_centred(words, FONT_UI, top, CC_WORDS_INK);
    font_set_cache_only(false);
    lcd_update();
    lcd_set_viewport(last);
    return true;
}

#endif /* USB_IPOD_IDENTITY */
