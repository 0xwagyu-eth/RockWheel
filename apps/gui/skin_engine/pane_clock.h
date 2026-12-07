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
#ifndef _PANE_CLOCK_H_
#define _PANE_CLOCK_H_

#include <stdbool.h>
#include "screen_access.h"

/* The hands of the Extras pane's clock, Classic (7G)'s and the other pane
   themes' on the Video: a skin viewport labelled "paneclock" holds the
   clock's face, a picture of the skin's, and the firmware draws the hands
   over it, as they turn with the time, in Classic (7G)'s geometry, their
   colours by the theme and its look. The skin engine draws the whole
   viewport again as the minute turns */

/* whether the viewport of this label is the clock, its hands drawn for
   another minute than now's */
bool pane_clock_due(const char *label);
/* whether it is the clock: drawn only whole, as its face, drawn again in a
   part update, would cover the hands */
bool pane_clock_is(const char *label);
/* after the viewport is drawn whole: the hands over its face, if it's the
   clock */
void pane_clock_draw(struct screen *display, const struct viewport *vp,
                     const char *label);

#endif /* _PANE_CLOCK_H_ */
