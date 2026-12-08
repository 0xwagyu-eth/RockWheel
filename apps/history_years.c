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
/* The years of Listening History's report and All Time, from the plays and
   the estimates, as history_cache.h has them. The rules, each in one place:
   - a play: a record of the plays file, and a CUT one with the next record
     of its key if that is CONTINUED (merge_records()); its seconds count
     whether it was counted or skipped, its play only if counted;
   - its time: its start, if in the year; else the dated record before it,
     else the one after, else none: it then counts in the totals and tops
     but in no bar (date_records());
   - Last.fm's plays the history doesn't have (history_build.c): counted,
     at their time, among the year's records after those of the same time;
     seconds = length x Last.fm's ratio (year_records());
   - estimates: the Mac's plays at the year of their sync (mac_year()), and
     the plays a song had before the history knew it, spread from its date
     added to its last play, half of them in the first 30 days
     (first_milli()); seconds = plays x length x the ratio (est_seconds());
   - songs, podcasts and books left out (music[]);
   - songs Finder added again count as one where artist, title and album
     match and the lengths are within 2 s (group());
   - order: songs by plays then seconds, artists and albums by seconds;
   - genres: each song's seconds in equal shares among its genres, a song
     without its own taking its artist's top genre of the scope (genre
     rows; GENRE_ROW_PERMILLE).
   A year's stamp holds everything it is made of (year_stamp()), and the
   year before's: All Time holds every year's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "crc32.h"
#include "itunesdb.h"
#include "health_log.h"
#include "genres.h"
#include "history_build.h"
#include "history_cache.h"
#include "history_int.h"

#ifdef HAVE_LISTENING_HISTORY

/* of the making: another makes every cache again */
#define HB_VERSION            1
/* open point 17: a genre under this many thousandths of the minutes goes
   into its family's row, and a family row under it into Other */
#define GENRE_ROW_PERMILLE    10
/* open point 16: songs added again count as one within this (ms) */
#define SAME_SONG_MS          2000
/* On Repeat: the days before the last play; Forgotten Favourites: plays
   at least, and the days since */
#define ON_REPEAT_DAYS        30
#define FORGOTTEN_PLAYS       5
#define FORGOTTEN_DAYS        180
#define FIRST_DAYS            30      /* half of the estimates in these */
#define MILESTONES_MAX        50
#define NO_INDEX              0xffffffffu
#define COLOUR_UNKNOWN        0xffffffffu

static struct hb_input *in;
static const struct hb_songs *songs;
static const struct hb_genres *gen;
static uint32_t n_songs;

/* each song's, once */
static uint8_t *music;
static uint32_t *art_of, *alb_of, *k_artist, *k_title, *k_album;
/* artists by key, albums by keys */
static uint32_t n_art, n_alb;
static uint32_t *art_key;
static uint64_t *alb_key;
static uint32_t n_shown;
/* across the years */
static int n_years;
static uint16_t *song_first, *art_first, *art_top10;
static uint8_t *art_top100, *gen_big;
static uint32_t *art_sec_y, *gen_sec_y;
static struct year_sum
{
    uint32_t sec, est, plays, est_milli, first, last;
    uint16_t flags;
    bool data;
    uint32_t top_artist_song;   /* the song its name is taken from */
} *ysum;
static uint32_t last_dated;
/* all time, each song's */
static uint32_t *t_sec, *t_cnt, *t_milli, *t_est, *t_last;
/* the fixed arrays below are the phase's memory too, taken by hb_years():
   T_BARS each */
static uint32_t *t_bar_sec, *t_bar_cnt;
static struct milestone
{
    uint8_t kind;
    uint32_t time, song, value;
} *ms;                                  /* MILESTONES_MAX */
static int n_ms;
static uint64_t cum_plays, cum_secs;
static bool first_play_seen;

/* the scope's: a year, or All Time */
static uint32_t *a_sec, *a_cnt, *a_milli, *a_est, *a_first, *a_last;
static uint32_t *leader;
static uint32_t *touched;           /* the songs of the scope, by index */
static uint32_t n_touched;
static uint32_t *as_sec, *as_milli; /* artists' */
static uint32_t *al_sec, *al_milli; /* albums' */
static uint32_t *as_name, *al_name; /* the song each takes its name from */
static uint32_t *g_sec;             /* each shown genre's seconds */
static uint32_t *art_genre;         /* each artist's top genre, or none */
static uint32_t *ranked;            /* the leaders, in order */
static uint32_t n_ranked;
static uint32_t *art_ranked, *alb_ranked;
static uint32_t n_art_ranked, n_alb_ranked;
static uint32_t *art_cover, *alb_cover;
static uint32_t *bar_sec, *bar_cnt;    /* BARS each */
#define BAR_MONTH 0
#define BAR_HOUR  12
#define BAR_WDAY  36
#define BAR_DAY   43
#define T_BARS    BAR_DAY               /* months, hours, weekdays */
#define BARS      (BAR_DAY + 366)       /* and days */

/* a year's plays, merged and dated: music only */
static uint32_t *rec_song, *rec_t, *rec_heard;
static uint8_t *rec_cnt;
static uint32_t n_rec;

/* sorts with a comparison of the build's tables: qsort() through these */
static int cmp_u32(const void *a, const void *b)
{
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static int cmp_u64(const void *a, const void *b)
{
    const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static uint32_t find_u32(const uint32_t *a, uint32_t n, uint32_t v)
{
    uint32_t lo = 0, hi = n;
    while (lo < hi)
    {
        const uint32_t mid = (lo + hi) / 2;
        if (a[mid] < v)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < n && a[lo] == v ? lo : NO_INDEX;
}

static uint32_t find_u64(const uint64_t *a, uint32_t n, uint64_t v)
{
    uint32_t lo = 0, hi = n;
    while (lo < hi)
    {
        const uint32_t mid = (lo + hi) / 2;
        if (a[mid] < v)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < n && a[lo] == v ? lo : NO_INDEX;
}

static const char *song_str(uint32_t s, int field)
{
    return hb_name(songs, hb_le32(hb_song(songs, s) + field));
}

static const char *album_artist_str(uint32_t s)
{
    const char *aa = song_str(s, HB_S_ALBUM_ARTIST);
    return *aa ? aa : song_str(s, HB_S_ARTIST);
}

static uint32_t song_len(uint32_t s)
{
    return hb_le32(hb_song(songs, s) + HB_S_LENGTH);
}

/* The year of a sync's Mac plays (open point 12): the sync's own */
static int mac_year(const uint8_t *row)
{
    const uint32_t to = hb_le32(row + 12), from = hb_le32(row + 8);
    const uint32_t t = to ? to : from;
    return t ? hb_year_of(t) : 0;
}

static uint32_t overlap(uint32_t a, uint32_t b, uint32_t y0, uint32_t y1)
{
    const uint32_t lo = MAX(a, y0), hi = MIN(b, y1);
    return hi >= lo ? hi - lo + 1 : 0;
}

/* its plays in thousandths that fall in the year: half in its first
   FIRST_DAYS days and half across all of them, or all across them if
   fewer */
static uint32_t first_milli(const uint8_t *row, int year)
{
    uint32_t d0, d1;
    const uint32_t plays = hb_le32(row + 12);
    if (!plays || !hb_first_days(row, &d0, &d1))
        return 0;
    const uint64_t total = (uint64_t)plays * 1000;
    const uint32_t n = d1 - d0 + 1;
    const uint32_t y0 = hb_days_before_year(year);
    const uint32_t y1 = hb_days_before_year(year + 1) - 1;
    if (n >= FIRST_DAYS)
    {
        const uint64_t first = total / 2, rest = total - first;
        return first * overlap(d0, d0 + FIRST_DAYS - 1, y0, y1) / FIRST_DAYS
               + rest * overlap(d0, d1, y0, y1) / n;
    }
    return total * overlap(d0, d1, y0, y1) / n;
}

static uint32_t est_seconds(uint32_t s, uint32_t milli)
{
    const uint32_t len = song_len(s) ? song_len(s) : HB_UNKNOWN_LENGTH;
    return (uint64_t)milli * len / 1000 * in->ratio[s] / 32768000u;
}

/* firstseen rows: the first of each id, with a song */
static uint8_t *first_use;

static uint32_t first_song(uint32_t i)
{
    if (!first_use[i])
        return NO_INDEX;
    return in->song_of_id(hb_le64(in->first + i * 24));
}

/* The plays file's records of a year, merged and dated, into rec_*: the
   music's. Every record dates its neighbours, music or not. */
/* Last.fm's plays of the year, music only, into rec_* from lf_at on */
static uint32_t lf_at, lf_n, lf_max;

static void lf_rec(uint32_t t, uint32_t s, void *data)
{
    (void)data;
    if (s >= n_songs || !music[s] || lf_n >= lf_max)
        return;
    const uint32_t len = song_len(s) ? song_len(s) : HB_UNKNOWN_LENGTH;
    const uint32_t i = lf_at + lf_n++;
    rec_song[i] = s;
    rec_t[i] = t;
    rec_heard[i] = (uint64_t)len * in->lastfm_ratio / 32768000u;
    rec_cnt[i] = 1;
}

static bool year_records(int year, bool milestones)
{
    n_rec = 0;
    const int yi = year - 2000;
    const uint8_t *data = yi >= 0 && yi < HB_YEARS_MAX ? in->plays[yi] : NULL;
    const uint32_t nl = yi >= 0 && yi < HB_YEARS_MAX && in->lastfm_plays
                        ? in->lastfm_plays[yi] : 0;
    if (!data || in->plays_size[yi] < HB_PLAYS_HEAD
        || hb_le32(data) != HISTORY_MAGIC('R','W','H','P'))
        data = NULL;
    if (!data && !nl)
        return true;
    const uint32_t n = data ? (in->plays_size[yi] - HB_PLAYS_HEAD) / HB_RECORD
                            : 0;
    const uint8_t *r0 = data ? data + HB_PLAYS_HEAD : NULL;
    uint8_t *gone = hb_take(n + 1);
    uint32_t *m_key = hb_take((n + 1) * sizeof(uint32_t)); /* record index */
    uint32_t *m_start = hb_take((n + 1) * sizeof(uint32_t));
    uint32_t *m_heard = hb_take((n + 1) * sizeof(uint32_t));
    uint8_t *m_flags = hb_take(n + 1);
    /* and room for Last.fm's twice: read in after the merged ones' room */
    rec_song = hb_take((n + nl * 2 + 1) * sizeof(uint32_t));
    rec_t = hb_take((n + nl * 2 + 1) * sizeof(uint32_t));
    rec_heard = hb_take((n + nl * 2 + 1) * sizeof(uint32_t));
    rec_cnt = hb_take(n + nl * 2 + 1);
    if (!gone || !m_key || !m_start || !m_heard || !m_flags || !rec_song
        || !rec_t || !rec_heard || !rec_cnt)
        return false;
    memset(gone, 0, n + 1);
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        if (gone[i])
            continue;
        const uint8_t *r = r0 + i * HB_RECORD;
        const uint64_t key = hb_le64(r);
        uint32_t start = hb_le32(r + 8), heard = hb_le16(r + 12);
        uint8_t flags = r[14];
        uint32_t from = i;
        while (flags & HISTORY_CUT)
        {
            uint32_t j = from + 1;
            while (j < n && (gone[j] || hb_le64(r0 + j * HB_RECORD) != key))
                j++;
            if (j >= n || !(r0[j * HB_RECORD + 14] & HISTORY_CONTINUED))
                break;
            const uint8_t *q = r0 + j * HB_RECORD;
            heard += hb_le16(q + 12);
            flags = (flags | q[14]) & ~HISTORY_CUT;
            flags |= q[14] & HISTORY_CUT;
            if (!start)
                start = hb_le32(q + 8);
            gone[j] = 1;
            from = j;
        }
        m_key[m] = i;
        m_start[m] = start && hb_year_of(start) == year ? start : 0;
        m_heard[m] = heard;
        m_flags[m] = flags;
        m++;
    }
    /* undated: the dated one before, else after */
    uint32_t prev = 0;
    for (uint32_t i = 0; i < m; i++)
    {
        if (m_start[i])
            prev = m_start[i];
        else
            rec_t[i] = prev;
    }
    uint32_t next = 0;
    for (uint32_t i = m; i-- > 0;)
    {
        if (m_start[i])
        {
            next = m_start[i];
            rec_t[i] = next;
        }
        else if (!rec_t[i])
            rec_t[i] = next;
    }
    /* the music's */
    for (uint32_t i = 0; i < m; i++)
    {
        const uint32_t s = in->resolve(hb_le64(r0 + m_key[i] * HB_RECORD));
        if (s != HB_NO_SONG && !music[s])
            continue;
        rec_song[n_rec] = s;
        rec_t[n_rec] = rec_t[i];
        rec_heard[n_rec] = m_heard[i];
        rec_cnt[n_rec] = (m_flags[i] & HISTORY_COUNTED) ? 1 : 0;
        n_rec++;
    }
    /* Last.fm's, by time, past the room of both (n_rec <= n, lf_n <= nl),
       then the two merged from the end: of the same time, the history's
       first */
    if (nl)
    {
        lf_at = n + nl;
        lf_n = 0;
        lf_max = nl;
        if (!in->lastfm_each(year, lf_rec, NULL))
            return false;
        uint32_t i = n_rec, j = lf_n, w = n_rec + lf_n;
        while (j)
        {
            const uint32_t l = lf_at + j - 1;
            if (i && rec_t[i - 1] > rec_t[l])
            {
                i--;
                w--;
                rec_song[w] = rec_song[i];
                rec_t[w] = rec_t[i];
                rec_heard[w] = rec_heard[i];
                rec_cnt[w] = rec_cnt[i];
            }
            else
            {
                j--;
                w--;
                rec_song[w] = rec_song[l];
                rec_t[w] = rec_t[l];
                rec_heard[w] = rec_heard[l];
                rec_cnt[w] = rec_cnt[l];
            }
        }
        n_rec += lf_n;
    }
    if (!milestones)
        return true;
    /* the milestones, as the plays go */
    static const uint32_t plays_at[] = { 100, 250, 500, 1000 };
    static const uint32_t minutes_at[] = { 10000, 50000, 100000 };
    for (uint32_t i = 0; i < n_rec; i++)
    {
        const uint32_t t = rec_t[i];
        if (t && !first_play_seen)
        {
            first_play_seen = true;
            if (n_ms < MILESTONES_MAX)
                ms[n_ms++] = (struct milestone){ HISTORY_MS_FIRST, t,
                                                 rec_song[i], 0 };
        }
        const uint64_t was_plays = cum_plays, was_secs = cum_secs;
        cum_plays += rec_cnt[i];
        cum_secs += rec_heard[i];
        for (size_t k = 0; k < ARRAYLEN(plays_at); k++)
            if (was_plays < plays_at[k] && cum_plays >= plays_at[k] && t
                && n_ms < MILESTONES_MAX)
                ms[n_ms++] = (struct milestone){ HISTORY_MS_PLAYS + k, t,
                                                 rec_song[i], plays_at[k] };
        for (size_t k = 0; k < ARRAYLEN(minutes_at); k++)
            if (was_secs < minutes_at[k] * 60ull
                && cum_secs >= minutes_at[k] * 60ull && t
                && n_ms < MILESTONES_MAX)
                ms[n_ms++] = (struct milestone){ HISTORY_MS_MINUTES + k, t,
                                                 rec_song[i], minutes_at[k] };
    }
    return true;
}

/* A year's stamp: every source of it, and the year before's. Its terms:
   the plays file, the Mac's plays, firstseen's, the songs it names (each
   one's entry, genres and ratio, and which song each record is), and the
   rest (the making's version, the year, whether it is the current one,
   the genre table, songs.dat's beginning, Last.fm's plays and ratio) */
#define TERMS 5
static uint8_t *stamp_ref;

static void lf_stamp(uint32_t t, uint32_t s, void *data)
{
    uint32_t *c = data;
    *c = hb_crc32(hb_crc32(*c, t), s);
    if (s < n_songs)
        stamp_ref[s / 8] |= 1 << (s % 8);
}

static uint32_t year_stamp(int year, uint32_t prev, uint32_t *terms,
                           uint8_t *ref)
{
    const int yi = year - 2000;
    memset(ref, 0, (n_songs + 7) / 8);
    uint32_t t = 0xffffffff;
    t = hb_crc32(t, in->plays_size[yi]);
    t = hb_crc32(t, in->plays_crc[yi]);
    terms[0] = t;
    /* which song each record is */
    uint32_t rc = 0xffffffff;
    const uint8_t *data = in->plays[yi];
    if (data && in->plays_size[yi] >= HB_PLAYS_HEAD
        && hb_le32(data) == HISTORY_MAGIC('R','W','H','P'))
    {
        const uint32_t n = (in->plays_size[yi] - HB_PLAYS_HEAD) / HB_RECORD;
        for (uint32_t i = 0; i < n; i++)
        {
            const uint32_t s =
                in->resolve(hb_le64(data + HB_PLAYS_HEAD + i * HB_RECORD));
            rc = hb_crc32(rc, s);
            if (s != HB_NO_SONG)
                ref[s / 8] |= 1 << (s % 8);
        }
    }
    uint32_t mc = 0xffffffff;
    for (uint32_t i = 0; i < in->mac_rows; i++)
    {
        const uint8_t *row = in->mac + i * 24;
        if (mac_year(row) != year)
            continue;
        mc = crc_32(row, 24, mc);
        const uint32_t s = in->song_of_id(hb_le64(row));
        if (s != HB_NO_SONG)
            ref[s / 8] |= 1 << (s % 8);
    }
    terms[1] = mc;
    uint32_t fc = 0xffffffff;
    for (uint32_t i = 0; i < in->first_rows; i++)
    {
        const uint8_t *row = in->first + i * 24;
        uint32_t d0, d1;
        if (!first_use[i] || !hb_le32(row + 12)
            || !hb_first_days(row, &d0, &d1)
            || d1 < hb_days_before_year(year)
            || d0 >= hb_days_before_year(year + 1))
            continue;
        fc = crc_32(row, 24, fc);
        const uint32_t s = first_song(i);
        if (s != HB_NO_SONG)
            ref[s / 8] |= 1 << (s % 8);
    }
    terms[2] = fc;
    /* Last.fm's: none, as a year without */
    uint32_t lc = 0;
    const uint32_t nl = in->lastfm_plays ? in->lastfm_plays[yi] : 0;
    if (nl)
    {
        uint32_t c = 0xffffffff;
        stamp_ref = ref;
        if (!in->lastfm_each(year, lf_stamp, &c))
            c = 0;
        lc = hb_crc32(hb_crc32(hb_crc32(0xffffffff, nl), in->lastfm_ratio), c);
    }
    uint32_t sc = hb_crc32(0xffffffff, rc);
    for (uint32_t s = 0; s < n_songs; s++)
    {
        if (!(ref[s / 8] & (1 << (s % 8))))
            continue;
        sc = hb_crc32(sc, s);
        sc = crc_32(hb_song(songs, s), HISTORY_SONG_SIZE, sc);
        sc = hb_crc32(sc, gen->flags[s] | gen->n[s] << 8);
        for (int k = 0; k < gen->n[s]; k++)
            sc = hb_crc32(sc, gen->members[gen->first[s] + k]);
        sc = hb_crc32(sc, in->ratio[s]);
    }
    terms[3] = sc;
    uint32_t x = 0xffffffff;
    x = hb_crc32(x, HB_VERSION);
    x = hb_crc32(x, year);
    x = hb_crc32(x, year == in->current);
    x = hb_crc32(x, in->table_crc);
    x = hb_crc32(x, in->created);
    x = hb_crc32(x, lc);
    terms[4] = x;
    uint32_t stamp = hb_crc32(0xffffffff, prev);
    for (int i = 0; i < TERMS; i++)
        stamp = hb_crc32(stamp, terms[i]);
    return stamp ? stamp : 1;
}

/* The output file, at the bottom of the memory as it grows: nothing else
   is taken from the bottom meanwhile */
static struct
{
    uint8_t *base;
    size_t len, cap;
    bool fail;
} out;

static void out_open(void)
{
    out.base = hb_take(8);
    out.cap = out.base ? 8 : 0;
    out.len = 0;
    out.fail = !out.base;
}

static uint8_t *out_reserve(size_t n)
{
    static uint8_t junk[64];
    if (out.fail)
        return junk;
    while (out.len + n > out.cap)
    {
        const size_t more = MAX(16384, (out.len + n - out.cap + 7) & ~7);
        uint8_t *p = hb_take(more);
        if (!p || p != out.base + out.cap)
        {
            out.fail = true;
            return junk;
        }
        out.cap += more;
    }
    uint8_t *p = out.base + out.len;
    out.len += n;
    return p;
}

/* Sections, each its entries and then its strings */
#define SECTIONS_MAX 4096
static struct dir_entry
{
    uint16_t type, key;
    uint32_t entries, offset, size;
} *dir;
static uint32_t n_dir;
static struct
{
    size_t start, strings;
    uint32_t rows, row_size;
    uint32_t *tab, mask;
    size_t top;
    uint16_t type, key;
} sec;

static uint32_t str_hash(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

static bool sec_begin(int type, int key, uint32_t rows, size_t entries)
{
    sec.type = type;
    sec.key = key;
    sec.rows = rows;
    sec.start = out.len;
    uint8_t *e = out_reserve(entries);
    if (out.fail)
        return false;
    memset(e, 0, entries);
    sec.strings = out.len;
    *out_reserve(1) = 0;
    uint32_t size = 64;
    while (size < (rows * 2 + 4) * 2)
        size <<= 1;
    sec.top = hb_top_mark();
    sec.tab = hb_take_top(size * sizeof(uint32_t));
    if (!sec.tab)
    {
        out.fail = true;
        return false;
    }
    memset(sec.tab, 0, size * sizeof(uint32_t));
    sec.mask = size - 1;
    return true;
}

static uint32_t sec_str(const char *s)
{
    if (!s || !*s || out.fail)
        return 0;
    uint32_t i = str_hash(s) & sec.mask;
    while (sec.tab[i])
    {
        if (!strcmp((const char *)out.base + sec.strings + sec.tab[i], s))
            return sec.tab[i];
        i = (i + 1) & sec.mask;
    }
    const size_t len = strlen(s) + 1;
    const uint32_t off = out.len - sec.strings;
    uint8_t *p = out_reserve(len);
    if (out.fail)
        return 0;
    memcpy(p, s, len);
    sec.tab[i] = off;
    return off;
}

static uint8_t *sec_entries(void)
{
    return out.base + sec.start;
}

static void sec_end(void)
{
    while (out.len & 3)
        *out_reserve(1) = 0;
    if (out.fail || n_dir >= SECTIONS_MAX)
    {
        out.fail = true;
        return;
    }
    dir[n_dir++] = (struct dir_entry){ sec.type, sec.key, sec.rows, sec.start,
                                       out.len - sec.start };
    hb_top_release(sec.top);
}

/* The scope's accumulators, emptied */
static void scope_clear(void)
{
    memset(a_sec, 0, n_songs * sizeof(uint32_t));
    memset(a_cnt, 0, n_songs * sizeof(uint32_t));
    memset(a_milli, 0, n_songs * sizeof(uint32_t));
    memset(a_est, 0, n_songs * sizeof(uint32_t));
    memset(a_first, 0, n_songs * sizeof(uint32_t));
    memset(a_last, 0, n_songs * sizeof(uint32_t));
    memset(bar_sec, 0, BARS * sizeof(uint32_t));
    memset(bar_cnt, 0, BARS * sizeof(uint32_t));
}

static uint32_t milli_of(uint32_t s)
{
    return a_cnt[s] * 1000 + a_milli[s];
}

static uint32_t sec_of(uint32_t s)
{
    return a_sec[s] + a_est[s];
}

/* songs: plays, then seconds, then the first in songs.dat */
static int cmp_song(const void *pa, const void *pb)
{
    const uint32_t a = *(const uint32_t *)pa, b = *(const uint32_t *)pb;
    const uint32_t ma = milli_of(a), mb = milli_of(b);
    if (ma != mb)
        return ma > mb ? -1 : 1;
    const uint32_t sa = sec_of(a), sb = sec_of(b);
    if (sa != sb)
        return sa > sb ? -1 : 1;
    return a < b ? -1 : a > b;
}

/* songs a list counts its own plays and seconds of: list_* by song */
static uint32_t *l_cnt, *l_sec;

static int cmp_list_song(const void *pa, const void *pb)
{
    const uint32_t a = *(const uint32_t *)pa, b = *(const uint32_t *)pb;
    if (l_cnt[a] != l_cnt[b])
        return l_cnt[a] > l_cnt[b] ? -1 : 1;
    if (l_sec[a] != l_sec[b])
        return l_sec[a] > l_sec[b] ? -1 : 1;
    return a < b ? -1 : a > b;
}

static int cmp_artist(const void *pa, const void *pb)
{
    const uint32_t a = *(const uint32_t *)pa, b = *(const uint32_t *)pb;
    if (as_sec[a] != as_sec[b])
        return as_sec[a] > as_sec[b] ? -1 : 1;
    if (as_milli[a] != as_milli[b])
        return as_milli[a] > as_milli[b] ? -1 : 1;
    return art_key[a] < art_key[b] ? -1 : art_key[a] > art_key[b];
}

static int cmp_album(const void *pa, const void *pb)
{
    const uint32_t a = *(const uint32_t *)pa, b = *(const uint32_t *)pb;
    if (al_sec[a] != al_sec[b])
        return al_sec[a] > al_sec[b] ? -1 : 1;
    if (al_milli[a] != al_milli[b])
        return al_milli[a] > al_milli[b] ? -1 : 1;
    return alb_key[a] < alb_key[b] ? -1 : alb_key[a] > alb_key[b];
}

/* shares: by a value table, then the key */
static uint32_t *share;
static const uint32_t *share_key32;
static const uint64_t *share_key64;

static int cmp_share(const void *pa, const void *pb)
{
    const uint32_t a = *(const uint32_t *)pa, b = *(const uint32_t *)pb;
    if (share[a] != share[b])
        return share[a] > share[b] ? -1 : 1;
    if (share_key64)
        return share_key64[a] < share_key64[b] ? -1
               : share_key64[a] > share_key64[b];
    if (share_key32)
        return share_key32[a] < share_key32[b] ? -1
               : share_key32[a] > share_key32[b];
    return a < b ? -1 : a > b;
}

/* Songs Finder added again: one leader for each, which takes the others'
   plays (open point 16) */
static int cmp_group(const void *pa, const void *pb)
{
    const uint32_t a = *(const uint32_t *)pa, b = *(const uint32_t *)pb;
    if (k_artist[a] != k_artist[b])
        return k_artist[a] < k_artist[b] ? -1 : 1;
    if (k_title[a] != k_title[b])
        return k_title[a] < k_title[b] ? -1 : 1;
    if (k_album[a] != k_album[b])
        return k_album[a] < k_album[b] ? -1 : 1;
    return a < b ? -1 : a > b;
}

static bool same_names(uint32_t a, uint32_t b)
{
    return k_artist[a] == k_artist[b] && k_title[a] == k_title[b]
           && k_album[a] == k_album[b];
}

static bool group(void)
{
    /* every song its own, those of no play of the scope too, as the lists
       by time read them */
    for (uint32_t s = 0; s < n_songs; s++)
        leader[s] = s;
    const size_t top = hb_top_mark();
    uint32_t *order = hb_take_top((n_touched + 1) * sizeof(uint32_t));
    if (!order)
        return false;
    memcpy(order, touched, n_touched * sizeof(uint32_t));
    qsort(order, n_touched, sizeof(uint32_t), cmp_group);
    for (uint32_t i = 0; i < n_touched;)
    {
        uint32_t j = i + 1;
        while (j < n_touched && same_names(order[i], order[j]))
            j++;
        /* a run of the same names: each not yet taken leads those within
           SAME_SONG_MS of it */
        if (*song_str(order[i], HB_S_TITLE))
        {
            for (uint32_t a = i; a < j; a++)
            {
                const uint32_t l = order[a];
                if (leader[l] != l)
                    continue;
                for (uint32_t b = a + 1; b < j; b++)
                {
                    const uint32_t x = order[b];
                    if (leader[x] != x)
                        continue;
                    const uint32_t la = song_len(l), lb = song_len(x);
                    if ((la > lb ? la - lb : lb - la) > SAME_SONG_MS)
                        continue;
                    leader[x] = l;
                    a_sec[l] += a_sec[x];
                    a_cnt[l] += a_cnt[x];
                    a_milli[l] += a_milli[x];
                    a_est[l] += a_est[x];
                    if (a_first[x] && (!a_first[l] || a_first[x] < a_first[l]))
                        a_first[l] = a_first[x];
                    if (a_last[x] > a_last[l])
                        a_last[l] = a_last[x];
                    a_sec[x] = a_cnt[x] = a_milli[x] = a_est[x] = 0;
                    a_first[x] = a_last[x] = 0;
                }
            }
        }
        i = j;
    }
    hb_top_release(top);
    return true;
}

/* The scope's songs, leaders, artists and albums, once its plays are in
   a_* */
static uint32_t *disc;          /* per song: still a discovery of the year */

static bool scope_finish(void)
{
    n_touched = 0;
    for (uint32_t s = 0; s < n_songs; s++)
        if (a_sec[s] || a_cnt[s] || a_milli[s] || a_est[s])
            touched[n_touched++] = s;
    if (!group())
        return false;
    n_ranked = 0;
    for (uint32_t i = 0; i < n_touched; i++)
        if (leader[touched[i]] == touched[i])
            ranked[n_ranked++] = touched[i];
    qsort(ranked, n_ranked, sizeof(uint32_t), cmp_song);
    /* artists and albums: named by their first song of the scope */
    memset(as_sec, 0, n_art * sizeof(uint32_t));
    memset(as_milli, 0, n_art * sizeof(uint32_t));
    memset(al_sec, 0, n_alb * sizeof(uint32_t));
    memset(al_milli, 0, n_alb * sizeof(uint32_t));
    for (uint32_t a = 0; a < n_art; a++)
        as_name[a] = art_cover[a] = NO_INDEX;
    for (uint32_t a = 0; a < n_alb; a++)
        al_name[a] = alb_cover[a] = NO_INDEX;
    for (uint32_t i = 0; i < n_touched; i++)
    {
        const uint32_t s = touched[i];
        const uint32_t a = art_of[s], b = alb_of[s];
        if (a != NO_INDEX && as_name[a] == NO_INDEX)
            as_name[a] = s;
        if (b != NO_INDEX && al_name[b] == NO_INDEX)
            al_name[b] = s;
        if (leader[s] != s)
            continue;
        if (a != NO_INDEX)
        {
            as_sec[a] += sec_of(s);
            as_milli[a] += milli_of(s);
        }
        if (b != NO_INDEX)
        {
            al_sec[b] += sec_of(s);
            al_milli[b] += milli_of(s);
        }
    }
    n_art_ranked = n_alb_ranked = 0;
    for (uint32_t a = 0; a < n_art; a++)
        if (as_sec[a] || as_milli[a])
            art_ranked[n_art_ranked++] = a;
    for (uint32_t b = 0; b < n_alb; b++)
        if (al_sec[b] || al_milli[b])
            alb_ranked[n_alb_ranked++] = b;
    qsort(art_ranked, n_art_ranked, sizeof(uint32_t), cmp_artist);
    qsort(alb_ranked, n_alb_ranked, sizeof(uint32_t), cmp_album);
    for (uint32_t i = 0; i < n_ranked; i++)
    {
        const uint32_t s = ranked[i];
        if (art_of[s] != NO_INDEX && art_cover[art_of[s]] == NO_INDEX)
            art_cover[art_of[s]] = s;
        if (alb_of[s] != NO_INDEX && alb_cover[alb_of[s]] == NO_INDEX)
            alb_cover[alb_of[s]] = s;
    }
    return true;
}

/* Genres: each leader's own, else its artist's top genre of the scope */
static uint32_t *gkey;          /* each shown genre's genre_hash() */
static uint8_t *gfamily;        /* and family */
static uint32_t *pair_start, *pair_n, *pair_song, *pair_share;
static uint32_t n_pairs;
static uint32_t *fam_sec;       /* GENRE_FAMILIES, by hb_years() */
static uint32_t total_sec;      /* the scope's, both kinds, every play */
/* the rows of section 7/0: big genres, families, Other */
#define ROWS_MAX (1024 + GENRE_FAMILIES + 1)
static struct row
{
    uint8_t kind, family;
    uint16_t flags;
    uint32_t genre;             /* kind 0 */
    uint32_t sec, prev;
    uint32_t first, n;          /* kinds 1 and 2: their genres in small[] */
} *rows;
static uint32_t n_rows, n_big;
static uint32_t *small;         /* the small genres of the rows, in order */
static uint32_t n_small;

static int song_genres(uint32_t s, uint32_t *out)
{
    if (gen->n[s])
    {
        for (int k = 0; k < gen->n[s]; k++)
            out[k] = gen->members[gen->first[s] + k];
        return gen->n[s];
    }
    const uint32_t a = art_of[s];
    if ((gen->flags[s] & HISTORY_GENRE_NONE) && a != NO_INDEX
        && art_genre[a] != NO_INDEX)
    {
        out[0] = art_genre[a];
        return 1;
    }
    return 0;
}

static uint32_t share_of(uint32_t sec, int k, int j)
{
    return sec / k + ((uint32_t)j < sec % k ? 1 : 0);
}

static int cmp_triple(const void *pa, const void *pb)
{
    const uint32_t *a = pa, *b = pb;
    if (a[0] != b[0])
        return a[0] < b[0] ? -1 : 1;
    return a[1] < b[1] ? -1 : a[1] > b[1];
}

static uint32_t *g_order;

static int cmp_genre(const void *pa, const void *pb)
{
    const uint32_t a = *(const uint32_t *)pa, b = *(const uint32_t *)pb;
    if (g_sec[a] != g_sec[b])
        return g_sec[a] > g_sec[b] ? -1 : 1;
    return a < b ? -1 : a > b;
}

static int cmp_family_row(const void *pa, const void *pb)
{
    const struct row *a = pa, *b = pb;
    if (a->sec != b->sec)
        return a->sec > b->sec ? -1 : 1;
    return a->family < b->family ? -1 : a->family > b->family;
}

static bool scope_genres(void)
{
    for (uint32_t a = 0; a < n_art; a++)
        art_genre[a] = NO_INDEX;
    memset(g_sec, 0, n_shown * sizeof(uint32_t));
    memset(fam_sec, 0, GENRE_FAMILIES * sizeof(uint32_t));
    n_rows = n_big = n_small = n_pairs = 0;
    if (!gen->have_table)
        return true;
    /* the artists' top genres, from their songs with genres of their own */
    const size_t top = hb_top_mark();
    uint32_t n_triples = 0;
    for (uint32_t i = 0; i < n_ranked; i++)
        if (art_of[ranked[i]] != NO_INDEX)
            n_triples += gen->n[ranked[i]];
    uint32_t *tri = hb_take_top((n_triples + 1) * 3 * sizeof(uint32_t));
    if (!tri)
        return false;
    uint32_t t = 0;
    for (uint32_t i = 0; i < n_ranked; i++)
    {
        const uint32_t s = ranked[i], a = art_of[s];
        const int k = gen->n[s];
        if (a == NO_INDEX || !k)
            continue;
        const uint32_t sec = sec_of(s);
        for (int j = 0; j < k; j++, t++)
        {
            tri[t * 3] = a;
            tri[t * 3 + 1] = gen->members[gen->first[s] + j];
            tri[t * 3 + 2] = share_of(sec, k, j);
        }
    }
    qsort(tri, n_triples, 3 * sizeof(uint32_t), cmp_triple);
    for (uint32_t i = 0; i < n_triples;)
    {
        const uint32_t a = tri[i * 3];
        uint32_t best = NO_INDEX, best_sec = 0;
        while (i < n_triples && tri[i * 3] == a)
        {
            const uint32_t g = tri[i * 3 + 1];
            uint32_t sum = 0;
            while (i < n_triples && tri[i * 3] == a && tri[i * 3 + 1] == g)
                sum += tri[i++ * 3 + 2];
            if (best == NO_INDEX || sum > best_sec)
            {
                best = g;
                best_sec = sum;
            }
        }
        art_genre[a] = best;
    }
    hb_top_release(top);
    /* each genre's leaders, in the songs' order, and their shares */
    memset(pair_n, 0, n_shown * sizeof(uint32_t));
    uint32_t gl[GENRE_MAX_VALUES];
    for (uint32_t i = 0; i < n_ranked; i++)
    {
        const int k = song_genres(ranked[i], gl);
        for (int j = 0; j < k; j++)
            if (gl[j] < n_shown)
                pair_n[gl[j]]++;
    }
    uint32_t at = 0;
    for (uint32_t g = 0; g < n_shown; g++)
    {
        pair_start[g] = at;
        at += pair_n[g];
        pair_n[g] = 0;
    }
    n_pairs = at;
    for (uint32_t i = 0; i < n_ranked; i++)
    {
        const uint32_t s = ranked[i];
        const int k = song_genres(s, gl);
        const uint32_t sec = sec_of(s);
        for (int j = 0; j < k; j++)
        {
            const uint32_t g = gl[j];
            if (g >= n_shown)
                continue;
            const uint32_t p = pair_start[g] + pair_n[g]++;
            pair_song[p] = s;
            pair_share[p] = share_of(sec, k, j);
            g_sec[g] += pair_share[p];
        }
    }
    /* rows: genres of GENRE_ROW_PERMILLE or more, then families, then
       Other */
    uint32_t n_order = 0;
    for (uint32_t g = 0; g < n_shown; g++)
        if (g_sec[g])
            g_order[n_order++] = g;
    qsort(g_order, n_order, sizeof(uint32_t), cmp_genre);
    for (uint32_t i = 0; i < n_order; i++)
    {
        const uint32_t g = g_order[i];
        if (gfamily[g] < GENRE_FAMILIES)
            fam_sec[gfamily[g]] += g_sec[g];
        if ((uint64_t)g_sec[g] * 1000 >= (uint64_t)total_sec * GENRE_ROW_PERMILLE
            && n_rows < ROWS_MAX)
        {
            struct row *r = &rows[n_rows++];
            memset(r, 0, sizeof(*r));
            r->kind = 0;
            r->family = gfamily[g];
            r->genre = g;
            r->sec = g_sec[g];
        }
    }
    n_big = n_rows;
    uint32_t fam_small[GENRE_FAMILIES + 1];
    memset(fam_small, 0, sizeof(fam_small));
    for (uint32_t i = 0; i < n_order; i++)
    {
        const uint32_t g = g_order[i];
        if ((uint64_t)g_sec[g] * 1000 >= (uint64_t)total_sec * GENRE_ROW_PERMILLE)
            continue;
        fam_small[MIN(gfamily[g], GENRE_FAMILIES)] += g_sec[g];
    }
    struct row fam_rows[GENRE_FAMILIES];
    int n_fam = 0;
    uint32_t other = fam_small[GENRE_FAMILIES];
    for (int f = 0; f < GENRE_FAMILIES; f++)
    {
        if (!fam_small[f])
            continue;
        if ((uint64_t)fam_small[f] * 1000
            >= (uint64_t)total_sec * GENRE_ROW_PERMILLE)
        {
            struct row *r = &fam_rows[n_fam++];
            memset(r, 0, sizeof(*r));
            r->kind = 1;
            r->family = f;
            r->sec = fam_small[f];
            const uint32_t word = gen->table.family_word[f];
            for (uint32_t b = 0; b < n_big; b++)
                if (rows[b].genre == word)
                    r->flags = 0x0001;
        }
        else
            other += fam_small[f];
    }
    qsort(fam_rows, n_fam, sizeof(struct row), cmp_family_row);
    for (int i = 0; i < n_fam && n_rows < ROWS_MAX; i++)
        rows[n_rows++] = fam_rows[i];
    if (other && n_rows < ROWS_MAX)
    {
        struct row *r = &rows[n_rows++];
        memset(r, 0, sizeof(*r));
        r->kind = 2;
        r->family = 0xff;
        r->sec = other;
    }
    /* each family row's and Other's genres, in the genres' order */
    for (uint32_t ri = n_big; ri < n_rows; ri++)
    {
        struct row *r = &rows[ri];
        r->first = n_small;
        for (uint32_t i = 0; i < n_order; i++)
        {
            const uint32_t g = g_order[i];
            if ((uint64_t)g_sec[g] * 1000
                >= (uint64_t)total_sec * GENRE_ROW_PERMILLE)
                continue;
            const int f = MIN(gfamily[g], GENRE_FAMILIES);
            bool mine;
            if (r->kind == 1)
                mine = f == r->family;
            else
            {
                /* Other: the families without a row of their own */
                mine = true;
                for (uint32_t q = n_big; q < n_rows; q++)
                    if (rows[q].kind == 1 && rows[q].family == f)
                        mine = false;
            }
            if (mine)
                small[n_small++] = g;
        }
        r->n = n_small - r->first;
    }
    return true;
}

/* the year before's seconds of a set of genres */
static uint32_t prev_genre(int yi, uint32_t g)
{
    return yi > 0 && g < n_shown ? gen_sec_y[(size_t)(yi - 1) * n_shown + g] : 0;
}

/* Section writers */
static void put_song_row(uint8_t *p, uint32_t s, uint32_t sec, uint32_t milli)
{
    const uint16_t flags = hb_le16(hb_song(songs, s) + HB_S_FLAGS);
    hb_put32(p, s);
    hb_put32(p + 4, sec);
    hb_put16(p + 8, MIN(milli / 1000, 65535u));
    hb_put16(p + 10, (flags & HISTORY_SONG_ON_IPOD) ? 0 : 0x01);
    hb_put32(p + 12, sec_str(song_str(s, HB_S_TITLE)));
    hb_put32(p + 16, sec_str(song_str(s, HB_S_ARTIST)));
}

/* songs of list[], at most max, ON_IPOD only if mix; their own figures, or
   l_cnt and l_sec's */
static bool on_ipod(uint32_t s)
{
    return hb_le16(hb_song(songs, s) + HB_S_FLAGS) & HISTORY_SONG_ON_IPOD;
}

static void write_songs(int type, int key, const uint32_t *list, uint32_t n,
                        uint32_t max, bool mix, bool own)
{
    uint32_t rows_n = 0;
    for (uint32_t i = 0; i < n && rows_n < max; i++)
        if (!mix || on_ipod(list[i]))
            rows_n++;
    if (!rows_n)
        return;
    if (!sec_begin(type, key, rows_n, rows_n * 20))
        return;
    uint32_t r = 0;
    for (uint32_t i = 0; i < n && r < rows_n; i++)
    {
        const uint32_t s = list[i];
        if (mix && !on_ipod(s))
            continue;
        uint8_t *p = sec_entries() + r++ * 20;
        if (own)
            put_song_row(p, s, l_sec[s], l_cnt[s] * 1000);
        else
            put_song_row(p, s, sec_of(s), milli_of(s));
    }
    sec_end();
}

static void put_artist_row(uint8_t *p, uint32_t a, uint32_t sec,
                           uint32_t milli, uint32_t cover)
{
    hb_put32(p, sec_str(song_str(as_name[a], HB_S_ARTIST)));
    hb_put32(p + 4, sec);
    hb_put16(p + 8, MIN(milli / 1000, 65535u));
    hb_put16(p + 10, art_top10[a]);
    hb_put32(p + 12, cover);
}

static void put_album_row(uint8_t *p, uint32_t b, uint32_t sec,
                          uint32_t milli, uint32_t cover)
{
    hb_put32(p, sec_str(song_str(al_name[b], HB_S_ALBUM)));
    hb_put32(p + 4, sec_str(album_artist_str(al_name[b])));
    hb_put32(p + 8, sec);
    hb_put16(p + 12, MIN(milli / 1000, 65535u));
    hb_put16(p + 14, 0);
    hb_put32(p + 16, cover);
}

static void write_artists(int type, int key, const uint32_t *list, uint32_t n,
                          uint32_t max)
{
    const uint32_t rows_n = MIN(n, max);
    if (!rows_n || !sec_begin(type, key, rows_n, rows_n * 16))
        return;
    for (uint32_t i = 0; i < rows_n; i++)
    {
        const uint32_t a = list[i];
        put_artist_row(sec_entries() + i * 16, a, as_sec[a], as_milli[a],
                       art_cover[a]);
    }
    sec_end();
}

/* a genre's songs (in the songs' order), artists and albums (by its share
   of their seconds) */
static uint32_t *tmp_sec, *tmp_milli, *tmp_cover;

static uint32_t genre_group(uint32_t g, bool albums, uint32_t *list)
{
    const uint32_t p0 = pair_start[g], pn = pair_n[g];
    uint32_t n = 0;
    for (uint32_t i = 0; i < pn; i++)
    {
        const uint32_t s = pair_song[p0 + i];
        const uint32_t x = albums ? alb_of[s] : art_of[s];
        if (x == NO_INDEX)
            continue;
        if (tmp_cover[x] == NO_INDEX)
        {
            tmp_cover[x] = s;
            tmp_sec[x] = tmp_milli[x] = 0;
            list[n++] = x;
        }
        tmp_sec[x] += pair_share[p0 + i];
        tmp_milli[x] += milli_of(s);
    }
    share = tmp_sec;
    share_key64 = albums ? alb_key : NULL;
    share_key32 = albums ? NULL : art_key;
    qsort(list, n, sizeof(uint32_t), cmp_share);
    return n;
}

static void genre_albums(int key, uint32_t g, uint32_t max)
{
    const size_t top = hb_top_mark();
    uint32_t *list = hb_take_top((pair_n[g] + 1) * sizeof(uint32_t));
    if (!list)
    {
        out.fail = true;
        return;
    }
    const uint32_t n = genre_group(g, true, list);
    const uint32_t rows_n = MIN(n, max);
    if (rows_n && sec_begin(HISTORY_SEC_ALBUMS, key, rows_n, rows_n * 20))
    {
        for (uint32_t i = 0; i < rows_n; i++)
        {
            const uint32_t b = list[i];
            put_album_row(sec_entries() + i * 20, b, tmp_sec[b], tmp_milli[b],
                          tmp_cover[b]);
        }
        sec_end();
    }
    for (uint32_t i = 0; i < n; i++)
        tmp_cover[list[i]] = NO_INDEX;
    hb_top_release(top);
}

static void genre_artists(int key, uint32_t g, uint32_t max)
{
    const size_t top = hb_top_mark();
    uint32_t *list = hb_take_top((pair_n[g] + 1) * sizeof(uint32_t));
    if (!list)
    {
        out.fail = true;
        return;
    }
    const uint32_t n = genre_group(g, false, list);
    const uint32_t rows_n = MIN(n, max);
    if (rows_n && sec_begin(HISTORY_SEC_ARTIST_LIST, key, rows_n, rows_n * 16))
    {
        for (uint32_t i = 0; i < rows_n; i++)
        {
            const uint32_t a = list[i];
            put_artist_row(sec_entries() + i * 16, a, tmp_sec[a], tmp_milli[a],
                           tmp_cover[a]);
        }
        sec_end();
    }
    for (uint32_t i = 0; i < n; i++)
        tmp_cover[list[i]] = NO_INDEX;
    hb_top_release(top);
}

static void genre_songs(int key, uint32_t g, uint32_t max)
{
    write_songs(HISTORY_SEC_SONG_LIST, key, pair_song + pair_start[g],
                pair_n[g], max, false, false);
}

/* Section 7/0 and 8: the Genres rows */
static const char *genre_name(uint32_t g)
{
    const char *name = g < n_shown ? genre_shown_name(&gen->table, g) : NULL;
    return name ? name : "";
}

static uint32_t row_prev(int yi, const struct row *r)
{
    if (r->kind == 0)
        return prev_genre(yi, r->genre);
    uint32_t sum = 0;
    for (uint32_t i = 0; i < r->n; i++)
        sum += prev_genre(yi, small[r->first + i]);
    return sum;
}

static void put_genre_row(uint8_t *p, uint32_t g, int yi)
{
    hb_put32(p, sec_str(genre_name(g)));
    hb_put32(p + 4, gkey[g]);
    hb_put32(p + 8, g_sec[g]);
    hb_put32(p + 12, prev_genre(yi, g));
    p[16] = gfamily[g];
    p[17] = 0;
    hb_put16(p + 18, 0);
}

static void write_genre_rows(int yi)
{
    if (!n_rows)
        return;
    if (sec_begin(HISTORY_SEC_GENRES, 0, n_rows, n_rows * 20))
    {
        for (uint32_t i = 0; i < n_rows; i++)
        {
            const struct row *r = &rows[i];
            uint8_t *p = sec_entries() + i * 20;
            if (r->kind == 0)
            {
                put_genre_row(p, r->genre, yi);
                continue;
            }
            const uint32_t word = r->kind == 1
                                  ? gen->table.family_word[r->family]
                                  : GENRE_NO_SHOWN;
            hb_put32(p, word != GENRE_NO_SHOWN ? sec_str(genre_name(word)) : 0);
            hb_put32(p + 4, 0);
            hb_put32(p + 8, r->sec);
            hb_put32(p + 12, row_prev(yi, r));
            p[16] = r->family;
            p[17] = r->kind;
            hb_put16(p + 18, r->flags);
        }
        sec_end();
    }
    /* the families' totals */
    uint32_t fams[GENRE_FAMILIES], nf = 0;
    for (int f = 0; f < GENRE_FAMILIES; f++)
        if (fam_sec[f])
            fams[nf++] = f;
    /* by seconds, then family: few, so in place */
    for (uint32_t i = 1; i < nf; i++)
        for (uint32_t j = i; j > 0; j--)
        {
            const uint32_t a = fams[j - 1], b = fams[j];
            if (fam_sec[a] > fam_sec[b] || (fam_sec[a] == fam_sec[b] && a < b))
                break;
            fams[j - 1] = b;
            fams[j] = a;
        }
    if (nf && sec_begin(HISTORY_SEC_GENRES, 1, nf, nf * 12))
    {
        for (uint32_t i = 0; i < nf; i++)
        {
            uint8_t *p = sec_entries() + i * 12;
            const uint32_t f = fams[i];
            uint32_t prev = 0;
            for (uint32_t g = 0; g < n_shown; g++)
                if (gfamily[g] == f)
                    prev += prev_genre(yi, g);
            p[0] = f;
            p[1] = 0;
            hb_put16(p + 2, 0);
            hb_put32(p + 4, fam_sec[f]);
            hb_put32(p + 8, prev);
        }
        sec_end();
    }
}

static void write_small_rows(int yi)
{
    for (uint32_t ri = n_big; ri < n_rows; ri++)
    {
        const struct row *r = &rows[ri];
        if (!r->n || !sec_begin(HISTORY_SEC_GENRE_ROWS, ri, r->n, r->n * 20))
            continue;
        for (uint32_t i = 0; i < r->n; i++)
            put_genre_row(sec_entries() + i * 20, small[r->first + i], yi);
        sec_end();
    }
}

/* Highlights */
static struct
{
    uint8_t kind;
    uint32_t cover, value1, value2;
    const char *text1, *text2;
} hl[HISTORY_HIGHLIGHTS];
static int n_hl;

static void hl_add(int kind, uint32_t cover, uint32_t v1, uint32_t v2,
                   const char *t1, const char *t2)
{
    if (n_hl < HISTORY_HIGHLIGHTS)
        hl[n_hl++] = (typeof(hl[0])){ kind, cover, v1, v2, t1, t2 };
}

static uint32_t permille(uint32_t part)
{
    return total_sec ? (uint64_t)part * 1000 / total_sec : 0;
}

static void highlights(int yi, bool all_time)
{
    n_hl = 0;
    const uint32_t top = n_ranked ? ranked[0] : NO_INDEX;
    const struct year_sum sum = all_time ? (struct year_sum){ 0 } : ysum[yi];
    uint32_t minutes, plays;
    if (all_time)
    {
        uint64_t sec = 0, pl = 0, milli = 0;
        for (int y = 0; y < n_years; y++)
        {
            sec += ysum[y].sec + ysum[y].est;
            pl += ysum[y].plays;
            milli += ysum[y].est_milli;
        }
        minutes = sec / 60;
        plays = pl + milli / 1000;
    }
    else
    {
        minutes = (sum.sec + sum.est) / 60;
        plays = sum.plays + sum.est_milli / 1000;
    }
    if (total_sec)
        hl_add(HISTORY_HL_YEAR, top, minutes, plays, "", "");
    if (top != NO_INDEX)
        hl_add(HISTORY_HL_SONG, top, milli_of(top) / 1000, sec_of(top),
               song_str(top, HB_S_TITLE), song_str(top, HB_S_ARTIST));
    if (n_art_ranked)
    {
        const uint32_t a = art_ranked[0];
        hl_add(HISTORY_HL_ARTIST, art_cover[a], as_sec[a], as_milli[a] / 1000,
               song_str(as_name[a], HB_S_ARTIST), "");
    }
    if (n_alb_ranked)
    {
        const uint32_t b = alb_ranked[0];
        hl_add(HISTORY_HL_ALBUM, alb_cover[b], al_sec[b], al_milli[b] / 1000,
               song_str(al_name[b], HB_S_ALBUM), album_artist_str(al_name[b]));
    }
    if (n_big)
    {
        const uint32_t g = rows[0].genre, f = gfamily[g];
        const uint32_t word = f < GENRE_FAMILIES ? gen->table.family_word[f]
                                                 : GENRE_NO_SHOWN;
        hl_add(HISTORY_HL_GENRE, pair_n[g] ? pair_song[pair_start[g]] : NO_INDEX,
               permille(g_sec[g]),
               f < GENRE_FAMILIES ? permille(fam_sec[f]) : 0, genre_name(g),
               word != GENRE_NO_SHOWN ? genre_name(word) : "");
    }
    if (!all_time)
    {
        for (uint32_t i = 0; i < n_ranked; i++)
        {
            const uint32_t s = ranked[i];
            if (disc[s] && on_ipod(s))
            {
                hl_add(HISTORY_HL_DISCOVERY, s, milli_of(s) / 1000, sec_of(s),
                       song_str(s, HB_S_TITLE), song_str(s, HB_S_ARTIST));
                break;
            }
        }
    }
    bool dated = false;
    for (int h = 0; h < 24; h++)
        dated |= bar_sec[BAR_HOUR + h] || bar_cnt[BAR_HOUR + h];
    if (dated)
    {
        int ph = 0, pw = 0;
        for (int h = 1; h < 24; h++)
            if (bar_sec[BAR_HOUR + h] > bar_sec[BAR_HOUR + ph])
                ph = h;
        for (int w = 1; w < 7; w++)
            if (bar_sec[BAR_WDAY + w] > bar_sec[BAR_WDAY + pw])
                pw = w;
        hl_add(HISTORY_HL_WHEN, top, ph, pw, "", "");
    }
    if (!all_time)
    {
        for (uint32_t i = 0; i < MIN(10u, n_art_ranked) && yi >= 2; i++)
        {
            const uint32_t a = art_ranked[i];
            if (art_sec_y[(size_t)(yi - 1) * n_art + a])
                continue;
            int last = -1;
            for (int y = yi - 2; y >= 0 && last < 0; y--)
                if (art_sec_y[(size_t)y * n_art + a])
                    last = y;
            if (last >= 0)
            {
                /* eight pages: a comeback takes the milestone's place */
                hl_add(HISTORY_HL_COMEBACK, art_cover[a], as_sec[a],
                       in->first_year + last, song_str(as_name[a], HB_S_ARTIST),
                       "");
                return;
            }
        }
    }
    const int year = all_time ? 0 : in->first_year + yi;
    for (int i = n_ms; i-- > 0;)
    {
        if (!all_time && hb_year_of(ms[i].time) != year)
            continue;
        const uint32_t s = ms[i].song;
        hl_add(HISTORY_HL_MILESTONE, s, ms[i].kind, ms[i].value,
               s != HB_NO_SONG ? song_str(s, HB_S_TITLE) : "",
               s != HB_NO_SONG ? song_str(s, HB_S_ARTIST) : "");
        break;
    }
}

static void write_highlights(void)
{
    if (!n_hl || !sec_begin(HISTORY_SEC_HIGHLIGHTS, 0, n_hl, n_hl * 24))
        return;
    for (int i = 0; i < n_hl; i++)
    {
        uint8_t *p = sec_entries() + i * 24;
        p[0] = hl[i].kind;
        p[1] = 0;
        hb_put16(p + 2, 0);
        hb_put32(p + 4, hl[i].cover);
        hb_put32(p + 8, hl[i].value1);
        hb_put32(p + 12, hl[i].value2);
        hb_put32(p + 16, sec_str(hl[i].text1));
        hb_put32(p + 20, sec_str(hl[i].text2));
    }
    sec_end();
}

/* the songs of the records of a month (what 0), an hour (1), or a time
   span (from, to], by leader, into l_cnt and l_sec: appended to list */
static uint8_t *l_mark;

static void time_collect(uint32_t *list, uint32_t *n, int what, int which,
                         uint32_t from, uint32_t to)
{
    for (uint32_t i = 0; i < n_rec; i++)
    {
        const uint32_t t = rec_t[i], s = rec_song[i];
        if (!t || s == HB_NO_SONG || (!rec_heard[i] && !rec_cnt[i]))
            continue;
        if (what >= 0)
        {
            struct hb_date d;
            hb_date(t, &d);
            if ((what == 0 ? d.month : d.hour) != which)
                continue;
        }
        else if (t <= from || t > to)
            continue;
        const uint32_t l = leader[s];
        if (!l_mark[l])
        {
            l_mark[l] = 1;
            list[(*n)++] = l;
        }
        l_cnt[l] += rec_cnt[i];
        l_sec[l] += rec_heard[i];
    }
}

static void time_done(const uint32_t *list, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
    {
        l_mark[list[i]] = 0;
        l_cnt[list[i]] = l_sec[list[i]] = 0;
    }
}

static void write_albums(const uint32_t *list, uint32_t n, uint32_t max)
{
    const uint32_t rows_n = MIN(n, max);
    if (!rows_n || !sec_begin(HISTORY_SEC_ALBUMS, 0, rows_n, rows_n * 20))
        return;
    for (uint32_t i = 0; i < rows_n; i++)
    {
        const uint32_t b = list[i];
        put_album_row(sec_entries() + i * 20, b, al_sec[b], al_milli[b],
                      alb_cover[b]);
    }
    sec_end();
}

static void write_bars(int key, const uint32_t *secs, const uint32_t *cnts,
                       const uint8_t *flags, uint32_t n)
{
    if (!n || !sec_begin(HISTORY_SEC_BARS, key, n, n * 8))
        return;
    for (uint32_t i = 0; i < n; i++)
    {
        uint8_t *p = sec_entries() + i * 8;
        hb_put32(p, secs[i]);
        hb_put16(p + 4, MIN(cnts[i], 65535u));
        hb_put16(p + 6, flags ? flags[i] : 0);
    }
    sec_end();
}

/* The file: its head, the directory and the head's pool before the
   sections written */
static uint8_t *file_data;
static size_t file_size;

static bool file_finish(uint32_t magic, const uint32_t *head_fields,
                        const char *top_genre, const char *top_artist)
{
    if (out.fail)
        return false;
    char pool[2 * 600];
    size_t pool_len = 1;
    pool[0] = 0;
    uint32_t genre_off = 0, artist_off = 0;
    if (*top_genre && strlen(top_genre) < 600)
    {
        genre_off = pool_len;
        strcpy(pool + pool_len, top_genre);
        pool_len += strlen(top_genre) + 1;
    }
    if (*top_artist && strlen(top_artist) < 590)
    {
        if (genre_off && !strcmp(top_genre, top_artist))
            artist_off = genre_off;
        else
        {
            artist_off = pool_len;
            strcpy(pool + pool_len, top_artist);
            pool_len += strlen(top_artist) + 1;
        }
    }
    while (pool_len & 3)
        pool[pool_len++] = 0;
    const size_t body = out.len;
    const size_t prefix = HISTORY_YEAR_HEAD + n_dir * 16 + pool_len;
    out_reserve(prefix);
    if (out.fail)
        return false;
    memmove(out.base + prefix, out.base, body);
    uint8_t *d = out.base;
    memset(d, 0, HISTORY_YEAR_HEAD);
    hb_put32(d + HISTORY_YH_STAMP, head_fields[0]);
    hb_put16(d + HISTORY_YH_YEAR, head_fields[1]);
    hb_put16(d + HISTORY_YH_FLAGS, head_fields[2]);
    for (int i = 0; i < 9; i++)
        hb_put32(d + HISTORY_YH_SECONDS + i * 4, head_fields[3 + i]);
    hb_put32(d + HISTORY_YH_TOP_GENRE, genre_off);
    hb_put32(d + HISTORY_YH_TOP_ARTIST, artist_off);
    hb_put32(d + HISTORY_YH_FIRST_DECADE, head_fields[12]);
    hb_put32(d + HISTORY_YH_EST_PLAYS, head_fields[13]);
    for (uint32_t i = 0; i < n_dir; i++)
    {
        uint8_t *p = d + HISTORY_YEAR_HEAD + i * 16;
        hb_put16(p, dir[i].type);
        hb_put16(p + 2, dir[i].key);
        hb_put32(p + 4, dir[i].entries);
        hb_put32(p + 8, dir[i].offset + prefix);
        hb_put32(p + 12, dir[i].size);
    }
    memcpy(d + HISTORY_YEAR_HEAD + n_dir * 16, pool, pool_len);
    hb_head(d, out.len, magic, HISTORY_YEAR_VERSION, HISTORY_YEAR_HEAD, n_dir);
    file_data = d;
    file_size = out.len;
    return true;
}

#ifdef ITUNESDB_HAVE_ART
/* A cell of the collage: the slide's middle square, each pixel the mean of
   those it covers */
static void draw_cell(uint16_t *dst, int side, int cx, int cy, int cell,
                      const uint16_t *src, int w, int h)
{
    const int m = MIN(w, h), ox = (w - m) / 2, oy = (h - m) / 2;
    for (int ty = 0; ty < cell; ty++)
    {
        int y0 = oy + ty * m / cell, y1 = oy + (ty + 1) * m / cell;
        if (y1 <= y0)
            y1 = y0 + 1;
        for (int tx = 0; tx < cell; tx++)
        {
            int x0 = ox + tx * m / cell, x1 = ox + (tx + 1) * m / cell;
            if (x1 <= x0)
                x1 = x0 + 1;
            uint32_t r = 0, g = 0, b = 0, n = 0;
            for (int x = x0; x < x1; x++)
                for (int y = y0; y < y1; y++)
                {
                    const uint16_t v = src[x * h + y];
                    r += v >> 11;
                    g += (v >> 5) & 63;
                    b += v & 31;
                    n++;
                }
            dst[(cy + ty) * side + cx + tx] = (r / n) << 11 | (g / n) << 5
                                              | (b / n);
        }
    }
}

static uint32_t art_size_of(void)
{
    const int big = ITUNESDB_SLIDE_SIZE, sm = HISTORY_ART_SMALL;
    return HISTORY_ART_HEAD + (big * big + sm * sm) * 2;
}

static bool art_write(const char *path, uint32_t stamp)
{
    const int big = ITUNESDB_SLIDE_SIZE, sm = HISTORY_ART_SMALL;
    const size_t total = art_size_of();
    const size_t top = hb_top_mark();
    uint8_t *d = hb_take_top(total);
    uint16_t *pix = hb_take_top((big * big + sm * sm) * sizeof(uint16_t));
    uint16_t *slide = hb_take_top(ITUNESDB_SLIDE_SIZE * ITUNESDB_SLIDE_SIZE
                                  * sizeof(uint16_t) + ITUNESDB_SLIDE_ROOM);
    if (!d || !pix || !slide)
        return false;
    memset(d, 0, HISTORY_ART_HEAD);
    memset(pix, 0, (big * big + sm * sm) * sizeof(uint16_t));
    struct itunesdb_art art;
    int drawn = 0;
    for (uint32_t i = 0; i < n_alb_ranked && drawn < 4; i++)
    {
        const uint32_t s = alb_cover[alb_ranked[i]];
        if (s == NO_INDEX || !on_ipod(s))
            continue;
        const char *p = song_str(s, HB_S_PATH);
        int w, h;
        if (!*p || !itunesdb_find_art(p, &art) || art.slide <= 0
            || itunesdb_load_slide(&art, slide, &w, &h) <= 0 || w <= 0
            || h <= 0)
            continue;
        draw_cell(pix, big, (drawn % 2) * big / 2, (drawn / 2) * big / 2,
                  big / 2, slide, w, h);
        draw_cell(pix + big * big, sm, (drawn % 2) * sm / 2,
                  (drawn / 2) * sm / 2, sm / 2, slide, w, h);
        drawn++;
    }
    hb_put16(d + 16, big);
    hb_put16(d + 18, sm);
    hb_put32(d + 20, drawn);
    hb_put32(d + 24, stamp);
    for (int i = 0; i < HISTORY_HIGHLIGHTS; i++)
    {
        uint32_t colour = COLOUR_UNKNOWN;
        const uint32_t s = i < n_hl ? hl[i].cover : NO_INDEX;
        if (s != NO_INDEX && s < n_songs && on_ipod(s)
            && itunesdb_find_art(song_str(s, HB_S_PATH), &art))
            colour = art.colour;
        hb_put32(d + 28 + i * 4, colour);
    }
    for (int i = 0; i < big * big + sm * sm; i++)
        hb_put16(d + HISTORY_ART_HEAD + i * 2, pix[i]);
    hb_head(d, total, HISTORY_MAGIC('R','W','A','R'), 1, HISTORY_ART_HEAD, 2);
    const bool ok = hb_write_file(path, d, total);
    hb_top_release(top);
    return ok;
}
#endif

/* the art's stamp: its year's, the slides' colours, which change as Cover
   Flow's slides are made again, and the slides' size, the only one
   history_art_get() takes: art of another size is made again, rather than
   taken away at its first read, also where no colours file changes */
static uint32_t art_stamp(uint32_t stamp)
{
    uint32_t crc = hb_crc32(hb_crc32(0xffffffff, stamp), in->colours_crc);
#ifdef ITUNESDB_HAVE_ART
    crc = hb_crc32(crc, ITUNESDB_SLIDE_SIZE);
#endif
    return crc | 1;
}

/* What a year is: its plays, estimates and lists, and its file if it is
   to be written */
static uint32_t *disc_list;

static bool year_aggregate(int yi, bool write, bool write_art,
                           uint32_t stamp, uint32_t *size_out,
                           uint32_t *art_size_out)
{
    const int year = in->first_year + yi;
    struct year_sum *ys = &ysum[yi];
    memset(ys, 0, sizeof(*ys));
    ys->top_artist_song = NO_INDEX;
    *size_out = 0;
    *art_size_out = 0;
    scope_clear();
    const size_t mark = hb_mark();
    if (!year_records(year, true))
        return false;
    for (uint32_t i = 0; i < n_rec; i++)
    {
        const uint32_t s = rec_song[i], t = rec_t[i];
        ys->sec += rec_heard[i];
        ys->plays += rec_cnt[i];
        if (t)
        {
            struct hb_date d;
            hb_date(t, &d);
            ys->flags |= HISTORY_YF_DATED;
            if (!ys->first || t < ys->first)
                ys->first = t;
            if (t > ys->last)
                ys->last = t;
            const int bars[4] = { BAR_MONTH + d.month, BAR_HOUR + d.hour,
                                  BAR_WDAY + d.wday, BAR_DAY + d.yday };
            for (int b = 0; b < 4; b++)
            {
                bar_sec[bars[b]] += rec_heard[i];
                bar_cnt[bars[b]] += rec_cnt[i];
            }
        }
        if (s == HB_NO_SONG)
            continue;
        a_sec[s] += rec_heard[i];
        a_cnt[s] += rec_cnt[i];
        if (t && (!a_first[s] || t < a_first[s]))
            a_first[s] = t;
        if (t > a_last[s])
            a_last[s] = t;
    }
    /* the estimates */
    for (uint32_t i = 0; i < in->mac_rows; i++)
    {
        const uint8_t *row = in->mac + i * 24;
        if (mac_year(row) != year)
            continue;
        const uint32_t s = in->song_of_id(hb_le64(row));
        if (s != HB_NO_SONG && music[s])
            a_milli[s] += hb_le16(row + 16) * 1000u;
    }
    for (uint32_t i = 0; i < in->first_rows; i++)
    {
        const uint32_t s = first_song(i);
        if (s != HB_NO_SONG && music[s])
            a_milli[s] += first_milli(in->first + i * 24, year);
    }
    for (uint32_t s = 0; s < n_songs; s++)
    {
        if (!a_milli[s])
            continue;
        a_est[s] = est_seconds(s, a_milli[s]);
        ys->est += a_est[s];
        ys->est_milli += a_milli[s];
    }
    ys->data = n_rec > 0 || ys->est_milli > 0;
    if (ys->est_milli)
        ys->flags |= HISTORY_YF_ESTIMATED;
    if (year == in->current)
        ys->flags |= HISTORY_YF_CURRENT;
    const bool all_est = !n_rec && ys->est_milli;
    if (all_est)
        ys->flags |= HISTORY_YF_ALL_ESTIMATED;
    /* into All Time, song by song */
    for (uint32_t s = 0; s < n_songs; s++)
    {
        t_sec[s] += a_sec[s];
        t_cnt[s] += a_cnt[s];
        t_milli[s] += a_milli[s];
        t_est[s] += a_est[s];
        if (a_last[s] > t_last[s])
            t_last[s] = a_last[s];
    }
    for (int b = 0; b < BAR_DAY; b++)
    {
        t_bar_sec[b] += bar_sec[b];
        t_bar_cnt[b] += bar_cnt[b];
    }
    if (ys->last > last_dated)
        last_dated = ys->last;
    total_sec = ys->sec + ys->est;
    if (!scope_finish())
        return false;
    /* discoveries: a leader none of whose songs was heard in a year before */
    for (uint32_t i = 0; i < n_touched; i++)
        disc[touched[i]] = 1;
    for (uint32_t i = 0; i < n_touched; i++)
    {
        const uint32_t s = touched[i];
        if (song_first[s] && song_first[s] < year)
            disc[leader[s]] = 0;
    }
    for (uint32_t i = 0; i < n_touched; i++)
        if (!song_first[touched[i]])
            song_first[touched[i]] = year;
    uint32_t n_new = 0;
    for (uint32_t i = 0; i < n_art_ranked; i++)
    {
        const uint32_t a = art_ranked[i];
        if (!art_first[a])
            art_first[a] = year;
        if (art_first[a] == year)
            disc_list[n_new++] = a;
        art_sec_y[(size_t)yi * n_art + a] = as_sec[a];
        if (i < 10)
            art_top10[a]++;
        if (i < 100)
            art_top100[a] = 1;
    }
    if (n_art_ranked)
        ys->top_artist_song = as_name[art_ranked[0]];
    if (!scope_genres())
        return false;
    for (uint32_t g = 0; g < n_shown; g++)
        gen_sec_y[(size_t)yi * n_shown + g] = g_sec[g];
    for (uint32_t r = 0; r < n_big; r++)
        gen_big[rows[r].genre] = 1;
    n_hl = 0;
    if (!all_est)
        highlights(yi, false);
    char path[MAX_PATH];
#ifdef ITUNESDB_HAVE_ART
    if (write_art && ys->data)
    {
        snprintf(path, sizeof(path), HISTORY_DIR "/art-%04d.dat", year);
        if (!art_write(path, art_stamp(stamp)))
            return false;
        *art_size_out = art_size_of();
    }
#else
    (void)write_art;
#endif
    if (!write || !ys->data)
    {
        hb_release(mark);
        return true;
    }

    /* the file */
    const size_t top = hb_top_mark();
    uint32_t *list = hb_take_top((n_touched + 1) * sizeof(uint32_t));
    dir = hb_take_top(SECTIONS_MAX * sizeof(*dir));
    if (!list || !dir)
        return false;
    n_dir = 0;
    out_open();
    const bool dated = (ys->flags & HISTORY_YF_DATED) && !all_est;
    write_songs(HISTORY_SEC_SONGS, 0, ranked, n_ranked, 100, false, false);
    write_artists(HISTORY_SEC_ARTISTS, 0, art_ranked, n_art_ranked, 100);
    if (!all_est)
        write_albums(alb_ranked, n_alb_ranked, 100);
    for (uint32_t r = 0; r < n_big; r++)
        genre_albums(300 + r, rows[r].genre, 10);
    if (dated)
    {
        const uint32_t days = hb_days_before_year(year + 1)
                              - hb_days_before_year(year);
        write_bars(1, bar_sec + BAR_MONTH, bar_cnt + BAR_MONTH, NULL, 12);
        write_bars(2, bar_sec + BAR_HOUR, bar_cnt + BAR_HOUR, NULL, 24);
        write_bars(3, bar_sec + BAR_WDAY, bar_cnt + BAR_WDAY, NULL, 7);
        write_bars(4, bar_sec + BAR_DAY, bar_cnt + BAR_DAY, NULL, days);
        for (int m = 0; m < 12; m++)
        {
            uint32_t n = 0;
            time_collect(list, &n, 0, m, 0, 0);
            qsort(list, n, sizeof(uint32_t), cmp_list_song);
            write_songs(HISTORY_SEC_SONG_LIST, 100 + m, list, n, 25, false,
                        true);
            time_done(list, n);
        }
        for (int h = 0; h < 24; h++)
        {
            uint32_t n = 0;
            time_collect(list, &n, 1, h, 0, 0);
            qsort(list, n, sizeof(uint32_t), cmp_list_song);
            write_songs(HISTORY_SEC_SONG_LIST, 200 + h, list, n, 10, false,
                        true);
            time_done(list, n);
        }
    }
    for (uint32_t r = 0; r < n_big; r++)
        genre_songs(300 + r, rows[r].genre, 25);
    if (!all_est)
    {
        write_songs(HISTORY_SEC_SONG_LIST, 500, ranked, n_ranked, 50, true,
                    false);
        uint32_t n = 0;
        for (uint32_t i = 0; i < n_ranked; i++)
            if (disc[ranked[i]])
                list[n++] = ranked[i];
        write_songs(HISTORY_SEC_SONG_LIST, 501, list, n, 100, true, false);
    }
    for (uint32_t m = 0; m < n_small; m++)
        genre_songs(1000 + m, small[m], 10);
    for (uint32_t r = 0; r < n_big; r++)
        genre_artists(300 + r, rows[r].genre, 25);
    if (!all_est)
        write_artists(HISTORY_SEC_ARTIST_LIST, 700, disc_list, n_new, 200);
    for (uint32_t m = 0; m < n_small; m++)
        genre_artists(1000 + m, small[m], 10);
    write_genre_rows(yi);
    write_small_rows(yi);
    write_highlights();
    const uint32_t prev = yi > 0 ? ysum[yi - 1].sec + ysum[yi - 1].est : 0;
    const uint32_t fields[14] = {
        stamp, year, ys->flags, ys->sec, ys->est, ys->plays, n_touched,
        n_art_ranked, n_new, prev, ys->first, ys->last, 0,
        ys->est_milli / 1000
    };
    snprintf(path, sizeof(path), HISTORY_DIR "/year-%04d.dat", year);
    bool ok = file_finish(HISTORY_MAGIC('R','W','Y','R'), fields,
                          n_big ? genre_name(rows[0].genre) : "",
                          n_art_ranked
                          ? song_str(as_name[art_ranked[0]], HB_S_ARTIST) : "")
              && hb_write_file(path, file_data, file_size);
    if (ok)
        *size_out = file_size;
    hb_top_release(top);
    hb_release(mark);
    return ok;
}

/* All Time: the years' sums */
#define DECADES_MAX 100
static uint32_t *dec_sec, *dec_milli;  /* DECADES_MAX each, by hb_years() */
static uint8_t *dec_flags;

static bool alltime_aggregate(bool write, bool write_art, uint32_t stamp,
                              uint32_t *size_out, uint32_t *art_size_out)
{
    *size_out = *art_size_out = 0;
    scope_clear();
    memcpy(a_sec, t_sec, n_songs * sizeof(uint32_t));
    memcpy(a_cnt, t_cnt, n_songs * sizeof(uint32_t));
    memcpy(a_milli, t_milli, n_songs * sizeof(uint32_t));
    memcpy(a_est, t_est, n_songs * sizeof(uint32_t));
    memcpy(a_last, t_last, n_songs * sizeof(uint32_t));
    memcpy(bar_sec, t_bar_sec, T_BARS * sizeof(uint32_t));
    memcpy(bar_cnt, t_bar_cnt, T_BARS * sizeof(uint32_t));
    uint64_t sec = 0, est = 0, plays = 0, milli = 0;
    uint32_t first = 0, last = 0, years = 0;
    uint16_t flags = 0;
    for (int y = 0; y < n_years; y++)
    {
        const struct year_sum *ys = &ysum[y];
        sec += ys->sec;
        est += ys->est;
        plays += ys->plays;
        milli += ys->est_milli;
        if (ys->first && (!first || ys->first < first))
            first = ys->first;
        if (ys->last > last)
            last = ys->last;
        years += ys->data;
        flags |= ys->flags & (HISTORY_YF_DATED | HISTORY_YF_ESTIMATED);
    }
    if (!years)
        return true;
    if (!sec && !plays && milli)
        flags |= HISTORY_YF_ALL_ESTIMATED;
    total_sec = MIN(sec + est, 0xffffffffull);
    if (!scope_finish() || !scope_genres())
        return false;
    const size_t mark = hb_mark();
    uint32_t *repeat = hb_take((n_songs + 1) * sizeof(uint32_t));
    uint32_t *list = hb_take((n_songs + 1) * sizeof(uint32_t));
    if (!repeat || !list)
        return false;
    /* On Repeat: the songs of the days before the last play */
    uint32_t n_repeat = 0;
    if (last_dated)
    {
        const uint32_t to = last_dated;
        const uint32_t from = to > ON_REPEAT_DAYS * 86400u
                              ? to - ON_REPEAT_DAYS * 86400u : 0;
        for (int y = hb_year_of(from + 1); y <= hb_year_of(to); y++)
        {
            const size_t m = hb_mark();
            if (!year_records(y, false))
                return false;
            time_collect(repeat, &n_repeat, -1, 0, from, to);
            hb_release(m);
        }
        qsort(repeat, n_repeat, sizeof(uint32_t), cmp_list_song);
    }
    /* the decades of release */
    memset(dec_sec, 0, DECADES_MAX * sizeof(uint32_t));
    memset(dec_milli, 0, DECADES_MAX * sizeof(uint32_t));
    memset(dec_flags, 0, DECADES_MAX);
    int dec_first = 0, dec_last = -1;
    for (uint32_t i = 0; i < n_ranked; i++)
    {
        const int y = hb_le16(hb_song(songs, ranked[i]) + HB_S_YEAR);
        if (y < 1000)
            continue;
        if (!dec_first || y / 10 < dec_first)
            dec_first = y / 10;
        if (y / 10 > dec_last)
            dec_last = y / 10;
    }
    if (dec_last - dec_first >= DECADES_MAX)
        dec_first = dec_last - DECADES_MAX + 1;
    for (uint32_t i = 0; i < n_ranked; i++)
    {
        const uint32_t s = ranked[i];
        const int y = hb_le16(hb_song(songs, s) + HB_S_YEAR);
        if (y < 1000 || y / 10 < dec_first)
            continue;
        const int d = y / 10 - dec_first;
        dec_sec[d] += sec_of(s);
        dec_milli[d] += milli_of(s);
        if (a_milli[s])
            dec_flags[d] = 0x01;
    }
    const int n_dec = dec_first ? dec_last - dec_first + 1 : 0;
    n_hl = 0;
    highlights(0, true);
#ifdef ITUNESDB_HAVE_ART
    if (write_art)
    {
        if (!art_write(HISTORY_ART_ALL_FILE, art_stamp(stamp)))
            return false;
        *art_size_out = art_size_of();
    }
#else
    (void)write_art;
#endif
    if (!write)
    {
        time_done(repeat, n_repeat);
        hb_release(mark);
        return true;
    }
    const size_t top = hb_top_mark();
    dir = hb_take_top(SECTIONS_MAX * sizeof(*dir));
    if (!dir)
        return false;
    n_dir = 0;
    out_open();
    write_songs(HISTORY_SEC_SONGS, 0, ranked, n_ranked, 100, false, false);
    write_artists(HISTORY_SEC_ARTISTS, 0, art_ranked, n_art_ranked, 100);
    write_albums(alb_ranked, n_alb_ranked, 100);
    for (uint32_t r = 0; r < n_big; r++)
        genre_albums(300 + r, rows[r].genre, 10);
    if (flags & HISTORY_YF_DATED)
    {
        write_bars(1, bar_sec + BAR_MONTH, bar_cnt + BAR_MONTH, NULL, 12);
        write_bars(2, bar_sec + BAR_HOUR, bar_cnt + BAR_HOUR, NULL, 24);
        write_bars(3, bar_sec + BAR_WDAY, bar_cnt + BAR_WDAY, NULL, 7);
    }
    if (n_dec)
    {
        uint32_t cnt[DECADES_MAX];
        for (int d = 0; d < n_dec; d++)
            cnt[d] = dec_milli[d] / 1000;
        write_bars(5, dec_sec, cnt, dec_flags, n_dec);
    }
    for (uint32_t r = 0; r < n_big; r++)
        genre_songs(300 + r, rows[r].genre, 25);
    write_songs(HISTORY_SEC_SONG_LIST, 510, repeat, n_repeat, 50, true, true);
    time_done(repeat, n_repeat);
    if (last_dated)
    {
        uint32_t n = 0;
        const uint32_t quiet = last_dated > FORGOTTEN_DAYS * 86400u
                               ? last_dated - FORGOTTEN_DAYS * 86400u : 0;
        for (uint32_t i = 0; i < n_ranked; i++)
        {
            const uint32_t s = ranked[i];
            if (milli_of(s) >= FORGOTTEN_PLAYS * 1000u && a_last[s] <= quiet)
                list[n++] = s;
        }
        write_songs(HISTORY_SEC_SONG_LIST, 511, list, n, 50, true, false);
    }
    for (int d = 0; d < n_dec; d++)
    {
        uint32_t n = 0;
        for (uint32_t i = 0; i < n_ranked; i++)
        {
            const int y = hb_le16(hb_song(songs, ranked[i]) + HB_S_YEAR);
            if (y >= 1000 && y / 10 == dec_first + d)
                list[n++] = ranked[i];
        }
        write_songs(HISTORY_SEC_SONG_LIST, 600 + d, list, n, 50, true, false);
    }
    for (uint32_t m = 0; m < n_small; m++)
        genre_songs(1000 + m, small[m], 10);
    for (uint32_t r = 0; r < n_big; r++)
        genre_artists(300 + r, rows[r].genre, 25);
    for (uint32_t m = 0; m < n_small; m++)
        genre_artists(1000 + m, small[m], 10);
    write_genre_rows(0);
    write_small_rows(0);
    write_highlights();
    /* the years */
    uint32_t ny = 0;
    for (int y = 0; y < n_years; y++)
        ny += ysum[y].data;
    if (ny && sec_begin(HISTORY_SEC_YEARS, 0, ny, ny * 16))
    {
        uint32_t i = 0;
        for (int y = 0; y < n_years; y++)
        {
            const struct year_sum *ys = &ysum[y];
            if (!ys->data)
                continue;
            uint8_t *p = sec_entries() + i++ * 16;
            hb_put16(p, in->first_year + y);
            hb_put16(p + 2, ys->flags);
            hb_put32(p + 4, ys->sec + ys->est);
            hb_put32(p + 8, ys->plays + ys->est_milli / 1000);
            hb_put32(p + 12, ys->top_artist_song != NO_INDEX
                             ? sec_str(song_str(ys->top_artist_song,
                                                HB_S_ARTIST)) : 0);
        }
        sec_end();
    }
    /* the genres over the years */
    uint32_t n = 0;
    for (uint32_t g = 0; g < n_shown; g++)
        if (gen_big[g])
            list[n++] = g;
    qsort(list, n, sizeof(uint32_t), cmp_genre);
    const size_t row = 12 + 4 * n_years;
    if (n && sec_begin(HISTORY_SEC_GENRE_YEARS, 0, n, n * row))
    {
        for (uint32_t i = 0; i < n; i++)
        {
            const uint32_t g = list[i];
            uint8_t *p = sec_entries() + i * row;
            hb_put32(p, sec_str(genre_name(g)));
            hb_put32(p + 4, gkey[g]);
            hb_put16(p + 8, in->first_year);
            hb_put16(p + 10, n_years);
            for (int y = 0; y < n_years; y++)
                hb_put32(p + 12 + y * 4, gen_sec_y[(size_t)y * n_shown + g]);
        }
        sec_end();
    }
    /* the artists of the years' tops */
    n = 0;
    for (uint32_t a = 0; a < n_art; a++)
        if (art_top100[a] && as_name[a] != NO_INDEX)
            list[n++] = a;
    qsort(list, n, sizeof(uint32_t), cmp_artist);
    const size_t arow = 8 + 4 * n_years;
    if (n && sec_begin(HISTORY_SEC_ARTIST_YEARS, 0, n, n * arow))
    {
        for (uint32_t i = 0; i < n; i++)
        {
            const uint32_t a = list[i];
            uint8_t *p = sec_entries() + i * arow;
            hb_put32(p, sec_str(song_str(as_name[a], HB_S_ARTIST)));
            hb_put16(p + 4, in->first_year);
            hb_put16(p + 6, n_years);
            for (int y = 0; y < n_years; y++)
                hb_put32(p + 8 + y * 4, art_sec_y[(size_t)y * n_art + a]);
        }
        sec_end();
    }
    if (n_ms && sec_begin(HISTORY_SEC_MILESTONES, 0, n_ms, n_ms * 16))
    {
        for (int i = 0; i < n_ms; i++)
        {
            uint8_t *p = sec_entries() + i * 16;
            p[0] = ms[i].kind;
            p[1] = 0;
            hb_put16(p + 2, 0);
            hb_put32(p + 4, ms[i].time);
            hb_put32(p + 8, ms[i].song);
            hb_put32(p + 12, ms[i].value);
        }
        sec_end();
    }
    const uint32_t fields[14] = {
        stamp, 0, flags, MIN(sec, 0xffffffffull), MIN(est, 0xffffffffull),
        MIN(plays, 0xffffffffull), n_touched, n_art_ranked, years, 0, first,
        last, n_dec ? dec_first * 10 : 0, MIN(milli / 1000, 0xffffffffull)
    };
    bool ok = file_finish(HISTORY_MAGIC('R','W','A','T'), fields,
                          n_big ? genre_name(rows[0].genre) : "",
                          n_art_ranked
                          ? song_str(as_name[art_ranked[0]], HB_S_ARTIST) : "")
              && hb_write_file(HISTORY_ALLTIME_FILE, file_data, file_size);
    if (ok)
        *size_out = file_size;
    hb_top_release(top);
    hb_release(mark);
    return ok;
}

/* A cache as written before: whole, of this stamp and size; without the
   memory to tell, made again */
static bool cache_ok(const char *path, uint32_t magic, uint16_t head,
                     uint32_t stamp, int stamp_at, uint32_t size)
{
    if (!size)
        return false;
    const size_t top = hb_top_mark();
    uint8_t *d = hb_take_top(size + 8);
    if (!d)
        hb_short = false;
    bool ok = false;
    int fd = d ? open(path, O_RDONLY) : -1;
    if (fd >= 0)
    {
        ok = ffilesize(fd) == (off_t)size && read(fd, d, size) == (ssize_t)size
             && size >= head && hb_le32(d) == magic && hb_le16(d + 6) == head
             && hb_le32(d + 12) == crc_32(d + 16, size - 16, 0xffffffff)
             && hb_le32(d + stamp_at) == stamp;
        close(fd);
    }
    hb_top_release(top);
    return ok;
}

static const uint8_t *old_row(int year)
{
    if (!in->state)
        return NULL;
    const uint32_t n = hb_le32(in->state + 8);
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t *r = in->state + HISTORY_STATE_HEAD + i * HISTORY_STATE_ROW;
        if ((size_t)(r - in->state) + HISTORY_STATE_ROW > in->state_size)
            break;
        if (hb_le16(r) == year)
            return r;
    }
    return NULL;
}

static void note_rebuilt(const char *fmt, int year, const char *why)
{
    const size_t len = strlen(in->rebuilt);
    if (len + 16 < sizeof(in->rebuilt))
        snprintf(in->rebuilt + len, sizeof(in->rebuilt) - len, fmt, year, why);
}

static void remove_year(int year)
{
    char path[MAX_PATH];
    snprintf(path, sizeof(path), HISTORY_DIR "/year-%04d.dat", year);
    remove(path);
    snprintf(path, sizeof(path), HISTORY_DIR "/art-%04d.dat", year);
    remove(path);
}

static int cmp_first(const void *pa, const void *pb)
{
    const uint64_t *a = pa, *b = pb;
    if (a[0] != b[0])
        return a[0] < b[0] ? -1 : 1;
    return a[1] < b[1] ? -1 : a[1] > b[1];
}

bool hb_years(struct hb_input *in_)
{
    in = in_;
    songs = in->songs;
    gen = in->genres;
    n_songs = songs->count;
    in->rebuilt[0] = 0;
    in->first_year = in->last_year = 0;
    in->rows = NULL;
    in->alltime_stamp = in->alltime_size = 0;
    in->art_all_stamp = in->art_all_size = 0;
    n_ms = 0;
    cum_plays = cum_secs = 0;
    first_play_seen = false;
    last_dated = 0;
    /* the fixed arrays, for the whole phase */
    t_bar_sec = hb_take(T_BARS * sizeof(uint32_t));
    t_bar_cnt = hb_take(T_BARS * sizeof(uint32_t));
    bar_sec = hb_take(BARS * sizeof(uint32_t));
    bar_cnt = hb_take(BARS * sizeof(uint32_t));
    ms = hb_take(MILESTONES_MAX * sizeof(*ms));
    fam_sec = hb_take(GENRE_FAMILIES * sizeof(uint32_t));
    dec_sec = hb_take(DECADES_MAX * sizeof(uint32_t));
    dec_milli = hb_take(DECADES_MAX * sizeof(uint32_t));
    dec_flags = hb_take(DECADES_MAX);
    if (!t_bar_sec || !t_bar_cnt || !bar_sec || !bar_cnt || !ms || !fam_sec
        || !dec_sec || !dec_milli || !dec_flags)
        return false;
    memset(t_bar_sec, 0, T_BARS * sizeof(uint32_t));
    memset(t_bar_cnt, 0, T_BARS * sizeof(uint32_t));

    /* firstseen's first row of each id */
    first_use = hb_take(in->first_rows + 1);
    if (!first_use)
        return false;
    {
        const size_t top = hb_top_mark();
        uint64_t *pairs = hb_take_top((in->first_rows + 1) * 16);
        if (!pairs)
            return false;
        for (uint32_t i = 0; i < in->first_rows; i++)
        {
            pairs[i * 2] = hb_le64(in->first + i * 24);
            pairs[i * 2 + 1] = i;
        }
        qsort(pairs, in->first_rows, 16, cmp_first);
        memset(first_use, 0, in->first_rows + 1);
        for (uint32_t i = 0; i < in->first_rows; i++)
            if (!i || pairs[i * 2] != pairs[(i - 1) * 2])
                first_use[pairs[i * 2 + 1]] = 1;
        hb_top_release(top);
    }

    /* the years */
    int first = 0, last = 0;
#define RANGE(y) do { const int y_ = (y); \
        if (y_ >= 2000 && y_ < 2000 + HB_YEARS_MAX) { \
            if (!first || y_ < first) first = y_; \
            if (y_ > last) last = y_; } } while (0)
    for (int y = 0; y < HB_YEARS_MAX; y++)
        if (in->plays[y] || (in->lastfm_plays && in->lastfm_plays[y]))
            RANGE(2000 + y);
    for (uint32_t i = 0; i < in->mac_rows; i++)
        RANGE(mac_year(in->mac + i * 24));
    for (uint32_t i = 0; i < in->first_rows; i++)
    {
        uint32_t d0, d1;
        const uint8_t *row = in->first + i * 24;
        if (first_use[i] && hb_le32(row + 12)
            && hb_first_days(row, &d0, &d1))
        {
            RANGE(hb_year_of(d0 * 86400));
            RANGE(hb_year_of(d1 * 86400));
        }
    }
#undef RANGE
    /* caches of years no longer in the range, and of none */
    if (in->state)
    {
        const uint32_t n = hb_le32(in->state + 8);
        for (uint32_t i = 0; i < n; i++)
        {
            const uint8_t *r = in->state + HISTORY_STATE_HEAD
                               + i * HISTORY_STATE_ROW;
            if ((size_t)(r - in->state) + HISTORY_STATE_ROW > in->state_size)
                break;
            const int y = hb_le16(r);
            if (!first || y < first || y > last)
                remove_year(y);
        }
    }
    if (!first)
    {
        remove(HISTORY_ALLTIME_FILE);
        remove(HISTORY_ART_ALL_FILE);
        return true;
    }
    in->first_year = first;
    in->last_year = last;
    n_years = last - first + 1;
    in->rows = hb_take((size_t)n_years * HISTORY_STATE_ROW);
    uint8_t *ref = hb_take((n_songs + 8) / 8);
    uint8_t *want = hb_take(n_years * 2);
    uint32_t *stamps = hb_take(n_years * sizeof(uint32_t));
    if (!in->rows || !ref || !want || !stamps)
        return false;
    memset(in->rows, 0, (size_t)n_years * HISTORY_STATE_ROW);

    /* each year's stamp, and whether its caches are as it says */
    uint32_t prev = 0, all = hb_crc32(0xffffffff, HB_VERSION);
    all = hb_crc32(hb_crc32(all, first), last);
    bool any = false;
    for (int yi = 0; yi < n_years; yi++)
    {
        const int year = first + yi;
        uint32_t terms[TERMS];
        const uint32_t stamp = year_stamp(year, prev, terms, ref);
        stamps[yi] = stamp;
        all = hb_crc32(all, stamp);
        uint8_t *row = in->rows + yi * HISTORY_STATE_ROW;
        hb_put16(row, year);
        hb_put32(row + HISTORY_SR_PLAYS_SIZE, in->plays_size[year - 2000]);
        hb_put32(row + HISTORY_SR_PLAYS_CRC, in->plays_crc[year - 2000]);
        hb_put32(row + HISTORY_SR_STAMP, stamp);
        for (int t = 0; t < TERMS; t++)
            hb_put32(row + HISTORY_SR_TERMS + t * 4, terms[t]);
        const uint8_t *o = old_row(year);
        char path[MAX_PATH];
        snprintf(path, sizeof(path), HISTORY_DIR "/year-%04d.dat", year);
        const bool data = o && (hb_le16(o + 2) & HISTORY_SR_FLAG_DATA);
        const bool same = o && hb_le32(o + HISTORY_SR_STAMP) == stamp;
        const bool year_ok = same
            && (!data || cache_ok(path, HISTORY_MAGIC('R','W','Y','R'),
                                  HISTORY_YEAR_HEAD, stamp, HISTORY_YH_STAMP,
                                  hb_le32(o + HISTORY_SR_SIZE)));
        bool art_ok = same;
#ifdef ITUNESDB_HAVE_ART
        snprintf(path, sizeof(path), HISTORY_DIR "/art-%04d.dat", year);
        art_ok = same
            && (!data || cache_ok(path, HISTORY_MAGIC('R','W','A','R'),
                                  HISTORY_ART_HEAD, art_stamp(stamp), 24,
                                  hb_le32(o + HISTORY_SR_ART_SIZE)));
#endif
        want[yi * 2] = !year_ok;
        want[yi * 2 + 1] = !art_ok;
        any |= !year_ok || !art_ok;
        if (year_ok)
        {
            hb_put16(row + 2, data ? HISTORY_SR_FLAG_DATA : 0);
            hb_put32(row + HISTORY_SR_SIZE, hb_le32(o + HISTORY_SR_SIZE));
        }
        if (art_ok && data)
        {
            hb_put32(row + HISTORY_SR_ART, art_stamp(stamp));
            hb_put32(row + HISTORY_SR_ART_SIZE,
                     hb_le32(o + HISTORY_SR_ART_SIZE));
        }
        prev = stamp;
    }
    all |= 1;
    in->alltime_stamp = all;
    const uint8_t *st = in->state;
    const bool all_ok = st && hb_le32(st + HISTORY_ST_ALLTIME) == all
        && cache_ok(HISTORY_ALLTIME_FILE, HISTORY_MAGIC('R','W','A','T'),
                    HISTORY_YEAR_HEAD, all, HISTORY_YH_STAMP,
                    hb_le32(st + HISTORY_ST_ALLTIME_SIZE));
    bool art_all_ok = all_ok;
#ifdef ITUNESDB_HAVE_ART
    art_all_ok = st && hb_le32(st + HISTORY_ST_ART_ALL) == art_stamp(all)
        && cache_ok(HISTORY_ART_ALL_FILE, HISTORY_MAGIC('R','W','A','R'),
                    HISTORY_ART_HEAD, art_stamp(all), 24,
                    hb_le32(st + HISTORY_ST_ART_ALL_SIZE));
#endif
    if (!any && all_ok && art_all_ok)
    {
        in->alltime_size = hb_le32(st + HISTORY_ST_ALLTIME_SIZE);
        in->art_all_stamp = hb_le32(st + HISTORY_ST_ART_ALL);
        in->art_all_size = hb_le32(st + HISTORY_ST_ART_ALL_SIZE);
        return true;
    }

    /* every year made, in order, for what each takes of those before */
    music = hb_take(n_songs + 1);
    art_of = hb_take((n_songs + 1) * sizeof(uint32_t));
    alb_of = hb_take((n_songs + 1) * sizeof(uint32_t));
    k_artist = hb_take((n_songs + 1) * sizeof(uint32_t));
    k_title = hb_take((n_songs + 1) * sizeof(uint32_t));
    k_album = hb_take((n_songs + 1) * sizeof(uint32_t));
    art_key = hb_take((n_songs + 1) * sizeof(uint32_t));
    alb_key = hb_take((n_songs + 1) * sizeof(uint64_t));
    if (!music || !art_of || !alb_of || !k_artist || !k_title || !k_album
        || !art_key || !alb_key)
        return false;
    n_art = n_alb = 0;
    for (uint32_t s = 0; s < n_songs; s++)
    {
        const uint16_t flags = hb_le16(hb_song(songs, s) + HB_S_FLAGS);
        music[s] = !(flags & HISTORY_SONG_NOT_MUSIC)
                   && !(gen->flags[s] & HISTORY_GENRE_NOT_MUSIC);
        k_artist[s] = hb_key(song_str(s, HB_S_ARTIST));
        k_title[s] = hb_key(song_str(s, HB_S_TITLE));
        k_album[s] = hb_key(song_str(s, HB_S_ALBUM));
        if (*song_str(s, HB_S_ARTIST))
            art_key[n_art++] = k_artist[s];
        if (*song_str(s, HB_S_ALBUM))
            alb_key[n_alb++] = (uint64_t)k_album[s] << 32
                               | hb_key(album_artist_str(s));
    }
    qsort(art_key, n_art, sizeof(uint32_t), cmp_u32);
    qsort(alb_key, n_alb, sizeof(uint64_t), cmp_u64);
    uint32_t u = 0;
    for (uint32_t i = 0; i < n_art; i++)
        if (!u || art_key[u - 1] != art_key[i])
            art_key[u++] = art_key[i];
    n_art = u;
    u = 0;
    for (uint32_t i = 0; i < n_alb; i++)
        if (!u || alb_key[u - 1] != alb_key[i])
            alb_key[u++] = alb_key[i];
    n_alb = u;
    for (uint32_t s = 0; s < n_songs; s++)
    {
        art_of[s] = *song_str(s, HB_S_ARTIST)
                    ? find_u32(art_key, n_art, k_artist[s]) : NO_INDEX;
        alb_of[s] = *song_str(s, HB_S_ALBUM)
                    ? find_u64(alb_key, n_alb, (uint64_t)k_album[s] << 32
                                               | hb_key(album_artist_str(s)))
                    : NO_INDEX;
    }
    n_shown = gen->have_table ? gen->table.shown_count : 0;
    const uint32_t nx = MAX(MAX(n_art, n_alb), 1) + 1;
    /* a song's genres, or its artist's one */
    size_t n_pair_max = 1;
    for (uint32_t s = 0; s < n_songs; s++)
        n_pair_max += MAX(gen->n[s], 1);
#define TAKE(p, n) ((p) = hb_take((size_t)(n) * sizeof(*(p))))
    if (!TAKE(a_sec, n_songs + 1) || !TAKE(a_cnt, n_songs + 1)
        || !TAKE(a_milli, n_songs + 1) || !TAKE(a_est, n_songs + 1)
        || !TAKE(a_first, n_songs + 1) || !TAKE(a_last, n_songs + 1)
        || !TAKE(leader, n_songs + 1) || !TAKE(touched, n_songs + 1)
        || !TAKE(ranked, n_songs + 1) || !TAKE(disc, n_songs + 1)
        || !TAKE(l_cnt, n_songs + 1) || !TAKE(l_sec, n_songs + 1)
        || !TAKE(l_mark, n_songs + 1)
        || !TAKE(t_sec, n_songs + 1) || !TAKE(t_cnt, n_songs + 1)
        || !TAKE(t_milli, n_songs + 1) || !TAKE(t_est, n_songs + 1)
        || !TAKE(t_last, n_songs + 1) || !TAKE(song_first, n_songs + 1)
        || !TAKE(as_sec, nx) || !TAKE(as_milli, nx) || !TAKE(as_name, nx)
        || !TAKE(al_sec, nx) || !TAKE(al_milli, nx) || !TAKE(al_name, nx)
        || !TAKE(art_ranked, nx) || !TAKE(alb_ranked, nx)
        || !TAKE(art_cover, nx) || !TAKE(alb_cover, nx)
        || !TAKE(art_genre, nx) || !TAKE(art_first, nx)
        || !TAKE(art_top10, nx) || !TAKE(art_top100, nx)
        || !TAKE(disc_list, nx) || !TAKE(tmp_sec, nx) || !TAKE(tmp_milli, nx)
        || !TAKE(tmp_cover, nx)
        || !TAKE(g_sec, n_shown + 1) || !TAKE(gkey, n_shown + 1)
        || !TAKE(gfamily, n_shown + 1) || !TAKE(gen_big, n_shown + 1)
        || !TAKE(g_order, n_shown + 1) || !TAKE(small, n_shown + 1)
        || !TAKE(pair_start, n_shown + 1) || !TAKE(pair_n, n_shown + 1)
        || !TAKE(pair_song, n_pair_max) || !TAKE(pair_share, n_pair_max)
        || !TAKE(rows, ROWS_MAX)
        || !TAKE(art_sec_y, (size_t)n_years * nx)
        || !TAKE(gen_sec_y, (size_t)n_years * (n_shown + 1))
        || !TAKE(ysum, n_years))
        return false;
#undef TAKE
    memset(t_sec, 0, n_songs * sizeof(uint32_t));
    memset(t_cnt, 0, n_songs * sizeof(uint32_t));
    memset(t_milli, 0, n_songs * sizeof(uint32_t));
    memset(t_est, 0, n_songs * sizeof(uint32_t));
    memset(t_last, 0, n_songs * sizeof(uint32_t));
    memset(song_first, 0, n_songs * sizeof(uint16_t));
    memset(l_cnt, 0, n_songs * sizeof(uint32_t));
    memset(l_sec, 0, n_songs * sizeof(uint32_t));
    memset(l_mark, 0, n_songs);
    memset(art_first, 0, nx * sizeof(uint16_t));
    memset(art_top10, 0, nx * sizeof(uint16_t));
    memset(art_top100, 0, nx);
    memset(gen_big, 0, n_shown + 1);
    memset(art_sec_y, 0, (size_t)n_years * nx * sizeof(uint32_t));
    memset(gen_sec_y, 0, (size_t)n_years * (n_shown + 1) * sizeof(uint32_t));
    for (uint32_t x = 0; x < nx; x++)
        tmp_cover[x] = NO_INDEX;
    /* the genres' keys and families */
    if (n_shown)
    {
        const size_t top = hb_top_mark();
        struct genre_work *w = hb_take_top(sizeof(struct genre_work));
        char *key = hb_take_top(1024);
        if (!w || !key)
            return false;
        for (uint32_t g = 0; g < n_shown; g++)
        {
            const char *name = genre_name(g);
            const int len = genre_key(w, name, strlen(name), key, 1024);
            gkey[g] = len >= 0 ? genre_hash(key, len) : 0;
            gfamily[g] = gen->table.shown[g * 8 + 4];
        }
        hb_top_release(top);
    }
    if (in->total)
        *in->total += n_years + 1;
    for (int yi = 0; yi < n_years; yi++)
    {
        const int year = first + yi;
        uint32_t size, art_size;
        if (!year_aggregate(yi, want[yi * 2], want[yi * 2 + 1], stamps[yi],
                            &size, &art_size))
            return false;
        uint8_t *row = in->rows + yi * HISTORY_STATE_ROW;
        const struct year_sum *ys = &ysum[yi];
        if (want[yi * 2] || want[yi * 2 + 1])
        {
            const uint8_t *o = old_row(year);
            char why[8];
            int n = 0;
            if (!o)
                why[n++] = 'n';
            else
            {
                static const char letters[TERMS] = { 'p', 'm', 'f', 's', 'x' };
                for (int t = 0; t < TERMS; t++)
                    if (hb_le32(o + HISTORY_SR_TERMS + t * 4)
                        != hb_le32(row + HISTORY_SR_TERMS + t * 4))
                        why[n++] = letters[t];
                if (!n && hb_le32(o + HISTORY_SR_STAMP)
                          != hb_le32(row + HISTORY_SR_STAMP))
                    why[n++] = 'y';
                if (!n)
                    why[n++] = want[yi * 2] ? 'c' : 'a';
            }
            why[n] = 0;
            if (ys->data || o)
                note_rebuilt(" %d:%s", year, why);
        }
        if (want[yi * 2])
        {
            hb_put16(row + 2, ys->data ? HISTORY_SR_FLAG_DATA : 0);
            hb_put32(row + HISTORY_SR_SIZE, size);
            if (!ys->data)
                remove_year(year);
        }
        if (want[yi * 2 + 1] && ys->data)
        {
            hb_put32(row + HISTORY_SR_ART, art_stamp(stamps[yi]));
            hb_put32(row + HISTORY_SR_ART_SIZE, art_size);
        }
        if (in->done)
            (*in->done)++;
        if (in->stop && in->stop())
            return false;
    }
    uint32_t size = 0, art_size = 0;
    if (!all_ok || !art_all_ok)
    {
        if (!alltime_aggregate(!all_ok, !art_all_ok, all, &size, &art_size))
            return false;
        if (!all_ok)
            note_rebuilt(" all%.0d%s", 0, "");
    }
    in->alltime_size = all_ok ? hb_le32(st + HISTORY_ST_ALLTIME_SIZE) : size;
#ifdef ITUNESDB_HAVE_ART
    in->art_all_stamp = art_stamp(all);
    in->art_all_size = art_all_ok ? hb_le32(st + HISTORY_ST_ART_ALL_SIZE)
                                  : art_size;
    itunesdb_slides_done();
#endif
    if (in->done)
        (*in->done)++;
    return true;
}

#endif /* HAVE_LISTENING_HISTORY */
