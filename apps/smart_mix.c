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
#include "string-extra.h"
#include "system.h"
#include "general.h"
#include "kernel.h"
#include "file.h"
#include "action.h"
#include "audio.h"
#include "lang.h"
#include "language.h"
#include "list.h"
#include "menu.h"
#include "misc.h"
#include "font.h"
#include "lcd.h"
#include "screens.h"
#include "splash.h"
#include "viewport.h"
#include "playlist.h"
#include "plugin.h"
#include "settings.h"
#include "tagcache.h"
#include "tagtree.h"
#include "transition.h"
#include "rbpaths.h"
#include "crc32.h"
#include "version.h"
#include "file_write.h"
#include "itunesdb.h"
#include "album_years.h"
#include "history_cache.h"
#include "smart_playlists.h"
#include "library_playlists.h"
#include "list_covers.h"
#include "album_header.h"
#include "root_menu.h"
#include "health_log.h"
#include "gui/line.h"
#include "gui/ui_theme.h"
#include "gui/classic5g_power.h"
#include "gui/wps.h"
#include "smart_mix.h"
#include "song_mix.h"

/* The mixes: the library's SM_AUTOS largest genres, genre families and
   decades, of SM_LEAST_AUTO songs or more, as stock's Genius Mixes are made
   for the library; smart playlists stay in Playlists (the owner's decision,
   2026-12-06). What each row shows is kept in memory: from the table made at
   Updating Library with the songs of each (below, the owner's decision,
   2026-12-06), else made as the screen opens, again only when the library
   changed. A mix's songs as it starts, from the table if it's of the
   library as it is, else chosen again. */
#define SM_AUTOS       8
#define SM_LEAST_AUTO  50
#define SM_ARTIST_ROOM 48
#define SM_NAME_ROOM   64
#define SM_NONE        0xffff
/* the artists' runs looked at for the collage, the largest first, and the
   albums of each tried for one with a cover */
#define SM_TOP         8
#define SM_ALBUM_TRIES 4

/* The plugin buffer as a making lays it out: a mix's songs as their
   entries (4 bytes a song); the artists' and albums' keys (8 bytes a song);
   and the rest for the database's numbers (smart_playlists.c), which the
   playlist's file is written through after. A mix has SM_SONGS_MAX songs at
   most, more than a playlist holds. Nothing is taken from the heap, the core
   or buflib. */
#define SM_SONGS_ROOM  (256 * 1024)
#define SM_KEYS_ROOM   (512 * 1024)
#define SM_ENGINE_AT   (SM_SONGS_ROOM + SM_KEYS_ROOM)
#define SM_SONGS_MAX   32768

/* A record's kinds, as smart_mix.dat keeps them: a smart playlist's mix
   (MIX_OWN, MIX_FINDER) only in a record of before the lists left Smart
   Mixes; and a song's (song_mix.c), of no row, its record's source its
   conditions */
enum { MIX_OWN, MIX_FINDER, MIX_FAMILY, MIX_GENRE, MIX_DECADE, MIX_SONG };

struct mix {
    uint8_t kind;
    uint8_t artists;        /* its artists, 3 for more than two */
    uint8_t albums;         /* of its collage */
    uint8_t bit;            /* its songs' in the table's bytes, SM_NO_BIT */
    uint16_t value;         /* a family, a shown genre, a decade's first year */
    uint16_t source;        /* in the pool: a genre's or a family's name */
    uint16_t artist[2];     /* in the pool: its two with the most songs */
    int songs;
    int album[LP_COLLAGE];  /* by their numbers in the table of years */
};

struct rows {
    struct mix mix[SM_AUTOS];
    int count;
    size_t used;
    char pool[(SM_NAME_ROOM + 2 * SM_ARTIST_ROOM) * SM_AUTOS];
};
static struct rows autos;

/* the rows, by the library alone: of the table, whose key table_of is, or
   made as the screen opened */
static struct {
    bool made;
    bool table;
    int commitid;
} autos_state;

/** The table: the rows and their songs, made at Updating Library **/

/* Smart Mixes' table, smart_mixes.dat: the rows as make_autos() makes them,
   and each song of music's of them, a bit in a byte of its entry's
   (smart_rows_masks()); made in one pass over the library at Updating
   Library, the artists and collages of all the rows from one sort of their
   songs by artist, as describe() has each. Taken into memory there, or as
   the boot's Updating Library reads it back, and a mix's songs read from
   its bytes as it starts, a song deleted since passed over. What it's of is
   its key: of another library, or none made, the rows are made as the
   screen opens and a mix's songs chosen as it starts, as before. A collage's
   albums are those with a cover in the lists' covers (list_covers_which()),
   which the list draws collages of, not those the iTunes database has art
   for (the owner's decision, 2026-12-06): an album the lists have no cover
   of leaves its place to the next. Without the lists' covers, as when they
   can't be made, those the iTunes database has art for, as the screen's
   own (describe()), for Classic (7G)'s page, which draws that art. The
   file: the head, its rows, then the bytes of the entries. */
#define TABLE_FILE    ROCKBOX_DIR "/smart_mixes.dat"
#define TABLE_MAGIC   0x534d5442 /* "SMTB" */
/* raised with any change of what the file holds or means, of the key or of
   how the rows and their songs are made; the key's firmware is crc_32() of
   rbversion, which two builds of one revision on one day share. 2: the
   collages by the iTunes database's art without the lists' covers */
#define TABLE_VERSION 2
/* rows of a head made for a library the table can't be made of, which its
   screen makes them for as it opens, not made again at each boot */
#define TABLE_NONE    0xffffffffu
#define SM_NO_BIT     0xff

struct table_key {
    uint32_t firmware;      /* crc_32() of rbversion: the table's maker */
    int32_t commitid;
    uint32_t entries;       /* tagcache_entry_count(): the bytes' */
    uint32_t live;          /* of them, songs of music not deleted */
    uint32_t albums, years; /* album_years_count(), album_years_hash() */
    uint32_t genres;        /* genre-table.dat's crc, as its head has it */
    uint32_t pad;
    uint64_t genre_names, artist_names; /* tagcache_tag_file_hash() */
};

struct table_row {
    uint8_t kind, bit, artists, albums;
    uint16_t value, pad;
    int32_t songs;
    int32_t album[LP_COLLAGE];
    char source[SM_NAME_ROOM];
    char artist[2][SM_ARTIST_ROOM];
};

struct table_head {
    uint32_t magic, version;
    struct table_key key;
    uint32_t rows;          /* or TABLE_NONE */
    uint32_t rows_crc;      /* crc_32() of the rows */
    uint32_t masks_crc;     /* of the entries' bytes */
    uint32_t pad;
};

/* the key of the table the rows in memory are of, with autos_state.table */
static struct table_key table_of;

/* The rows in memory are the table's and of the library as it is, by what
   is cheap to tell, as the screen opens and a mix starts: its genres and
   the rest are told at Updating Library (smart_mixes_stale()), which makes
   it again or forgets it (smart_mixes_forget()) */
static bool table_current(void)
{
    return autos_state.made && autos_state.table
           && table_of.commitid == tagcache_get_commitid()
           && table_of.entries == (uint32_t)tagcache_entry_count()
           && table_of.albums == (uint32_t)album_years_count()
           && table_of.years == album_years_hash();
}

/* the rows in memory are of the library as it is: the table's, or made as
   the screen opened */
static bool rows_current(void)
{
    return autos_state.made && autos_state.commitid == tagcache_get_commitid()
           && (!autos_state.table || table_current());
}

static const char *pool_str(const char *pool, uint16_t at)
{
    return at == SM_NONE ? "" : pool + at;
}

static uint16_t pool_put(char *pool, size_t room, size_t *used,
                         const char *s)
{
    const size_t len = strlen(s) + 1;
    if (*used + len > room || *used >= SM_NONE)
        return SM_NONE;
    memcpy(pool + *used, s, len);
    const uint16_t at = *used;
    *used += len;
    return at;
}

/** Rows **/

static int mix_count(void)
{
    return autos.count;
}

static const struct mix *mix_at(int row)
{
    return &autos.mix[row];
}

static const char *mix_source(int row)
{
    return pool_str(autos.pool, mix_at(row)->source);
}

/* its name: a genre's, a family's or a decade's */
static const char *mix_name(int row, char *buf, size_t size)
{
    const struct mix *m = mix_at(row);
    if (m->kind == MIX_DECADE)
        snprintf(buf, size, str(LANG_MIX_OF_DECADE), (int)m->value);
    else
        snprintf(buf, size, str(LANG_MIX_OF_GENRE), mix_source(row));
    return buf;
}

/* "Artist & Artist", "Artist, Artist & others", or the one */
static const char *mix_artists(int row, char *buf, size_t size)
{
    const struct mix *m = mix_at(row);
    const char *a = pool_str(autos.pool, m->artist[0]);
    const char *b = pool_str(autos.pool, m->artist[1]);
    if (m->artists == 0 || !a[0])
        return "";
    if (m->artists == 1 || !b[0])
        return a;
    snprintf(buf, size, str(m->artists == 2 ? LANG_MIX_TWO_ARTISTS
                                            : LANG_MIX_ARTISTS_MORE), a, b);
    return buf;
}

/** The mix playing: the record of the one last started **/

#define RECORD_FILE  ROCKBOX_DIR "/smart_mix.dat"
#define RECORD_MAGIC 0x534d5831 /* "SMX1" */

struct mix_record {
    uint32_t magic;
    int32_t commitid;       /* of the library it was made of */
    uint32_t amount;        /* its songs as it started */
    uint8_t kind;
    uint8_t pad;
    uint16_t value;
    char slot[MAX_PATH];    /* the playlist's file it plays from */
    char source[MAX_PATH];  /* a genre's name, a song's mix's conditions;
                               an older record's list's path */
};

static struct {
    bool read, ok;
    struct mix_record r;
} record;

static bool record_load(void)
{
    if (!record.read)
    {
        record.read = true;
        const int fd = open(RECORD_FILE, O_RDONLY);
        record.ok = fd >= 0
                    && read(fd, &record.r, sizeof(record.r)) == sizeof(record.r)
                    && record.r.magic == RECORD_MAGIC;
        if (fd >= 0)
            close(fd);
        record.r.slot[sizeof(record.r.slot) - 1] = '\0';
        record.r.source[sizeof(record.r.source) - 1] = '\0';
    }
    return record.ok;
}

/* none, before a new list replaces the one playing: no record is ever of
   another list than the one it names */
static void record_drop(void)
{
    remove(RECORD_FILE);
    record.read = true;
    record.ok = false;
}

/* the same before a mix's file is written into the free slot, which may be
   the one an old record names; the record of the mix playing names the
   other, and stays until the new one replaces it (record_write()) */
static void record_drop_unless_playing(void)
{
    if (!smart_mix_playing())
        record_drop();
}

static void record_write(const struct mix *m, const char *source)
{
    struct mix_record *r = &record.r;
    memset(r, 0, sizeof(*r));
    r->magic = RECORD_MAGIC;
    r->commitid = tagcache_get_commitid();
    r->amount = playlist_amount();
    r->kind = m->kind;
    r->value = m->value;
    strmemccpy(r->source, source, sizeof(r->source));
    record.read = true;
    record.ok = playlist_get_name(NULL, r->slot, sizeof(r->slot)) != NULL;
    if (!record.ok)
        return;
    const int fd = open(RECORD_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    record.ok = fd >= 0 && write(fd, r, sizeof(*r)) == sizeof(*r);
    if (fd >= 0)
        close(fd);
    if (!record.ok)
        remove(RECORD_FILE);
}

bool smart_mix_playing(void)
{
    char name[MAX_PATH];
    return playlist_is_mix() && record_load()
           && playlist_get_name(NULL, name, sizeof(name))
           && !strcmp(name, record.r.slot);
}

/* of the kinds the screen lists */
static bool kind_listed(int kind)
{
    return kind == MIX_FAMILY || kind == MIX_GENRE || kind == MIX_DECADE;
}

bool smart_mix_playing_listed(void)
{
    return smart_mix_playing() && kind_listed(record.r.kind);
}

void smart_mix_song_writing(void)
{
    record_drop_unless_playing();
}

void smart_mix_song_made(const char *conditions)
{
    struct mix m;
    memset(&m, 0, sizeof(m));
    m.kind = MIX_SONG;
    record_write(&m, conditions);
}

/* whether row is the mix of kind and value, and of source's name for a
   genre or a family: a genre's value is its place in the genre table,
   another genre's in another table */
static bool row_is(int row, int kind, unsigned value, const char *source)
{
    const struct mix *m = mix_at(row);
    return m->kind == kind && m->value == value
           && ((kind != MIX_GENRE && kind != MIX_FAMILY)
               || !strcmp(mix_source(row), source));
}

/* the row of the mix playing, -1 for none */
static int playing_row(void)
{
    if (!smart_mix_playing())
        return -1;
    for (int row = 0; row < mix_count(); row++)
    {
        if (row_is(row, record.r.kind, record.r.value, record.r.source))
            return row;
    }
    return -1;
}

/** Making **/

static void making_progress(int done, int total)
{
    if (total > 0)
        smart_making_at(done * 100 / total);
}

static int cmp_u64(const void *a, const void *b)
{
    const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

/* Of a mix's songs: its artists, the two with the most songs named, and its
   collage, an album of each of the artists with the most songs, their
   largest with a cover, as many as LP_COLLAGE. Through keys, of max */
static void describe(struct mix *m, char *pool, size_t room, size_t *used,
                     const uint32_t *songs, int n, uint64_t *keys, int max)
{
    int k = 0;
    for (int i = 0; i < n && k < max; i++)
    {
        const long key = tagcache_sort_key(songs[i], tag_artist);
        if (key >= 0)
            keys[k++] = (uint64_t)(uint32_t)key << 32 | songs[i];
    }
    qsort(keys, k, sizeof(*keys), cmp_u64);
    int top_at[SM_TOP], top_len[SM_TOP];
    int tops = 0, distinct = 0;
    for (int i = 0, end; i < k; i = end)
    {
        end = i + 1;
        while (end < k && keys[end] >> 32 == keys[i] >> 32)
            end++;
        distinct++;
        const int len = end - i;
        int at = tops;
        while (at > 0 && top_len[at - 1] < len)
            at--;
        if (at >= SM_TOP)
            continue;
        if (tops < SM_TOP)
            tops++;
        memmove(&top_at[at + 1], &top_at[at], (tops - 1 - at) * sizeof(int));
        memmove(&top_len[at + 1], &top_len[at], (tops - 1 - at) * sizeof(int));
        top_at[at] = i;
        top_len[at] = len;
    }
    m->artists = MIN(distinct, 3);
    m->artist[0] = m->artist[1] = SM_NONE;
    for (int a = 0; a < 2 && a < tops; a++)
    {
        char name[SM_ARTIST_ROOM];
        if (tagcache_get_string((uint32_t)keys[top_at[a]], tag_artist, name,
                                sizeof(name)))
            m->artist[a] = pool_put(pool, room, used, name);
    }
    m->albums = 0;
    for (int a = 0; a < tops && m->albums < LP_COLLAGE; a++)
    {
        /* this artist's songs by their albums */
        uint64_t *run = keys + top_at[a];
        const int len = top_len[a];
        for (int j = 0; j < len; j++)
        {
            const uint32_t idx = (uint32_t)run[j];
            const int no = tagtree_song_album(idx);
            run[j] = (uint64_t)(no < 0 ? 0xffffffffu : (uint32_t)no) << 32 | idx;
        }
        qsort(run, len, sizeof(*run), cmp_u64);
        int tried[SM_ALBUM_TRIES];
        for (int t = 0; t < SM_ALBUM_TRIES; t++)
        {
            int best = -1, best_len = 0;
            for (int i = 0, end; i < len; i = end)
            {
                end = i + 1;
                while (end < len && run[end] >> 32 == run[i] >> 32)
                    end++;
                const uint32_t no = run[i] >> 32;
                bool skip = no == 0xffffffffu;
                for (int s = 0; !skip && s < t; s++)
                    skip = (uint32_t)tried[s] == no;
                for (int s = 0; !skip && s < m->albums; s++)
                    skip = (uint32_t)m->album[s] == no;
                if (!skip && end - i > best_len)
                {
                    best = i;
                    best_len = end - i;
                }
            }
            if (best < 0)
                break;
            tried[t] = run[best] >> 32;
            if (album_header_song_cover((uint32_t)run[best]) == 1)
            {
                m->album[m->albums++] = tried[t];
                break;
            }
        }
    }
}

/* the automatic ones' candidates, the largest SM_AUTOS kept in order */
struct auto_pick {
    int by;
    unsigned value;
    int songs;
    char name[SM_NAME_ROOM];
};
struct auto_picks {
    struct auto_pick pick[SM_AUTOS];
    int count;
};
static struct auto_picks picks;

/* into the picks at data */
static void auto_each(int by, unsigned value, const char *name, int songs,
                      void *data)
{
    struct auto_picks *to = data;
    if (name && strlen(name) >= SM_NAME_ROOM)
        return;
    int at = to->count;
    while (at > 0 && to->pick[at - 1].songs < songs)
        at--;
    if (at >= SM_AUTOS)
        return;
    if (to->count < SM_AUTOS)
        to->count++;
    memmove(&to->pick[at + 1], &to->pick[at],
            (to->count - 1 - at) * sizeof(to->pick[0]));
    struct auto_pick *p = &to->pick[at];
    p->by = by;
    p->value = value;
    p->songs = songs;
    strmemccpy(p->name, name ? name : "", sizeof(p->name));
}

/* the conditions that choose an automatic one's songs (smart_playlists.c),
   its name's , ; % escaped */
static void auto_line(int kind, unsigned value, const char *name, char *line,
                      size_t size)
{
    if (kind == MIX_DECADE)
    {
        snprintf(line, size, "years=%u-%u", value, value + 9);
        return;
    }
    size_t at = strlcpy(line, kind == MIX_FAMILY ? "family=" : "genre=", size);
    for (const char *p = name; *p && at + 4 < size; p++)
    {
        if (*p == ',' || *p == ';' || *p == '%')
            at += snprintf(line + at, size - at, "%%%02X", (unsigned char)*p);
        else
            line[at++] = *p;
    }
    line[MIN(at, size - 1)] = '\0';
}

static int cmp_pick(const void *a, const void *b)
{
    const struct auto_pick *x = a, *y = b;
    const bool dx = x->by == SMART_BY_DECADE, dy = y->by == SMART_BY_DECADE;
    if (dx != dy)
        return dx - dy;
    if (dx)
        return (int)x->value - (int)y->value;
    return y->songs - x->songs;
}

/* a stable order: the picks' own, by size, kept for those alike */
static void picks_sort(struct auto_picks *to)
{
    for (int i = 1; i < to->count; i++)
    {
        for (int j = i; j > 0 && cmp_pick(&to->pick[j - 1], &to->pick[j]) > 0; j--)
        {
            struct auto_pick t = to->pick[j];
            to->pick[j] = to->pick[j - 1];
            to->pick[j - 1] = t;
        }
    }
}

static int kind_of_pick(int by)
{
    return by == SMART_BY_FAMILY ? MIX_FAMILY
           : by == SMART_BY_GENRE ? MIX_GENRE : MIX_DECADE;
}

/* Whether a mix the library's counts found is one of Smart Mixes': the
   screen's rows (make_autos(), smart_mixes_make()) take only those it
   passes, and leave out one of fewer than SM_LEAST_AUTO songs as they're
   chosen or placed, or one their pool has no room for. After an Album's
   draw (smart_mix_random()) takes the rows when they're of the library as
   it is; else it counts in the playlist's room, takes those it passes, and
   leaves out the genres and families when that is short. A mix the user
   hides is to be left out here, not in the counts kept for the library,
   which only a library change makes again; as the counts keep only the
   SM_AUTOS largest, one left out here leaves SM_AUTOS - 1 rows, the next
   largest not in its place */
static bool auto_listed(const struct auto_pick *p)
{
    return p->songs >= SM_LEAST_AUTO;
}

/* how long the rows' last making took in each of its parts, in ticks, for
   its line in health.log (make_rows()): counts with the library's read in
   them, which reading gives alone */
static struct {
    long reading, counts, songs, covers;
} autos_took;

/* The rows, by the library alone: the largest genres, genre families and
   decades, genres and families first, the largest first, then decades, the
   earliest first. True if they were made now, not kept nor failed */
static bool make_autos(char *buf, size_t size)
{
    const int commitid = tagcache_get_commitid();
    if (rows_current())
        return false;
    smart_making_span(0, 100);
    memset(&autos_took, 0, sizeof(autos_took));
    /* none of another library's, if they can't be counted now */
    autos.count = 0;
    autos.used = 0;
    autos_state.made = false;
    autos_state.table = false;
    picks.count = 0;
    char *engine = buf + SM_ENGINE_AT;
    const size_t engine_size = size - SM_ENGINE_AT;
    long at = current_tick;
    const bool counted = smart_library_counts(engine, engine_size,
                                              SM_LEAST_AUTO, auto_each, &picks);
    autos_took.counts = current_tick - at;
    autos_took.reading = smart_read_ticks();
    if (!counted)
        return false;
    autos_state.made = true;
    autos_state.commitid = commitid;
    picks_sort(&picks);
    uint32_t *songs = (uint32_t *)buf;
    uint64_t *keys = (uint64_t *)(buf + SM_SONGS_ROOM);
    for (int i = 0; i < picks.count; i++)
    {
        const struct auto_pick *p = &picks.pick[i];
        if (!auto_listed(p))
            continue;
        struct mix m;
        memset(&m, 0, sizeof(m));
        m.kind = kind_of_pick(p->by);
        m.value = p->value;
        m.bit = SM_NO_BIT;
        m.source = pool_put(autos.pool, sizeof(autos.pool), &autos.used,
                            p->name);
        if (m.source == SM_NONE)
            continue;
        char line[2 * SM_NAME_ROOM + 16];
        auto_line(m.kind, m.value, p->name, line, sizeof(line));
        at = current_tick;
        const int n = smart_choose_songs(line, engine, engine_size, songs,
                                         SM_SONGS_ROOM / sizeof(*songs));
        autos_took.songs += current_tick - at;
        if (n < SM_LEAST_AUTO)
            continue;
        m.songs = n;
        at = current_tick;
        describe(&m, autos.pool, sizeof(autos.pool), &autos.used, songs,
                 MIN(n, (int)(SM_SONGS_ROOM / sizeof(*songs))), keys,
                 SM_KEYS_ROOM / sizeof(*keys));
        autos_took.covers += current_tick - at;
        autos.mix[autos.count++] = m;
        smart_making_at((i + 1) * 100 / picks.count);
    }
    return true;
}

/* the rows as the library is now, Making Mix shown if that takes long: true
   if it was. Nothing at all while those in memory are of it: the table's,
   or made before */
static bool make_rows(void)
{
    if (rows_current())
        return false;
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf || size <= SM_ENGINE_AT)
        return false;
    smart_making_begin();
    const bool made = make_autos(buf, size);
    const bool shown = smart_making_end("smart mixes' rows");
    /* and where its time went, for its owner to send: of rows made */
    if (shown && made)
        health_note("smart mixes' rows: the library read in %ld ms and "
                    "counted in %ld ms more, the rows' songs chosen in %ld ms, "
                    "their artists and covers in %ld ms",
                    autos_took.reading * 1000 / HZ,
                    (autos_took.counts - autos_took.reading) * 1000 / HZ,
                    autos_took.songs * 1000 / HZ,
                    autos_took.covers * 1000 / HZ);
    return shown;
}

#ifdef HAVE_TC_RAMCACHE
/* a song of music not deleted, as the pass takes them (read_entry()) */
static void count_live(int idx_id, const int32_t *tag_seek, void *data)
{
    (void)tag_seek;
    const int kind = tagcache_track_kind(idx_id);
    if (kind != 1 && kind != 2)
        (*(uint32_t *)data)++;
}

/* genre-table.dat's crc, as its head has it (genres.h): 0 without it */
static uint32_t genres_crc(void)
{
    uint8_t head[16];
    const int fd = open(HISTORY_GENRE_TABLE, O_RDONLY);
    if (fd < 0)
        return 0;
    const bool ok = read(fd, head, sizeof(head)) == sizeof(head);
    close(fd);
    return ok ? head[12] | (uint32_t)head[13] << 8 | (uint32_t)head[14] << 16
                | (uint32_t)head[15] << 24
              : 0;
}

/* the library as it is now, as the table goes by it: a pass over the
   entries in memory, a few milliseconds, and the genre table's head */
static void key_now(struct table_key *k)
{
    memset(k, 0, sizeof(*k));
    k->firmware = crc_32(rbversion, strlen(rbversion), 0xffffffff);
    k->commitid = tagcache_get_commitid();
    k->entries = tagcache_entry_count();
    tagcache_for_each_track(count_live, &k->live);
    k->albums = album_years_count();
    k->years = album_years_hash();
    k->genres = genres_crc();
    k->genre_names = tagcache_tag_file_hash(tag_genre);
    k->artist_names = tagcache_tag_file_hash(tag_artist);
}

/* the file's head, if it's of the library as now is */
static bool head_current(struct table_head *h, int fd, const struct table_key *now)
{
    return read(fd, h, sizeof(*h)) == sizeof(*h) && h->magic == TABLE_MAGIC
           && h->version == TABLE_VERSION
           && !memcmp(&h->key, now, sizeof(*now))
           && (h->rows <= SM_AUTOS || h->rows == TABLE_NONE);
}

bool smart_mixes_stale(void)
{
    /* none without the database in memory and its table of years, which
       it's made of: told again once they are */
    const struct tagcache_stat *tc = tagcache_get_stat();
    if (!tc->ready || !tc->ramcache || !album_years_ready()
        || !tagcache_finds_entries())
        return false;
    struct table_key now;
    key_now(&now);
    struct table_head h;
    const int fd = open(TABLE_FILE, O_RDONLY);
    const bool made = fd >= 0 && head_current(&h, fd, &now);
    if (fd >= 0)
        close(fd);
    return !made;
}

void smart_mixes_forget(void)
{
    remove(TABLE_FILE);
    /* the rows stay, of the same library, a mix's songs chosen again */
    autos_state.table = false;
}

static bool in_field(const char *s, size_t size)
{
    return memchr(s, '\0', size) != NULL;
}

bool smart_mixes_load(void)
{
    if (table_current())
        return true;
    if (!tagcache_finds_entries() || !album_years_ready())
        return false;
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf || size < sizeof(struct rows) + SM_AUTOS * sizeof(struct table_row) + 16)
        return false;
    /* read whole and checked in the plugin buffer, free at Updating Library,
       before the rows in memory are its */
    struct rows *rows = (struct rows *)ALIGN_UP((uintptr_t)buf, 8);
    struct table_row *row = (struct table_row *)(rows + 1);
    struct table_key now;
    key_now(&now);
    struct table_head h;
    const int fd = open(TABLE_FILE, O_RDONLY);
    if (fd < 0)
        return false;
    const bool head = head_current(&h, fd, &now) && h.rows != TABLE_NONE;
    bool ok = head;
    const ssize_t bytes = ok ? h.rows * sizeof(*row) : 0;
    ok = ok && read(fd, row, bytes) == bytes
         && crc_32(row, bytes, 0xffffffff) == h.rows_crc;
    close(fd);
    memset(rows, 0, sizeof(*rows));
    uint8_t bits = 0;
    for (uint32_t i = 0; ok && i < h.rows; i++)
    {
        const struct table_row *r = &row[i];
        ok = kind_listed(r->kind) && r->bit < SM_AUTOS && !(bits & 1u << r->bit)
             && r->artists <= 3 && r->albums <= LP_COLLAGE && r->songs >= 0
             && in_field(r->source, sizeof(r->source))
             && in_field(r->artist[0], sizeof(r->artist[0]))
             && in_field(r->artist[1], sizeof(r->artist[1]));
        for (int a = 0; ok && a < r->albums; a++)
            ok = r->album[a] >= 0 && r->album[a] < (int32_t)now.albums;
        if (!ok)
            break;
        bits |= 1u << r->bit;
        struct mix *m = &rows->mix[rows->count++];
        m->kind = r->kind;
        m->bit = r->bit;
        m->artists = r->artists;
        m->albums = r->albums;
        m->value = r->value;
        m->songs = r->songs;
        memcpy(m->album, r->album, sizeof(m->album));
        m->source = pool_put(rows->pool, sizeof(rows->pool), &rows->used,
                             r->source);
        for (int a = 0; a < 2; a++)
            m->artist[a] = r->artist[a][0]
                           ? pool_put(rows->pool, sizeof(rows->pool),
                                      &rows->used, r->artist[a])
                           : SM_NONE;
        ok = m->source != SM_NONE;
    }
    if (!ok)
    {
        /* rows damaged under a head of the library as it is: the file gone,
           for the next Updating Library to make it again, not read and
           failed at each. A table's rows in memory aren't of the library as
           it is, or this wouldn't be read: made as the screen opens */
        if (head)
        {
            remove(TABLE_FILE);
            if (autos_state.table)
                autos_state.made = false;
            autos_state.table = false;
        }
        return false;
    }
    autos = *rows;
    autos_state.made = true;
    autos_state.commitid = now.commitid;
    autos_state.table = true;
    table_of = now;
    return true;
}

/* The table's bytes of the library's entries into to, of size bytes, for
   the row of kind, value and source (row_is()): its bit in them, 0 if it
   can't be told so */
static int table_masks(int kind, unsigned value, const char *source,
                       uint8_t *to, size_t size)
{
    if (!table_current())
        return 0;
    int bit = -1;
    for (int row = 0; row < mix_count(); row++)
    {
        if (row_is(row, kind, value, source) && mix_at(row)->bit < SM_AUTOS)
            bit = mix_at(row)->bit;
    }
    const uint32_t entries = table_of.entries;
    if (bit < 0 || size < entries)
        return 0;
    struct table_head h;
    const int fd = open(TABLE_FILE, O_RDONLY);
    const off_t at = sizeof(h) + (off_t)autos.count * sizeof(struct table_row);
    const bool head = fd >= 0 && read(fd, &h, sizeof(h)) == sizeof(h)
                      && h.magic == TABLE_MAGIC && h.version == TABLE_VERSION
                      && !memcmp(&h.key, &table_of, sizeof(h.key))
                      && h.rows == (uint32_t)autos.count;
    const bool ok = head && lseek(fd, at, SEEK_SET) == at
                    && read(fd, to, entries) == (ssize_t)entries
                    && crc_32(to, entries, 0xffffffff) == h.masks_crc;
    if (fd >= 0)
        close(fd);
    /* not the table in memory, or its bytes damaged: a mix's songs chosen
       from then on, and a damaged file gone, for the next Updating Library
       to make it again, not read and failed at each start */
    if (!ok && head)
        smart_mixes_forget();
    else if (!ok)
        autos_state.table = false;
    return ok ? 1 << bit : 0;
}

/* A row's songs from the table: those of bit in the bytes at mask, of the
   entries not deleted since, in their order, as a choice takes them; into
   songs, as many as max: how many */
static int table_songs(const uint8_t *mask, int bit, uint32_t *songs, int max)
{
    const int entries = table_of.entries;
    int n = 0;
    for (int idx = 0; idx < entries && n < max; idx++)
    {
        if ((mask[idx] & bit) && !tagcache_entry_deleted(idx))
            songs[n++] = idx;
        if ((idx & 255) == 255)
            smart_making_at(100 * idx / entries);
    }
    return n;
}

/** Making it **/

/* The plugin buffer as the table's making lays it out: in the songs' room,
   the entries' bytes, then the masks' scratch (smart_rows_masks()), the
   covers' bits and this; in the keys' room, the rows' songs by artist, 8
   bytes each, as describe() has its row's; the database's numbers after,
   as make_autos() has them */
#define TABLE_OUT 4096
struct table_top {
    int at[SM_TOP], end[SM_TOP];    /* an artist's songs in the keys */
    int len[SM_TOP];                /* of them, the row's */
    int count, distinct;
};
struct table_work {
    char line[SM_AUTOS][2 * SM_NAME_ROOM + 16];
    const char *lines[SM_AUTOS];
    int counts[SM_AUTOS];
    struct table_top top[SM_AUTOS];
    int sorted[SM_AUTOS * SM_TOP];  /* the artists' songs sorted by album */
    int sorted_count;
    struct rows made;
    struct table_row row[SM_AUTOS];
    char out[TABLE_OUT];
};

/* an artist's songs, as describe() has a row's of theirs: among the top
   ones, that artist's place if it's new, a stable order kept for those
   alike */
static void top_put(struct table_top *t, int at, int end, int len)
{
    t->distinct++;
    int i = t->count;
    while (i > 0 && t->len[i - 1] < len)
        i--;
    if (i >= SM_TOP)
        return;
    if (t->count < SM_TOP)
        t->count++;
    const size_t move = (t->count - 1 - i) * sizeof(int);
    memmove(&t->at[i + 1], &t->at[i], move);
    memmove(&t->end[i + 1], &t->end[i], move);
    memmove(&t->len[i + 1], &t->len[i], move);
    t->at[i] = at;
    t->end[i] = end;
    t->len[i] = len;
}

static bool has_cover(const uint8_t *covers, int count, uint32_t no)
{
    return no < (uint32_t)count && (covers[no >> 3] & (1 << (no & 7)));
}

/* Of a row's songs, the bit's of mask: what describe() makes of them, its
   two artists with the most songs named, their count, and its collage, by
   the lists' covers, or without them (covers NULL) by the iTunes
   database's art as describe() tells it, of the album's first song of the
   row. The top artists' songs sorted by album in their place, once,
   whichever row's they are first */
static void describe_row(struct mix *m, struct rows *rows, struct table_work *w,
                         const struct table_top *t, uint64_t *keys,
                         const uint8_t *mask, int bit, const uint8_t *covers,
                         int albums)
{
    m->artists = MIN(t->distinct, 3);
    m->artist[0] = m->artist[1] = SM_NONE;
    for (int a = 0; a < 2 && a < t->count; a++)
    {
        /* any of the artist's songs names them, all of one key */
        const uint32_t idx = (uint32_t)keys[t->at[a]];
        char name[SM_ARTIST_ROOM];
        if (tagcache_get_string(idx, tag_artist, name, sizeof(name)))
            m->artist[a] = pool_put(rows->pool, sizeof(rows->pool), &rows->used,
                                    name);
    }
    m->albums = 0;
    for (int a = 0; a < t->count && m->albums < LP_COLLAGE; a++)
    {
        uint64_t *run = keys + t->at[a];
        const int len = t->end[a] - t->at[a];
        bool sorted = false;
        for (int i = 0; i < w->sorted_count && !sorted; i++)
            sorted = w->sorted[i] == t->at[a];
        if (!sorted)
        {
            for (int j = 0; j < len; j++)
            {
                const uint32_t idx = (uint32_t)run[j];
                const int no = tagtree_song_album(idx);
                run[j] = (uint64_t)(no < 0 ? 0xffffffffu : (uint32_t)no) << 32
                         | idx;
            }
            qsort(run, len, sizeof(*run), cmp_u64);
            if (w->sorted_count < (int)ARRAYLEN(w->sorted))
                w->sorted[w->sorted_count++] = t->at[a];
        }
        /* its largest album among the row's songs not tried yet, the first
           of those alike, as many as SM_ALBUM_TRIES for one with a cover */
        uint32_t tried[SM_ALBUM_TRIES];
        for (int tr = 0; tr < SM_ALBUM_TRIES; tr++)
        {
            uint32_t best = 0, best_song = 0;
            int best_len = 0;
            for (int i = 0, end; i < len; i = end)
            {
                const uint32_t no = run[i] >> 32;
                int n = 0;
                uint32_t first = 0;
                for (end = i; end < len && run[end] >> 32 == no; end++)
                {
                    /* by their entries in an album: the first the row's */
                    const uint32_t idx = (uint32_t)run[end];
                    if ((mask[idx] & bit) && n++ == 0)
                        first = idx;
                }
                bool skip = n == 0 || no == 0xffffffffu;
                for (int s = 0; !skip && s < tr; s++)
                    skip = tried[s] == no;
                for (int s = 0; !skip && s < m->albums; s++)
                    skip = (uint32_t)m->album[s] == no;
                if (!skip && n > best_len)
                {
                    best = no;
                    best_song = first;
                    best_len = n;
                }
            }
            if (best_len == 0)
                break;
            tried[tr] = best;
            if (covers ? has_cover(covers, albums, best)
                       : album_header_song_cover((int32_t)best_song) == 1)
            {
                m->album[m->albums++] = best;
                break;
            }
        }
    }
}

/* the file of a library the table can't be made of: its head alone, so
   that it isn't tried again at each boot; the screen makes its rows */
static void table_none(const struct table_key *key, char *out)
{
    struct table_head h;
    memset(&h, 0, sizeof(h));
    h.magic = TABLE_MAGIC;
    h.version = TABLE_VERSION;
    h.key = *key;
    h.rows = TABLE_NONE;
    struct fw f;
    if (fw_open(&f, TABLE_FILE, FW_OPTIONAL, out, TABLE_OUT))
        fw_close(&f, fw_put(&f, &h, sizeof(h)));
}

void smart_mixes_make(void (*progress)(int done, int total), bool (*go_on)(void))
{
    if (!tagcache_finds_entries() || !album_years_ready())
        return;
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf || size <= SM_ENGINE_AT)
        return;
    /* the songs' names and their places held still as they're read, with
       commits held off, and the CPU boosted: a making unseen, its steps
       telling the hang catcher the UI goes on */
    if (!tagcache_hold())
        return;
    smart_making_begin_unseen();
    const long start = current_tick;
    struct table_key key;
    key_now(&key);
    const int entries = key.entries;
    const int albums = key.albums;
    uint8_t *mask = (uint8_t *)buf;
    char *scratch = buf + ALIGN_UP((size_t)entries, 16);
    const size_t scratch_size = ALIGN_UP(smart_rows_room(), 16);
    uint8_t *covers = (uint8_t *)scratch + scratch_size;
    struct table_work *w = (struct table_work *)ALIGN_UP(
        (uintptr_t)(covers + albums / 8 + 1), 8);
    uint64_t *keys = (uint64_t *)(buf + SM_SONGS_ROOM);
    const int keys_max = SM_KEYS_ROOM / sizeof(*keys);
    char *engine = buf + SM_ENGINE_AT;
    const size_t engine_size = size - SM_ENGINE_AT;
    long took_counts = 0, took_masks = 0, took_artists = 0, took_write = 0;
    bool stopped = false, made = false, written = false;
    /* a library too large for it: the counts' room too small, as the
       screen can't make the rows then either (make_autos()); or the
       entries' bytes with the work past the songs' room */
    if ((char *)(w + 1) > buf + SM_SONGS_ROOM
        || engine_size < smart_count_room())
    {
        table_none(&key, (char *)keys);
        goto end;
    }
    memset(w, 0, sizeof(*w));
    progress(0, 4);

    /* the rows, by the same counts as the screen's */
    long at = current_tick;
    picks.count = 0;
    const bool counted = smart_library_counts(engine, engine_size,
                                              SM_LEAST_AUTO, auto_each, &picks);
    took_counts = current_tick - at;
    if (!counted)
        goto end;
    picks_sort(&picks);
    progress(1, 4);
    stopped = !go_on();
    if (stopped)
        goto end;

    /* each song's of them, as each row's line would choose them */
    at = current_tick;
    for (int i = 0; i < picks.count; i++)
    {
        const struct auto_pick *p = &picks.pick[i];
        auto_line(kind_of_pick(p->by), p->value, p->name, w->line[i],
                  sizeof(w->line[i]));
        w->lines[i] = w->line[i];
    }
    if (!smart_rows_masks(engine, engine_size, w->lines, picks.count, scratch,
                          scratch_size, mask, entries, w->counts))
        goto end;
    took_masks = current_tick - at;
    progress(2, 4);
    stopped = !go_on();
    if (stopped)
        goto end;

    /* the songs of the rows by artist, once, as describe() sorts a row's */
    at = current_tick;
    int k = 0;
    for (int idx = 0; idx < entries; idx++)
    {
        if (!mask[idx])
            continue;
        const long artist = tagcache_sort_key(idx, tag_artist);
        if (artist < 0)
            continue;
        if (k == keys_max)
        {
            table_none(&key, w->out);
            goto end;
        }
        keys[k++] = (uint64_t)(uint32_t)artist << 32 | (uint32_t)idx;
    }
    qsort_yielding(keys, k, sizeof(*keys), cmp_u64);
    progress(3, 4);
    /* each artist's songs counted in each row */
    for (int i = 0, end, runs = 0; i < k; i = end, runs++)
    {
        int len[SM_AUTOS] = { 0 };
        for (end = i; end < k && keys[end] >> 32 == keys[i] >> 32; end++)
        {
            const unsigned bits = mask[(uint32_t)keys[end]];
            for (int r = 0; r < picks.count; r++)
                len[r] += (bits >> r) & 1;
        }
        for (int r = 0; r < picks.count; r++)
        {
            if (len[r] > 0)
                top_put(&w->top[r], i, end, len[r]);
        }
        if ((runs & 63) == 63)
        {
            smart_making_at(100 * end / k);
            stopped = !go_on();
            if (stopped)
                goto end;
        }
    }
    /* which albums have a cover in the lists' covers; if their file isn't
       of the table of years as it is, or can't be made, by the iTunes
       database's art, as the screen's own rows, for Classic (7G)'s page.
       When they're made again, so is this (list_covers_make()) */
    const bool listed = list_covers_which(covers, albums);
    /* the rows, in make_autos()' order and by its rules */
    struct rows *rows = &w->made;
    for (int i = 0; i < picks.count; i++)
    {
        const struct auto_pick *p = &picks.pick[i];
        if (!auto_listed(p))
            continue;
        struct mix m;
        memset(&m, 0, sizeof(m));
        m.kind = kind_of_pick(p->by);
        m.value = p->value;
        m.bit = i;
        m.source = pool_put(rows->pool, sizeof(rows->pool), &rows->used,
                            p->name);
        if (m.source == SM_NONE || w->counts[i] < SM_LEAST_AUTO)
            continue;
        m.songs = w->counts[i];
        describe_row(&m, rows, w, &w->top[i], keys, mask, 1u << i,
                     listed ? covers : NULL, albums);
        rows->mix[rows->count++] = m;
        smart_making_at((i + 1) * 100 / picks.count);
    }
    took_artists = current_tick - at;

    /* the file, of the library the key is of, which commits held off kept */
    at = current_tick;
    for (int i = 0; i < rows->count; i++)
    {
        const struct mix *m = &rows->mix[i];
        struct table_row *r = &w->row[i];
        r->kind = m->kind;
        r->bit = m->bit;
        r->artists = m->artists;
        r->albums = m->albums;
        r->value = m->value;
        r->songs = m->songs;
        for (int a = 0; a < LP_COLLAGE; a++)
            r->album[a] = a < m->albums ? m->album[a] : -1;
        strmemccpy(r->source, pool_str(rows->pool, m->source),
                   sizeof(r->source));
        for (int a = 0; a < 2; a++)
            strmemccpy(r->artist[a], pool_str(rows->pool, m->artist[a]),
                       sizeof(r->artist[a]));
    }
    struct table_head h;
    memset(&h, 0, sizeof(h));
    h.magic = TABLE_MAGIC;
    h.version = TABLE_VERSION;
    h.key = key;
    h.rows = rows->count;
    h.rows_crc = crc_32(w->row, rows->count * sizeof(w->row[0]), 0xffffffff);
    h.masks_crc = crc_32(mask, entries, 0xffffffff);
    struct fw f;
    if (tagcache_get_commitid() == key.commitid
        && fw_open(&f, TABLE_FILE, FW_OPTIONAL, w->out, TABLE_OUT))
    {
        const bool ok = fw_put(&f, &h, sizeof(h))
                        && fw_put(&f, w->row, rows->count * sizeof(w->row[0]))
                        && fw_put(&f, mask, entries);
        written = fw_close(&f, ok);
    }
    took_write = current_tick - at;
    /* the rows in memory now, their songs read from the file if it was
       written, else chosen as a mix starts */
    autos = *rows;
    autos_state.made = true;
    autos_state.commitid = key.commitid;
    autos_state.table = written;
    table_of = key;
    made = true;

end:
    smart_making_end("smart mixes' table");
    tagcache_release();
    /* for its owner to send: where Updating Library's time went */
    if (stopped)
        health_note("smart mixes' table cut short after %ld ms",
                    (current_tick - start) * 1000 / HZ);
    else if (!made)
        health_note("smart mixes' table not made: the rows made as Smart "
                    "Mixes opens");
    else
        health_note("smart mixes' table made in %ld ms: the library read and "
                    "counted in %ld ms, the songs placed in %ld ms, the rows' "
                    "artists and covers in %ld ms, %s %ld ms",
                    (current_tick - start) * 1000 / HZ,
                    took_counts * 1000 / HZ, took_masks * 1000 / HZ,
                    took_artists * 1000 / HZ,
                    written ? "written in" : "its write failed after",
                    took_write * 1000 / HZ);
}
#else /* !HAVE_TC_RAMCACHE */
bool smart_mixes_stale(void) { return false; }
void smart_mixes_make(void (*progress)(int done, int total), bool (*go_on)(void))
{
    (void)progress; (void)go_on;
}
bool smart_mixes_load(void) { return false; }
void smart_mixes_forget(void) {}
static int table_masks(int kind, unsigned value, const char *source,
                       uint8_t *to, size_t size)
{
    (void)kind; (void)value; (void)source; (void)to; (void)size;
    return 0;
}
static int table_songs(const uint8_t *mask, int bit, uint32_t *songs, int max)
{
    (void)mask; (void)bit; (void)songs; (void)max;
    return 0;
}
#endif /* HAVE_TC_RAMCACHE */

/* a mix's songs, as it is now, into the buffer's first part: how many.
   From the table if it's of the library as it is, its bytes read into the
   keys' room (*table then), else chosen from the database's numbers */
static int mix_songs(int kind, unsigned value, const char *source, char *buf,
                     size_t size, bool *table)
{
    uint8_t *mask = (uint8_t *)buf + SM_SONGS_ROOM;
    const int bit = table_masks(kind, value, source, mask,
                                size - SM_SONGS_ROOM);
    *table = bit != 0;
    if (bit)
        return table_songs(mask, bit, (uint32_t *)buf,
                           SM_SONGS_ROOM / sizeof(uint32_t));
    char line[2 * SM_NAME_ROOM + 16];
    auto_line(kind, value, source, line, sizeof(line));
    return smart_choose_songs(line, buf + SM_ENGINE_AT, size - SM_ENGINE_AT,
                              (uint32_t *)buf, SM_SONGS_ROOM / sizeof(uint32_t));
}

/* The mix of row played, shuffled, from a song of any: false if it
   couldn't be. Its songs as they are now, Making Mix shown if that takes
   long */
static bool start_mix(int row)
{
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf || size <= SM_ENGINE_AT || !tagcache_finds_entries())
        return false;
    const struct mix m = *mix_at(row);
    char source[MAX_PATH];
    strmemccpy(source, mix_source(row), sizeof(source));
    smart_making_begin();
    smart_making_span(0, 50);
    /* each part's time, for its line in health.log */
    long took[4] = { current_tick };
    bool table;
    const int n = MIN(mix_songs(m.kind, m.value, source, buf, size, &table),
                      SM_SONGS_MAX);
    took[1] = current_tick;
    smart_making_span(50, 100);
    int played = PLAY_MIX_NO_SONGS;
    if (n > 0)
    {
        record_drop_unless_playing();
        played = tagtree_play_mix((const uint32_t *)buf, n, SM_SONGS_ROOM,
                                  making_progress);
    }
    took[2] = took[3] = current_tick;
    if (played == PLAY_MIX_OK)
    {
        playlist_mark_mix(true);
        playlist_shuffle_mix(current_tick, -1);
        took[3] = current_tick;
        smart_making_at(100); /* the arrows' turn after the shuffle */
        record_write(&m, source);
        playlist_start(0, 0, 0);
    }
    const bool shown = smart_making_end("smart mix");
    /* and where its time went, for its owner to send */
    if (shown && played == PLAY_MIX_OK)
        health_note("smart mix's parts: its %d songs %s in %ld ms, written in "
                    "%ld ms, shuffled in %ld ms, started in %ld ms", n,
                    table ? "taken from the table" : "chosen from the library",
                    (took[1] - took[0]) * 1000 / HZ,
                    (took[2] - took[1]) * 1000 / HZ,
                    (took[3] - took[2]) * 1000 / HZ,
                    (current_tick - took[3]) * 1000 / HZ);
    /* none of its songs to play, as when Finder skips each when shuffling,
       or its file not written, the music then playing on; or the list not
       made after the stop: said */
    if (played != PLAY_MIX_OK)
        splash(HZ * 2, played == PLAY_MIX_NO_SONGS
                       ? ID2P(LANG_NO_SONGS) : ID2P(LANG_PLAYLIST_ACCESS_ERROR));
    return played == PLAY_MIX_OK;
}

/* a song's mix made again: resumed at index, the song it was at if it's
   kept there, else from the start of index's */
static void resume_at(int index, bool kept)
{
    kept = kept && playlist_get_filename_crc32(NULL, index)
                   == global_status.resume_crc32;
    global_status.resume_index = index;
    if (!kept)
    {
        global_status.resume_crc32 = playlist_get_filename_crc32(NULL, index);
        global_status.resume_elapsed = 0;
        global_status.resume_offset = 0;
    }
    status_save(false);
}

void smart_mix_resume(void)
{
    if (audio_status() || !smart_mix_playing()
        || record.r.commitid == tagcache_get_commitid()
        || !tagcache_finds_entries())
        return;
    if (record.r.kind == MIX_OWN || record.r.kind == MIX_FINDER)
    {
        /* a smart playlist's, made before the lists left Smart Mixes: it
           plays on from its place, as it was loaded, never made again */
        record_drop();
        return;
    }
    size_t size;
    char *buf = record.r.kind == MIX_SONG ? NULL : plugin_get_buffer(&size);
    if (record.r.kind != MIX_SONG && (!buf || size <= SM_ENGINE_AT))
        return;
    /* the song to go on with, if it's the one the resume is at */
    char path[MAX_PATH];
    path[0] = '\0';
    const int at = global_status.resume_index;
    struct playlist_track_info info;
    if (at >= 0 && playlist_get_track_info(NULL, at, &info) == 0
        && playlist_get_filename_crc32(NULL, at) == global_status.resume_crc32)
        strmemccpy(path, info.filename, sizeof(path));
    struct mix m;
    memset(&m, 0, sizeof(m));
    m.kind = record.r.kind;
    m.value = record.r.value;
    char source[MAX_PATH];
    strmemccpy(source, record.r.source, sizeof(source));
    if (m.kind == MIX_SONG)
    {
        /* in the playlist's own room, by its conditions; its record as of
           this library either way */
        bool kept;
        const int index = song_mix_remake(source, path, &kept);
        if (index >= 0)
            resume_at(index, kept);
        record_write(&m, source);
        return;
    }
    smart_making_begin();
    smart_making_span(0, 50);
    bool table;
    const int n = MIN(mix_songs(m.kind, m.value, source, buf, size, &table),
                      SM_SONGS_MAX);
    uint32_t *songs = (uint32_t *)buf;
    /* that song first, for its place in the list made */
    const long keep = path[0] ? tagcache_find_entry(path) : -1;
    int found = -1;
    for (int i = 0; keep >= 0 && i < n && found < 0; i++)
    {
        if (songs[i] == (uint32_t)keep)
            found = i;
    }
    if (found > 0)
    {
        songs[found] = songs[0];
        songs[0] = keep;
    }
    smart_making_span(50, 100);
    /* the record names the list loaded, which a mix not made keeps (none of
       its songs to play, its file not written): it is then of this library,
       for its saved order to be replayed from now on, not made again at
       each resume */
    const int played = n > 0 ? tagtree_play_mix(songs, n, SM_SONGS_ROOM,
                                                making_progress)
                             : PLAY_MIX_NO_SONGS;
    if (played == PLAY_MIX_NO_SONGS || played == PLAY_MIX_NOT_WRITTEN)
        record_write(&m, source);
    else if (played == PLAY_MIX_NOT_MADE)
        record_drop();
    else
    {
        playlist_mark_mix(true);
        const bool kept = found >= 0
            && playlist_get_filename_crc32(NULL, 0)
               == global_status.resume_crc32;
        const int index = playlist_shuffle_mix(current_tick, kept ? 0 : -1);
        global_status.resume_index = index;
        if (!kept)
        {
            global_status.resume_crc32 = playlist_get_filename_crc32(NULL,
                                                                     index);
            global_status.resume_elapsed = 0;
            global_status.resume_offset = 0;
        }
        status_save(false);
        record_write(&m, source);
    }
    smart_making_end("smart mix");
}

/** After an Album's mix **/

/* the library's automatic ones, as song_mix_counts() finds them, for the
   library they were counted for: without the rows in memory alone */
static struct {
    bool made;
    int commitid;
    struct auto_picks p;
} drawn_autos;

/* one drawn from those seen, each as likely: the last that replaced it */
struct draw {
    int seen;
    int kind;
    unsigned value;
    char source[SM_NAME_ROOM];
};

static void draw_take(struct draw *d, int kind, unsigned value,
                      const char *source)
{
    if (rand() % ++d->seen == 0)
    {
        d->kind = kind;
        d->value = value;
        strmemccpy(d->source, source, sizeof(d->source));
    }
}

/* the drawn row's songs, from the table if it's of the library as it is,
   for song_mix.c to read into its room */
static struct draw drawn;

static int drawn_masks(uint8_t *to, int entries)
{
    return entries > 0 ? table_masks(drawn.kind, drawn.value, drawn.source,
                                     to, entries)
                       : 0;
}

bool smart_mix_random(void)
{
    if (!tagcache_finds_entries())
        return false;
    drawn.seen = 0;
    srand(prng_newseed());
    /* the screen's rows, if they're of the library as it is: the table's,
       read at the boot or made at Updating Library, or made as it opened */
    if (rows_current())
    {
        for (int row = 0; row < mix_count(); row++)
            draw_take(&drawn, mix_at(row)->kind, mix_at(row)->value,
                      mix_source(row));
    }
    else
    {
        const int commitid = tagcache_get_commitid();
        if (!drawn_autos.made || drawn_autos.commitid != commitid)
        {
            drawn_autos.p.count = 0;
            drawn_autos.commitid = commitid;
            drawn_autos.made = song_mix_counts(SM_LEAST_AUTO, auto_each,
                                               &drawn_autos.p);
        }
        for (int i = 0; drawn_autos.made && i < drawn_autos.p.count; i++)
        {
            const struct auto_pick *p = &drawn_autos.p.pick[i];
            if (auto_listed(p))
                draw_take(&drawn, kind_of_pick(p->by), p->value, p->name);
        }
    }
    if (drawn.seen == 0)
        return false;
    char line[2 * SM_NAME_ROOM + 16];
    auto_line(drawn.kind, drawn.value, drawn.source, line, sizeof(line));
    const int first = song_mix_of(line, drawn_masks);
    if (first < 0)
        return false;
    struct mix m;
    memset(&m, 0, sizeof(m));
    m.kind = drawn.kind;
    m.value = drawn.value;
    record_write(&m, drawn.source);
    playlist_start(first, 0, 0);
    return true;
}

/** The list **/

/* the screen opens next at the mix playing */
static bool open_at_playing;
/* the row left, for the next time it opens */
static int last_row;

void smart_mix_open_at_playing(void)
{
    open_at_playing = true;
}

static const char *row_name(int row, void *data, char *buf, size_t size)
{
    (void)data;
    return mix_name(row, buf, size);
}

static const char *row_subline(int row, void *data, char *buf, size_t size)
{
    (void)data;
    return mix_artists(row, buf, size);
}

static int row_cover(int row, void *data, const fb_data **pixels)
{
    (void)data;
    const struct mix *m = mix_at(row);
    return list_covers_collage(m->album, m->albums, pixels);
}

static bool row_playing(int row, void *data)
{
    (void)data;
    return audio_status() && row == playing_row();
}

/* as Playlists' with covers: what the frame lacks counted anew, read now if
   it can be at once, and the collages of the rows next to those shown
   asked for after theirs */
static void rows_before_draw(struct gui_synclist *list)
{
    list_covers_frame();
    list_covers_draw_soon(list);
    const int start = list->start_item[SCREEN_MAIN];
    const int shown = list_get_nb_lines(list, SCREEN_MAIN);
    for (int row = MAX(start - shown, 0);
         row < MIN(start + 2 * shown, mix_count()); row++)
    {
        const struct mix *m = mix_at(row);
        for (int i = 0; i < m->albums; i++)
            list_covers_ahead(m->album[i]);
    }
}

/* a screen's loop's "none yet": some GO_TO_ values are negative */
#define SM_STAY (GO_TO_PREVIOUS_MUSIC - 100)

/* the row's mix: to Now Playing if it's the one playing, or paused, or
   stopped where it can resume, which goes on with the list made; else
   started, as one played to its end is, made anew of the library as it is
   (the owner's decisions, 2026-12-06). At a list's end the resume's index
   is none (playlist_update_resume_info()), and Now Playing would play the
   same order again from its first song */
static int choose(int row)
{
    if (row == playing_row()
        && (audio_status() || global_status.resume_index != -1))
        return GO_TO_WPS;
    return start_mix(row) ? GO_TO_WPS : SM_STAY;
}

static int list_screen(int row)
{
    struct gui_synclist list;
    gui_synclist_init(&list, row_name, NULL, false, 1, NULL);
    gui_synclist_set_title(&list, str(LANG_SMART_MIXES), Icon_NOICON);
    gui_synclist_set_icon_callback(&list, NULL);
    gui_synclist_set_playing_callback(&list, row_playing);
    gui_synclist_set_subline_callback(&list, row_subline);
    /* none: how to get one, as stock's Genius Mixes says, in every theme */
    gui_synclist_set_empty_text(&list, ID2P(LANG_MIXES_HOW));
    /* each one's collage, as Playlists' rows have theirs; two lines without */
    list_covers_apply();
    const bool covers = list_covers_on();
    if (covers)
    {
        gui_synclist_set_cover_callback(&list, row_cover);
        gui_synclist_set_before_draw(&list, rows_before_draw);
        list_covers_opened();
    }
    else
        list_covers_cancel();
    gui_synclist_set_nb_items(&list, mix_count());
    gui_synclist_select_item(&list, row);

    int ret = SM_STAY;
    bool redraw = true;
    while (ret == SM_STAY)
    {
        if (redraw)
            gui_synclist_draw(&list);
        redraw = false;
        int timeout = list_do_action_timeout(&list, HZ / 2);
        if (covers)
            timeout = list_covers_timeout(timeout);
        keyclick_set_callback(gui_synclist_keyclick_callback, &list);
        int action = get_action(CONTEXT_TREE | ALLOW_SOFTLOCK, timeout);
        if (covers && action != ACTION_NONE)
            list_covers_input();
        if (covers && list_covers_poll())
            redraw = true;
        const bool remote = get_action_statuscode(NULL) & ACTION_REMOTE;
        const int sel = gui_synclist_get_sel_pos(&list);
        /* Play on a mix starts it, as Select; on the one playing it pauses
           and goes on, as in any list */
        if (action == ACTION_LIST_PLAYPAUSE && !remote && mix_count() > 0
            && !(audio_status() && sel == playing_row()))
            action = ACTION_STD_OK;
        if (gui_synclist_do_button(&list, &action))
            continue;
        switch (action)
        {
            case ACTION_STD_OK:
                if (mix_count() <= 0)
                    break;
                transition_begin(TRANSITION_FORWARD);
                ret = choose(sel);
                if (ret == SM_STAY)
                    transition_cancel();
                redraw = true;
                break;
            case ACTION_STD_CANCEL:
                transition_begin(TRANSITION_BACK);
                ret = GO_TO_PREVIOUS;
                break;
            case ACTION_TREE_WPS:
                if (audio_status() || remote)
                    ret = GO_TO_WPS;
                break;
            case ACTION_TREE_STOP:
                if (now_playing_available())
                    ret = GO_TO_WPS;
                break;
            case ACTION_STD_MENU:
                ret = GO_TO_ROOT;
                break;
            default:
                if (default_event_handler(action) == SYS_USB_CONNECTED)
                    ret = GO_TO_ROOT;
                break;
        }
    }
    last_row = gui_synclist_get_sel_pos(&list);
    return ret;
}

/** Classic (7G)'s page, as the 7G's Genius Mixes: a mix a page, the wheel
    turning them, Select or Play starting the one shown **/

#if defined(UI_THEME_HAS_CLASSIC_7G) && defined(USB_IPOD_IDENTITY) \
    && defined(UI_CLASSIC_5G_POWER) && LCD_WIDTH == 320 && LCD_HEIGHT == 240
#define SM_PAGE

/* Stock's layout, measured on Apple's picture of it (smart-mix/tools/
   sm7g.py): the ground's grey at every second row from the top, black from
   row 54; the name in white, its capitals' foot on row 16, as wide as 208;
   the artists in grey 182, theirs on row 32, as wide as 300; the mosaic of
   140 px at (90, 57), a white frame and gap of 2 px round 67 px covers; 6 px
   dots on rows 215-220, 12.5 px apart; the speaker at (10, 4) */
static const unsigned char page_ground[] = {
    83, 82, 80, 77, 74, 73, 68, 65, 62, 59, 56, 52, 49, 44, 41, 37, 34, 29,
    26, 22, 19, 16, 13, 10, 7, 5, 2, 1,
};
#define PAGE_GROUND_ROWS 54
#define PAGE_NAME_FOOT   16
#define PAGE_NAME_ROOM   208
#define PAGE_ARTISTS_FOOT 32
#define PAGE_ARTISTS_ROOM 300
#define PAGE_ARTISTS_GREY 182
#define MOSAIC_X         90
#define MOSAIC_Y         57
#define MOSAIC_SIDE      140
#define MOSAIC_FRAME     2
#define MOSAIC_TILE      67
#define MOSAIC_INSIDE    (MOSAIC_SIDE - 2 * MOSAIC_FRAME)
#define PAGE_DOT         6
#define PAGE_DOT_Y       215
#define PAGE_DOT_PITCH10 125
#define PAGE_DOTS_MAX    24
#define PAGE_SPEAKER_X   10
#define PAGE_SPEAKER_Y   4
static const unsigned char page_dot[PAGE_DOT][PAGE_DOT] = {
    {   6, 146, 241, 241, 146,   6 },
    { 146, 255, 255, 255, 255, 146 },
    { 241, 255, 255, 255, 255, 241 },
    { 241, 255, 255, 255, 255, 241 },
    { 146, 255, 255, 255, 255, 146 },
    {   6, 146, 241, 241, 146,   6 },
};

/* A mix's covers in the plugin buffer, read as its page or one near it
   shows: by the cells of a collage (album_header.c), 4 a quarter, 3 a half
   and two quarters, 2 two halves, 1 the whole */
#define CELL_ROOM (MOSAIC_INSIDE * MOSAIC_INSIDE)
enum { CELL_UNREAD, CELL_READ, CELL_NONE };
static struct {
    fb_data *pixels;        /* CELL_ROOM a mix */
    uint8_t (*state)[LP_COLLAGE];
    unsigned gen;
    bool ok;
} art;

struct cell { int x, y, w, h; };

static void cells_of(int n, struct cell *c)
{
    const int t = MOSAIC_TILE, g = MOSAIC_TILE + MOSAIC_FRAME;
    const int whole = MOSAIC_INSIDE;
    static const signed char at[LP_COLLAGE + 1][LP_COLLAGE][4] = {
        { { 0 } },
        { { 0, 0, 2, 2 } },
        { { 0, 0, 1, 2 }, { 1, 0, 1, 2 } },
        { { 0, 0, 1, 2 }, { 1, 0, 1, 1 }, { 1, 1, 1, 1 } },
        { { 0, 0, 1, 1 }, { 1, 0, 1, 1 }, { 0, 1, 1, 1 }, { 1, 1, 1, 1 } },
    };
    for (int k = 0; k < n; k++)
    {
        c[k].x = at[n][k][0] ? g : 0;
        c[k].y = at[n][k][1] ? g : 0;
        c[k].w = at[n][k][2] == 2 ? whole : t;
        c[k].h = at[n][k][3] == 2 ? whole : t;
    }
}

static bool art_take(void)
{
    size_t size;
    char *buf = plugin_get_buffer(&size);
    const int n = mix_count();
    const size_t need = n * (CELL_ROOM * sizeof(fb_data) + LP_COLLAGE) + 8;
    art.ok = buf && size >= need;
    if (!art.ok)
        return false;
    art.pixels = (fb_data *)ALIGN_UP((uintptr_t)buf, 4);
    art.state = (uint8_t (*)[LP_COLLAGE])(art.pixels + n * CELL_ROOM);
    memset(art.state, CELL_UNREAD, n * LP_COLLAGE);
    art.gen = plugin_buffer_gen();
    return true;
}

/* one cell of the page's mix or one near it read, the page's first: false
   if none is left to read */
static bool art_read_one(int page)
{
    if (plugin_buffer_gen() != art.gen && !art_take())
        return false;
    const int n = mix_count();
    for (int d = 0; d < 2 * n; d++)
    {
        const int row = page + (d & 1 ? -(d + 1) / 2 : d / 2);
        if (row < 0 || row >= n)
            continue;
        const struct mix *m = mix_at(row);
        struct cell c[LP_COLLAGE];
        cells_of(m->albums, c);
        fb_data *px = art.pixels + row * CELL_ROOM;
        for (int k = 0; k < m->albums; k++)
        {
            if (art.state[row][k] == CELL_UNREAD)
            {
                struct itunesdb_art a;
                const int32_t song = album_header_cover_song(m->album[k]);
                struct bitmap bm;
                memset(&bm, 0, sizeof(bm));
                bm.width = c[k].w;
                bm.height = c[k].h;
                bm.data = (unsigned char *)px;
                const int bytes = bm.width * bm.height * sizeof(fb_data);
                art.state[row][k] =
                    song >= 0 && album_header_find_art(song, &a) > 0
                    && itunesdb_load_small_art_filled(&a, &bm, sizeof(bm) + bytes) >= 0
                    && bm.width == c[k].w && bm.height == c[k].h
                    ? CELL_READ : CELL_NONE;
                return true;
            }
            px += c[k].w * c[k].h;
        }
    }
    return false;
}

static unsigned grey(int v)
{
    return LCD_RGBPACK(v, v, v);
}

static void text_centred(const char *s, int font, int foot, int room,
                         unsigned ink)
{
    char buf[128];
    const char *fitted = line_fit(s, font, room, buf, sizeof(buf));
    if (!fitted)
        return;
    int w, h;
    font_getstringsize((const unsigned char *)fitted, &w, &h, font);
    lcd_setfont(font);
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(ink);
    lcd_putsxy((LCD_WIDTH - w) / 2, foot + 1 - font_get(font)->ascent,
               (const unsigned char *)fitted);
    lcd_set_drawmode(DRMODE_SOLID);
}

static int font_of(enum ui_font role)
{
    const int font = font_find(ui_font_file(role));
    return font >= 0 ? font : screens[SCREEN_MAIN].getuifont();
}

static void page_draw(int page)
{
    const int n = mix_count();
    /* the ground */
    for (int y = 0; y < LCD_HEIGHT; y++)
    {
        int v = 0;
        if (y < PAGE_GROUND_ROWS)
        {
            const int i = y / 2;
            const int a = page_ground[i];
            const int b = i + 1 < (int)ARRAYLEN(page_ground) ? page_ground[i + 1] : 0;
            v = y & 1 ? (a + b + 1) / 2 : a;
        }
        lcd_set_foreground(grey(v));
        lcd_hline(0, LCD_WIDTH - 1, y);
    }
    classic7g_bar_glyphs();
    if (n <= 0)
        return;
    const struct mix *m = mix_at(page);
    if (audio_status() && page == playing_row())
    {
        lcd_set_foreground(LCD_WHITE);
        line_draw_speaker_at(PAGE_SPEAKER_X, PAGE_SPEAKER_Y);
    }
    char name[MAX_PATH], artists[2 * SM_ARTIST_ROOM + 32];
    text_centred(mix_name(page, name, sizeof(name)),
                 font_of(UI_FONT_HEADER_ARTIST), PAGE_NAME_FOOT,
                 PAGE_NAME_ROOM, LCD_WHITE);
    text_centred(mix_artists(page, artists, sizeof(artists)),
                 font_of(UI_FONT_HEADER_COUNTS), PAGE_ARTISTS_FOOT,
                 PAGE_ARTISTS_ROOM, grey(PAGE_ARTISTS_GREY));
    /* the mosaic: its frame, and each cell's cover read, a dark tile for
       one not read yet or without one */
    lcd_set_foreground(LCD_WHITE);
    lcd_fillrect(MOSAIC_X, MOSAIC_Y, MOSAIC_SIDE, MOSAIC_SIDE);
    const int x0 = MOSAIC_X + MOSAIC_FRAME, y0 = MOSAIC_Y + MOSAIC_FRAME;
    struct cell cell[LP_COLLAGE];
    cells_of(m->albums, cell);
    /* none from a buffer another user has had since (art_read_one() takes
       it again) */
    const fb_data *px = art.ok && art.gen == plugin_buffer_gen()
                        ? art.pixels + page * CELL_ROOM : NULL;
    lcd_set_foreground(grey(51));
    if (m->albums == 0)
        lcd_fillrect(x0, y0, MOSAIC_INSIDE, MOSAIC_INSIDE);
    for (int k = 0; k < m->albums; k++)
    {
        const struct cell *ck = &cell[k];
        if (px && art.state[page][k] == CELL_READ)
            lcd_bitmap(px, x0 + ck->x, y0 + ck->y, ck->w, ck->h);
        else
            lcd_fillrect(x0 + ck->x, y0 + ck->y, ck->w, ck->h);
        if (px)
            px += ck->w * ck->h;
    }
    /* the dots, a window of them round this one's if they're many */
    const int shown = MIN(n, PAGE_DOTS_MAX);
    const int first = MAX(0, MIN(page - shown / 2, n - shown));
    for (int i = 0; i < shown; i++)
    {
        const int cx10 = LCD_WIDTH * 10 / 2
                         + (2 * i - (shown - 1)) * PAGE_DOT_PITCH10 / 2;
        const int left = (cx10 - 10 * PAGE_DOT / 2 + 5) / 10;
        const int ink = first + i == page ? 255 : 89;
        for (int y = 0; y < PAGE_DOT; y++)
        {
            for (int x = 0; x < PAGE_DOT; x++)
            {
                const int v = ink * page_dot[y][x] / 255;
                if (!v)
                    continue;
                lcd_set_foreground(grey(v));
                lcd_drawpixel(left + x, PAGE_DOT_Y + y);
            }
        }
    }
}

/* the wheel's click only as it turns a page */
static bool page_click(int action, void *data)
{
    const int *page = data;
    switch (action)
    {
        case ACTION_STD_NEXT:
        case ACTION_STD_NEXTREPEAT:
            return *page < mix_count() - 1;
        case ACTION_STD_PREV:
        case ACTION_STD_PREVREPEAT:
            return *page > 0;
        default:
            return true;
    }
}

static int page_screen(int page)
{
    struct viewport vp;
    viewportmanager_theme_enable(SCREEN_MAIN, false, &vp);
    struct viewport *last = screens[SCREEN_MAIN].set_viewport(&vp);
    /* its covers read here, not by the reader's thread, as a plugin's */
    album_header_reader_wait();
    album_header_reader_hold();
    art_take();
    int ret = SM_STAY;
    bool redraw = true;
    int bar = classic5g_title_bar_state();
    while (ret == SM_STAY)
    {
        if (redraw || classic5g_title_bar_state() != bar)
        {
            bar = classic5g_title_bar_state();
            screens[SCREEN_MAIN].set_viewport(&vp);
            page_draw(page);
            lcd_update();
        }
        redraw = false;
        /* a cover at a time between the buttons, the page's first */
        const bool reading = art.ok && art_read_one(page);
        keyclick_set_callback(page_click, &page);
        int action = get_action(CONTEXT_TREE | ALLOW_SOFTLOCK,
                                reading ? 0 : HZ / 2);
        if (reading)
            redraw = true;
        if ((get_action_statuscode(NULL) & ACTION_REMOTE)
            && gui_list_skip_track(action))
            continue;
        switch (action)
        {
            case ACTION_STD_NEXT:
            case ACTION_STD_NEXTREPEAT:
                if (page < mix_count() - 1)
                {
                    page++;
                    redraw = true;
                }
                break;
            case ACTION_STD_PREV:
            case ACTION_STD_PREVREPEAT:
                if (page > 0)
                {
                    page--;
                    redraw = true;
                }
                break;
            case ACTION_STD_OK:
            case ACTION_LIST_PLAYPAUSE:
                if ((get_action_statuscode(NULL) & ACTION_REMOTE)
                    && action == ACTION_LIST_PLAYPAUSE)
                {
                    if (audio_status() & AUDIO_STATUS_PLAY)
                        wps_do_playpause(false);
                    break;
                }
                ret = choose(page);
                /* the art's room taken by the making: read again */
                if (ret == SM_STAY)
                    art_take();
                redraw = true;
                break;
            case ACTION_STD_CANCEL:
                ret = GO_TO_PREVIOUS;
                break;
            case ACTION_TREE_WPS:
                if (audio_status())
                    ret = GO_TO_WPS;
                break;
            case ACTION_TREE_STOP:
                if (now_playing_available())
                    ret = GO_TO_WPS;
                break;
            case ACTION_STD_MENU:
                ret = GO_TO_ROOT;
                break;
            case ACTION_REDRAW:
                redraw = true;
                break;
            default:
                if (default_event_handler(action) == SYS_USB_CONNECTED)
                    ret = GO_TO_ROOT;
                break;
        }
    }
    album_header_reader_release();
    screens[SCREEN_MAIN].set_viewport(last);
    viewportmanager_theme_undo(SCREEN_MAIN, false);
    last_row = page;
    return ret;
}
#endif /* SM_PAGE */

int smart_mix_screen(void)
{
    if (!tagcache_is_usable() || !tagtree_ready())
        return GO_TO_PREVIOUS;
    const bool was_wide = menu_wide();
    if (!was_wide)
        menu_set_wide(true);
    push_current_activity(ACTIVITY_DATABASEBROWSER);
    const bool waited = make_rows();
    int row = MIN(last_row, mix_count() - 1);
    if (open_at_playing)
    {
        const int playing = playing_row();
        if (playing >= 0)
            row = playing;
    }
    open_at_playing = false;
    row = MAX(row, 0);
    int ret;
#ifdef SM_PAGE
    if (global_settings.ui_theme == UI_THEME_CLASSIC_7G && mix_count() > 0)
        ret = page_screen(row);
    else
#endif
    {
        if (!waited && !transition_pending())
            transition_begin(TRANSITION_FORWARD);
        ret = list_screen(row);
    }
    pop_current_activity_without_refresh();
    if (!was_wide)
        menu_set_wide(false);
    return ret;
}
