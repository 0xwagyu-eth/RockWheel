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
/* What history_build.c and history_years.c share while a build runs: not
   for other files */
#ifndef _HISTORY_INT_H_
#define _HISTORY_INT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "genres.h"
#include "history_cache.h"

/* the record of a plays file (listening_history.h) */
#define HB_RECORD             16
#define HB_PLAYS_HEAD         16
/* the years a build covers at most, from the first plays file's */
#define HB_YEARS_MAX          100
/* a song of unknown length counts this long in estimates (ms) */
#define HB_UNKNOWN_LENGTH     225000u

static inline uint16_t hb_le16(const uint8_t *p)
{
    return p[0] | p[1] << 8;
}
static inline uint32_t hb_le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline uint64_t hb_le64(const uint8_t *p)
{
    return hb_le32(p) | (uint64_t)hb_le32(p + 4) << 32;
}
static inline void hb_put16(uint8_t *p, uint16_t v)
{
    p[0] = v;
    p[1] = v >> 8;
}
static inline void hb_put32(uint8_t *p, uint32_t v)
{
    hb_put16(p, v);
    hb_put16(p + 2, v >> 16);
}
static inline void hb_put64(uint8_t *p, uint64_t v)
{
    hb_put32(p, v);
    hb_put32(p + 4, v >> 32);
}

/* The build's memory: taken from the bottom, given back to a mark; and
   from the top, for what a file being made needs meanwhile, as the file
   grows at the bottom */
void *hb_take(size_t size);
size_t hb_mark(void);
void hb_release(size_t mark);
void *hb_take_top(size_t size);
size_t hb_top_mark(void);
void hb_top_release(size_t mark);
extern bool hb_short;            /* a take found too little */

/* the crc of a run of u32s, from crc */
uint32_t hb_crc32(uint32_t crc, uint32_t v);

/* a file written whole: <name>.new, then over the old one. False, nothing
   left behind, if it couldn't be. */
bool hb_write_file(const char *name, const void *data, size_t size);
/* a cache's common head, its crc of the rest */
void hb_head(uint8_t *data, size_t size, uint32_t magic, uint16_t version,
             uint16_t head, uint32_t count);

/* A song, as songs.dat has it, and its names */
struct hb_songs
{
    uint8_t *entries;            /* count of HISTORY_SONG_SIZE */
    uint32_t count;
    const char *pool;            /* songs-names.dat's pool */
    uint32_t pool_used;
    uint32_t crc;                /* songs.dat's head crc, as written */
    uint32_t created;
};
static inline const uint8_t *hb_song(const struct hb_songs *s, uint32_t i)
{
    return s->entries + (size_t)i * HISTORY_SONG_SIZE;
}
static inline const char *hb_name(const struct hb_songs *s, uint32_t off)
{
    return off < s->pool_used ? s->pool + off : "";
}
#define HB_S_ID      0
#define HB_S_LENGTH  8
#define HB_S_YEAR    12
#define HB_S_FLAGS   14
#define HB_S_TITLE   16
#define HB_S_ARTIST  20
#define HB_S_ALBUM   24
#define HB_S_ALBUM_ARTIST 28
#define HB_S_GENRE   32
#define HB_S_PATH    36

/* A name's key, as artists and albums are told apart by: ASCII letters in
   lower case, spaces run together and trimmed; FNV-1a-32 */
uint32_t hb_key(const char *s);

/* Each song's genres, from genres.dat: the shown genres of its genre
   string, music only */
struct hb_genres
{
    uint16_t *first;             /* a song's first member, or 0xffff */
    uint8_t *n;                  /* its members */
    uint8_t *flags;              /* HISTORY_GENRE_* */
    uint16_t *members;           /* shown genres */
    struct genre_table table;
    bool have_table;
};

/* What the years are made of: each song's id resolved, a song's index or
   HB_NO_SONG for each key of the plays */
#define HB_NO_SONG 0xffffffffu
struct hb_input
{
    struct hb_songs *songs;
    struct hb_genres *genres;
    uint16_t *ratio;             /* each song's ratio x 32768 */
    uint32_t (*resolve)(uint64_t key);
    uint32_t (*song_of_id)(uint64_t id);
    /* the plays files, whole, by year from 2000, and their sizes and
       crcs: HB_YEARS_MAX each */
    const uint8_t *const *plays;
    const uint32_t *plays_size, *plays_crc;
    int current;                 /* the current year, 0 none */
    /* the years with anything, as hb_years() finds them: 0, none */
    int first_year, last_year;
    const uint8_t *mac;          /* macplays.dat's rows */
    uint32_t mac_rows;
    const uint8_t *first;        /* firstseen.dat's rows */
    uint32_t first_rows;
    /* Last.fm's plays the history doesn't have (history_build.c): each
       counted one of a year (local time), in order, to fn; false if
       lastfm.dat couldn't be read. Their count a year from 2000, and their
       ratio of time heard to length x 32768. */
    bool (*lastfm_each)(int year, void (*fn)(uint32_t t, uint32_t song,
                                             void *data), void *data);
    const uint32_t *lastfm_plays;
    uint16_t lastfm_ratio;
    uint32_t table_crc;
    uint32_t colours_crc;
    uint32_t created;            /* songs.dat's */
    bool (*stop)(void);
    volatile int *done, *total;
    /* state.dat as it was, or NULL */
    const uint8_t *state;
    size_t state_size;
    /* what the years wrote, for state.dat */
    uint8_t *rows;               /* HISTORY_STATE_ROW a year, first_year on */
    uint32_t alltime_stamp, alltime_size, art_all_stamp, art_all_size;
    /* for health.log: the caches written and why */
    char rebuilt[200];
};

/* history_years.c: every year and All Time made, those whose stamp
   changed written. False if stopped or short of memory or room. */
bool hb_years(struct hb_input *in);

/* times: local seconds since 2000 to its date */
struct hb_date
{
    int year, month, day, yday, wday, hour; /* month 0-11, wday 0 Sunday */
};
void hb_date(uint32_t t, struct hb_date *d);
int hb_year_of(uint32_t t);
uint32_t hb_days_before_year(int year); /* days from 2000 to its 1 January */

/* A firstseen row's days, which its plays are spread over (from its date
   added, else seen, to its last play, else seen): false if it has no date
   to spread from */
static inline bool hb_first_days(const uint8_t *row, uint32_t *d0,
                                 uint32_t *d1)
{
    const uint32_t seen = hb_le32(row + 8), added = hb_le32(row + 16);
    const uint32_t last = hb_le32(row + 20);
    const uint32_t start = added ? added : seen;
    uint32_t end = last ? last : seen;
    if (!start)
        return false;
    if (!end || end < start)
        end = start;
    *d0 = start / 86400;
    *d1 = end / 86400;
    return true;
}

#endif /* _HISTORY_INT_H_ */
