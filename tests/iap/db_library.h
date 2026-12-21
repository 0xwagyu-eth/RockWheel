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
#ifndef TESTS_IAP_DB_LIBRARY_H
#define TESTS_IAP_DB_LIBRARY_H

#include <stdbool.h>
#include <stdint.h>

/* A stand-in for tagcache.c that the car's lists read: a library made from a
   seed, each tag's names in a sorted file of its own whose seeks the songs
   hold, as tagcache.c has them. It is searched as tagcache.c searches, in
   memory or from the disk, and gives each name once with tagcache.c's own
   add_uniqbuf(), which make_uniq_src.py takes from the tree. */

struct lib_counts {
    long searches;   /* tagcache_search()es */
    long nexts;      /* tagcache_get_next()s that gave a name */
    long scanned;    /* songs a filtered search looked at */
    long holds;      /* searches open now */
};
extern struct lib_counts lib_counts;

/* The library's switches, which the test sets. */
extern bool lib_ram;     /* in memory: names' marks, kinds, a song's numbers */
/* Kinds read 0 from a search off the disk, as tagcache.c's do (ram_kind()).
   Only the load's case sets it, outside the sections base and tree compare. */
extern bool lib_kinds_ram_only;
extern bool lib_usable;
extern bool lib_busy;    /* a commit: tagcache_search_would_wait() */
extern int  lib_commitid;
/* The least bytes each name of a tag's file takes, from the next lib_make(). */
extern int  lib_spread;
/* Raises the commit id, as a commit of the same songs would, at the start of
   the Nth tagcache_search() from now (0: none). */
extern int  lib_commit_in;

/* Makes the library again from the start. huge_artists: a genre with that
   many artists, each of two songs of its own. */
void lib_make(unsigned seed, int huge_artists);
int  lib_songs(void);
/* A song's name for a tag; NULL, and lib_number()'s -1, for an index outside
   the library. */
const char *lib_name(int idx, int tag);
long lib_number(int idx, int tag);
int  lib_kind(int idx);
bool lib_deleted(int idx);
/* Marks a song deleted, as the UI's Delete leaves it until a commit, and
   counts the change in tagcache_states_generation(). */
void lib_delete(int idx);
/* Changes a song's title as a commit does: the tag files are made again and
   the commit's id raised. */
void lib_retitle(int idx, const char *title);

#endif
