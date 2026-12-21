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

/* Music > Smart Mixes: a page per mix, of the iPod's own smart playlists
   marked Show in Smart Mixes, the kinds of plays (Forgotten Favourites, Never
   Played) and the library's largest genres, families and decades; smart_mix.c
   has the limits. A mix plays shuffled, each artist's songs spread, in endless
   rounds (PLAYLIST_FLAG_MIX). The rows, their collages and the pages' mosaics
   are made at Updating Library and kept across a boot; for a library they
   aren't of, the screen works the rows out as it opens. A record of the mix
   last started lets a resume make it again after a library change. */

/* Runs the screen for the root loop: GO_TO_WPS for a mix started or the one
   playing, paused or stopped to resume, GO_TO_PREVIOUS for back, GO_TO_ROOT
   for the main menu or USB. */
int smart_mix_screen(void);
/* Makes the screen open next at the mix playing, as from Playing From. */
void smart_mix_open_at_playing(void);
/* Whether the music playing, paused or stopped to resume is a mix started here
   or a song's (song_mix.c). smart_mix_playing_listed() also asks that the
   screen has a page for it, which Playing From goes to: of a kind it lists,
   not hidden, and Forgotten Favourites only with the clock set. A hidden one
   plays on without. */
bool smart_mix_playing(void);
bool smart_mix_playing_listed(void);
/* For a song's mix: smart_mix_song_writing() before its file is written into
   the lists' free slot, which an old record may name; smart_mix_song_made()
   once it is the current playlist, for its record with the conditions it chose
   its songs by, which a resume after a library change makes it again by
   (song_mix_remake()). */
void smart_mix_song_writing(void);
void smart_mix_song_made(const char *conditions);
/* Before a resume starts the mix it loaded (wpsscrn()): makes it again if the
   library changed since, its song and place kept if the song is still in it,
   else from a new round's start. Otherwise, or if none could be made, it stays
   as loaded and is taken as of this library. A smart playlist's mix from
   before the lists left Smart Mixes is never made again: it plays on as
   loaded, as a playlist rather than a Smart Mix. */
void smart_mix_resume(void);
/* After an Album's Random Mix (after_album.c), the music stopped: starts
   unseen one of the screen's mixes but the hidden, each as likely, its record
   as the screen's own. The rows are the screen's if they are of the library as
   it is, else its largest genres, families and decades, counted in the
   playlist's room once per library and passed by the same check as the
   screen's rows (auto_listed()). Own pages are chosen in the same room
   (smart_choose_masks()); one over LP_MAX songs, or a mix with no songs, is
   passed over for another, as many times as there are rows at most. No
   plugin buffer, which Cover Flow may hold. False if none started. */
bool smart_mix_random(void);

/* For Updating Library (root_menu.c). The table is stale if it isn't of the
   library as it is, or of its table of years and genres. smart_mixes_make()
   makes it after the lists' covers, whose albums the collages are of, in the
   plugins' buffer until go_on() says to stop, and takes it into memory as the
   screen's rows. smart_mixes_load() reads it back if it is of the library as
   it is, and is then true. smart_mixes_forget(), as the lists' covers are made
   again, keeps the rows in memory; a mix's songs are then chosen as it starts
   until the table is made again. */
bool smart_mixes_stale(void);
void smart_mixes_make(void (*progress)(int done, int total), bool (*go_on)(void));
bool smart_mixes_load(void);
void smart_mixes_forget(void);

/* The own playlists' pages, kept in memory and in smart_mixes_own.dat with
   the library and the marked playlists' paths and conditions they were made
   of. At Updating Library (root_menu.c), after its pass over the playlists
   writes the file of the iPod's own: nothing if those in memory are of both
   as they are now, read back if the file is, else made in the plugins' buffer
   until go_on() says to stop, the bar standing. True if they were made. */
bool smart_mixes_own_update(bool (*go_on)(void));
/* The pages' mosaics of covers in smart_mixes_covers.dat, for a page's first
   draw. At Updating Library (root_menu.c), after the table and the own pages:
   mosaics of the same albums and covers stay, the others are made in the
   plugins' buffer until go_on() says to stop, progress after each, and one
   with an unread cover is left to its page. Nothing is written without the
   next import's room unless only the head goes over its own; health.log says
   why. True if the file or its head was written. smart_mixes_mosaics_forget(),
   as the covers change and the lists' covers are made again (list_covers.c),
   hides them. */
bool smart_mixes_mosaics_update(void (*progress)(int done, int total),
                                bool (*go_on)(void));
void smart_mixes_mosaics_forget(void);
/* For the editor's Done (smart_own_write()). smart_mix_own_due(), asked before
   the plugin buffer is taken: whether file's page, to be written with line's
   conditions, is to be made again, as when line or the file was marked.
   smart_mix_own_made(), once the file and its record are written: with due the
   pages are made again through the plugin buffer, only file's if it is the
   only change since; without, they are taken as of the file as it is now.
   Smart Mixes' rows stay; the screen makes them again if these couldn't be. */
bool smart_mix_own_due(const char *file, const char *line);
void smart_mix_own_made(const char *file, bool due);
/* After one of the iPod's own was renamed or moved from from to to, or deleted
   (to NULL), and its record in their file done (smart_own_moved()): its
   playing mix's record follows the new path, and a deleted one's plays on as
   made. A marked one's mark and page go with it, their file written again;
   with more than SMART_OWN_SHOWN_MAX marked, or the pages behind their file,
   they are left to be made again. Nothing for other playlists; no plugin
   buffer. */
void smart_mix_own_moved(const char *from, const char *to);

#endif /* _SMART_MIX_H_ */
