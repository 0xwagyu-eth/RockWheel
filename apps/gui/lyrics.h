/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 Sergei Sarkisian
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
#ifndef _LYRICS_H_
#define _LYRICS_H_

#include <stdbool.h>
#include "metadata.h"
#include "screen_access.h"

/* The lyrics view of the WPS: lyrics embedded in the track, wrapped to a
   viewport of the skin and scrolled with the wheel */

/* read the lyrics of id3 and wrap them to fit vp, false if there are none;
   for the track they are of already, they stay as they are. head: the
   pixels a theme's header takes above the text, scrolling with it, in
   whole lines; 0 for none */
bool lyrics_load(const struct mp3entry *id3, struct viewport *vp, int head);

/* looked for again the next time, for the same track too: after USB, which
   may have brought an .lrc for the track playing */
void lyrics_forget(void);

/* synced lyrics: the line sung at elapsed ms becomes the current one and
   the view follows it, unless the wheel moved it a moment ago; true when
   they should be drawn again */
bool lyrics_follow(unsigned long elapsed);

/* the lines in view, in vp, cleared; first head_draw, if given, for the
   header while some of it is in view, y the header's top in vp, 0 or less
   (above vp's top once scrolled), the display's viewport vp and its drawmode
   free */
void lyrics_draw(struct screen *display, struct viewport *vp,
                 void (*head_draw)(struct screen *display, int y));

/* the lines, the header's among them, and the first and the one after the
   last of them drawn, for a scrollbar: false when they all fit */
bool lyrics_shown(int *count, int *first, int *last);

/* move the first line shown by delta lines, false if it did not move */
bool lyrics_scroll(int delta);

#endif /* _LYRICS_H_ */
