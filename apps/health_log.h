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
#ifndef _HEALTH_LOG_H
#define _HEALTH_LOG_H

#include <stdbool.h>
#include "gcc_extensions.h"

/* What went wrong, in ROCKBOX_DIR "/health.log", for someone whose iPod
   misbehaves to send: no song's name or path goes in a line, but for its
   owner to find that of a song whose tags the library couldn't read, or one
   deleted on the iPod whose entry in the database couldn't be written
   (tagcache.c), or one that didn't play (health_note_song()); no album's
   name, but those whose covers were found to be noise (itunesdb.c); nor
   anything that tells the very iPod. */

/* A line, kept in memory with the seconds since boot. From threads of the
   CPU only, never from an interrupt or the COP; allocates nothing and
   touches no file. */
void health_note(const char *fmt, ...) ATTRIBUTE_PRINTF(1, 2);

/* A line of a song that didn't play: fmt's text, then ": " and the end of
   its path. Once a song, as many as 8, in 640 bytes of lines, until the
   next flush, the rest of the notes keeping their room; the flush counts
   the failed plays of songs past that, and of any whose line found the
   notes full, each play, on a line of its own. True for one named, now or
   before; false for one counted instead. As health_note(). */
bool health_note_song(const char *path, const char *fmt, ...)
    ATTRIBUTE_PRINTF(2, 3);

/* One more of a kind of event, by its name, a string that lasts (a
   literal): the kinds counted since boot go on one line at the flush when
   one has grown. From threads of the CPU only; HEALTH_TALLIES kinds at most,
   any more dropped. Allocates nothing and touches no file. */
#define HEALTH_TALLIES 6
void health_tally(const char *name);

/* The FAT's sectors read from the disk one at a time since boot, and their
   time in microseconds, 0 where the target can't tell: a step's are those
   after it less those before (fat.c). Both 0 without fat.c, as in the
   simulator. */
void health_fat_reads(unsigned long *reads, unsigned long *us);
/* A line of each step's of those, as "<what>, FAT sectors read one at a time:
   <name> <reads> in <seconds> s, ...", for the n steps with any; none
   without. For Updating Library's steps: what Cover Flow's slides and the
   covers cost on an iPod whose card is slow at small reads. */
void health_note_fat_reads(const char *what, const char *const *names,
                           const unsigned long *reads,
                           const unsigned long *us, int n);

/* A line of the volume's free clusters: as USB connects, before the flush;
   the first flush since boot adds one itself if none came before */
void health_note_free(void);

/* The lines since the last time, written: from system_flush(), so as USB
   connects and at power off, and as the iPod falls asleep (SYS_SLEEP_FLUSH,
   misc.c); not during use */
void health_flush(void);
#ifdef HAVE_SLEEP_LOG
/* SYS_SLEEP_FLUSH's: health_flush(), the sleep just begun not written as
   going on (powermgmt_sleep_log()) */
void health_sleep_flush(void);
#endif

/* As the computer lets the disk go, the volume mounted again: the time it
   had it is left out of the next line of the CPU's clocks, the USB stack's
   boost being no use of the iPod's; and a line when it wrote and gave the
   disk back without an eject, or left FAT[1] marked in use or with a disk
   error, or FAT[1] couldn't be read, with what the marks read
   (usb_storage_session_ended(), fat_host_marks()) */
void health_usb_ended(void);

#endif
