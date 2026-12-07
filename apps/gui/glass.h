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
#ifndef _GLASS_H_
#define _GLASS_H_

#include <stdbool.h>
#include "lcd.h"

/* Neo's large signs, as glass (themes/tools/neo_icons.py): of each pixel L,
   its place on a ramp from near black through the deeper of the note's two
   colours to near white; A, how much of it the sign covers; H, how much
   white a highlight adds. The ramp is made from the theme's colours for a
   note as they are when a sign is drawn, so the signs take the user's tint
   and, where the theme takes a cover's, the cover's. Drawn on the main
   screen in its current viewport, over what is there; nothing is taken
   for it */
enum glass_sign {
    GLASS_SYNC,         /* Updating Library */
    GLASS_DRIVE,        /* Not Enough Space */
    GLASS_CAR,          /* the car's screen */
    GLASS_QUESTION,     /* a cover that can't be shown: the 320 x 240 screen's */
    GLASS_CHARGING,
    GLASS_CHARGED,
    /* the USB connector: its top, and under it its cable or an arrow
       (glass_draw_connector()) */
    GLASS_USB_TOP,
    GLASS_USB_CABLE,
    GLASS_USB_ARROW,
    GLASS_SIGNS
};

#if defined(HAVE_LCD_COLOR) && !defined(DISABLE_ALPHA_BITMAP) && LCD_DEPTH == 16
/* whether the build has the sign: some are made for one screen's size */
bool glass_has(enum glass_sign sign);
/* the size of the sign's ink */
void glass_ink_size(enum glass_sign sign, int *w, int *h);
/* the sign, its ink's top left at x, y */
void glass_draw(enum glass_sign sign, int x, int y);
/* the sign, its ink in the middle of the box */
void glass_draw_in(enum glass_sign sign, int x, int y, int w, int h);
/* the USB connector in the middle of the box, with its cable or its arrow */
void glass_draw_connector(bool arrow, int x, int y, int w, int h);
/* rows src_y on of a skin's picture made as glass (%xG), its top left at
   x, y: each pixel's L in the green of its 16 bits and the low two of its
   red, its H in the blue, its A in its alpha */
void glass_draw_bitmap(const struct bitmap *bm, int src_y, int height, int x, int y);
#endif

#endif /* _GLASS_H_ */
