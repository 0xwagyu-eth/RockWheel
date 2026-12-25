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
#ifndef _LISTENING_HISTORY_H_
#define _LISTENING_HISTORY_H_

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "metadata.h"
#include "scrobbler.h"

/* Listening History: every play, Last.fm on or not, as a record of 16 bytes
   appended to HISTORY_DIR "/plays-YYYY.dat", the year of its start. The
   file's format is fixed from the first release that writes it:

     head, 16 bytes: "RWHP", u16 version 1, u16 head size 16, u32 count 0
                     (records = (size - 16) / 16), u32 crc 0
     record, 16 bytes, little-endian:
       0  u64 key     itunesdb_path_hash() of the file played
       8  u32 start   local seconds since 2000-01-01 00:00:00 as the play
                      began, 0 with the clock unset
       12 u16 heard   seconds heard, seeks and a resume's replay left out,
                      at most 65535
       14 u8  flags   HISTORY_* below
       15 u8  0

   The scrobbler measures a play and says where it ends (scrobbler.c); the
   records wait in memory taken with the setting on, with the music stopped,
   and go to the disk at its own idle, never waking it, and at USB, at
   power-off and as the iPod goes to sleep. The pages are drawn in colour,
   from the covers (history_screen.c): without HAVE_LCD_COLOR there are
   neither pages nor records. */
#if defined(HAVE_SCROBBLER) && defined(HAVE_LCD_COLOR)
#define HAVE_LISTENING_HISTORY

#define HISTORY_DIR         ROCKBOX_DIR "/history"
/* The setting's default. */
#define HISTORY_DEFAULT     true

/* The database counted it as a play (tagtree.c). */
#define HISTORY_COUNTED     0x01
/* Left before its end: Next, Previous, or other music chosen. */
#define HISTORY_SKIPPED     0x02
/* Played to its end. */
#define HISTORY_ENDED       0x04
/* Its list played in a shuffled order, by songs or by albums. */
#define HISTORY_SHUFFLE     0x08
/* Stopped in the middle by USB, a power-off, a sleep or anything else the
   music then went on from: the rest, resumed within the scrobbler's window,
   is the next record of the same key, with HISTORY_CONTINUED. */
#define HISTORY_CUT         0x10
#define HISTORY_CONTINUED   0x20
/* A play with neither SKIPPED nor ENDED nor CUT was sought back to 0:00
   and began again, as a play of its own. */

/* Called at boot, at each settings_apply() and as the setting's callback.
   The memory, about 4.3 KB, is taken only with the music stopped, so that
   the audio buffer gives way to nothing. Switched on while music plays, or
   refused, it is taken as music next starts from stopped (history_start()),
   or at one of those before. Switched off, the memory goes once what waits
   in it is written. */
void history_apply(bool on);
/* Called by playback.c's audio_play() and audio_play_paused() on the
   starting thread, before the start is sent. */
void history_start(void);
/* Called by scrobbler.c on the audio thread: a play begins (begin_play());
   a track begins, true and *floor the place a stopped play goes on from if
   it is that play's rest; a play ends, with its TRACK_FINISH flags, the ms
   heard and whether a stop left it in the middle; the music stopped, or
   sounds for the first time since its track began (first). */
void history_begin(void);
bool history_track_change(const struct mp3entry *id3, unsigned long *floor);
void history_track_finish(const struct mp3entry *id3, unsigned int flags,
                          unsigned long heard, bool stopped);
void history_stopped(void);
void history_sounds(void);
/* Called by tagtree.c on the audio thread, as the database counts the play
   that just ended. */
void history_counted(const struct mp3entry *id3);
/* Writes what waits, and the play a stop left in the middle as CUT: at USB,
   at power-off and as the iPod goes to sleep (misc.c, tagcache.c). */
void history_flush(void);
/* Clear Listening History: removes every file of HISTORY_DIR, what waits in
   memory and the play under way; a report being made is stopped first. */
void history_clear(void);
/* Local seconds since 2000 by the clock, 0 when it is unset; its year in
   *year: with the clock unset, the last one it gave since boot, else the
   firmware's. */
uint32_t history_now(int *year);
#else
static inline void history_apply(bool on) { (void)on; }
static inline void history_start(void) {}
static inline void history_counted(const struct mp3entry *id3) { (void)id3; }
static inline void history_flush(void) {}
static inline void history_clear(void) {}
/* The scrobbler's calls, which a greyscale screen makes without the history. */
static inline void history_begin(void) {}
static inline bool history_track_change(const struct mp3entry *id3,
                                        unsigned long *floor)
{ (void)id3; (void)floor; return false; }
static inline void history_track_finish(const struct mp3entry *id3,
                                        unsigned int flags,
                                        unsigned long heard, bool stopped)
{ (void)id3; (void)flags; (void)heard; (void)stopped; }
static inline void history_stopped(void) {}
static inline void history_sounds(void) {}
#endif

#endif /* _LISTENING_HISTORY_H_ */
