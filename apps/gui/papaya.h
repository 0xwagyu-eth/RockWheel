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
#ifndef _PAPAYA_H_
#define _PAPAYA_H_

/* What Papaya draws itself: the covers' shapes, Now Playing's bars and its
   row of buttons */
#include <stdbool.h>
#include "config.h"
#include "lcd.h"
#include "gui/ui_theme.h"

#ifdef UI_THEME_HAS_PAPAYA
struct screen;
/* The colours of the cover of the song playing, looked at now and then by the
   lists as it changes while they are up; true with the theme's changed, the
   status line and the pane drawn anew by then */
bool papaya_follow(void);

/* Now Playing's cover as just drawn in the framebuffer, for its glide there
   (transition.c): its place, x, y, width, height and its corners' radius, and
   the PAPAYA_NP_COVER squared pixels of it; false where it shows none, as in
   another view. And it put back */
#define PAPAYA_NP_COVER 140
bool papaya_np_cover(short to[5], fb_data *pixels);
void papaya_np_cover_back(const short to[5], const fb_data *pixels);

/* a picture at x, y of the viewport: what is outside its shape goes to the
   ground. Now Playing's (np) has the style's shape, any other is rounded */
void papaya_cover(struct screen *display, int x, int y, int w, int h, bool np);
/* A bar of end of length at x, y of the viewport, its form by its shape: as
   wide as high a ring, 18 rows or higher a card with the times in it, else a
   wave (level: a volume or a speed, a straight line without times); held:
   the scrubber's, with a larger handle */
void papaya_bar(struct screen *display, int x, int y, int w, int h,
                unsigned long length, unsigned long end, bool level, bool held);
/* the buttons in the viewport: play or pause, shuffle, repeat */
void papaya_buttons(struct screen *display);
#endif

#endif /* _PAPAYA_H_ */
