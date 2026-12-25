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
#ifndef _MUSIC_SEARCH_H_
#define _MUSIC_SEARCH_H_

#include <stdbool.h>

/* Search in Music, as on an Apple TV: a row of letters the wheel goes along,
   Select adds one, and what matches is listed under it as the typing pauses.
   The screen to go to, as root_menu has them. */
int music_search_screen(void *param);
/* Search as it's opened from Music: nothing typed. */
void music_search_new(void);

#include <stddef.h>
/* A name typed with Search's ring, as a playlist or a folder is named: the
   menu language's letters and the Latin ones, ⇧ for capitals, ✓ or Play when
   done, Menu to give up. buf has the name to start from and gets the name,
   max_bytes of it at most; taken() says whether one of that name is there
   already. 1 if named, 0 if given up, -1 for USB. */
int music_search_name(const char *title, char *buf, size_t size,
                      size_t max_bytes, bool (*taken)(const char *name));

/* Whether the ring's letters of the alphabets other than the Latin one that
   the library's names have are of another database; Updating Library then
   finds them again. */
bool music_search_letters_stale(void);
/* Forgets its files, made from a database that has gone: a new one counts its
   commits from 1 again, and the old names' songs would be played. */
void music_search_forget(void);
/* Finds the letters; progress is told how many names are done of about how
   many. */
void music_search_letters_make(void (*progress)(int done, int total));

#endif /* _MUSIC_SEARCH_H_ */
