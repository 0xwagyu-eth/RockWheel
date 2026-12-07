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
#include "config.h"
#include <stdint.h>
#include <string.h>
#include "lcd.h"
#include "glass.h"
#include "ui_theme.h"

#if defined(HAVE_LCD_COLOR) && !defined(DISABLE_ALPHA_BITMAP) && LCD_DEPTH == 16

struct glass_sign_data {
    const unsigned char *rows;  /* as glass_runs() codes them */
    unsigned char w, h;
    unsigned char ink[4];       /* the box of the ink: x, y, w, h */
};
#include "neo_glass.h"

/* make_theme_glyphs.py's glass_runs(): an op's top bits, its count of
   pixels less one in the rest */
#define RUN_PIXELS      0x40    /* each its L, then its A << 4 | H */
#define RUN_LINE        0x80    /* A << 4 | H, L * 4096 (24 bits), step (16) */
#define LINE_FRACTION   12

/* the ramp, from the note's colours as they were at its making: L to a
   colour 8 bits a channel, and to the screen's with no highlight */
static unsigned char ramp[256][3];
static fb_data ramp_plain[256];
static unsigned ramp_top, ramp_foot;
static bool ramp_dark, ramp_made;

/* a pixel on the screen from a colour of 8 bits a channel, rounded */
static fb_data pack(int r, int g, int b)
{
    return FB_SCALARPACK_LCD(LCD_RGBPACK_LCD((r * 31 + 127) / 255, (g * 63 + 127) / 255,
                                             (b * 31 + 127) / 255));
}

/* Under a quarter, from 0.22 of the deeper note colour up to it; over, on
   towards white, bent deeper so that glass keeps its colour (report-round-3b,
   in 15 bits): to 0.96 of the way on a pale ground, to 0.60 on the dark
   look's, where a brighter glass outshone the words (the owner's C, 2026-12-05) */
static void ramp_make(void)
{
    const unsigned top = ui_colour(UI_COLOUR_NOTE_TOP);
    const unsigned foot = ui_colour(UI_COLOUR_NOTE_FOOT);
    const bool dark = ui_theme_dark();
    if (ramp_made && top == ramp_top && foot == ramp_foot && dark == ramp_dark)
        return;
    const int t[3] = { RGB_UNPACK_RED(top), RGB_UNPACK_GREEN(top), RGB_UNPACK_BLUE(top) };
    const int f[3] = { RGB_UNPACK_RED(foot), RGB_UNPACK_GREEN(foot), RGB_UNPACK_BLUE(foot) };
    const int *const deep = t[0] + t[1] + t[2] <= f[0] + f[1] + f[2] ? t : f;
    for (int L = 0; L < 256; L++)
    {
        for (int c = 0; c < 3; c++)
        {
            const int b = deep[c];
            int v;
            if (4 * L < 255)
                v = (b * (7209 + (102236 * L + 127) / 255) + 16384) >> 15;
            else
            {
                int u = ((4 * L - 255) * 32768 + 382) / 765;
                u = (u * u + 16384) >> 15;
                v = b + (((255 - b) * ((u * (dark ? 19661 : 31457) + 16384) >> 15) + 16384) >> 15);
            }
            ramp[L][c] = v;
        }
        ramp_plain[L] = pack(ramp[L][0], ramp[L][1], ramp[L][2]);
    }
    ramp_top = top;
    ramp_foot = foot;
    ramp_dark = dark;
    ramp_made = true;
}

/* L's colour with h fifteenths of white over it, half as much in the dark
   look (the owner's C) */
static fb_data shade(int L, int h)
{
    if (!h)
        return ramp_plain[L];
    if (ramp_dark)
        h = (h + 1) / 2;
    const unsigned char *const v = ramp[L];
    return pack(v[0] + ((255 - v[0]) * h + 7) / 15, v[1] + ((255 - v[1]) * h + 7) / 15,
                v[2] + ((255 - v[2]) * h + 7) / 15);
}

/* A row at a time: its pixels, then their alpha (4 bits, 0 whole, 15
   none), as a bitmap of one row; as draw_marks_part() does */
static uint32_t line[(LCD_WIDTH * sizeof(fb_data) + LCD_WIDTH / 2) / 4 + 2];
#define LINE_PIXELS ((fb_data *)line)

static unsigned char *line_alpha(int w)
{
    return (unsigned char *)line + w * sizeof(fb_data);
}

static void line_put(int i, int L, unsigned ah, unsigned char *alpha)
{
    LINE_PIXELS[i] = shade(L, ah & 15);
    alpha[i / 2] &= i & 1 ? 0x0f | (15 - (ah >> 4)) << 4 : 0xf0 | (15 - (ah >> 4));
}

static void line_draw(int w, int x, int y)
{
    struct bitmap bm = {
        .width = w, .height = 1, .format = FORMAT_NATIVE, .maskdata = NULL,
        .alpha_offset = w * sizeof(fb_data), .data = (unsigned char *)line,
    };
    lcd_bmp_part(&bm, 0, 0, x, y, w, 1);
}

/* the sign's stored box with its top left at x, y */
static void draw_rows(const struct glass_sign_data *s, int x, int y)
{
    const unsigned char *p = s->rows;
    const int w = s->w;
    if (!p || w > LCD_WIDTH)
        return;
    ramp_make();
    lcd_set_drawmode(DRMODE_FG);
    for (int row = 0; row < s->h; row++)
    {
        unsigned char *const alpha = line_alpha(w);
        memset(alpha, 0xff, (w + 1) / 2);
        for (int i = 0; i < w; )
        {
            const unsigned op = *p++;
            int n = (op & (op & RUN_LINE ? 0x7f : 0x3f)) + 1;
            if (op & RUN_LINE)
            {
                const unsigned ah = p[0];
                int32_t l = p[1] | p[2] << 8 | p[3] << 16;
                const int32_t step = (int16_t)(p[4] | p[5] << 8);
                p += 6;
                for (; n > 0; n--, i++, l += step)
                    if (i < w)
                        line_put(i, l >> LINE_FRACTION, ah, alpha);
            }
            else if (op & RUN_PIXELS)
                for (; n > 0; n--, i++, p += 2)
                {
                    if (i < w)
                        line_put(i, p[0], p[1], alpha);
                }
            else
                i += n;
        }
        line_draw(w, x, y + row);
    }
    lcd_set_drawmode(DRMODE_SOLID);
}

bool glass_has(enum glass_sign sign)
{
    return neo_glass[sign].rows != NULL;
}

void glass_ink_size(enum glass_sign sign, int *w, int *h)
{
    *w = neo_glass[sign].ink[2];
    *h = neo_glass[sign].ink[3];
}

void glass_draw(enum glass_sign sign, int x, int y)
{
    const struct glass_sign_data *const s = &neo_glass[sign];
    draw_rows(s, x - s->ink[0], y - s->ink[1]);
}

void glass_draw_in(enum glass_sign sign, int x, int y, int w, int h)
{
    const struct glass_sign_data *const s = &neo_glass[sign];
    glass_draw(sign, x + (w - s->ink[2]) / 2, y + (h - s->ink[3]) / 2);
}

void glass_draw_connector(bool arrow, int x, int y, int w, int h)
{
    /* its top's ink box is the whole's, either way */
    const struct glass_sign_data *const top = &neo_glass[GLASS_USB_TOP];
    const int x0 = x + (w - top->ink[2]) / 2 - top->ink[0];
    const int y0 = y + (h - top->ink[3]) / 2 - top->ink[1];
    draw_rows(top, x0, y0);
    draw_rows(&neo_glass[arrow ? GLASS_USB_ARROW : GLASS_USB_CABLE], x0, y0 + top->h);
}

void glass_draw_bitmap(const struct bitmap *bm, int src_y, int height, int x, int y)
{
    const int w = bm->width;
    const int stride = (w + 1) / 2;
    if (w > LCD_WIDTH || bm->alpha_offset <= 0 || bm->format == FORMAT_MONO)
        return;
    ramp_make();
    lcd_set_drawmode(DRMODE_FG);
    for (int row = 0; row < height; row++)
    {
        const fb_data *const src = (const fb_data *)bm->data + (src_y + row) * w;
        unsigned char *const alpha = line_alpha(w);
        memcpy(alpha, bm->data + bm->alpha_offset + (src_y + row) * stride, stride);
        for (int i = 0; i < w; i++)
        {
            const unsigned c = FB_UNPACK_SCALAR_LCD(src[i]);
            LINE_PIXELS[i] = shade(RGB_UNPACK_GREEN_LCD(c) << 2 | (RGB_UNPACK_RED_LCD(c) & 3),
                                   RGB_UNPACK_BLUE_LCD(c) & 15);
        }
        line_draw(w, x, y + row);
    }
    lcd_set_drawmode(DRMODE_SOLID);
}

#endif
