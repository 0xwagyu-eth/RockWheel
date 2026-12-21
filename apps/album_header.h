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
#ifndef _ALBUM_HEADER_H_
#define _ALBUM_HEADER_H_

#include <stdbool.h>
#include <stdint.h>
#include "tree.h"
#include "screen_access.h"
#include "gui/list.h"

/* The header over an album's songs, as iOS's: its cover, its name in a line
   or two, its album artist, its year and how many songs, in the list's first
   rows, which scroll away with it. Shown if tagtree_album() says the list
   loaded last is an album's; returns the rows it takes, 0 for none. Its texts
   come from the database in memory, never the disk; its cover from a thread
   of its own, waited for a moment only if that costs no spin-up. rows_after,
   the songs' and their groups', tells its texts if a scrollbar is beside. */
int album_header_open(struct tree_context *c, struct gui_synclist *list,
                      int rows_after);
/* The same over a playlist's songs: its name and "24 songs · 1 h 32 min"
   beside a collage of the covers of its first albums with one, in their
   order, as library_playlists.c chose them for its index; collage has their
   songs, -1 past them, the note for none. Seconds 0 leaves the length out.
   Nothing is worked out as it opens. Returns the rows it takes in this list,
   0 for none, as with no songs. */
#define ALBUM_HEADER_COLLAGE 4
int album_header_open_playlist(struct gui_synclist *list, const char *name,
                               int songs, unsigned long seconds,
                               const int32_t *collage, int rows_after);
/* gui_synclist's block: draws the header with its top at y of the list's
   viewport. */
void album_header_draw(struct screen *display, int y, void *data);
/* An album's copyright under its songs, as iOS's Music has it, from Updating
   Library's files (album_copyright.h), read by the cover's reader as the
   album opens: returns the rows it takes at the list's end, as wrapped now,
   0 for none or none yet (album_header_cover_came() says it came). */
int album_header_foot_rows(struct gui_synclist *list);
/* gui_synclist's foot: draws it with its top at y of the list's viewport. */
void album_header_draw_foot(struct screen *display, int y, void *data);
/* Whether the header's cover is still being read, the note in its place
   meanwhile. */
bool album_header_cover_reading(void);
/* True once as the cover or the copyright came, read or found to be none,
   to be drawn again. */
bool album_header_cover_came(void);
/* Forgets the cover kept, which may be another's after the covers are made
   again, or Finder's after an import. */
void album_header_forget_cover(void);
/* Ends the cover's read, if one is on, and its thread with it, as a plugin
   starts, which may want every thread slot there is; the covers of lists'
   rows asked for (list_covers.h) are left unread. */
void album_header_reader_wait(void);
/* The same as a plugin starts (plugin.c), the thread then kept from a car's
   cover until release, as the plugin has ended, so as not to take a slot it
   wants (Cover Flow's two, with a voice file, are the last). Held, a car's
   cover is made without the reader (usbstack/iap2/artwork.c). */
void album_header_reader_hold(void);
void album_header_reader_release(void);
bool album_header_reader_held(void);
struct itunesdb_art;
/* Starts the reader's thread, which reads the covers of lists' rows too, if
   it isn't on; false if it couldn't be. */
bool album_header_reader_start(void);
/* The same for the menus' cover, leaving on the thread that moves it: its
   caller has seen a slot free for each. */
bool album_header_reader_start_beside(void);
/* On the reader's thread: where an album's cover is, by one of its songs'
   number in the database; 1 found, 0 none, -1 not known, as with the
   database busy. */
int album_header_find_art(int32_t song, struct itunesdb_art *art);
/* Whether the header would show a cover for the album of this song, as
   album_header_find_art() finds, by the covers' indexes in memory, no picture
   read: 1, 0 none, -1 not known. On any thread, the lookup's buffers held by
   a lock; it may wait as album_header_find_art() does. */
int album_header_song_cover(int32_t song);
/* Returns the song whose cover is the album's, of the table of years
   (album_years.h), as its header, its row and Cover Flow show it; for a
   name's merged compilations, one album, the first of them's. It is the
   album's first song in the database, unless Updating Library found that it
   has no cover and another of its first 8 songs, by disc and track, has one:
   then that one, from the table it kept (below). -1 for none. From memory,
   nothing looked through: on any thread. */
int32_t album_header_cover_song(int no);
/* Finds those songs at Updating Library, as the rows' covers are made
   (list_covers_make()), for albums whose first song has no cover: nos[] has
   n albums' numbers, each the first of a name's compilations if it's one, in
   their order; songs[] gets their songs, the first for one without a cover.
   Each pass over the database, which lets the other threads run, takes as
   many albums as room's size bytes hold at 68 bytes each; go_on(done) is
   asked between every 16 albums' lookups, false to stop, then false here. */
bool album_header_cover_songs(const int *nos, int n, int32_t *songs,
                              void *room, size_t size,
                              bool (*go_on)(int done));
/* Writes the table of those whose song isn't the first's, once they're found,
   for the database of commitid. */
bool album_header_cover_table_write(const int *nos, const int32_t *songs,
                                    int n, int commitid);
/* Whether the file is of the database and the table of years as they are
   now; if not, the rows' covers are made again. */
bool album_header_cover_table_current(void);
/* Takes the table into memory with the rows' covers' index
   (list_covers_load()), never while music plays. */
void album_header_cover_table_load(void);
struct mp3entry;
/* For a song with no cover of its own nor one of its album by its names
   (itunesdb_find_track_art()): gets its album's cover into art, false for
   none. From memory, the song by its entry or its file; kept for the song
   asked last, so that Now Playing's redraws don't look it up again. Now
   Playing's, the car's and the menus' cover of the song playing use it. */
bool album_header_album_art(const struct mp3entry *id3, const char *path,
                            struct itunesdb_art *art);

#endif /* _ALBUM_HEADER_H_ */
