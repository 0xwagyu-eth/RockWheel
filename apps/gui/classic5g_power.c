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

/* Classic (5G)'s USB and charging screens as a stock 5G's: on the white
   ground under 1.3's title bar, the red prohibition sign over "Do not
   disconnect.", or the big green battery with its bolt or its plug.

   The bar's gradient is dithered here as the theme's backdrop has it; the
   pictures are classic5g_power_art.h's runs of pixels
   (themes/tools/make_classic5g_theme.py), written into the frame buffer
   as they are. Nothing is allocated, as these screens show while music
   plays, and nothing is read from the disk, which the computer may have:
   the callers read the words' glyphs into their fonts' caches before. */

#include "config.h"
#include "classic5g_power.h"

#if defined(USB_IPOD_IDENTITY) && defined(UI_THEME_HAS_CLASSIC_5G)
#include "system.h"
#include "lcd.h"
#include "font.h"
#include "settings.h"
#include "viewport.h"
#include "classic5g_power_art.h"

/* 1.3's title bar: rows 0-22 from TOP to FOOT, row 23 its line; the
   battery's place in it is the art's */
#define BAR_ROWS        23
#define BAR_TOP_R       0xf7
#define BAR_TOP_G       0xf7
#define BAR_TOP_B       0xff
#define BAR_FOOT_R      0xc6
#define BAR_FOOT_G      0xcb
#define BAR_FOOT_B      0xce
#define BAR_LINE        LCD_RGBPACK(0x5a, 0x61, 0x6b)
/* the words' caps end on this row, the sign's and the battery's under
   them alike */
#define WORDS_CAPS_FOOT 191

bool classic5g_power(void)
{
    return ui_metric(UI_METRIC_POWER_5G);
}

/* the 4x4 ordered dither of the theme's backdrop and selection (line.c's
   gradient_dithered(), classic_power.c's dither565()) */
static const unsigned char bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6,
                                         3, 11, 1, 9, 15, 7, 13, 5 };

/* level of a channel on a bar's row, in sixteenths: from top to foot,
   rounded */
static int bar_level(int top, int foot, int row)
{
    return (16 * top * (BAR_ROWS - 1) + 16 * (foot - top) * row
            + (BAR_ROWS - 1) / 2) / (BAR_ROWS - 1);
}

static void bar(void)
{
    for (int y = 0; y < BAR_ROWS; y++)
    {
        const int r = bar_level(BAR_TOP_R, BAR_FOOT_R, y);
        const int g = bar_level(BAR_TOP_G, BAR_FOOT_G, y);
        const int b = bar_level(BAR_TOP_B, BAR_FOOT_B, y);
        fb_data four[4];
        for (int q = 0; q < 4; q++)
        {
            const int d = (2 * bayer[((y & 3) << 2) | q] + 1) * 4080;
            four[q] = FB_RGBPACK_LCD(MIN((r * 992 + d) / 130560, 31),
                                     MIN((g * 2016 + d) / 130560, 63),
                                     MIN((b * 992 + d) / 130560, 31));
        }
        fb_data *p = FBADDR(0, y);
        for (int x = 0; x < LCD_WIDTH; x++)
            p[x] = four[x & 3];
    }
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(BAR_LINE);
    lcd_hline(0, LCD_WIDTH - 1, BAR_ROWS);
}

static void ground(void)
{
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(LCD_WHITE);
    lcd_fillrect(0, BAR_ROWS + 1, LCD_WIDTH, LCD_HEIGHT - BAR_ROWS - 1);
}

/* a picture's runs over what is there */
static void draw_runs(const unsigned short *w)
{
    while (w[0] != CLASSIC5G_RUN_END)
    {
        const int n = w[2] & ~CLASSIC5G_RUN_REPEAT;
        fb_data *p = FBADDR(w[0], w[1]);
        if (w[2] & CLASSIC5G_RUN_REPEAT)
        {
            const fb_data c = FB_RGBPACK_LCD(w[3] >> 11, (w[3] >> 5) & 63,
                                             w[3] & 31);
            for (int i = 0; i < n; i++)
                p[i] = c;
            w += 4;
        }
        else
        {
            for (int i = 0; i < n; i++)
                p[i] = FB_RGBPACK_LCD(w[3 + i] >> 11, (w[3 + i] >> 5) & 63,
                                      w[3 + i] & 31);
            w += 3 + n;
        }
    }
}

/* black, with its cell's top at y and its middle at the screen's, in every
   language: the whole screen's viewport is aligned right in Arabic and
   Hebrew, which would mirror x, and the art isn't mirrored */
static void text_centred(const char *s, int font, int y)
{
    struct viewport *vp = lcd_current_viewport;
    const unsigned int flags = vp->flags;
    int width;
    font_getstringsize(s, &width, NULL, font);
    vp->flags &= ~VP_FLAG_ALIGNMENT_MASK;
    lcd_setfont(font);
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(LCD_BLACK);
    lcd_putsxy((LCD_WIDTH - width) / 2, y, (const unsigned char *)s);
    lcd_set_drawmode(DRMODE_SOLID);
    vp->flags = flags;
}

/* in the title bar's line, as the theme's skin has its title */
static void title(const char *s, int font)
{
    text_centred(s, font, 0);
}

/* under the picture, the caps' foot on WORDS_CAPS_FOOT */
static void words(const char *s, int font)
{
    if (s)
        text_centred(s, font, WORDS_CAPS_FOOT + 1 - font_get(font)->ascent);
}

void classic5g_usb_draw(const char *name, int name_font, bool charging,
                        bool ejected, const char *s, int words_font)
{
    bar();
    draw_runs(charging ? classic5g_bar_charging : classic5g_bar_charged);
    title(name, name_font);
    ground();
    if (!ejected)
        draw_runs(classic5g_sign);
    words(s, words_font);
}

void classic5g_car_frame(const char *name, int name_font)
{
    bar();
    title(name, name_font);
    ground();
}

void classic5g_charge_draw(const char *s, int title_font, bool charging,
                           const char *line, int words_font)
{
    bar();
    title(s, title_font);
    ground();
    draw_runs(classic5g_battery);
    draw_runs(charging ? classic5g_bolt : classic5g_plug);
    words(line, words_font);
}

#endif
