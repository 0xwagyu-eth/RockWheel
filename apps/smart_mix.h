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

#ifndef _SMART_MIX_H_
#define _SMART_MIX_H_

#include <stdbool.h>

/* Music > Smart Mixes: the library's largest genres, genre families and
   decades, of 50 songs or more, 8 at most; smart playlists stay in
   Playlists. A mix plays its songs shuffled, each artist's spread, in
   endless rounds (PLAYLIST_FLAG_MIX). What the screen shows is worked out as
   it opens, only when the library changed since, Making Mix shown if that
   takes long; a mix's songs as it starts. Nothing is kept across a boot but
   the record of the mix last started, which a resume after a library change
   makes the mix again by. */

/* the screen, as the root loop's: GO_TO_WPS for a mix started or the one
   playing, GO_TO_PREVIOUS back, GO_TO_ROOT for the main menu or USB */
int smart_mix_screen(void);
/* the screen opens next at the mix playing, as from Playing From */
void smart_mix_open_at_playing(void);
/* the music playing, paused or stopped to resume is a mix started here, or
   one of a song's (song_mix.c); and one of a kind the screen lists, which
   Playing From goes to */
bool smart_mix_playing(void);
bool smart_mix_playing_listed(void);
/* For a song's mix: before its file is written into the lists' free slot,
   which an old record may name; and once it's the current playlist, its
   record, with the conditions it chose its songs by, for a resume after a
   library change (song_mix_remake()) */
void smart_mix_song_writing(void);
void smart_mix_song_made(const char *conditions);
/* Before a resume starts the mix it loaded (wpsscrn()): made again if the
   library changed since it was made, its song and place kept if it's still
   in it, else a new round from its start; as it was otherwise, and if none
   could be made, which is then taken as of this library. A smart playlist's
   mix of before the lists left Smart Mixes is never made again: it plays on
   as it was loaded, a Smart Mix no more */
void smart_mix_resume(void);
/* After an Album's Random Mix (after_album.c), the music stopped: one of
   the screen's kind of mixes drawn at random, each as likely, and started,
   unseen, its record as the screen's own; without the plugin buffer, which
   Cover Flow may hold. The library's largest genres, genre families and
   decades, counted in the playlist's room once for each library, and
   passed by the same check as the screen's rows (auto_listed()), which
   the screen counts again as it makes them. False if there was none to
   start, or it couldn't be made */
bool smart_mix_random(void);

#endif /* _SMART_MIX_H_ */
