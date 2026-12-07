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
#ifndef CLASSIC5G_POWER_H
#define CLASSIC5G_POWER_H

#include "config.h"
#include <stdbool.h>
#include "ui_theme.h"

#if defined(USB_IPOD_IDENTITY) && defined(UI_CLASSIC_5G_POWER)
/* Classic (5G)'s USB and charging screens as a stock 5G's
   (classic5g_power.c), in place of Classic's (classic_power.c) where the
   theme has them (UI_METRIC_POWER_5G), in the look Dark Theme gives as
   each draw starts. The draws draw into the whole screen's viewport, which
   the caller has set, and leave the display to the caller. */

/* the theme has them */
bool classic5g_power(void);

/* The USB screen: the title bar with name in its middle, fitted by the
   caller to CLASSIC5G_TITLE_ROOM, and the battery charging or charged; the
   sign while the computer has the disk, none once ejected; words under it */
#define CLASSIC5G_TITLE_ROOM 232
void classic5g_usb_draw(const char *name, int name_font, bool charging,
                        bool ejected, const char *words, int words_font);

/* The car's screen's frame (usb_screen.c's car_screen_show()): the USB
   screen's title bar with name in its middle, fitted by the caller to
   CLASSIC5G_TITLE_ROOM, and its ground; no battery in the bar, which
   the car's screen draws at its level (classic_power.c's
   classic5g_car_draw()) */
void classic5g_car_frame(const char *name, int name_font);

/* The charging screen: the title bar with title alone, the big battery
   with the bolt while charging or the plug once charged, words under it or
   NULL */
void classic5g_charge_draw(const char *title, int title_font, bool charging,
                           const char *words, int words_font);

/* The title bar alone over rows 0-23, as the theme's skin draws it: the
   play or pause glyph, title in its middle, fitted, and the battery; in
   Classic (7G) that theme's over rows 0-19, the title from the left in the
   skin's font. For Cover Flow (pictureflow), which draws it over its
   frame; it calls classic5g_title_bar_state() for a change to draw it
   again for, its value only compared. */
void classic5g_title_bar(const char *title, int font);
int classic5g_title_bar_state(void);
/* As a plugin starts (plugin_load()): the bar keeps the theme's look then,
   light or dark, as Cover Flow keeps the ground it takes then */
void classic5g_title_bar_start(void);
#else
static inline bool classic5g_power(void) { return false; }
#endif

#endif
