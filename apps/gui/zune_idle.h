/***************************************************************************
 * Zune's idle screen: Now Playing left alone for a minute becomes the cover
 * over the whole screen, darkened, with the artist and the song in huge words
 * drifting over it.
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
#ifndef ZUNE_IDLE_H
#define ZUNE_IDLE_H

#include <stdbool.h>
#include "ui_theme.h"

#ifdef UI_THEME_HAS_ZUNE
/* wps.c's, as Classic (7G)'s idle clock is: over Now Playing's picture, which
   fades into it. It never lights the screen nor keeps it lit */
void zune_idle_open(void);
/* its next frame, if it's due: the words move only while the light is on, a
   picture that stays otherwise; another song's cover and words as it
   begins; whole, drawn anew over whatever covered it */
void zune_idle_draw(bool whole);
/* the ticks to its next frame, no longer than wait */
int zune_idle_wait(int wait);
#endif

#endif /* ZUNE_IDLE_H */
