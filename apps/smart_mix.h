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

/* Music > Smart Mixes, a page a mix: first the two kinds of plays,
   Forgotten Favourites (songs played 3 times or more, the last time more
   than 90 days ago), made and shown only with the clock set, and Never
   Played; then the library's largest genres, genre families and decades, 8
   at most; each of 50 songs or more. A mix deleted on its page stays
   deleted, by what it is of, until Restore Smart Mixes brings every one
   back (smart_mixes_deleted.dat); smart playlists stay in Playlists. A mix
   plays its songs shuffled, each artist's spread, in endless rounds
   (PLAYLIST_FLAG_MIX). The rows and their collages are made at Updating
   Library, kept in a table across a boot with each mix's songs but the kinds
   of plays', which are chosen as the mix starts; for a library it isn't of,
   the rows are worked out as the screen opens, Making Mix shown if that takes
   long, and a mix's songs as it starts. A record of the mix last started is
   kept too, which a resume after a library change makes the mix again by. */

/* the screen, as the root loop's: GO_TO_WPS for a mix started or the one
   playing, paused or stopped to resume, GO_TO_PREVIOUS back, GO_TO_ROOT for
   the main menu or USB */
int smart_mix_screen(void);
/* the screen opens next at the mix playing, as from Playing From */
void smart_mix_open_at_playing(void);
/* the music playing, paused or stopped to resume is a mix started here, or
   one of a song's (song_mix.c); and one the screen has a page for, which
   Playing From goes to: of a kind it lists, not deleted, and Forgotten
   Favourites only with the clock set. One deleted plays on without */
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
   Cover Flow may hold. None deleted. The screen's rows, if they're of the
   library as it is, the kinds of plays among them as its pages have them
   (Forgotten Favourites only with the clock set), its songs from the table
   if it is; else, without the kinds of plays, the library's largest
   genres, genre families and decades, counted in the playlist's room once
   for each library, and passed by the same check as the screen's rows
   (auto_listed()), which the screen counts again as it makes them. One
   that makes no mix, as a kind of plays' may have no songs by the plays
   as they are now, is passed over for another of the rest, as many times
   as there are rows at most. False if there was none to start, or none
   could be made */
bool smart_mix_random(void);

/* Updating Library's (root_menu.c): the table isn't of the library as it
   is, nor of its table of years and genres; made, after the lists' covers,
   whose albums the collages are of, in the plugins' buffer, until go_on()
   says to stop, and taken into memory, the screen's rows from then; read
   back, the rows into memory, if it's of the library as it is, true then;
   and forgotten, as the lists' covers are made again, the rows staying in
   memory, a mix's songs chosen as it starts until it's made again */
bool smart_mixes_stale(void);
void smart_mixes_make(void (*progress)(int done, int total), bool (*go_on)(void));
bool smart_mixes_load(void);
void smart_mixes_forget(void);

#endif /* _SMART_MIX_H_ */
