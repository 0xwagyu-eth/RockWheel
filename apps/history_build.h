/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 Sergei Sarkisian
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
#ifndef _HISTORY_BUILD_H_
#define _HISTORY_BUILD_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "listening_history.h"

/* Listening History's report, made from the plays the logger writes
   (listening_history.h) and from what the database and Finder say of their
   songs, as the files of HISTORY_DIR beside the plays (history_cache.h has
   their formats and readers). Every file is whole at any point: caches are
   written under ".new" and renamed, sources are only appended to, and
   state.dat, written last, records what the caches were made of. */

#ifdef HAVE_LISTENING_HISTORY

/* Called by tagcache.c on its thread, in its memory (allocate_tempbuf()):
   history_phase_a() before a sync's import changes the database and
   itunesdb_ids.dat, so that a song the sync deletes keeps its name;
   history_snapshot() after Finder's counts exchange (macplays.dat);
   history_build() on a request, with the music stopped. stop() says to give
   way (USB, a power-off, a sync, a cancel). Each returns at once with the
   setting off. */
void history_phase_a(void *buf, size_t size, bool (*stop)(void));
void history_snapshot(void *buf, size_t size, bool (*stop)(void));
void history_build(void *buf, size_t size, bool (*stop)(void),
                   volatile int *done, volatile int *total);

/* history_request()'s answers. */
enum history_request_result
{
    HISTORY_REQUEST_FRESH = 0, /* the report is up to date: show it */
    HISTORY_REQUEST_BUILDING,  /* asked for; see history_build_state() */
    HISTORY_REQUEST_OFF,       /* the setting is off */
    HISTORY_REQUEST_BUSY,      /* the music wouldn't stop: ask again */
    HISTORY_REQUEST_FAILED,    /* a source has a later format:
                                  nothing made, the music untouched */
};
/* On the UI thread: whether the report must be made again before it is
   shown (a source changed, a cache is missing or of another size, the year
   turned, or it was never made). Reads the sources through a small stack
   buffer and takes no memory, so it may run with music playing; it reads
   about the size of the plays files. */
bool history_report_stale(void);
/* On the UI thread, with the report stale: asks the database's thread for
   a build. Music playing or paused is stopped first, as Stop does, its
   place kept for Play, and *music_stopped says so. The build takes the
   memory once the music has stopped; meanwhile a start, by the dock or a
   car too, is turned away, as during a database commit. */
int history_request(bool *music_stopped);

/* A build's state, from history_build_state(): HISTORY_BUILD_RUNNING with
   done of total steps until it ends, as tagcache_get_import() reports for
   TAGCACHE_IMPORT_HISTORY. The report is shown only after
   HISTORY_BUILD_DONE. */
enum history_build_state
{
    HISTORY_BUILD_IDLE = 0,
    HISTORY_BUILD_RUNNING,
    HISTORY_BUILD_DONE,
    HISTORY_BUILD_CANCELLED,   /* by history_build_cancel(), USB, a sync */
    HISTORY_BUILD_FAILED,      /* no memory or a full disk; see health.log */
};
int history_build_state(int *done, int *total);
/* Stops the build at its next step, every file whole; the next request goes
   on from what was finished. */
void history_build_cancel(void);
/* Whether the database's thread is inside history_build(), which may write
   into the folder until it returns. */
bool history_build_busy(void);

/* For tagcache.c's thread: set the state as a build starts and ends, and
   report a cancel. */
void history_build_began(void);
void history_build_ended(int state);
bool history_build_cancelled(void);
/* At USB, on the database's thread, as the queue's posts are dropped: a
   requested build counts as cancelled. */
void history_build_dropped(void);

#endif /* HAVE_LISTENING_HISTORY */
#endif /* _HISTORY_BUILD_H_ */
