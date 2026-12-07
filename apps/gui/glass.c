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
#include "system.h"
#include "lcd.h"
#include "glass.h"
#include "ui_theme.h"

#if defined(HAVE_LCD_COLOR) && !defined(DISABLE_ALPHA_BITMAP) && LCD_DEPTH == 16

extern void lcd_alpha_bitmap_part(const unsigned char *src, int src_x,
                                  int src_y, int stride, int x, int y,
                                  int width, int height);

struct glass_sign_data {
    const unsigned char *alpha; /* as an anti-aliased font's glyphs: 0 opaque,
                                   15 clear, its rows run on */
    unsigned char w, h;
    unsigned char ink[4];       /* the box of the ink: x, y, w, h */
};
#include "neo_glass.h"

/* rows src_y on of a mask stride pixels a row, w x h of it with its top
   left at x, y, in the paint. The foreground is as it was after; the draw
   mode is left solid, whatever it was */
static void draw_mask(const unsigned char *alpha, int stride, int src_y, int w, int h,
                      int x, int y)
{
    const unsigned fg = lcd_get_foreground();
    lcd_set_foreground(ui_theme_sign_paint());
    lcd_set_drawmode(DRMODE_FG);
    lcd_alpha_bitmap_part(alpha, 0, src_y, stride, x, y, w, h);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(fg);
}

/* the sign's stored box with its top left at x, y */
static void draw_sign(const struct glass_sign_data *s, int x, int y)
{
    if (s->alpha)
        draw_mask(s->alpha, s->w, 0, s->w, s->h, x, y);
}

bool glass_has(enum glass_sign sign)
{
    return neo_glass[sign].alpha != NULL;
}

void glass_ink_size(enum glass_sign sign, int *w, int *h)
{
    *w = neo_glass[sign].ink[2];
    *h = neo_glass[sign].ink[3];
}

void glass_draw(enum glass_sign sign, int x, int y)
{
    const struct glass_sign_data *const s = &neo_glass[sign];
    draw_sign(s, x - s->ink[0], y - s->ink[1]);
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
    draw_sign(top, x0, y0);
    draw_sign(&neo_glass[arrow ? GLASS_USB_ARROW : GLASS_USB_CABLE], x0, y0 + top->h);
}

/* a picture's alpha rows are an even count of pixels (lcd_bmp()'s) */
void glass_draw_bitmap(const struct bitmap *bm, int src_y, int height, int x, int y)
{
    if (bm->alpha_offset <= 0 || bm->format == FORMAT_MONO)
        return;
    draw_mask(bm->data + bm->alpha_offset, ALIGN_UP(bm->width, 2), src_y, bm->width, height,
              x, y);
}

#endif
