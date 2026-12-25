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

/* ROCKBOX_DIR "/health.log" records what went wrong, for someone whose iPod
   misbehaves to send. A line names no song, path or album, except for its
   owner to find a song whose tags the library couldn't read, one deleted on
   the iPod whose database entry couldn't be written (tagcache.c), one that
   didn't play (health_note_song()), a folder of Finder's, named by the sync
   app, that an import's scan couldn't read (itunesdb.c, "import: songs of
   Finder's "), and albums whose covers were found to be noise (itunesdb.c).
   Nothing in it identifies the iPod itself. */

/* The RockWheel app reads health.log and health.old.log: its report of the
   damaged files, and Send Logs' hiding of names, go by these lines, by how
   each begins and where its path or names stand. Change them only with the
   app; a new line beside them costs it nothing. Each flush begins with
   "--- YYYY-MM-DD HH:MM:SS, <n> s after start, <rbversion>" (the date left
   out where the clock isn't set); a note after it with the seconds since
   start and a space, then:
   - "library check: an unreadable song of ", "library check: an unreadable
     song's size not read: ", "library check: unreadable as before, not
     parsed: ", "library scan: unreadable as before, not parsed: " and
     "library check: unreadable songs left out " (tagcache.c);
   - where a check begins and ends, by which the app tells the songs the
     last one left out: "library check: changed (" (fp_check_skip()),
     "library check: no fingerprint (" (fp_check_skip(), fp_files_now()),
     "library check after the import, " (fp_chain_due()), "library check:
     fingerprint saved", "library check: fingerprint not saved" and
     "library check: fingerprint not written" (fp_check_end());
   - "library check: the damaged files' list not written" (damaged_end()),
     which tells the app that a missing list was removed for a failure;
   - "scan: <format> file of <n> bytes" (tagcache.c, the scan's guard);
   - "codec: a song not played, its tags not made out" (playback.c), and
     "codec: <format> ended on an error before any sound", "... on the CPU
     after sound began" (codec_thread.c) and "... on the COP after sound
     began" (codec_cop.c), each a song's path after ": " at its end
     (health_note_song()); but the COP's, once health_note_song() has no
     room, comes once a format with no path (health_note());
   - "covers: <n> frames looked like noise, of <n> albums: " and "covers:
     the slides the check found made of noise were of <n> albums: "
     (itunesdb.c), the albums' names after it;
   - "usb: the disk given back with" or "without an eject" (health_log.c);
   and without the seconds, "<n> more lines found no room" and "<n> more
   failed plays of songs not named" (health_flush()). A path ends its line,
   its start maybe cut to "...". The library check's list of every damaged
   file it leaves out, ROCKBOX_DIR "/damaged.txt", has a format of its own,
   which the app reads too: tagcache.c, at DAMAGED_FILE. Unlike these
   lines, it names each file by its whole path. */

/* Adds a line, kept in memory with the seconds since boot. Call it from the
   CPU's threads only, never from an interrupt or the COP; it allocates
   nothing and touches no file. */
void health_note(const char *fmt, ...) ATTRIBUTE_PRINTF(1, 2);

/* Adds a line of a song that didn't play, as health_note(): fmt's text, then
   ": " and the end of its path. Each song is named once until the next flush,
   8 songs at most in 640 bytes of lines, so the other notes keep their room;
   the flush counts the failed plays of songs past that, or whose line found
   the notes full, on a line of its own. Returns true for a song named, now or
   before, false for one counted instead. */
bool health_note_song(const char *path, const char *fmt, ...)
    ATTRIBUTE_PRINTF(2, 3);

/* Counts one more of a kind of event, by its name, a string that lasts (a
   literal). The kinds counted since boot go on one line at the flush when
   one has grown. CPU threads only; HEALTH_TALLIES kinds at most, any more
   dropped; it allocates nothing and touches no file. */
#define HEALTH_TALLIES 6
void health_tally(const char *name);

/* A clock in microseconds for health_step_time(), whose differences are
   right across its wrap. */
unsigned long health_usec(void);
/* Counts one more step of a kind, from since (health_usec()) to now, by its
   name, a string that lasts (a literal). Each kind's count and least, average
   and most time since the last flush go in the notes as the flush begins, as
   "<name>: <count>, <least> to <most> ms, <average> ms on average". CPU
   threads only; HEALTH_STEP_KINDS kinds at most, any more dropped; it
   allocates nothing and touches no file. */
#define HEALTH_STEP_KINDS 4
void health_step_time(const char *name, unsigned long since);

/* Gets the FAT's sectors read from the disk one at a time since boot and
   their time in microseconds, 0 where the target can't tell; a step's are
   those after it less those before (fat.c). Both are 0 without fat.c, as in
   the simulator. */
void health_fat_reads(unsigned long *reads, unsigned long *us);
/* Adds a line of the n steps' counts, as "<what>, FAT sectors read one at a
   time: <name> <reads> in <seconds> s, ...", for the steps with any; none
   without. It shows what Updating Library's steps cost on an iPod whose card
   is slow at small reads. */
void health_note_fat_reads(const char *what, const char *const *names,
                           const unsigned long *reads,
                           const unsigned long *us, int n);

/* Adds a line of the volume's free clusters, as USB connects, before the
   flush; the first flush since boot adds one itself if none came before. */
void health_note_free(void);

/* Writes the lines since the last flush: from system_flush(), so as USB
   connects and at power off, and as the iPod falls asleep (SYS_SLEEP_FLUSH,
   misc.c); not during use. */
void health_flush(void);
#ifdef HAVE_SLEEP_LOG
/* SYS_SLEEP_FLUSH's flush: health_flush(), without writing the sleep just
   begun as going on (powermgmt_sleep_log()). */
void health_sleep_flush(void);
#endif

/* Called as the computer lets the disk go and the volume is mounted again.
   The computer's time is left out of the next line of the CPU's clocks, the
   USB stack's boost being no use of the iPod's. A line tells, with what the
   marks read, when it wrote and gave the disk back without an eject, left
   FAT[1] marked in use or with a disk error, or FAT[1] couldn't be read
   (usb_storage_session_ended(), fat_host_marks()). */
void health_usb_ended(void);

/* At boot, once the disk has been read: adds a line with the disk DMA's
   registers as they were before this firmware set them */
#ifdef ATA_DMA_RANGE
void health_note_set_up(void);
#else
static inline void health_note_set_up(void) {}
#endif

/* At boot, after restart_mark_boot(): adds two "restart: " lines if a reset
   ended the last boot in a USB session's record (restart_mark.h): in the
   session, after its end, on the way into a new firmware or in its start, or
   ROLO's own when the COP didn't answer; or of this boot, if it came by that
   restart's ROLO. Its times "after the eject" count from the session's end
   if no eject came first. Nothing without HAVE_RESTART_MARK. */
void health_note_restart(void);

#endif
