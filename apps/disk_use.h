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
#ifndef _DISK_USE_H
#define _DISK_USE_H

#include <stdbool.h>
#include <stdint.h>

/* The disk's use by kind, which About's capacity bar shows: the bytes of
   the audio files and of the photos Finder syncs (disk_use.c). Counted at
   Updating Library when a count is owed, never as About opens: after each
   USB session, at a boot with none kept, as the first of a firmware that
   had none, and at one that finds the disk changed without RockWheel. */

/* As USB connects, before the computer has the disk: drops the count kept,
   so that a boot before the next count makes one. */
void disk_use_usb_connected(void);
/* As the computer has let the disk go: a count is owed. */
void disk_use_usb_ended(void);
/* The database is about to change, which makes the count kept outdated. Called
   by the thread that changes it; the main thread then calls
   disk_use_library_changed(). */
void disk_use_outdated(void);
void disk_use_library_changed(void);
/* For the library check's walk of every song's file (tagcache.c):
   disk_use_counts() says whether the count's own walk would take the file at
   path for audio, database.ignore aside; disk_use_songs() then gives those
   files' bytes to the next count, or forgets them as a walk begins. A file of
   2 GB or more counts as empty. */
bool disk_use_counts(const char *path);
void disk_use_songs(bool known, uint64_t bytes);
/* If the disk changed without RockWheel, as in a disk mode entered with the
   buttons, by the stamps kept or the songs' bytes given last, the free space's
   count is owed (free_space.c). From the main thread, before that count;
   disk_use_count() looks too. */
void disk_use_look(void);
/* Whether a count is owed. */
bool disk_use_due(void);
/* Makes the count if one is owed or the songs' bytes given last aren't those
   kept. From the main thread, by Updating Library. progress and go_on may be
   NULL: progress is given the number of files met, and go_on's false stops the
   walk, the count still owed. True once none is owed. */
bool disk_use_count(void (*progress)(unsigned long files), bool (*go_on)(void));
/* For an audio file the iPod removes itself, an episode: disk_use_removing()
   takes its size before its remove(), disk_use_removed() takes it off the
   count after it, and disk_use_flush() writes the count once a deletion of
   one or many is over. */
void disk_use_removing(const char *path);
void disk_use_removed(void);
void disk_use_flush(void);
/* Gets the last count, from memory or, once after a boot, from its file;
   false while none holds, as before the first count or while one is owed. */
bool disk_use_get(uint64_t *audio, uint64_t *photos);

#endif
