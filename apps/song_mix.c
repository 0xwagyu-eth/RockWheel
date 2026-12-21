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

#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <time.h>
#include "string-extra.h"
#include "system.h"
#include "general.h"
#include "kernel.h"
#include "file.h"
#include "timefuncs.h"
#include "audio.h"
#include "lang.h"
#include "splash.h"
#include "settings.h"
#include "playlist.h"
#include "tagcache.h"
#include "tagtree.h"
#include "genres.h"
#include "hang.h"
#include "smart_playlists.h"
#include "smart_mix.h"
#include "song_mix.h"

/* A level's songs at least, after its artists' cap, as Smart Mixes'
   automatic mixes have; an artist has at most one in SONG_MIX_ONE_IN. */
#define SONG_MIX_LEAST  50
#define SONG_MIX_ONE_IN 8
#define VALUES_ROOM     1024
/* Genre strings' answers kept, by their places in the genres' file; a
   13,000-song library has about a quarter as many strings. */
#define SEEN_COUNT      1024
/* The mix's file is written a block at a time: a write() per song is slow on
   the iPod. */
#define BLOCK_ROOM      (16 * 1024)
/* A last play's value from here on is a time, below it a serial. */
#define LASTPLAYED_TIME 0x40000000L

/* A song the pass found, 8 bytes in the room: its artist's key (32 bits), its
   IN_* and NO_ARTIST bits (4) and its entry (28). Sorted, each artist's songs
   are together. */
#define CAND(artist, in, idx) \
    ((uint64_t)(artist) << 32 | (uint32_t)(in) << 28 | (uint32_t)(idx))
#define CAND_ENTRY(c)  ((int32_t)((uint32_t)(c) & 0x0fffffffu))
#define CAND_IN(c)     (((uint32_t)(c) >> 28) & 0xfu)
#define CAND_ARTIST(c) ((uint32_t)((c) >> 32))
#define ENTRY_MAX      0x0fffffff
enum {
    IN_GENRE  = 1,      /* the mix's genre, G */
    IN_FAMILY = 2,      /* its family, F */
    IN_DECADE = 4,      /* its decade, D */
    NO_ARTIST = 8,      /* a song without one: an artist of its own */
};

struct seen {
    int32_t key;
    int8_t in;          /* -1: none yet */
};

/* The making. In the room lent, the songs found go from its start, and the
   genre table and its scratch at its end while the pass reads them. */
static struct {
    uint64_t *cand;
    int count, max;
    int total;                  /* the database's entries, for the bar */
    bool table;
    struct genre_table t;
    struct genre_work *work;
    char *values;
    char *tag;
    struct seen *seen;
    /* what the mix is of: G, F and D, or none of each */
    unsigned genre;             /* a shown genre, or GENRE_NO_SHOWN */
    int family;                 /* or -1 */
    int decade;                 /* its first year, or 0 */
    const char *genre_name;     /* G's, which a whole genre string may match */
    char name_buf[MAX_PATH];
    /* A plays mix's (smart_mix.c): plays within plays_from..plays_to, and a
       last play known and over idle days ago, as plays= and idle= choose
       them; set only by a line. */
    bool plays;
    long plays_from, plays_to;
    long idle;
    long played_by;             /* the latest last play idle takes */
} sm;

/* The conditions of the mix made, for its record, as Smart Mixes' lines have
   them. */
static char conditions[MAX_PATH];

bool song_mix_possible(const char *path)
{
    if (!path || !tagcache_finds_entries())
        return false;
    const long idx = tagcache_find_entry(path);
    return idx >= 0 && idx <= ENTRY_MAX && tagcache_track_kind(idx) == 0
           && !tagcache_entry_deleted(idx);
}

/* A family's name as Smart Mixes' rows have it, or NULL. */
static const char *family_name(int family)
{
    const unsigned word = sm.t.family_word[family];
    return word == GENRE_NO_SHOWN ? NULL : genre_shown_name(&sm.t, word);
}

/* Which of G and F a genre string is in: by its whole name, else by each of
   its genres, as genre= and family= choose songs. */
static unsigned string_in(const char *s)
{
    unsigned in = 0;
    if (sm.genre_name && !strcasecmp(s, sm.genre_name))
        in |= IN_GENRE;
    if (!sm.table)
        return in;
    const int n = genre_split(&sm.t, sm.work, s, strlen(s), sm.values,
                              VALUES_ROOM, NULL);
    const char *v = sm.values;
    for (int i = 0; i < n; i++, v += strlen(v) + 1)
    {
        const struct genre_found g = genre_lookup(&sm.t, sm.work, v,
                                                  strlen(v));
        if (sm.genre != GENRE_NO_SHOWN && g.shown == sm.genre)
            in |= IN_GENRE;
        if (sm.family >= 0 && g.family == sm.family)
            in |= IN_FAMILY;
    }
    return in;
}

/* The same for an entry's genre, each string worked out once, by its
   place. */
static unsigned genre_in(int idx)
{
    const long key = tagcache_sort_key(idx, tag_genre);
    unsigned slot = ((uint32_t)key * 2654435761u) >> 22;
    for (int probe = 0; probe < 8; probe++, slot = (slot + 1) % SEEN_COUNT)
    {
        if (sm.seen[slot].in >= 0 && sm.seen[slot].key == key)
            return sm.seen[slot].in;
        if (sm.seen[slot].in < 0)
            break;
    }
    const unsigned in = tagcache_get_string(idx, tag_genre, sm.tag,
                                            TAGCACHE_BUFSZ)
                        ? string_in(sm.tag) : 0;
    if (sm.seen[slot].in < 0)
    {
        sm.seen[slot].key = key;
        sm.seen[slot].in = in;
    }
    return in;
}

/* A song of in, with its artist, as the pass finds it. */
static uint64_t candidate_in(int idx, unsigned in)
{
    uint32_t artist = 0;
    if (!tagcache_artist_key(NULL, idx, &artist))
    {
        artist = 0;
        in |= NO_ARTIST;
    }
    return CAND(artist, in, idx);
}

static uint64_t candidate(int idx)
{
    unsigned in = 0;
    if (sm.decade)
    {
        const long year = tagcache_get_numeric_ram(idx, tag_year);
        if (year >= sm.decade && year < sm.decade + 10)
            in |= IN_DECADE;
    }
    if (sm.genre != GENRE_NO_SHOWN || sm.family >= 0)
        in |= genre_in(idx);
    return candidate_in(idx, in);
}


/* Whether a song's plays meet a plays line's conditions. */
static bool plays_met(const struct tagcache_numbers *n)
{
    if (sm.plays && (n->playcount < sm.plays_from || n->playcount > sm.plays_to))
        return false;
    return !sm.idle || (sm.played_by > 0 && n->lastplayed >= LASTPLAYED_TIME
                        && n->lastplayed <= sm.played_by);
}

/* Takes the library's music, as smart playlists do, but the seed, which is
   first already. */
static void pass_each(int idx, const char *filename,
                      const struct tagcache_numbers *n, void *data)
{
    (void)filename;
    const int32_t seed = *(const int32_t *)data;
    if (n->kind == 1 || n->kind == 2 || idx > ENTRY_MAX || idx == seed
        || !plays_met(n))
        return;
    if (sm.count < sm.max)
        sm.cand[sm.count++] = candidate(idx);
    if ((idx & 255) == 0 && sm.total > 0)
        smart_making_at(idx * 100 / sm.total);
}

/* Returns where the songs of the artist of the one at i end; a song without
   an artist is alone. */
static int group_end(int i)
{
    const uint64_t c = sm.cand[i];
    if (CAND_IN(c) & NO_ARTIST)
        return i + 1;
    while (++i < sm.count && CAND_ARTIST(sm.cand[i]) == CAND_ARTIST(c)
           && !(CAND_IN(sm.cand[i]) & NO_ARTIST));
    return i;
}

static bool in_level(uint64_t c, unsigned need)
{
    return (CAND_IN(c) & need) == need;
}

/* Counts a level's songs, each artist's at most cap. */
static int level_songs(unsigned need, int cap)
{
    int songs = 0;
    for (int i = 0, end; i < sm.count; i = end)
    {
        end = group_end(i);
        int n = 0;
        for (int j = i; j < end; j++)
            n += in_level(sm.cand[j], need);
        songs += MIN(n, cap);
    }
    return songs;
}

/* Returns the most songs of an artist in a level's mix: the most for which
   none has more than one in SONG_MIX_ONE_IN of them. With too few artists for
   that, 0, or with last that share of the level's songs, which a mix of one
   or two artists needs. */
static int level_cap(unsigned need, bool last)
{
    int artists = 0, most = 0, all = 0;
    for (int i = 0, end; i < sm.count; i = end)
    {
        end = group_end(i);
        int n = 0;
        for (int j = i; j < end; j++)
            n += in_level(sm.cand[j], need);
        artists += n > 0;
        most = MAX(most, n);
        all += n;
    }
    if (artists < SONG_MIX_ONE_IN)
        return last && all > 0
               ? (all + SONG_MIX_ONE_IN - 1) / SONG_MIX_ONE_IN : 0;
    /* The songs a cap leaves grow ever slower with it, and cap 1 is enough
       with artists enough, so the largest cap that is enough is found by
       halves. */
    int lo = 1, hi = most;
    while (lo < hi)
    {
        const int mid = (lo + hi + 1) / 2;
        if (SONG_MIX_ONE_IN * mid <= level_songs(need, mid))
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

static void swap_cand(int a, int b)
{
    const uint64_t c = sm.cand[a];
    sm.cand[a] = sm.cand[b];
    sm.cand[b] = c;
}

/* Draws the level's songs at random, each artist's at most cap, always taking
   seed if it is one. Their entries go over the room's start, 4 bytes each,
   never past the songs still to be read. Returns how many. */
static int draw(unsigned need, int cap, int32_t seed)
{
    char *out = (char *)sm.cand;
    int count = 0;
    for (int i = 0, end; i < sm.count; i = end)
    {
        end = group_end(i);
        /* The level's songs first, the seed first of them. */
        int n = 0, from = 0;
        for (int j = i; j < end; j++)
        {
            if (!in_level(sm.cand[j], need))
                continue;
            swap_cand(i + n, j);
            if (CAND_ENTRY(sm.cand[i + n]) == seed)
            {
                swap_cand(i, i + n);
                from = 1;
            }
            n++;
        }
        const int take = MIN(n, cap);
        for (int k = from; k < take; k++)
            swap_cand(i + k, i + k + rand() % (n - k));
        for (int k = 0; k < take; k++)
        {
            const int32_t entry = CAND_ENTRY(sm.cand[i + k]);
            memcpy(out + count++ * sizeof(entry), &entry, sizeof(entry));
        }
    }
    return count;
}

/* Sets the seed's G, F and D: the first of its genres that Smart Mixes makes
   a mix of, as it would list it, and that genre's family, or without one the
   first family of its genres but Other; and its decade. */
static void seed_conditions(int32_t seed)
{
    sm.genre = GENRE_NO_SHOWN;
    sm.family = -1;
    sm.genre_name = NULL;
    sm.plays = false;
    sm.idle = 0;
    const long year = tagcache_get_numeric_ram(seed, tag_year);
    sm.decade = year >= SMART_DECADE_FIRST && year < SMART_DECADE_FIRST + 320
                ? year - year % 10 : 0;
    if (!sm.table || !tagcache_get_string(seed, tag_genre, sm.tag,
                                          TAGCACHE_BUFSZ))
        return;
    const int n = genre_split(&sm.t, sm.work, sm.tag, strlen(sm.tag),
                              sm.values, VALUES_ROOM, NULL);
    const char *v = sm.values;
    int family = -1;
    for (int i = 0; i < n; i++, v += strlen(v) + 1)
    {
        const struct genre_found g = genre_lookup(&sm.t, sm.work, v,
                                                  strlen(v));
        if (sm.genre == GENRE_NO_SHOWN && g.shown < sm.t.shown_count)
        {
            /* as smart_library_counts() lists one */
            const uint8_t *rec = sm.t.shown + 8 * g.shown;
            if (rec[4] < GENRE_FAMILIES - 1
                && !(rec[5] & GENRE_SHOWN_FAMILY_WORD)
                && genre_shown_name(&sm.t, g.shown))
                sm.genre = g.shown;
        }
        if (family < 0 && g.family < GENRE_FAMILIES - 1)
            family = g.family;
    }
    if (sm.genre != GENRE_NO_SHOWN)
    {
        family = sm.t.shown[8 * sm.genre + 4];
        sm.genre_name = genre_shown_name(&sm.t, sm.genre);
    }
    sm.family = family >= 0 && family_name(family) ? family : -1;
}

/* Appends key=name, its , ; and % escaped as Smart Mixes' lines have them. */
static size_t put_name(char *line, size_t at, size_t size, const char *key,
                       const char *name)
{
    at += snprintf(line + at, at < size ? size - at : 0, "%s%s=",
                   at ? ";" : "", key);
    for (const char *p = name; *p && at + 4 < size; p++)
    {
        if (*p == ',' || *p == ';' || *p == '%')
            at += snprintf(line + at, size - at, "%%%02X", (unsigned char)*p);
        else
            line[at++] = *p;
    }
    if (at < size)
        line[at] = '\0';
    return at;
}

/* Writes the conditions of level need, for the record. */
static void put_conditions(unsigned need)
{
    size_t at = 0;
    conditions[0] = '\0';
    if (need & IN_GENRE)
        at = put_name(conditions, at, sizeof(conditions), "genre",
                      sm.genre_name);
    if (need & IN_FAMILY)
        at = put_name(conditions, at, sizeof(conditions), "family",
                      family_name(sm.family));
    if ((need & IN_DECADE) && at < sizeof(conditions))
        snprintf(conditions + at, sizeof(conditions) - at, "%syears=%d-%d",
                 at ? ";" : "", sm.decade, sm.decade + 9);
}

/* a hex digit's value, -1 for another character */
static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Reads G, F, D and the level from a record's conditions, and a plays mix's
   plays= and idle=, which choose the songs the pass takes. Returns the
   level. */
static unsigned read_conditions(const char *line)
{
    unsigned need = 0;
    sm.genre = GENRE_NO_SHOWN;
    sm.family = -1;
    sm.decade = 0;
    sm.genre_name = NULL;
    sm.plays = false;
    sm.idle = 0;
    sm.played_by = 0;
    char part[MAX_PATH];
    while (*line)
    {
        size_t len = strcspn(line, ";");
        strmemccpy(part, line, MIN(len + 1, sizeof(part)));
        line += len + (line[len] == ';');
        char *value = strchr(part, '=');
        if (!value)
            continue;
        *value++ = '\0';
        char *o = value;
        for (const char *p = value; *p; o++)
        {
            const int hi = p[0] == '%' ? hex_digit(p[1]) : -1;
            const int lo = hi >= 0 ? hex_digit(p[2]) : -1;
            if (lo >= 0)
            {
                *o = hi << 4 | lo;
                p += 3;
            }
            else
                *o = *p++;
        }
        *o = '\0';
        if (!strcmp(part, "genre"))
        {
            need |= IN_GENRE;
            strmemccpy(sm.name_buf, value, sizeof(sm.name_buf));
            sm.genre_name = sm.name_buf;
            if (sm.table)
                sm.genre = smart_shown_of(&sm.t, sm.work, value);
        }
        else if (!strcmp(part, "family"))
        {
            need |= IN_FAMILY;
            if (sm.table)
                sm.family = smart_family_of(&sm.t, value);
        }
        else if (!strcmp(part, "years"))
        {
            need |= IN_DECADE;
            sm.decade = atoi(value);
        }
        else if (!strcmp(part, "plays"))
        {
            /* "a", "a-b" or "a-", to as many as there are */
            char *dash = strchr(value, '-');
            sm.plays = true;
            sm.plays_from = atoi(value);
            sm.plays_to = !dash ? sm.plays_from
                          : dash[1] ? atoi(dash + 1) : LONG_MAX;
        }
        else if (!strcmp(part, "idle"))
        {
            sm.idle = atoi(value);
            /* By the clock, as last plays are local times: no song without
               one. */
#if CONFIG_RTC
            struct tm *tm = get_time();
            if (sm.idle > 0 && valid_time(tm))
                sm.played_by = mktime(tm) - sm.idle * 86400L;
#endif
        }
    }
    return need;
}

static int cmp_u64(const void *a, const void *b)
{
    const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

/* Lays out the room for the pass, the table and its scratch at its end if the
   library's songs leave room for them. False if it holds no song. */
static bool room_layout(char *room, size_t size)
{
    const size_t tail = GENRE_TABLE_ROOM + sizeof(struct genre_work)
                        + VALUES_ROOM + TAGCACHE_BUFSZ
                        + SEEN_COUNT * sizeof(struct seen) + 16;
    const size_t songs = sizeof(*sm.cand)
                         * ((size_t)MAX(tagcache_entry_count(), 0) + 1);
    sm.table = false;
    size_t songs_room = size;
    if (size >= songs + tail)
    {
        char *at = room + size - tail;
        sm.seen = (struct seen *)ALIGN_UP((uintptr_t)at, 8);
        for (int i = 0; i < SEEN_COUNT; i++)
            sm.seen[i].in = -1;
        sm.work = (struct genre_work *)ALIGN_UP((uintptr_t)(sm.seen
                                                            + SEEN_COUNT), 8);
        sm.values = (char *)(sm.work + 1);
        sm.tag = sm.values + VALUES_ROOM;
        sm.table = smart_table_read(&sm.t, (uint8_t *)sm.tag + TAGCACHE_BUFSZ,
                                    GENRE_TABLE_ROOM);
        songs_room = size - tail;
    }
    sm.cand = (uint64_t *)room;
    sm.max = songs_room / sizeof(*sm.cand);
    sm.count = 0;
    return sm.max > 0;
}

/* how a making ended */
enum { MADE, NO_SONGS, NOT_WRITTEN };

struct made {
    char file[MAX_PATH];
    unsigned long *order;   /* its songs' places in it, in the mix's order */
    int count;
    int first;              /* the round's first place */
    bool seeded;            /* the seed is one of them, the file's first */
    unsigned int seed;      /* the order's random seed */
    bool spread;
};

static void making_progress(int done, int total)
{
    if (total > 0)
        smart_making_at(done * 100 / total);
}

/* Writes the mix's file of the n songs whose entries are at the room's start,
   4 bytes each, seed's first if it is one, and makes its play order: the round
   begins at the seed, with after right after it, or anywhere without one.
   With must_seed nothing is made if the seed's file can't be read. */
static int write_mix(char *room, size_t size, int n, int32_t seed,
                     bool must_seed, bool after, struct made *m)
{
    /* The seed goes first in the file; as many as the playlist and the room
       hold are drawn at random, the seed kept. */
    int32_t *ids = (int32_t *)room;
    m->seeded = false;
    for (int i = 0; seed >= 0 && i < n; i++)
    {
        if (ids[i] == seed)
        {
            ids[i] = ids[0];
            ids[0] = seed;
            m->seeded = true;
            break;
        }
    }
    const int limit = MIN(playlist_get_current()->max_playlist_size,
                          (int)((size - BLOCK_ROOM)
                                / (sizeof(uint64_t) + sizeof(unsigned long))));
    srand(prng_newseed());
    for (int k = m->seeded; n > limit && k < limit; k++)
    {
        const int r = k + rand() % (n - k);
        const int32_t e = ids[k];
        ids[k] = ids[r];
        ids[r] = e;
    }
    n = MIN(n, limit);

    /* The room's start keeps the entries, then the keys' room for them, then
       their places, then the block. */
    smart_making_span(60, 95);
    unsigned long *order = (unsigned long *)(room + sizeof(uint64_t) * n);
    smart_mix_song_writing();
    const int written = tagtree_write_mix(ids, n, m->seeded ? 0 : -1,
                                          (char *)(order + n), BLOCK_ROOM,
                                          (uint32_t *)order, m->file,
                                          sizeof(m->file), making_progress);
    if (written <= 0)
        return written < 0 ? NOT_WRITTEN : NO_SONGS;
    if (m->seeded && ids[0] != seed)
    {
        /* The seed's file couldn't be read: no song to start the mix from. */
        if (must_seed)
            return NOT_WRITTEN;
        m->seeded = false;
    }
    /* Each place is widened in place, from the last, where unsigned long is
       larger. */
    for (int p = written - 1;
         sizeof(unsigned long) > sizeof(uint32_t) && p >= 0; p--)
    {
        uint32_t at;
        memcpy(&at, (const char *)order + p * sizeof(at), sizeof(at));
        order[p] = at;
    }

    smart_making_span(95, 100);
    m->seed = prng_newseed();
    if (!m->seed)
        m->seed = 1; /* 0 at a resume would be another */
    const unsigned long song = order[0];
    m->first = playlist_mix_order(order, room, written, m->seed,
                                  m->seeded ? &song : NULL, after, &m->spread);
    m->order = order;
    m->count = written;
    return m->first >= 0 ? MADE : NOT_WRITTEN;
}

/* Takes a line's songs from Smart Mixes' table, as the pass would find them
   (pass_each()), all of the line's level, before anything else is in the room.
   masks() reads the entries' bytes into the room's end, with the room before
   them meanwhile; the songs of the bit it gives are taken, those deleted since
   passed over; with no line, all it gives, of no level. False, the room to be
   laid out again, if they can't be taken. */
static bool table_pass(char *room, size_t size, const char *line,
                       int (*masks)(uint8_t *to, int entries, char *room,
                                    size_t size),
                       unsigned *need)
{
    const int entries = tagcache_entry_count();
    const size_t bytes = ALIGN_UP((size_t)MAX(entries, 0), 8);
    if (entries <= 0 || size < bytes + 64 * sizeof(*sm.cand))
        return false;
    const uint8_t *mask = (const uint8_t *)room + size - bytes;
    const int bit = masks((uint8_t *)mask, entries, room, size - bytes);
    if (!bit)
        return false;
    sm.table = false;
    sm.cand = (uint64_t *)room;
    sm.max = (size - bytes) / sizeof(*sm.cand);
    sm.count = 0;
    *need = line ? read_conditions(line) : 0;
    smart_making_span(0, 60);
    for (int idx = 0; idx < entries && idx <= ENTRY_MAX; idx++)
    {
        if ((mask[idx] & bit) && !tagcache_entry_deleted(idx))
        {
            if (sm.count == sm.max)
                return false;
            sm.cand[sm.count++] = candidate_in(idx, *need);
        }
        if ((idx & 255) == 255)
            smart_making_at(idx * 100 / entries);
    }
    return true;
}

/* The room lent, from an 8-byte boundary, in whole 8 bytes; NULL if too
   small for anything. */
static char *room_aligned(char *room, size_t *size)
{
    if (!room || *size < BLOCK_ROOM + 64)
        return NULL;
    *size = ALIGN_DOWN(*size - 8, 8);
    return (char *)ALIGN_UP((uintptr_t)room, 8);
}

/* Makes a mix in the room and writes its file. With no line, by the seed's
   levels: its genre and decade, its genre, its family and decade, its family,
   its decade alone for a song of neither, then the library; the first with
   SONG_MIX_LEAST songs of SONG_MIX_ONE_IN artists or more is taken. With a
   record's line, by its level, seed (or -1) kept if it meets it, each artist
   capped as in a song's mix, or with whole all its songs, as Smart Mixes' own.
   With masks and no seed, a line's songs come from the table if they can
   (table_pass()); with masks and no line, only those it gives. */
static int make(char *room, size_t size, int32_t seed, const char *line,
                bool after, bool whole,
                int (*masks)(uint8_t *to, int entries, char *room,
                             size_t size),
                struct made *m)
{
    room = room_aligned(room, &size);
    if (!room)
        return NO_SONGS;
    unsigned need = 0;
    if (!(masks && seed < 0 && table_pass(room, size, line, masks, &need)))
    {
        /* Never the whole library for the songs masks() gives. */
        if (!line && masks)
            return NO_SONGS;
        if (!room_layout(room, size))
            return NO_SONGS;
        if (line)
            need = read_conditions(line);
        else
            seed_conditions(seed);

        /* The seed first, in each of its own levels, then the library's
           music. */
        smart_making_span(0, 60);
        sm.total = tagcache_entry_count();
        if (seed >= 0)
        {
            sm.cand[sm.count++] = candidate(seed)
                                  | (line ? 0 : (uint64_t)(IN_GENRE | IN_FAMILY
                                                           | IN_DECADE) << 28);
        }
        if (!tagcache_read_entries(pass_each, &seed, false))
            return NO_SONGS;
        if (seed >= 0 && !in_level(sm.cand[0], need))
            seed = -1; /* not of the record's */
    }
    qsort(sm.cand, sm.count, sizeof(*sm.cand), cmp_u64);

    /* the first level with songs enough, or the given one */
    int cap = 0, n = 0;
    if (line || masks)
    {
        cap = whole ? sm.count : level_cap(need, true);
        n = cap ? level_songs(need, cap) : 0;
    }
    else
    {
        unsigned levels[6];
        int count = 0;
        if (sm.genre != GENRE_NO_SHOWN)
        {
            if (sm.decade)
                levels[count++] = IN_GENRE | IN_DECADE;
            levels[count++] = IN_GENRE;
        }
        if (sm.family >= 0)
        {
            if (sm.decade)
                levels[count++] = IN_FAMILY | IN_DECADE;
            levels[count++] = IN_FAMILY;
        }
        if (sm.genre == GENRE_NO_SHOWN && sm.family < 0 && sm.decade)
            levels[count++] = IN_DECADE;
        levels[count++] = 0;
        for (int l = 0; l < count; l++)
        {
            cap = level_cap(levels[l], l == count - 1);
            n = cap ? level_songs(levels[l], cap) : 0;
            need = levels[l];
            if (n >= SONG_MIX_LEAST)
                break;
        }
        put_conditions(need);
    }
    if (n <= 0)
        return NO_SONGS;
    srand(prng_newseed());
    n = draw(need, cap, seed);
    return write_mix(room, size, n, seed, !line, after, m);
}

bool song_mix_start(const char *path, bool after)
{
    static struct made m;
    if (!song_mix_possible(path))
    {
        if (!after)
            splash(HZ * 2, ID2P(LANG_NO_SONGS));
        return false;
    }
    const int32_t seed = tagcache_find_entry(path);
    /* The song playing goes on from its place in the mix. It is found by its
       entry, not its path: a list or Cover Flow gives the database's path,
       with the volume on the iPod ("/<HDD0>/"), and the song playing has its
       playlist's, which a Playlists line gives without it. */
    const struct mp3entry *id3 = audio_current_track();
    const bool playing = !after && (audio_status() & AUDIO_STATUS_PLAY)
                         && id3 && tagcache_find_entry(id3->path) == seed;
    struct playlist_stamp stamp;
    if (playing)
        playlist_stamp_take(&stamp);
    if (after)
        smart_making_begin_unseen();
    else
        smart_making_begin();
    size_t size = 0;
    char *room = playlist_room_lend(&size);
    const int result = room ? make(room, size, seed, NULL, after, false, NULL,
                                   &m)
                            : NOT_WRITTEN;
    int first = -1;
    bool kept = false;
    if (result == MADE)
    {
        first = PLAYLIST_SWAP_MOVED;
        if (playing)
            first = playlist_swap_mix(m.file, m.order, m.count, m.seed,
                                      m.first, m.spread, &stamp);
        kept = first >= 0;
        if (first == PLAYLIST_SWAP_MOVED)
        {
            /* A new start: music of another list played, or the seed ended
               while the mix was made, which then begins after it. */
            if (audio_status() & AUDIO_STATUS_PLAY)
                audio_stop();
            first = playlist_swap_mix(m.file, m.order, m.count, m.seed,
                                      m.first, m.spread, NULL);
            if (playing && first >= 0 && m.count > 1)
                first = (first + 1) % m.count;
        }
        smart_making_at(100); /* the bar's end, after the order and the swap */
    }
    if (room)
        playlist_room_return(room);
    if (first >= 0)
    {
        smart_mix_song_made(conditions);
        if (kept)
            playlist_update_resume_info(audio_current_track());
        else
            playlist_start(first, 0, 0);
    }
    smart_making_end("song mix");
    if (first < 0 && !after)
        splash(HZ * 2, result == NO_SONGS ? ID2P(LANG_NO_SONGS)
                                          : ID2P(LANG_PLAYLIST_ACCESS_ERROR));
    return first >= 0;
}

/* Makes a mix by a line of conditions (make()), with the music stopped, as the
   current playlist, not started. Returns its first place, *kept whether that
   is seed's; SONG_MIX_UNMADE if it wasn't made, the playlist then as it was. */
static int remake(const char *line, int32_t seed, bool whole,
                  int (*masks)(uint8_t *to, int entries, char *room,
                               size_t size),
                  bool *kept)
{
    static struct made m;
    *kept = false;
    size_t size = 0;
    char *room = playlist_room_lend(&size);
    int first = SONG_MIX_UNMADE;
    if (room && make(room, size, seed, line, false, whole, masks, &m) == MADE)
    {
        first = playlist_swap_mix(m.file, m.order, m.count, m.seed, m.first,
                                  m.spread, NULL);
        if (first < 0)
            first = SONG_MIX_UNMADE;
        *kept = first >= 0 && m.seeded;
    }
    if (room)
        playlist_room_return(room);
    return first;
}

int song_mix_remake(const char *line, const char *keep, bool *kept)
{
    const long found = keep && keep[0] ? tagcache_find_entry(keep) : -1;
    const int32_t seed = found >= 0 && found <= ENTRY_MAX ? found : -1;
    smart_making_begin();
    const int first = remake(line, seed, false, NULL, kept);
    smart_making_end("song mix");
    return first;
}

int song_mix_of(const char *line,
                int (*masks)(uint8_t *to, int entries, char *room,
                             size_t size))
{
    bool kept;
    smart_making_begin_unseen();
    const int first = remake(line, -1, true, masks, &kept);
    smart_making_end("song mix");
    return first;
}

#define DECADES 32

/* Puts each song of the library's music as its genre string's place in the
   genres' file, then its entry, and counts its decade. */
static void count_each(int idx, const char *filename,
                       const struct tagcache_numbers *n, void *data)
{
    (void)filename;
    int *decades = data;
    /* Tells the hang catcher that the UI goes on (hang_ui_alive(), UI thread
       only): this read of the whole library comes before the making, which
       would step it. */
    if ((idx & 255) == 0)
        hang_ui_alive();
    if (n->kind == 1 || n->kind == 2 || idx > ENTRY_MAX)
        return;
    const long year = tagcache_get_numeric_ram(idx, tag_year);
    if (year >= SMART_DECADE_FIRST && year < SMART_DECADE_FIRST + 10 * DECADES)
        decades[(year - SMART_DECADE_FIRST) / 10]++;
    if (sm.count < sm.max)
        sm.cand[sm.count] = (uint64_t)(uint32_t)tagcache_sort_key(idx, tag_genre)
                            << 32 | (uint32_t)idx;
    /* Past the room too it is counted, so that the caller gives up. */
    sm.count++;
}

bool song_mix_counts(int least,
                     void (*each)(int by, unsigned value, const char *name,
                                  int songs, void *data),
                     void *data)
{
    if (!tagcache_finds_entries())
        return false;
    size_t size = 0;
    char *lent = playlist_room_lend(&size);
    char *room = room_aligned(lent, &size);
    int decades[DECADES] = { 0 };
    bool ok = room && room_layout(room, size)
              && tagcache_read_entries(count_each, decades, false)
              && sm.count <= sm.max;
    /* Each family's and shown genre's songs, a song once in each, as family=
       and genre= choose them, counted the way smart_library_counts() does:
       each string is split and looked up once. The shown genres' counts go
       after the songs, if there is room. */
    uint32_t *shown = ok ? (uint32_t *)(sm.cand + sm.count) : NULL;
    if (ok && sm.count > 0 && sm.table
        && (size_t)(sm.max - sm.count) * sizeof(*sm.cand)
           >= sm.t.shown_count * sizeof(*shown))
    {
        qsort(sm.cand, sm.count, sizeof(*sm.cand), cmp_u64);
        int families[GENRE_FAMILIES] = { 0 };
        memset(shown, 0, sm.t.shown_count * sizeof(*shown));
        for (int i = 0, end; i < sm.count; i = end)
        {
            const uint32_t key = (uint32_t)(sm.cand[i] >> 32);
            end = i + 1;
            while (end < sm.count && (uint32_t)(sm.cand[end] >> 32) == key)
                end++;
            if ((int32_t)key < 0
                || !tagcache_get_string((int32_t)(uint32_t)sm.cand[i],
                                        tag_genre, sm.tag, TAGCACHE_BUFSZ))
                continue;
            const int n = genre_split(&sm.t, sm.work, sm.tag, strlen(sm.tag),
                                      sm.values, VALUES_ROOM, NULL);
            uint32_t fams = 0;
            unsigned seen[GENRE_MAX_VALUES];
            int seen_count = 0;
            const char *v = sm.values;
            for (int k = 0; k < n; k++, v += strlen(v) + 1)
            {
                const struct genre_found g = genre_lookup(&sm.t, sm.work, v,
                                                          strlen(v));
                if (g.family < GENRE_FAMILIES)
                    fams |= 1u << g.family;
                if (g.shown >= sm.t.shown_count)
                    continue;
                int at = 0;
                while (at < seen_count && seen[at] != g.shown)
                    at++;
                if (at == seen_count && seen_count < GENRE_MAX_VALUES)
                    seen[seen_count++] = g.shown;
            }
            for (int fam = 0; fam < GENRE_FAMILIES; fam++)
                if (fams & 1u << fam)
                    families[fam] += end - i;
            for (int at = 0; at < seen_count; at++)
                shown[seen[at]] += end - i;
        }
        for (int fam = 0; fam < GENRE_FAMILIES; fam++)
        {
            const char *name = family_name(fam);
            if (fam != GENRE_FAMILIES - 1 && name && families[fam] >= least)
                each(SMART_BY_FAMILY, fam, name, families[fam], data);
        }
        for (unsigned g = 0; g < sm.t.shown_count; g++)
        {
            const uint8_t *rec = sm.t.shown + 8 * g;
            const char *name = genre_shown_name(&sm.t, g);
            if ((int)shown[g] >= least && name && rec[4] < GENRE_FAMILIES - 1
                && !(rec[5] & GENRE_SHOWN_FAMILY_WORD))
                each(SMART_BY_GENRE, g, name, shown[g], data);
        }
    }
    for (int d = 0; ok && d < DECADES; d++)
    {
        if (decades[d] >= least)
            each(SMART_BY_DECADE, SMART_DECADE_FIRST + 10 * d, NULL,
                 decades[d], data);
    }
    if (lent)
        playlist_room_return(lent);
    return ok;
}
