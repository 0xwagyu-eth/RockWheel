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
#ifndef _ALBUM_COPYRIGHT_H_
#define _ALBUM_COPYRIGHT_H_

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* The copyright of each song that has one, "(P) 2009 Label", for the line
   under an album's songs, by the hash of the song's path
   (itunesdb_path_hash()). Made at Updating Library and read from the disk
   as an album opens; nothing is kept in memory. Finder's songs' come from
   iTunesDB (mhod 39), the others' from their tags (TCOP, cprt, COPYRIGHT,
   the ASF header's). */

/* Bytes of a song's text at most, with its end; the line shows 3 rows at
   most. */
#define ALBUM_COPYRIGHT_MAX 512

/* Finder's, written whole by each import as it reads the tracks: begun
   with the stamp of the iTunesDB read; each track's text as it is read
   (returns its place in the file, 0 for none; a text the same as one of the
   last few given has that one's place); then each track that has one, in
   the order of their hashes; then ended, ok if all of iTunesDB was read,
   else the file before stays. */
void album_copyright_finder_begin(uint32_t db_size, uint32_t db_mtime);
uint32_t album_copyright_finder_text(const char *text);
void album_copyright_finder_song(uint64_t hash, uint32_t text);
void album_copyright_finder_end(bool ok);

/* The others', on the database's thread: each song's text as the scan
   reads its tags (NULL or "" for none now), then closed as the scan ends,
   whole or cut: false if notes were lost. Those written are kept for the next
   scan, which reads the lost ones' songs again if this one's were not taken.
   If they were, no later scan would until they change: the caller forgets the
   notes and has every song's tags read again once. Merged into their file
   after a whole scan, nothing allocated while music plays; put off, they are
   kept for the next scan's end. */
void album_copyright_scan_song(uint64_t hash, uint32_t mtime, const char *text);
bool album_copyright_scan_close(void);
void album_copyright_scan_forget(void);
void album_copyright_scan_merge(void);

/* Copies a song's copyright, by the hash of its path, into buf; false for
   none. A Finder song's is found only with the iTunesDB of the file's
   stamp, so none between a sync and its import; another's only while its
   file has mtime, the time it had when the scan read its tags. Any thread;
   a few short reads of the disk. */
bool album_copyright_find(uint64_t hash, bool finder, uint32_t mtime,
                          char *buf, size_t size);

#endif /* _ALBUM_COPYRIGHT_H_ */
