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
#include "dir.h"
#include "pathfuncs.h"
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
#include "playlist_catalog.h"
#include "plugin.h"
#include "settings.h"
#include "tagcache.h"
#include "tagtree.h"
#include "transition.h"
#include "rbpaths.h"
#include "itunesdb.h"
#include "ipod_playlists.h"
#include "smart_playlists.h"
#include "library_playlists.h"
#include "list_covers.h"
#include "album_header.h"
#include "filetree.h"
#include "root_menu.h"
#include "timefuncs.h"
#include "gui/line.h"
#include "gui/ui_theme.h"
#include "gui/classic5g_power.h"
#include "gui/wps.h"
#include "smart_mix.h"
#include "song_mix.h"

/* The mixes: those of the iPod's own smart playlists and Finder's, in
   Playlists' order, of SM_LEAST_LIST songs or more, as many as SM_LISTS;
   then the library's SM_AUTOS largest genres and decades, of SM_LEAST_AUTO
   or more. What each row shows is kept in memory, made again only when
   the library, the playlists or their order changed; its songs are chosen
   again as it starts. */
#define SM_LISTS       32
#define SM_AUTOS       8
#define SM_LEAST_LIST  10
#define SM_LEAST_AUTO  50
/* smart playlists looked at, the first SM_LISTS of them by Playlists' order
   with songs enough shown */
#define SM_CANDIDATES  64
#define SM_ARTIST_ROOM 48
#define SM_NAME_ROOM   64
#define SM_NONE        0xffff
/* the artists' runs looked at for the collage, the largest first, and the
   albums of each tried for one with a cover */
#define SM_TOP         8
#define SM_ALBUM_TRIES 4

/* The plugin buffer as a making lays it out: a mix's songs, read as a
   playlist's index (8 bytes a song) and kept as their entries (4); the
   artists' and albums' keys; and the rest for the database's numbers
   (smart_playlists.c), which the playlist's file is written through after.
   The 13k library's largest mix, 6,038 songs, takes 48 KB of the first
   and 48 KB of the second; a library of 32,000 songs, the most a playlist
   has, 256 KB, 256 KB and 0.9 MB of the 2 MB. Nothing is taken from the
   heap, the core or buflib. */
#define SM_SONGS_ROOM  (256 * 1024)
#define SM_KEYS_ROOM   (512 * 1024)
#define SM_ENGINE_AT   (SM_SONGS_ROOM + SM_KEYS_ROOM)
#define SM_SONGS_MAX   (SM_SONGS_ROOM / (int)sizeof(struct lp_song))

/* and a song's (song_mix.c), of no row, its record's source its conditions */
enum { MIX_OWN, MIX_FINDER, MIX_FAMILY, MIX_GENRE, MIX_DECADE, MIX_SONG };

struct mix {
    uint8_t kind;
    uint8_t artists;        /* its artists, 3 for more than two */
    uint8_t albums;         /* of its collage */
    uint16_t value;         /* a family, a shown genre, a decade's first year */
    uint16_t source;        /* in the pool: a list's path, a genre's name */
    uint16_t artist[2];     /* in the pool: its two with the most songs */
    int songs;
    int album[LP_COLLAGE];  /* by their numbers in the table of years */
};

/* the smart playlists found, then those shown, the first SM_LISTS by
   Playlists' order */
static struct {
    struct mix mix[SM_CANDIDATES];
    int count;
    size_t used;
    char pool[8 * 1024];
} lists;
static struct {
    struct mix mix[SM_AUTOS];
    int count;
    size_t used;
    char pool[(SM_NAME_ROOM + 2 * SM_ARTIST_ROOM) * SM_AUTOS];
} autos;

/* What the lists were made for: the library, the playlists' indexes as
   written (smart_lists_generation()), their order and the catalogue's
   smart playlists by their paths; and what may make one of them work out
   its songs again (smart_prepare()) besides, its ratings, its plays and the
   day, without which a list's isn't worked out again as the screen opens */
struct lists_stamp {
    int commitid;
    unsigned lists;
    long ratings, plays;
    int day;
    bool sort;
    uint32_t walk;
};
static struct {
    bool made;
    struct lists_stamp seen;    /* as the lists were last looked at */
    struct lists_stamp made_at; /* as they were last made */
} lists_state;
/* the automatic ones by the library alone */
static struct {
    bool made;
    int commitid;
} autos_state;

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
    return lists.count + autos.count;
}

static const struct mix *mix_at(int row)
{
    return row < lists.count ? &lists.mix[row] : &autos.mix[row - lists.count];
}

static const char *mix_pool(int row)
{
    return row < lists.count ? lists.pool : autos.pool;
}

static const char *mix_source(int row)
{
    return pool_str(mix_pool(row), mix_at(row)->source);
}

/* its name: a playlist's as Playlists shows it, or a genre's or a
   decade's */
static const char *mix_name(int row, char *buf, size_t size)
{
    const struct mix *m = mix_at(row);
    const char *source = mix_source(row);
    switch (m->kind)
    {
        case MIX_DECADE:
            snprintf(buf, size, str(LANG_MIX_OF_DECADE), (int)m->value);
            return buf;
        case MIX_FAMILY:
        case MIX_GENRE:
            snprintf(buf, size, str(LANG_MIX_OF_GENRE), source);
            return buf;
        default:
        {
            const char *base = strrchr(source, '/');
            strmemccpy(buf, base ? base + 1 : source, size);
            char *ext = strrchr(buf, '.');
            if (ext && ext != buf)
                *ext = '\0';
            return buf;
        }
    }
}

/* "Artist & Artist", "Artist, Artist & others", or the one */
static const char *mix_artists(int row, char *buf, size_t size)
{
    const struct mix *m = mix_at(row);
    const char *pool = mix_pool(row);
    const char *a = pool_str(pool, m->artist[0]);
    const char *b = pool_str(pool, m->artist[1]);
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
    char source[MAX_PATH];  /* a list's path, a genre's name */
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

bool smart_mix_playing_listed(void)
{
    return smart_mix_playing() && record.r.kind != MIX_SONG;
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

/* the row of the mix playing, -1 for none */
static int playing_row(void)
{
    if (!smart_mix_playing())
        return -1;
    for (int row = 0; row < mix_count(); row++)
    {
        const struct mix *m = mix_at(row);
        if (m->kind != record.r.kind)
            continue;
        if (m->kind == MIX_OWN || m->kind == MIX_FINDER
            ? lp_same_file(mix_source(row), record.r.source)
            : m->value == record.r.value)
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

/* today, for the lists by the date added */
static int day_now(void)
{
#if CONFIG_RTC
    const struct tm *tm = get_time();
    if (valid_time(tm))
        return tm->tm_year * 400 + tm->tm_yday;
#endif
    return -1;
}

/* Each of the catalogue's smart playlists, Finder's and the iPod's own, as
   Playlists has them (filetree.c), to each(); the hash of their paths */
static uint32_t walk_dir(char *path, size_t len, size_t size, int depth,
                         void (*each)(const char *path, bool own, void *data),
                         void *data)
{
    uint32_t hash = 0;
    DIR *dir = opendir(path);
    if (!dir)
        return 0;
    struct dirent *e;
    while ((e = readdir(dir)))
    {
        const struct dirinfo info = dir_get_info(dir, e);
        if (e->d_name[0] == '.' || (info.attribute & ATTR_HIDDEN)
            || is_macos_name(e->d_name))
            continue;
        if (len + 1 + strlen(e->d_name) + 1 > size)
            continue;
        path[len] = '/';
        strcpy(path + len + 1, e->d_name);
        const size_t sub = len + 1 + strlen(e->d_name);
        if (info.attribute & ATTR_DIRECTORY)
        {
            if (depth > 0)
                hash += walk_dir(path, sub, size, depth - 1, each, data);
        }
        else
        {
            const char *ext = strrchr(e->d_name, '.');
            const bool finder = ip_is_smart(path);
            if (ext && (!strcasecmp(ext, ".m3u8") || !strcasecmp(ext, ".m3u"))
                && (finder || smart_own_listed(path)))
            {
                /* the order of the walk aside */
                hash += crc_32(path, sub, 0xffffffff) | 1;
                if (each)
                    each(path, !finder, data);
            }
        }
        path[len] = '\0';
    }
    closedir(dir);
    return hash;
}

static uint32_t walk(void (*each)(const char *path, bool own, void *data),
                     void *data)
{
    char path[MAX_PATH];
    if (!catalog_directory_name(path, sizeof(path)))
        return 0;
    size_t len = strlen(path);
    while (len > 1 && path[len - 1] == '/')
        path[--len] = '\0';
    return walk_dir(path, len, sizeof(path), 3, each, data);
}

static void prepare_each(const char *path, bool own, void *data)
{
    (void)own;
    int *done = data;
    smart_prepare(path, false);
    smart_making_at(MIN(++*done * 4, 99));
}

static void collect_each(const char *path, bool own, void *data)
{
    (void)data;
    if (lists.count >= SM_CANDIDATES)
        return;
    struct mix *m = &lists.mix[lists.count];
    memset(m, 0, sizeof(*m));
    m->kind = own ? MIX_OWN : MIX_FINDER;
    m->source = pool_put(lists.pool, sizeof(lists.pool), &lists.used, path);
    m->artist[0] = m->artist[1] = SM_NONE;
    if (m->source != SM_NONE)
        lists.count++;
}

/* Playlists' order of two paths of the catalogue: the iPod's own first,
   then Finder's; at the first name they differ by, a playlist before a
   folder, as smart ones are listed first, else by Sort By's rules */
static int cmp_list(const void *a, const void *b)
{
    const struct mix *x = a, *y = b;
    if (x->kind != y->kind)
        return x->kind - y->kind;
    const char *p = lists.pool + x->source, *q = lists.pool + y->source;
    while (true)
    {
        const char *pe = strchr(p, '/'), *qe = strchr(q, '/');
        const size_t pl = pe ? (size_t)(pe - p) : strlen(p);
        const size_t ql = qe ? (size_t)(qe - q) : strlen(q);
        if (pl == ql && !strncmp(p, q, pl))
        {
            if (!pe || !qe)
                return (pe != NULL) - (qe != NULL);
            p = pe + 1;
            q = qe + 1;
            continue;
        }
        /* a playlist here, a folder there */
        if (!pe != !qe)
            return pe ? 1 : -1;
        char pn[MAX_PATH], qn[MAX_PATH];
        strmemccpy(pn, p, MIN(pl + 1, sizeof(pn)));
        strmemccpy(qn, q, MIN(ql + 1, sizeof(qn)));
        return ft_catalogue_compare(pn, qn, !pe);
    }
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

/* a list's songs, as its index has them now, into the buffer's first part
   as their entries: how many, -1 if it can't be read */
static int list_songs(const char *file, char *buf)
{
    struct lp_song *read_songs = (struct lp_song *)buf;
    const int n = lp_index_read(file, read_songs, SM_SONGS_MAX, NULL);
    uint32_t *songs = (uint32_t *)buf;
    for (int i = 0; i < n; i++)
        songs[i] = read_songs[i].idx;
    return n;
}

static bool lists_stamp_equal(const struct lists_stamp *a,
                              const struct lists_stamp *b, bool all)
{
    return a->commitid == b->commitid && a->lists == b->lists
           && a->sort == b->sort && a->walk == b->walk
           && (!all || (a->ratings == b->ratings && a->plays == b->plays
                        && a->day == b->day));
}

static void lists_stamp_now(struct lists_stamp *s, uint32_t walk_hash)
{
    s->commitid = tagcache_get_commitid();
    s->lists = smart_lists_generation();
    s->ratings = tagcache_runtime_generation(true);
    s->plays = tagcache_runtime_generation(false);
    s->day = day_now();
    s->sort = global_settings.playlists_sort;
    s->walk = walk_hash;
}

/* The lists' part: each smart playlist worked out, if it may have changed
   since, and the rows made again if any did */
static void make_lists(char *buf, size_t size)
{
    struct lists_stamp now;
    lists_stamp_now(&now, walk(NULL, NULL));
    if (lists_state.made && lists_stamp_equal(&now, &lists_state.seen, true))
        return;
    smart_making_span(0, 40);
    int done = 0;
    walk(prepare_each, &done);
    /* the prepares' writes counted in */
    lists_stamp_now(&now, now.walk);
    lists_state.seen = now;
    if (lists_state.made && lists_stamp_equal(&now, &lists_state.made_at, false))
        return;
    lists_state.made_at = now;
    lists_state.made = true;
    lists.count = 0;
    lists.used = 0;
    walk(collect_each, NULL);
    qsort(lists.mix, lists.count, sizeof(lists.mix[0]), cmp_list);
    smart_making_span(40, 60);
    uint64_t *keys = (uint64_t *)(buf + SM_SONGS_ROOM);
    const int keys_max = MIN(size - SM_SONGS_ROOM, SM_KEYS_ROOM) / sizeof(*keys);
    int kept = 0;
    for (int i = 0; i < lists.count; i++)
    {
        smart_making_at(i * 100 / lists.count);
        struct mix m = lists.mix[i];
        const int n = list_songs(lists.pool + m.source, buf);
        if (n < SM_LEAST_LIST)
            continue;
        m.songs = n;
        describe(&m, lists.pool, sizeof(lists.pool), &lists.used,
                 (const uint32_t *)buf, n, keys, keys_max);
        lists.mix[kept++] = m;
        if (kept >= SM_LISTS)
            break;
    }
    lists.count = kept;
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

static int kind_of_pick(int by)
{
    return by == SMART_BY_FAMILY ? MIX_FAMILY
           : by == SMART_BY_GENRE ? MIX_GENRE : MIX_DECADE;
}

/* The automatic ones' part, by the library alone: the largest genres and
   decades, genres first, the largest first, then decades, the earliest
   first */
static void make_autos(char *buf, size_t size)
{
    const int commitid = tagcache_get_commitid();
    if (autos_state.made && autos_state.commitid == commitid)
        return;
    smart_making_span(60, 100);
    /* none of another library's, if they can't be counted now */
    autos.count = 0;
    autos.used = 0;
    picks.count = 0;
    char *engine = buf + SM_ENGINE_AT;
    const size_t engine_size = size - SM_ENGINE_AT;
    if (!smart_library_counts(engine, engine_size, SM_LEAST_AUTO, auto_each,
                              &picks))
        return;
    autos_state.made = true;
    autos_state.commitid = commitid;
    /* a stable order: the picks' own, by size, kept for those alike */
    for (int i = 1; i < picks.count; i++)
    {
        for (int j = i; j > 0 && cmp_pick(&picks.pick[j - 1], &picks.pick[j]) > 0; j--)
        {
            struct auto_pick t = picks.pick[j];
            picks.pick[j] = picks.pick[j - 1];
            picks.pick[j - 1] = t;
        }
    }
    uint32_t *songs = (uint32_t *)buf;
    uint64_t *keys = (uint64_t *)(buf + SM_SONGS_ROOM);
    for (int i = 0; i < picks.count; i++)
    {
        const struct auto_pick *p = &picks.pick[i];
        struct mix m;
        memset(&m, 0, sizeof(m));
        m.kind = kind_of_pick(p->by);
        m.value = p->value;
        m.source = pool_put(autos.pool, sizeof(autos.pool), &autos.used,
                            p->name);
        if (m.source == SM_NONE)
            continue;
        char line[2 * SM_NAME_ROOM + 16];
        auto_line(m.kind, m.value, p->name, line, sizeof(line));
        const int n = smart_choose_songs(line, engine, engine_size, songs,
                                         SM_SONGS_ROOM / sizeof(*songs));
        if (n < SM_LEAST_AUTO)
            continue;
        m.songs = n;
        describe(&m, autos.pool, sizeof(autos.pool), &autos.used, songs,
                 MIN(n, (int)(SM_SONGS_ROOM / sizeof(*songs))), keys,
                 SM_KEYS_ROOM / sizeof(*keys));
        autos.mix[autos.count++] = m;
        smart_making_at((i + 1) * 100 / picks.count);
    }
}

/* the rows as the library and the playlists are now, Making Mix shown if
   that takes long: true if it was */
static bool make_rows(void)
{
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf || size <= SM_ENGINE_AT)
        return false;
    smart_making_begin();
    make_lists(buf, size);
    make_autos(buf, size);
    return smart_making_end();
}

/* a mix's songs, as it is now, into the buffer's first part: how many */
static int mix_songs(int kind, unsigned value, const char *source, char *buf,
                     size_t size)
{
    if (kind == MIX_OWN || kind == MIX_FINDER)
    {
        smart_prepare(source, false);
        return list_songs(source, buf);
    }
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
    const int n = MIN(mix_songs(m.kind, m.value, source, buf, size),
                      SM_SONGS_MAX);
    smart_making_span(50, 100);
    int played = PLAY_MIX_NO_SONGS;
    if (n > 0)
    {
        record_drop_unless_playing();
        played = tagtree_play_mix((const uint32_t *)buf, n, SM_SONGS_ROOM,
                                  making_progress);
    }
    if (played == PLAY_MIX_OK)
    {
        playlist_mark_mix(true);
        playlist_shuffle_mix(current_tick, -1);
        record_write(&m, source);
        playlist_start(0, 0, 0);
    }
    smart_making_end();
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
    const int n = MIN(mix_songs(m.kind, m.value, source, buf, size),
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
    smart_making_end();
}

/** After an Album's mix **/

/* the library's automatic ones, as song_mix_counts() finds them, for the
   library they were counted for */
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
    char source[MAX_PATH];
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

static void draw_each(const char *path, bool own, void *data)
{
    if (smart_known_songs(path) >= SM_LEAST_LIST)
        draw_take(data, own ? MIX_OWN : MIX_FINDER, 0, path);
}

bool smart_mix_random(void)
{
    if (!tagcache_finds_entries())
        return false;
    const int commitid = tagcache_get_commitid();
    if (!drawn_autos.made || drawn_autos.commitid != commitid)
    {
        drawn_autos.p.count = 0;
        drawn_autos.commitid = commitid;
        drawn_autos.made = song_mix_counts(SM_LEAST_AUTO, auto_each,
                                           &drawn_autos.p);
    }
    static struct draw d;
    d.seen = 0;
    srand(prng_newseed());
    walk(draw_each, &d);
    for (int i = 0; drawn_autos.made && i < drawn_autos.p.count; i++)
    {
        const struct auto_pick *p = &drawn_autos.p.pick[i];
        draw_take(&d, kind_of_pick(p->by), p->value, p->name);
    }
    if (d.seen == 0)
        return false;
    int first;
    if (d.kind == MIX_OWN || d.kind == MIX_FINDER)
        first = song_mix_of(NULL, d.source);
    else
    {
        char line[2 * SM_NAME_ROOM + 16];
        auto_line(d.kind, d.value, d.source, line, sizeof(line));
        first = song_mix_of(line, NULL);
    }
    if (first < 0)
        return false;
    struct mix m;
    memset(&m, 0, sizeof(m));
    m.kind = d.kind;
    m.value = d.value;
    record_write(&m, d.source);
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

/* the row's mix: to Now Playing if it's the one playing, else started */
/* a screen's loop's "none yet": some GO_TO_ values are negative */
#define SM_STAY (GO_TO_PREVIOUS_MUSIC - 100)

static int choose(int row)
{
    if (audio_status() && row == playing_row())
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
