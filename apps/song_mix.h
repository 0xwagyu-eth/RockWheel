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

#ifndef _SONG_MIX_H_
#define _SONG_MIX_H_

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Start Mix: a mix of the library's music like a seed song, drawn as make()
   in song_mix.c says and played as Smart Mixes' are (PLAYLIST_FLAG_MIX).
   Nothing is taken from the heap, the core or buflib, nor the plugin buffer,
   which Cover Flow may hold: all is worked out in the room the playlist keeps
   for its shuffles (playlist_room_lend()), the music playing on meanwhile. */

/* Whether a file is a song of the library's music in the database in memory,
   which a mix can start from. */
bool song_mix_possible(const char *path);
/* Makes the mix of path's song and starts it. If that song plays (or is
   paused), it plays on with the mix after it, as if it had begun the mix;
   other music stops, and the mix starts at the song. True if it started, else
   a splash said why. With after, as music stopped after the song (After an
   Album), the song comes at the first round's end, or near it where that parts
   two songs of an artist (mix_order()); made unseen, with no splash. */
bool song_mix_start(const char *path, bool after);
/* Makes a song's mix again as a resume loads it (smart_mix_resume()), the
   music stopped and the library changed since: by its record's conditions,
   with keep, if given, the song to go on with while it still meets them. The
   new mix is then the current playlist, not started. Returns the place to
   resume at, *kept whether that is keep's; SONG_MIX_UNMADE if no song meets
   them or it couldn't be made, the playlist then as it was. */
#define SONG_MIX_UNMADE (-2)
int song_mix_remake(const char *conditions, const char *keep, bool *kept);
/* Makes unseen, with the music stopped and in the same room, the mix of a line
   of conditions with all its songs, as Smart Mixes' own of a genre, a family
   or a decade: the current playlist, not started, played as theirs. masks()
   may read the entries' bytes of Smart Mixes' table into to and give the bit
   of the line's songs, else a pass over the library finds them; it has the
   room before to, of size, until it returns. With no line, only the songs
   masks() gives, as for an own smart playlist's page (smart_mix.c). Returns
   the first place, or SONG_MIX_UNMADE with the playlist as it was. */
int song_mix_of(const char *conditions,
                int (*masks)(uint8_t *to, int entries, char *room,
                             size_t size));
/* Counts the library's music in the same room as smart_library_counts()
   does, calling each() the same way; false if it can't be counted there. */
bool song_mix_counts(int least,
                     void (*each)(int by, unsigned value, const char *name,
                                  int songs, void *data),
                     void *data);

#endif /* _SONG_MIX_H_ */
