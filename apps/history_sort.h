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
/* A Listening History build's records kept on the disk: fixed-size records
   written and read again in order, or sorted; in the caller's memory while
   they fit, else through scratch files of their own (XS_DIR), which no
   other module opens. Records last for one build only and are in the CPU's
   own layout. */
#ifndef _HISTORY_SORT_H_
#define _HISTORY_SORT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef XS_DIR
#include "listening_history.h"
#define XS_DIR HISTORY_DIR
#endif

#define XS_REC_MAX   256         /* a record's size at most, bytes */
#define XS_FILES     64          /* most scratch files at once */
/* Scratch descriptors open at most, the least recently used closed for
   another: the fonts and the playlist keep theirs of MAX_OPEN_FILES open. */
#define XS_FDS       6
#define XS_RUNS_MAX  64          /* most runs one merge takes */

/* Removes every scratch file: at each phase's start, those a power cut
   left, and at a build's end. */
void xs_clean(void);
/* Begins a build's records: xs_clean(), then stop() is asked every
   XS_STOP_EVERY records the calls below put, get or merge, until the next
   xs_clean(). Once it says to stop, every call fails as at a disk error,
   and xs_stopped() tells which. */
#define XS_STOP_EVERY 4096
void xs_begin(bool (*stop)(void));
/* Whether a scratch file couldn't be made, written or read since
   xs_clean(), or the build was stopped; the disk is full, as a rule. */
bool xs_failed(void);
bool xs_stopped(void);

/* Records written, then read from the first, as often as rewound. */
struct xs_seq
{
    uint32_t rec;
    uint8_t *buf;
    size_t cap, len, at;         /* the buffer, bytes in it, read from */
    int file;                    /* its scratch file, -1 none yet */
    uint64_t count, done;        /* records written, read */
    bool reading;
};

void xs_seq_open(struct xs_seq *q, uint32_t rec, void *buf, size_t cap);
bool xs_seq_put(struct xs_seq *q, const void *r);
/* Ends any writing and reads again from the first record. */
bool xs_seq_rewind(struct xs_seq *q);
/* Returns the next record, or NULL past the last or if it couldn't be read
   (then xs_failed()). */
const void *xs_seq_get(struct xs_seq *q);
void xs_seq_close(struct xs_seq *q);
/* Writes every record put to the scratch file and lets the buffer go, to
   be read later through another (xs_seq_unpark()). The file is closed
   meanwhile, as descriptors are few (MAX_OPEN_FILES). */
bool xs_seq_park(struct xs_seq *q);
/* Reads a parked sequence from its first record through buf. */
bool xs_seq_unpark(struct xs_seq *q, void *buf, size_t cap);

/* Bytes appended and read again from anywhere: strings by their offset. */
struct xs_blob
{
    uint8_t *buf;
    size_t cap, len;             /* the write buffer, bytes in it */
    uint8_t *rbuf;               /* what was read, from rat on */
    size_t rcap, rlen;
    uint64_t rat;
    int file;
    uint64_t size;               /* bytes appended */
};
void xs_blob_open(struct xs_blob *b, void *buf, size_t cap);
/* Makes reads of the file go through rbuf, rcap bytes at a time, which
   suits reading offsets in order. */
void xs_blob_reader(struct xs_blob *b, void *rbuf, size_t rcap);
/* Appends n bytes; returns their offset, or -1. */
int64_t xs_blob_put(struct xs_blob *b, const void *p, size_t n);
/* Reads n bytes from at, as written; false if they couldn't be read. */
bool xs_blob_get(struct xs_blob *b, uint64_t at, void *p, size_t n);
void xs_blob_close(struct xs_blob *b);

/* A sort's order: cmp must order any two records (none equal), as the runs
   are merged without regard to which came first. */
typedef int (*xs_cmp)(const void *a, const void *b);

struct xs_run
{
    uint64_t at, end;            /* bytes in the file */
    uint8_t *buf;
    size_t len, pos;
};

/* The runs, the heap and the record xs_sort_get() gave live at the start
   of the sort's buffer, XS_SORT_META bytes of it at most, so that a sort
   costs little of the caller's stack: the tagcache thread's is small. */
struct xs_sort
{
    uint32_t rec;
    xs_cmp cmp;
    uint8_t *buf;
    size_t cap, len, pos;
    int file;
    uint64_t count;
    int n_runs;
    struct xs_run *runs;         /* XS_RUNS_MAX */
    uint8_t *heap;               /* XS_RUNS_MAX */
    uint64_t *out;               /* XS_REC_MAX bytes */
    int n_heap;
    bool merging, ended;
};
#define XS_SORT_META (XS_RUNS_MAX * sizeof(struct xs_run) + XS_REC_MAX \
                      + XS_RUNS_MAX + 8)

/* A merge of many runs needs a cap of at least
   2 * XS_READ_MIN + XS_SORT_META. */
#define XS_READ_MIN  (16 * 1024)

void xs_sort_open(struct xs_sort *s, uint32_t rec, xs_cmp cmp, void *buf,
                  size_t cap);
bool xs_sort_put(struct xs_sort *s, const void *r);
/* Ends the input; the records are then read in order. */
bool xs_sort_end(struct xs_sort *s);
const void *xs_sort_get(struct xs_sort *s);
void xs_sort_close(struct xs_sort *s);

#endif /* _HISTORY_SORT_H_ */
