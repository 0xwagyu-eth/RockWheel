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
#ifndef _HISTORY_SCREEN_H_
#define _HISTORY_SCREEN_H_

#include <stdbool.h>

/* Shows Listening History's report, made of its caches (history_cache.h).
   A new opening (history_screen_new()) asks for the report first and shows
   its making (history_build.h); any other is where the last one was left.
   Returns the screen to go to. */
int history_screen(void);
/* Makes the next opening a new one, at its first page. */
void history_screen_new(void);
/* True while history_screen() runs, also under another screen: what it shows
   doesn't follow the caches. */
bool history_screen_open(void);

#endif /* _HISTORY_SCREEN_H_ */
