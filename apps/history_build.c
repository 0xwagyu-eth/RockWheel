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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "crc32.h"
#include "settings.h"
#include "audio.h"
#include "playback.h"
#include "metadata.h"
#include "metadata_parsers.h"
#include "tagcache.h"
#include "itunesdb.h"
#include "health_log.h"
#include "listening_history.h"
#include "history_build.h"
#include "history_cache.h"
#include "history_int.h"

#ifdef HAVE_LISTENING_HISTORY

/* The build's memory, the database's own (allocate_tempbuf()): taken from
   the bottom up, given back to a mark */
static uint8_t *arena;
static size_t arena_size, arena_used, arena_top, arena_peak;
bool hb_short;

static void arena_init(void *buf, size_t size)
{
    uintptr_t a = ((uintptr_t)buf + 7) & ~(uintptr_t)7;
    arena = (uint8_t *)a;
    arena_size = size > a - (uintptr_t)buf
                 ? (size - (a - (uintptr_t)buf)) & ~(size_t)7 : 0;
    arena_used = arena_peak = 0;
    arena_top = arena_size;
    hb_short = false;
}

static void arena_peak_note(void)
{
    const size_t used = arena_used + (arena_size - arena_top);
    if (used > arena_peak)
        arena_peak = used;
}

void *hb_take(size_t size)
{
    size = (size + 7) & ~(size_t)7;
    if (size > arena_top - arena_used)
    {
        hb_short = true;
        return NULL;
    }
    void *p = arena + arena_used;
    arena_used += size;
    arena_peak_note();
    return p;
}

size_t hb_mark(void)
{
    return arena_used;
}

void hb_release(size_t mark)
{
    arena_used = mark;
}

void *hb_take_top(size_t size)
{
    size = (size + 7) & ~(size_t)7;
    if (size > arena_top - arena_used)
    {
        hb_short = true;
        return NULL;
    }
    arena_top -= size;
    arena_peak_note();
    return arena + arena_top;
}

size_t hb_top_mark(void)
{
    return arena_top;
}

void hb_top_release(size_t mark)
{
    arena_top = mark;
}

uint32_t hb_crc32(uint32_t crc, uint32_t v)
{
    uint8_t b[4];
    hb_put32(b, v);
    return crc_32(b, 4, crc);
}

/* The database's commit id, which a deleted database begins again, and the
   sizes of its strings' files */
static uint32_t db_stamp(int32_t commitid, size_t strings)
{
    return hb_crc32(hb_crc32(0xffffffff, commitid), strings);
}

uint32_t hb_key(const char *s)
{
    uint32_t h = 2166136261u;
    bool space = false, any = false;
    for (; *s; s++)
    {
        unsigned char c = *s;
        if (c == ' ' || c == '\t')
        {
            space = any;
            continue;
        }
        if (space)
            h = (h ^ ' ') * 16777619u;
        space = false;
        any = true;
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        h = (h ^ c) * 16777619u;
    }
    return h;
}

/* Dates: days from 2000-01-01, a Saturday */
static bool leap(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

uint32_t hb_days_before_year(int year)
{
    const int y = year - 2000;
    return y * 365 + (y + 3) / 4 - (y + 99) / 100 + (y + 399) / 400;
}

void hb_date(uint32_t t, struct hb_date *d)
{
    static const uint16_t before[13] = {
        0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365
    };
    uint32_t days = t / 86400;
    d->hour = t % 86400 / 3600;
    d->wday = (days + 6) % 7;
    int y = 2000 + days / 366;
    while (hb_days_before_year(y + 1) <= days)
        y++;
    d->year = y;
    d->yday = days - hb_days_before_year(y);
    int m = 0;
    const int l = leap(y) ? 1 : 0;
    while (m < 11 && d->yday >= before[m + 1] + (m + 1 >= 2 ? l : 0))
        m++;
    d->month = m;
    d->day = d->yday - before[m] - (m >= 2 ? l : 0) + 1;
}

int hb_year_of(uint32_t t)
{
    struct hb_date d;
    hb_date(t, &d);
    return d.year;
}

void hb_head(uint8_t *data, size_t size, uint32_t magic, uint16_t version,
             uint16_t head, uint32_t count)
{
    hb_put32(data, magic);
    hb_put16(data + 4, version);
    hb_put16(data + 6, head);
    hb_put32(data + 8, count);
    hb_put32(data + 12, crc_32(data + 16, size - 16, 0xffffffff));
}

/* A file written whole: under "<name>.new", then put in the old one's
   place. A source's .new that couldn't take the place is left, for
   recover() to put there at the next build. */
static bool write_parts(const char *name, const void *const *parts,
                        const size_t *sizes, int n, bool source)
{
    char tmp[MAX_PATH];
    snprintf(tmp, sizeof(tmp), "%s.new", name);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return false;
    bool ok = true;
    for (int i = 0; i < n && ok; i++)
        ok = !sizes[i] || write(fd, parts[i], sizes[i]) == (ssize_t)sizes[i];
    if (close(fd) < 0)
        ok = false;
    if (!ok)
    {
        remove(tmp);
        return false;
    }
    remove(name);
    if (rename(tmp, name) < 0)
    {
        if (!source)
            remove(tmp);
        return false;
    }
    return true;
}

bool hb_write_file(const char *name, const void *data, size_t size)
{
    return write_parts(name, &data, &size, 1, false);
}

/* A file's size and the crc of all of it, read through buf */
static bool file_crc(const char *name, uint32_t *size, uint32_t *crc,
                     void *buf, size_t bufsize)
{
    *size = 0;
    *crc = 0;
    int fd = open(name, O_RDONLY);
    if (fd < 0)
        return false;
    uint32_t c = 0xffffffff, n = 0;
    ssize_t got;
    while ((got = read(fd, buf, bufsize)) > 0)
    {
        c = crc_32(buf, got, c);
        n += got;
    }
    close(fd);
    if (got < 0)
        return false;
    *size = n;
    *crc = c;
    return true;
}

/* A whole file into the build's memory: its size, or -1 */
static ssize_t load_file(const char *name, uint8_t **data, size_t extra)
{
    *data = NULL;
    int fd = open(name, O_RDONLY);
    if (fd < 0)
        return -1;
    const off_t size = ffilesize(fd);
    uint8_t *p = size >= 0 ? hb_take(size + extra + 1) : NULL;
    if (!p || read(fd, p, size) != size)
    {
        close(fd);
        return -1;
    }
    close(fd);
    *data = p;
    return size;
}

/* A cache's head and crc, of size bytes loaded whole */
static bool cache_valid(const uint8_t *data, ssize_t size, uint32_t magic,
                        uint16_t version, uint16_t head)
{
    return data && size >= head && hb_le32(data) == magic
           && hb_le16(data + 4) == version && hb_le16(data + 6) == head
           && hb_le32(data + 12) == crc_32(data + 16, size - 16, 0xffffffff);
}

/* What a build, or a phase, does with the files: a ".new" left by one cut
   short put in its file's place if that is a source's and whole, else
   removed */
static void recover(void)
{
    static const char *const sources[] = { "songs.dat", "counts.dat" };
    char path[MAX_PATH], name[MAX_PATH];
    DIR *dir = opendir(HISTORY_DIR);
    if (!dir)
        return;
    struct dirent *e;
    char found[8][32];
    int n = 0;
    while ((e = readdir(dir)) && n < 8)
    {
        const size_t len = strlen(e->d_name);
        if (len > 4 && len < sizeof(found[0])
            && !strcmp(e->d_name + len - 4, ".new"))
            strcpy(found[n++], e->d_name);
    }
    closedir(dir);
    for (int i = 0; i < n; i++)
    {
        memcpy(path, HISTORY_DIR "/", sizeof(HISTORY_DIR));
        strcpy(path + sizeof(HISTORY_DIR), found[i]);
        bool keep = false;
        for (size_t s = 0; s < ARRAYLEN(sources); s++)
        {
            snprintf(name, sizeof(name), "%s.new", sources[s]);
            if (strcmp(found[i], name))
                continue;
            snprintf(name, sizeof(name), HISTORY_DIR "/%s", sources[s]);
            if (file_exists(name))
                break;
            const size_t mark = hb_mark();
            uint8_t *data;
            const ssize_t size = load_file(path, &data, 0);
            keep = size >= 32 && hb_le16(data + 6) >= 16
                   && hb_le32(data + 12)
                      == crc_32(data + 16, size - 16, 0xffffffff);
            hb_release(mark);
            if (keep)
                rename(path, name);
            break;
        }
        if (!keep)
            remove(path);
    }
}

/* u64 keys (0 none) to u32 values, open addressing */
struct map
{
    uint64_t *keys;
    uint32_t *vals;
    uint32_t mask, used;
};

static uint32_t map_slot(const struct map *m, uint64_t key)
{
    uint32_t h = (uint32_t)(key ^ (key >> 32)) * 0x9e3779b1u;
    h ^= h >> 15;
    return h & m->mask;
}

static bool map_init(struct map *m, uint32_t want)
{
    uint32_t size = 64;
    while (size / 10 * 7 < want + 1)
        size <<= 1;
    m->keys = hb_take(size * sizeof(uint64_t));
    m->vals = hb_take(size * sizeof(uint32_t));
    if (!m->keys || !m->vals)
        return false;
    memset(m->keys, 0, size * sizeof(uint64_t));
    m->mask = size - 1;
    m->used = 0;
    return true;
}

static uint32_t map_get(const struct map *m, uint64_t key)
{
    if (!key || !m->keys)
        return HB_NO_SONG;
    for (uint32_t i = map_slot(m, key);; i = (i + 1) & m->mask)
    {
        if (m->keys[i] == key)
            return m->vals[i];
        if (!m->keys[i])
            return HB_NO_SONG;
    }
}

/* put: false if short of memory. A key there already keeps its value
   unless replace. */
static bool map_put(struct map *m, uint64_t key, uint32_t val, bool replace)
{
    if (!key)
        return true;
    if ((m->used + 1) > (m->mask + 1) / 10 * 7)
    {
        struct map bigger;
        if (!map_init(&bigger, (m->mask + 1) / 10 * 14))
            return false;
        for (uint32_t i = 0; i <= m->mask; i++)
            if (m->keys[i])
                map_put(&bigger, m->keys[i], m->vals[i], true);
        *m = bigger;
    }
    uint32_t i = map_slot(m, key);
    for (; m->keys[i]; i = (i + 1) & m->mask)
    {
        if (m->keys[i] == key)
        {
            if (replace)
                m->vals[i] = val;
            return true;
        }
    }
    m->keys[i] = key;
    m->vals[i] = val;
    m->used++;
    return true;
}

/* The build's state */
static struct
{
    struct hb_songs songs;
    uint32_t cap;                /* songs room */
    uint32_t names_cap;          /* pool room */
    uint32_t names_on_disk;      /* of the pool, in songs-names.dat */
    uint32_t counter;            /* songs.dat's changes */
    bool songs_changed;
    uint64_t *path_hash;         /* each song's path's, 0 none */
    uint32_t *genre_crc;
    uint8_t *seen;               /* by the database's pass */
    uint8_t *read_tags;          /* its tags to read, every genre */
    struct { uint64_t hash; uint32_t index; } *aliases;
    uint32_t n_aliases, cap_aliases;
    struct map by_id, by_hash;
    /* strings of the pool, by their hash */
    uint32_t *strtab;
    uint32_t strtab_mask, strtab_used;
    /* the keys the plays have: counted plays and song of each */
    struct map key_map;
    uint64_t *key;
    uint32_t *key_counted, *key_song;
    uint32_t n_keys;
    /* the plays files, whole; HB_YEARS_MAX each, by plays_load() */
    uint8_t **plays;
    uint32_t *plays_size, *plays_crc;
    int first_year, last_year;
    uint32_t plays_bytes;
    /* itunesdb_ids.dat, by hash */
    struct map ids;
    uint32_t ids_size, ids_crc;
    /* macplays.dat, firstseen.dat */
    uint8_t *mac, *first;
    uint32_t mac_rows, first_rows, mac_size, first_size, mac_crc, first_crc;
    struct map first_ids, mac_ids;
    /* songs firstseen.dat doesn't have yet */
    struct cand { uint64_t id, hash; uint32_t count, added, last; } *cand;
    uint32_t n_cand, cap_cand;
    /* the database's */
    long entries;
    int32_t commitid;
    size_t db_strings;            /* the bytes of its strings' files */
    bool phase_a;
    bool (*stop)(void);
    char *bufs;
    uint32_t now;
    int now_year;
} hb;

static bool stopped(void)
{
    return hb.stop && hb.stop();
}

/* songs-names.dat's pool: each string once */
static uint32_t str_hash(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

static bool strtab_init(uint32_t more)
{
    /* the pool's strings, six new ones a song and its genres read */
    uint32_t want = more * 7 + 64;
    for (uint32_t off = 1; off < hb.songs.pool_used; want++)
        off += strlen(hb.songs.pool + off) + 1;
    uint32_t size = 1024;
    while (size / 10 * 7 < want + 8)
        size <<= 1;
    uint32_t *t = hb_take(size * sizeof(uint32_t));
    if (!t)
        return false;
    memset(t, 0, size * sizeof(uint32_t));
    hb.strtab = t;
    hb.strtab_mask = size - 1;
    hb.strtab_used = 0;
    for (uint32_t off = 1; off < hb.songs.pool_used;)
    {
        const char *s = hb.songs.pool + off;
        const size_t len = strlen(s);
        uint32_t i = str_hash(s) & hb.strtab_mask;
        while (hb.strtab[i] && strcmp(hb.songs.pool + hb.strtab[i], s))
            i = (i + 1) & hb.strtab_mask;
        if (!hb.strtab[i])
        {
            hb.strtab[i] = off;
            hb.strtab_used++;
        }
        off += len + 1;
        if (hb.strtab_used * 10 > hb.strtab_mask * 7)
            return false;
    }
    return true;
}

/* the offset of s in the pool, added if new; 0 for "" or no room */
static uint32_t intern(const char *s)
{
    if (!s || !*s)
        return 0;
    uint32_t i = str_hash(s) & hb.strtab_mask;
    while (hb.strtab[i])
    {
        if (!strcmp(hb.songs.pool + hb.strtab[i], s))
            return hb.strtab[i];
        i = (i + 1) & hb.strtab_mask;
    }
    const size_t len = strlen(s) + 1;
    if ((hb.strtab_used + 1) * 10 > hb.strtab_mask * 7
        || hb.songs.pool_used + len > hb.names_cap)
    {
        hb_short = true;
        return 0;
    }
    const uint32_t off = hb.songs.pool_used;
    memcpy((char *)hb.songs.pool + off, s, len);
    hb.songs.pool_used += len;
    hb.strtab[i] = off;
    hb.strtab_used++;
    return off;
}

static uint8_t *song_w(uint32_t i)
{
    return hb.songs.entries + (size_t)i * HISTORY_SONG_SIZE;
}

static void song_index_add(uint32_t s)
{
    const uint8_t *e = hb_song(&hb.songs, s);
    const uint64_t id = hb_le64(e + HB_S_ID);
    map_put(&hb.by_id, id, s, false);
    if (!(hb_le16(e + HB_S_FLAGS) & HISTORY_SONG_FINDER))
        map_put(&hb.by_hash, id, s, false);
    if (hb.path_hash[s])
        map_put(&hb.by_hash, hb.path_hash[s], s, false);
}

/* a path's hash that names song s from now on: one that names nothing yet,
   or the path s is leaving, unless that is the id it is named by anyway */
static void alias_add(uint64_t hash, uint32_t s)
{
    if (!hash || hb.n_aliases >= hb.cap_aliases)
        return;
    const uint32_t was = map_get(&hb.by_hash, hash);
    const uint8_t *e = hb_song(&hb.songs, s);
    if (was != HB_NO_SONG
        && (was != s || hb.path_hash[s] != hash
            || (!(hb_le16(e + HB_S_FLAGS) & HISTORY_SONG_FINDER)
                && hb_le64(e + HB_S_ID) == hash)))
        return;
    hb.aliases[hb.n_aliases].hash = hash;
    hb.aliases[hb.n_aliases].index = s;
    hb.n_aliases++;
    map_put(&hb.by_hash, hash, s, false);
    hb.songs_changed = true;
}

/* songs.dat and songs-names.dat into memory, room for more songs and
   names; false if short of memory. A songs.dat that isn't whole is
   begun again (health.log says so), as nothing else can be made of it. */
static bool songs_load(uint32_t more_songs, uint32_t more_names)
{
    uint8_t head[32];
    uint32_t count = 0, aliases = 0, names_used = 1;
    hb.counter = 0;
    hb.songs.created = 0;
    hb.songs.crc = 0;
    int fd = open(HISTORY_SONGS_FILE, O_RDONLY);
    bool have = false;
    if (fd >= 0)
    {
        const off_t size = ffilesize(fd);
        have = read(fd, head, 32) == 32
               && hb_le32(head) == HISTORY_MAGIC('R','W','S','G')
               && hb_le16(head + 4) == 1 && hb_le16(head + 6) == 32;
        count = have ? hb_le32(head + 8) : 0;
        aliases = have ? hb_le32(head + 24) : 0;
        have = have && (uint64_t)size == 32 + (uint64_t)count
                                             * (HISTORY_SONG_SIZE + 4)
                                        + (uint64_t)aliases * 16;
        if (!have)
        {
            close(fd);
            fd = -1;
            count = aliases = 0;
        }
    }
    hb.cap = count + more_songs + 16;
    hb.cap_aliases = aliases + hb.cap;
    hb.songs.entries = hb_take((size_t)hb.cap * HISTORY_SONG_SIZE);
    hb.path_hash = hb_take(hb.cap * sizeof(uint64_t));
    hb.genre_crc = hb_take(hb.cap * sizeof(uint32_t));
    hb.seen = hb_take(hb.cap);
    hb.read_tags = hb_take(hb.cap);
    hb.aliases = hb_take(hb.cap_aliases * sizeof(*hb.aliases));
    if (!hb.songs.entries || !hb.path_hash || !hb.genre_crc || !hb.seen
        || !hb.read_tags || !hb.aliases)
    {
        if (fd >= 0)
            close(fd);
        return false;
    }
    if (fd >= 0)
    {
        /* the rest through the end of the memory, then into place */
        const size_t rest = (size_t)aliases * 16 + (size_t)count * 4;
        const size_t mark = hb_mark();
        uint8_t *tail = hb_take(rest + 1);
        const size_t entries = (size_t)count * HISTORY_SONG_SIZE;
        have = tail && read(fd, hb.songs.entries, entries) == (ssize_t)entries
               && read(fd, tail, rest) == (ssize_t)rest;
        close(fd);
        if (!tail)
            return false;
        uint32_t crc = crc_32(head + 16, 16, 0xffffffff);
        crc = crc_32(hb.songs.entries, entries, crc);
        crc = crc_32(tail, rest, crc);
        have = have && crc == hb_le32(head + 12);
        if (have)
        {
            names_used = hb_le32(head + 16);
            hb.counter = hb_le32(head + 20);
            hb.songs.created = hb_le32(head + 28);
            hb.songs.crc = crc;
            for (uint32_t i = 0; i < aliases; i++)
            {
                hb.aliases[i].hash = hb_le64(tail + i * 16);
                hb.aliases[i].index = hb_le32(tail + i * 16 + 8);
            }
            const uint8_t *g = tail + (size_t)aliases * 16;
            for (uint32_t i = 0; i < count; i++)
                hb.genre_crc[i] = hb_le32(g + i * 4);
        }
        hb_release(mark);
    }
    if (fd >= 0 && !have)
    {
        health_note("history: songs.dat damaged, begun again");
        count = aliases = 0;
    }
    hb.songs.count = count;
    hb.n_aliases = aliases;
    memset(hb.seen, 0, hb.cap);
    memset(hb.read_tags, 0, hb.cap);

    /* the names: as far as songs.dat names them */
    hb.names_cap = names_used + more_names + 1;
    uint8_t *names = hb_take(hb.names_cap);
    if (!names)
        return false;
    bool named = !count;
    fd = open(HISTORY_NAMES_FILE, O_RDONLY);
    if (fd >= 0)
    {
        uint8_t nh[16];
        named = ffilesize(fd) >= 16 + (off_t)names_used
                && read(fd, nh, 16) == 16
                && hb_le32(nh) == HISTORY_MAGIC('R','W','S','N')
                && names_used >= 1
                && read(fd, names, names_used) == (ssize_t)names_used
                && !names[0] && !names[names_used - 1];
        close(fd);
    }
    if (!named)
    {
        /* songs that can't be named: begun again */
        health_note("history: songs-names.dat damaged, songs begun again");
        hb.songs.count = count = 0;
        hb.n_aliases = 0;
        hb.songs.crc = 0;
    }
    if (!count)
    {
        names_used = 1;
        names[0] = 0;
    }
    hb.songs.pool = (const char *)names;
    hb.songs.pool_used = names_used;
    hb.names_on_disk = names_used;
    if (!hb.songs.created)
        hb.songs.created = hb.now ? hb.now : 1;
    hb.songs_changed = false;

    /* the index by id and by path */
    if (!map_init(&hb.by_id, hb.cap) || !map_init(&hb.by_hash, hb.cap_aliases))
        return false;
    for (uint32_t s = 0; s < count; s++)
    {
        const uint8_t *e = hb_song(&hb.songs, s);
        const uint32_t path = hb_le32(e + HB_S_PATH);
        hb.path_hash[s] = (hb_le16(e + HB_S_FLAGS) & HISTORY_SONG_ON_IPOD)
                          && path ? itunesdb_path_hash(hb_name(&hb.songs, path))
                                  : 0;
        song_index_add(s);
    }
    for (uint32_t i = 0; i < hb.n_aliases; i++)
        map_put(&hb.by_hash, hb.aliases[i].hash, hb.aliases[i].index, false);
    return strtab_init(hb.cap - count);
}

/* songs-names.dat's new names, then songs.dat: the songs never name a
   string the names file hasn't */
static int cmp_alias(const void *a, const void *b)
{
    const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static bool songs_save(void)
{
    if (!hb.songs_changed && hb.songs.pool_used == hb.names_on_disk
        && file_exists(HISTORY_SONGS_FILE))
        return true;
    /* the names, appended after the last that songs.dat names */
    int fd = open(HISTORY_NAMES_FILE, O_RDWR);
    if (fd >= 0 && ffilesize(fd) < 16 + (off_t)hb.names_on_disk)
    {
        close(fd);
        fd = -1;
    }
    if (fd < 0)
    {
        if (hb.names_on_disk > 1)
            return false;
        fd = open(HISTORY_NAMES_FILE, O_RDWR | O_CREAT | O_TRUNC, 0666);
        uint8_t head[16];
        memset(head, 0, sizeof(head));
        hb_put32(head, HISTORY_MAGIC('R','W','S','N'));
        hb_put16(head + 4, 1);
        hb_put16(head + 6, 16);
        if (fd < 0 || write(fd, head, 16) != 16 || write(fd, "", 1) != 1)
        {
            if (fd >= 0)
                close(fd);
            remove(HISTORY_NAMES_FILE);
            return false;
        }
    }
    const uint32_t add = hb.songs.pool_used - hb.names_on_disk;
    bool ok = ftruncate(fd, 16 + hb.names_on_disk) == 0
              && lseek(fd, 16 + hb.names_on_disk, SEEK_SET)
                 == (off_t)(16 + hb.names_on_disk)
              && (!add || write(fd, hb.songs.pool + hb.names_on_disk, add)
                          == (ssize_t)add);
    if (close(fd) < 0)
        ok = false;
    if (!ok)
    {
        /* the names cut back to what songs.dat names */
        fd = open(HISTORY_NAMES_FILE, O_RDWR);
        if (fd >= 0)
        {
            ftruncate(fd, 16 + hb.names_on_disk);
            close(fd);
        }
        return false;
    }
    hb.names_on_disk = hb.songs.pool_used;

    qsort(hb.aliases, hb.n_aliases, sizeof(*hb.aliases), cmp_alias);
    /* a path had twice, as by a song moved back: once */
    uint32_t u = 0;
    for (uint32_t i = 0; i < hb.n_aliases; i++)
        if (!u || hb.aliases[u - 1].hash != hb.aliases[i].hash)
            hb.aliases[u++] = hb.aliases[i];
    hb.n_aliases = u;
    const size_t n = hb.songs.count;
    uint8_t *tail = hb_take(hb.n_aliases * 16 + n * 4 + 8);
    if (!tail)
        return false;
    for (uint32_t i = 0; i < hb.n_aliases; i++)
    {
        hb_put64(tail + i * 16, hb.aliases[i].hash);
        hb_put32(tail + i * 16 + 8, hb.aliases[i].index);
        hb_put32(tail + i * 16 + 12, 0);
    }
    uint8_t *g = tail + hb.n_aliases * 16;
    for (uint32_t i = 0; i < n; i++)
        hb_put32(g + i * 4, hb.genre_crc[i]);
    uint8_t head[32];
    memset(head, 0, sizeof(head));
    hb_put32(head, HISTORY_MAGIC('R','W','S','G'));
    hb_put16(head + 4, 1);
    hb_put16(head + 6, 32);
    hb_put32(head + 8, n);
    hb_put32(head + 16, hb.songs.pool_used);
    hb_put32(head + 20, hb.counter);
    hb_put32(head + 24, hb.n_aliases);
    hb_put32(head + 28, hb.songs.created);
    uint32_t crc = crc_32(head + 16, 16, 0xffffffff);
    crc = crc_32(hb.songs.entries, n * HISTORY_SONG_SIZE, crc);
    crc = crc_32(tail, hb.n_aliases * 16 + n * 4, crc);
    hb_put32(head + 12, crc);
    const void *parts[3] = { head, hb.songs.entries, tail };
    const size_t sizes[3] = { 32, n * HISTORY_SONG_SIZE,
                              hb.n_aliases * 16 + n * 4 };
    if (!write_parts(HISTORY_SONGS_FILE, parts, sizes, 3, true))
        return false;
    hb.songs.crc = crc;
    hb.songs_changed = false;
    return true;
}

/* The plays files, whole, with their sizes and crcs; every key's counted
   plays */
static bool records_each(bool (*fn)(const uint8_t *r))
{
    for (int y = 0; y < HB_YEARS_MAX; y++)
    {
        const uint8_t *data = hb.plays[y];
        if (!data || hb.plays_size[y] < HB_PLAYS_HEAD
            || hb_le32(data) != HISTORY_MAGIC('R','W','H','P'))
            continue;
        const uint32_t n = (hb.plays_size[y] - HB_PLAYS_HEAD) / HB_RECORD;
        for (uint32_t i = 0; i < n; i++)
            if (!fn(data + HB_PLAYS_HEAD + i * HB_RECORD))
                return false;
    }
    return true;
}

/* each key once, numbered as first met */
static bool key_number(const uint8_t *r)
{
    const uint64_t key = hb_le64(r);
    if (map_get(&hb.key_map, key) != HB_NO_SONG)
        return true;
    return map_put(&hb.key_map, key, hb.n_keys++, false);
}

static bool key_count(const uint8_t *r)
{
    const uint32_t k = map_get(&hb.key_map, hb_le64(r));
    hb.key[k] = hb_le64(r);
    if (r[14] & HISTORY_COUNTED)
        hb.key_counted[k]++;
    return true;
}

static bool plays_load(void)
{
    hb.first_year = hb.last_year = 0;
    hb.plays_bytes = 0;
    hb.plays = hb_take(HB_YEARS_MAX * sizeof(*hb.plays));
    hb.plays_size = hb_take(HB_YEARS_MAX * sizeof(uint32_t));
    hb.plays_crc = hb_take(HB_YEARS_MAX * sizeof(uint32_t));
    if (!hb.plays || !hb.plays_size || !hb.plays_crc)
        return false;
    memset(hb.plays, 0, HB_YEARS_MAX * sizeof(*hb.plays));
    memset(hb.plays_size, 0, HB_YEARS_MAX * sizeof(uint32_t));
    memset(hb.plays_crc, 0, HB_YEARS_MAX * sizeof(uint32_t));
    DIR *dir = opendir(HISTORY_DIR);
    if (!dir)
        return true;
    struct dirent *e;
    bool have[HB_YEARS_MAX];
    memset(have, 0, sizeof(have));
    while ((e = readdir(dir)))
    {
        int y;
        char rest[8];
        if (strlen(e->d_name) == 14 && !strncmp(e->d_name, "plays-", 6)
            && sscanf(e->d_name + 6, "%4d%7s", &y, rest) == 2
            && !strcmp(rest, ".dat") && y >= 2000 && y < 2000 + HB_YEARS_MAX)
            have[y - 2000] = true;
    }
    closedir(dir);
    for (int y = 0; y < HB_YEARS_MAX; y++)
    {
        if (!have[y])
            continue;
        char path[MAX_PATH];
        snprintf(path, sizeof(path), HISTORY_DIR "/plays-%04d.dat", 2000 + y);
        uint8_t *data;
        const ssize_t size = load_file(path, &data, 0);
        if (size < 0)
        {
            if (hb_short)
                return false;
            continue;
        }
        hb.plays[y] = data;
        hb.plays_size[y] = size;
        hb.plays_crc[y] = crc_32(data, size, 0xffffffff);
        hb.plays_bytes += size;
        if (!hb.first_year)
            hb.first_year = 2000 + y;
        hb.last_year = 2000 + y;
    }
    /* the keys numbered, then their arrays as many */
    hb.n_keys = 0;
    if (!map_init(&hb.key_map, 4096) || !records_each(key_number))
        return false;
    hb.key = hb_take((hb.n_keys + 1) * sizeof(uint64_t));
    hb.key_counted = hb_take((hb.n_keys + 1) * sizeof(uint32_t));
    hb.key_song = hb_take((hb.n_keys + 1) * sizeof(uint32_t));
    if (!hb.key || !hb.key_counted || !hb.key_song)
        return false;
    memset(hb.key_counted, 0, (hb.n_keys + 1) * sizeof(uint32_t));
    memset(hb.key_song, 0xff, (hb.n_keys + 1) * sizeof(uint32_t));
    return records_each(key_count);
}

static uint32_t resolve(uint64_t key)
{
    uint32_t k = map_get(&hb.key_map, key);
    if (k != HB_NO_SONG && hb.key_song[k] != HB_NO_SONG)
        return hb.key_song[k];
    return map_get(&hb.by_hash, key);
}

static uint32_t song_of_id(uint64_t id)
{
    return map_get(&hb.by_id, id);
}

static void keys_resolve(void)
{
    for (uint32_t k = 0; k < hb.n_keys; k++)
        if (hb.key_song[k] == HB_NO_SONG)
            hb.key_song[k] = map_get(&hb.by_hash, hb.key[k]);
}

/* itunesdb_ids.dat: Finder's dbid of a path's hash */
static uint64_t *ids_dbids;

static bool ids_load(void)
{
    hb.ids_size = hb.ids_crc = 0;
    ids_dbids = NULL;
    uint8_t *data;
    const ssize_t size = load_file(ITUNESDB_IDS_FILE, &data, 0);
    if (size < 0)
        return !hb_short && map_init(&hb.ids, 16);
    hb.ids_size = size;
    hb.ids_crc = crc_32(data, size, 0xffffffff);
    uint32_t n = size >= 8 && hb_le32(data) == ITUNESDB_IDS_MAGIC
                 ? hb_le32(data + 4) : 0;
    if ((uint64_t)n * 16 + 8 > (uint64_t)size)
        n = (size - 8) / 16;
    ids_dbids = hb_take((size_t)n * sizeof(uint64_t) + 8);
    if (!ids_dbids || !map_init(&hb.ids, n + 16))
        return false;
    for (uint32_t i = 0; i < n; i++)
    {
        ids_dbids[i] = hb_le64(data + 8 + i * 16);
        if (!map_put(&hb.ids, hb_le64(data + 16 + i * 16), i, false))
            return false;
    }
    return true;
}

/* a dbid of the ids file by a path's hash, 0 for none */
static uint64_t ids_dbid(uint64_t hash)
{
    const uint32_t i = map_get(&hb.ids, hash);
    return i == HB_NO_SONG || !ids_dbids ? 0 : ids_dbids[i];
}

/* macplays.dat, firstseen.dat: a short tail is left out */
static bool rows_load(const char *name, uint32_t magic, uint8_t **rows,
                      uint32_t *n, uint32_t *size, uint32_t *crc)
{
    uint8_t *data;
    const ssize_t got = load_file(name, &data, 0);
    *rows = NULL;
    *n = *size = *crc = 0;
    if (got < 0)
        return !hb_short;
    *size = got;
    *crc = crc_32(data, got, 0xffffffff);
    if (got < 16 || hb_le32(data) != magic)
        return true;
    *rows = data + 16;
    *n = (got - 16) / 24;
    return true;
}

static bool sources_load(void)
{
    if (!rows_load(HISTORY_MACPLAYS_FILE, HISTORY_MAGIC('R','W','M','P'),
                   &hb.mac, &hb.mac_rows, &hb.mac_size, &hb.mac_crc)
        || !rows_load(HISTORY_FIRST_FILE, HISTORY_MAGIC('R','W','F','S'),
                      &hb.first, &hb.first_rows, &hb.first_size,
                      &hb.first_crc))
        return false;
    if (!map_init(&hb.first_ids, hb.first_rows + 16)
        || !map_init(&hb.mac_ids, hb.mac_rows + 16))
        return false;
    for (uint32_t i = 0; i < hb.first_rows; i++)
        if (!map_put(&hb.first_ids, hb_le64(hb.first + i * 24), i, false))
            return false;
    for (uint32_t i = 0; i < hb.mac_rows; i++)
        if (!map_put(&hb.mac_ids, hb_le64(hb.mac + i * 24), i, false))
            return false;
    return true;
}

/* The database's pass: each entry's id, and what is done with it */
static struct
{
    uint32_t song;               /* its song, HB_NO_SONG for a new one */
    uint64_t id;
    bool finder;
} cur;

static bool want(struct tagcache_history_entry *e, void *data)
{
    (void)data;
    const uint64_t dbid = ids_dbid(e->hash);
    cur.id = dbid ? dbid : e->hash;
    cur.finder = dbid != 0;
    cur.song = song_of_id(cur.id);
    const uint32_t k = map_get(&hb.key_map, e->hash);
    const bool key_open = k != HB_NO_SONG && hb.key_song[k] == HB_NO_SONG;
    if (hb.phase_a)
    {
        /* only Finder's songs, whose names and ids a sync can take away;
           the rest at the next build */
        if (!key_open || !cur.finder)
            return false;
        if (cur.song != HB_NO_SONG)
        {
            hb.key_song[k] = cur.song;
            alias_add(e->hash, cur.song);
            return false;
        }
        return true;
    }
    if (cur.song != HB_NO_SONG)
    {
        hb.seen[cur.song] = 1;
        if (key_open)
            hb.key_song[k] = cur.song;
        if (map_get(&hb.first_ids, cur.id) == HB_NO_SONG
            && hb.n_cand < hb.cap_cand)
        {
            struct cand *c = &hb.cand[hb.n_cand++];
            c->id = cur.id;
            c->hash = e->hash;
            c->count = e->playcount;
            c->added = e->dateadded;
            c->last = e->lastplayed;
        }
        return true;
    }
    bool need = key_open || map_get(&hb.mac_ids, cur.id) != HB_NO_SONG;
    const uint32_t f = map_get(&hb.first_ids, cur.id);
    if (f != HB_NO_SONG)
        need |= hb_le32(hb.first + f * 24 + 12) > 0;
    else
    {
        const uint32_t counted = k != HB_NO_SONG ? hb.key_counted[k] : 0;
        need |= e->playcount > (long)counted;
        if (hb.n_cand < hb.cap_cand)
        {
            struct cand *c = &hb.cand[hb.n_cand++];
            c->id = cur.id;
            c->hash = e->hash;
            c->count = e->playcount;
            c->added = e->dateadded;
            c->last = e->lastplayed;
        }
    }
    return need;
}

static uint16_t song_flags(const struct tagcache_history_entry *e, bool finder)
{
    return (finder ? HISTORY_SONG_FINDER | HISTORY_SONG_ALL_GENRES : 0)
           | HISTORY_SONG_ON_IPOD | (e->kind ? HISTORY_SONG_NOT_MUSIC : 0);
}

static void set_name(uint8_t *s, int field, const char *value, bool *changed)
{
    const uint32_t old = hb_le32(s + field);
    if (!strcmp(hb_name(&hb.songs, old), value ? value : ""))
        return;
    hb_put32(s + field, intern(value));
    *changed = true;
}

static void take(struct tagcache_history_entry *e, void *data)
{
    (void)data;
    const uint32_t gcrc = crc_32(e->genre, strlen(e->genre), 0xffffffff);
    const uint32_t k = map_get(&hb.key_map, e->hash);
    if (cur.song == HB_NO_SONG)
    {
        if (hb.songs.count >= hb.cap || hb_short)
            return;
        const uint32_t s = hb.songs.count++;
        uint8_t *w = song_w(s);
        memset(w, 0, HISTORY_SONG_SIZE);
        hb_put64(w + HB_S_ID, cur.id);
        hb_put32(w + HB_S_LENGTH, MAX(e->length, 0));
        hb_put16(w + HB_S_YEAR, e->year > 0 && e->year < 65536 ? e->year : 0);
        hb_put16(w + HB_S_FLAGS, song_flags(e, cur.finder));
        hb_put32(w + HB_S_TITLE, intern(e->title));
        hb_put32(w + HB_S_ARTIST, intern(e->artist));
        hb_put32(w + HB_S_ALBUM, intern(e->album));
        hb_put32(w + HB_S_ALBUM_ARTIST, intern(e->albumartist));
        hb_put32(w + HB_S_GENRE, intern(e->genre));
        hb_put32(w + HB_S_PATH, intern(e->path));
        hb.path_hash[s] = e->hash;
        hb.genre_crc[s] = cur.finder ? 0 : gcrc;
        hb.seen[s] = 1;
        /* a song played outside Finder: every genre of its tags */
        hb.read_tags[s] = !cur.finder && k != HB_NO_SONG;
        song_index_add(s);
        if (k != HB_NO_SONG)
            hb.key_song[k] = s;
        hb.songs_changed = true;
        return;
    }
    /* known: what changed of it */
    const uint32_t s = cur.song;
    uint8_t *w = song_w(s);
    bool moved = false, retagged = false;
    uint16_t flags = hb_le16(w + HB_S_FLAGS);
    if (!(flags & HISTORY_SONG_ON_IPOD) || hb.path_hash[s] != e->hash)
    {
        if (hb.path_hash[s])
            alias_add(hb.path_hash[s], s);
        hb_put32(w + HB_S_PATH, intern(e->path));
        hb.path_hash[s] = e->hash;
        map_put(&hb.by_hash, e->hash, s, false);
        moved = true;
    }
    const uint16_t want_flags = (flags & ~(HISTORY_SONG_ON_IPOD
                                           | HISTORY_SONG_NOT_MUSIC))
                                | HISTORY_SONG_ON_IPOD
                                | (e->kind ? HISTORY_SONG_NOT_MUSIC : 0);
    if (want_flags != flags)
    {
        hb_put16(w + HB_S_FLAGS, want_flags);
        retagged |= (want_flags ^ flags) & HISTORY_SONG_NOT_MUSIC;
        moved = true;
    }
    if ((long)hb_le32(w + HB_S_LENGTH) != MAX(e->length, 0))
    {
        hb_put32(w + HB_S_LENGTH, MAX(e->length, 0));
        retagged = true;
    }
    const uint16_t year = e->year > 0 && e->year < 65536 ? e->year : 0;
    if (hb_le16(w + HB_S_YEAR) != year)
    {
        hb_put16(w + HB_S_YEAR, year);
        retagged = true;
    }
    set_name(w, HB_S_TITLE, e->title, &retagged);
    set_name(w, HB_S_ARTIST, e->artist, &retagged);
    set_name(w, HB_S_ALBUM, e->album, &retagged);
    set_name(w, HB_S_ALBUM_ARTIST, e->albumartist, &retagged);
    if (flags & HISTORY_SONG_FINDER)
        set_name(w, HB_S_GENRE, e->genre, &retagged);
    else if (hb.genre_crc[s] != gcrc)
    {
        /* the file's tags changed: every genre read again if it was */
        if (flags & HISTORY_SONG_ALL_GENRES)
            hb.read_tags[s] = 1;
        else
            set_name(w, HB_S_GENRE, e->genre, &retagged);
        hb.genre_crc[s] = gcrc;
        retagged = true;
    }
    if (retagged)
        hb.counter++;
    if (moved || retagged)
        hb.songs_changed = true;
}

static bool db_pass(void)
{
    cur.song = HB_NO_SONG;
    return tagcache_history_pass(want, take, NULL, hb.bufs, hb.stop);
}

/* Every genre of a played song's tags, as the database keeps the first */
static void tags_read(volatile int *done)
{
    struct mp3entry *id3 = hb_take(sizeof(struct mp3entry));
    if (!id3)
        return;
    for (uint32_t s = 0; s < hb.songs.count && !hb_short; s++)
    {
        if (!hb.read_tags[s])
            continue;
        if ((s & 15) == 0)
        {
            yield();
            if (stopped())
                return;
        }
        uint8_t *w = song_w(s);
        const char *path = hb_name(&hb.songs, hb_le32(w + HB_S_PATH));
        int fd = *path ? open(path, O_RDONLY) : -1;
        if (fd < 0)
            continue;
        memset(id3, 0, sizeof(*id3));
        const bool ok = get_metadata_ex(id3, fd, path, METADATA_ALL_GENRES);
        close(fd);
        hb.read_tags[s] = 0;
        if (!ok)
            continue;
        /* no room left for its names: the database's genre kept, as
           Finder's would be */
        const char *g = id3->genre_string ? id3->genre_string : "";
        if (hb.songs.pool_used + strlen(g) + 1 > hb.names_cap)
            continue;
        uint16_t flags = hb_le16(w + HB_S_FLAGS) | HISTORY_SONG_ALL_GENRES;
        const uint32_t genre = intern(g);
        if (genre != hb_le32(w + HB_S_GENRE)
            || flags != hb_le16(w + HB_S_FLAGS))
        {
            hb_put32(w + HB_S_GENRE, genre);
            hb_put16(w + HB_S_FLAGS, flags);
            hb.songs_changed = true;
        }
        if (done)
            (*done)++;
    }
}

/* The songs the pass didn't find left the iPod: their paths kept as
   aliases, for their plays */
static void songs_gone(void)
{
    for (uint32_t s = 0; s < hb.songs.count; s++)
    {
        uint8_t *w = song_w(s);
        const uint16_t flags = hb_le16(w + HB_S_FLAGS);
        if (hb.seen[s] || !(flags & HISTORY_SONG_ON_IPOD))
            continue;
        if (hb.path_hash[s])
        {
            /* in by_hash already, as its path's: an alias of its own now */
            if (hb.n_aliases < hb.cap_aliases)
            {
                hb.aliases[hb.n_aliases].hash = hb.path_hash[s];
                hb.aliases[hb.n_aliases].index = s;
                hb.n_aliases++;
            }
        }
        hb.path_hash[s] = 0;
        hb_put32(w + HB_S_PATH, 0);
        hb_put16(w + HB_S_FLAGS, flags & ~HISTORY_SONG_ON_IPOD);
        hb.songs_changed = true;
    }
}

/* firstseen.dat: a row for each song the database has that it hasn't, with
   the plays the database counted before the history logged them */
static uint32_t counted_of_song(uint32_t s, const uint32_t *by_song)
{
    return s == HB_NO_SONG ? 0 : by_song[s];
}

static bool firstseen_add(void)
{
    if (!hb.n_cand)
        return true;
    const size_t mark = hb_mark();
    uint32_t *by_song = hb_take((hb.songs.count + 1) * sizeof(uint32_t));
    uint8_t *rows = hb_take((size_t)hb.n_cand * 24);
    if (!by_song || !rows)
        return false;
    memset(by_song, 0, (hb.songs.count + 1) * sizeof(uint32_t));
    for (uint32_t k = 0; k < hb.n_keys; k++)
        if (hb.key_song[k] != HB_NO_SONG)
            by_song[hb.key_song[k]] += hb.key_counted[k];
    for (uint32_t i = 0; i < hb.n_cand; i++)
    {
        const struct cand *c = &hb.cand[i];
        const uint32_t s = song_of_id(c->id);
        uint32_t counted;
        if (s != HB_NO_SONG)
            counted = counted_of_song(s, by_song);
        else
        {
            const uint32_t k = map_get(&hb.key_map, c->hash);
            counted = k != HB_NO_SONG ? hb.key_counted[k] : 0;
        }
        const uint32_t plays = c->count > counted ? c->count - counted : 0;
        uint8_t *r = rows + i * 24;
        hb_put64(r, c->id);
        hb_put32(r + 8, hb.now);
        hb_put32(r + 12, plays);
        /* the database's are unix times, of the local clock */
        hb_put32(r + 16, c->added > 946684800 ? c->added - 946684800 : 0);
        hb_put32(r + 20, c->last >= 0x40000000 && c->last > 946684800
                         ? c->last - 946684800 : 0);
    }
    /* appended after the last whole row; a file whose head isn't whole has
       no rows that can be read, and is begun again */
    int fd = hb.first ? open(HISTORY_FIRST_FILE, O_RDWR) : -1;
    if (fd < 0)
    {
        if (hb.first_size)
            health_note("history: firstseen.dat damaged, begun again");
        fd = open(HISTORY_FIRST_FILE, O_RDWR | O_CREAT | O_TRUNC, 0666);
        uint8_t head[16];
        memset(head, 0, 16);
        hb_put32(head, HISTORY_MAGIC('R','W','F','S'));
        hb_put16(head + 4, 1);
        hb_put16(head + 6, 16);
        if (fd < 0 || write(fd, head, 16) != 16)
        {
            if (fd >= 0)
                close(fd);
            remove(HISTORY_FIRST_FILE);
            return false;
        }
        hb.first_rows = 0;
    }
    const off_t at = 16 + (off_t)hb.first_rows * 24;
    bool ok = ftruncate(fd, at) == 0 && lseek(fd, at, SEEK_SET) == at
              && write(fd, rows, hb.n_cand * 24) == (ssize_t)(hb.n_cand * 24);
    if (!ok)
        ftruncate(fd, at);
    close(fd);
    hb_release(mark);
    if (!ok)
        return false;
    /* read again, for the years */
    return rows_load(HISTORY_FIRST_FILE, HISTORY_MAGIC('R','W','F','S'),
                     &hb.first, &hb.first_rows, &hb.first_size,
                     &hb.first_crc);
}

/* songs-index.dat, if songs.dat changed since it was made */
static int cmp_pair(const void *a, const void *b)
{
    const uint64_t x = hb_le64(a), y = hb_le64(b);
    return x < y ? -1 : x > y;
}

static bool index_write(void)
{
    const size_t mark = hb_mark();
    uint8_t *old;
    const ssize_t size = load_file(HISTORY_INDEX_FILE, &old, 0);
    if (cache_valid(old, size, HISTORY_MAGIC('R','W','S','I'), 1, 32)
        && hb_le32(old + 20) == hb.songs.crc)
    {
        hb_release(mark);
        return true;
    }
    hb_release(mark);
    uint32_t hashes = 0;
    for (uint32_t s = 0; s < hb.songs.count; s++)
        hashes += hb.path_hash[s] != 0;
    hashes += hb.n_aliases;
    size_t total = 32 + ((size_t)hb.songs.count + hashes) * 16;
    uint8_t *d = hb_take(total);
    if (!d)
        return false;
    memset(d, 0, total);
    uint8_t *p = d + 32;
    for (uint32_t s = 0; s < hb.songs.count; s++, p += 16)
    {
        hb_put64(p, hb_le64(hb_song(&hb.songs, s) + HB_S_ID));
        hb_put32(p + 8, s);
    }
    qsort(d + 32, hb.songs.count, 16, cmp_pair);
    uint8_t *h = p;
    for (uint32_t s = 0; s < hb.songs.count; s++)
    {
        if (!hb.path_hash[s])
            continue;
        hb_put64(p, hb.path_hash[s]);
        hb_put32(p + 8, s);
        p += 16;
    }
    for (uint32_t i = 0; i < hb.n_aliases; i++, p += 16)
    {
        hb_put64(p, hb.aliases[i].hash);
        hb_put32(p + 8, hb.aliases[i].index);
    }
    qsort(h, hashes, 16, cmp_pair);
    uint32_t u = 0;
    for (uint32_t i = 0; i < hashes; i++)
        if (!u || hb_le64(h + (u - 1) * 16) != hb_le64(h + i * 16))
            memmove(h + u++ * 16, h + i * 16, 16);
    hashes = u;
    total = 32 + ((size_t)hb.songs.count + hashes) * 16;
    hb_put32(d + 16, hashes);
    hb_put32(d + 20, hb.songs.crc);
    hb_head(d, total, HISTORY_MAGIC('R','W','S','I'), 1, 32, hb.songs.count);
    const bool ok = hb_write_file(HISTORY_INDEX_FILE, d, total);
    hb_release(mark);
    return ok;
}

/* genres.dat: each genre string's shown genres, by genre-table.dat */
static char *genre_id3_name(unsigned int n)
{
    return (char *)id3_get_num_genre(n);
}

static struct hb_genres genres;

static int cmp_u32(const void *a, const void *b)
{
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static bool genres_make(uint32_t *table_crc)
{
    memset(&genres, 0, sizeof(genres));
    *table_crc = 0;
    uint8_t *tdata;
    const ssize_t tsize = load_file(HISTORY_GENRE_TABLE, &tdata, 0);
    if (tsize > 0 && genre_table_load(&genres.table, tdata, tsize)
        && genres.table.crc == crc_32(tdata + GENRE_TABLE_HEAD,
                                       tsize - GENRE_TABLE_HEAD, 0xffffffff))
    {
        genres.table.id3_name = genre_id3_name;
        genres.have_table = true;
        *table_crc = genres.table.crc;
    }
    else if (hb_short)
        return false;
    /* the strings, sorted, each once */
    const uint32_t n = hb.songs.count;
    uint32_t *raw = hb_take((n + 1) * sizeof(uint32_t));
    genres.first = hb_take((n + 1) * sizeof(uint16_t));
    genres.n = hb_take(n + 1);
    genres.flags = hb_take(n + 1);
    if (!raw || !genres.first || !genres.n || !genres.flags)
        return false;
    uint32_t strings = 0;
    for (uint32_t s = 0; s < n; s++)
        raw[strings++] = hb_le32(hb_song(&hb.songs, s) + HB_S_GENRE);
    qsort(raw, strings, sizeof(uint32_t), cmp_u32);
    uint32_t u = 0;
    for (uint32_t i = 0; i < strings; i++)
        if (!u || raw[u - 1] != raw[i])
            raw[u++] = raw[i];
    strings = u;

    /* made again only when songs.dat or the table changed */
    const size_t mark = hb_mark();
    uint8_t *old;
    ssize_t osize = load_file(HISTORY_GENRES_FILE, &old, 0);
    const bool keep = cache_valid(old, osize, HISTORY_MAGIC('R','W','G','E'),
                                  1, 32)
                      && hb_le32(old + 24) == hb.songs.crc
                      && hb_le32(old + 28) == *table_crc
                      && hb_le32(old + 8) == strings;
    uint8_t *d = keep ? old : NULL;
    size_t total = keep ? (size_t)osize : 0;
    if (!keep)
    {
        hb_release(mark);
        /* values: (shown, how) each once, in the strings' order */
        struct genre_work *w = hb_take(sizeof(struct genre_work));
        char *out = hb_take(1024);
        uint16_t *members = hb_take((size_t)strings * GENRE_MAX_VALUES
                                    * sizeof(uint16_t) + 2);
        uint32_t *values = hb_take((size_t)strings * GENRE_MAX_VALUES
                                   * sizeof(uint32_t) + 4);
        uint8_t *rows = hb_take((size_t)strings * 12 + 4);
        if (!w || !out || !members || !values || !rows)
            return false;
        uint32_t n_members = 0, n_values = 0;
        for (uint32_t i = 0; i < strings; i++)
        {
            const char *g = hb_name(&hb.songs, raw[i]);
            uint8_t flags = 0, count = 0;
            bool not_music = false, music = false;
            const uint32_t first = n_members;
            /* members are u16s: a string past them has none */
            if (genres.have_table && *g
                && n_members + GENRE_MAX_VALUES <= 0xffff)
            {
                const int k = genre_split(&genres.table, w, g, strlen(g), out,
                                          1024, NULL);
                const char *v = out;
                uint16_t shown_seen[GENRE_MAX_VALUES];
                int n_seen = 0;
                for (int j = 0; j < k; j++, v += strlen(v) + 1)
                {
                    const struct genre_found f =
                        genre_lookup(&genres.table, w, v, strlen(v));
                    if (f.family == GENRE_NOT_MUSIC)
                    {
                        not_music = true;
                        continue;
                    }
                    if (f.shown == GENRE_NO_SHOWN)
                        continue;
                    music = true;
                    bool dup = false;
                    for (int q = 0; q < n_seen; q++)
                        dup |= shown_seen[q] == f.shown;
                    if (dup)
                        continue;
                    shown_seen[n_seen++] = f.shown;
                    const uint32_t value = f.shown | (uint32_t)f.how << 16;
                    uint32_t vi = 0;
                    while (vi < n_values && values[vi] != value)
                        vi++;
                    if (vi == n_values)
                        values[n_values++] = value;
                    members[n_members++] = vi;
                    count++;
                }
            }
            if (not_music && !music)
                flags |= HISTORY_GENRE_NOT_MUSIC;
            else if (!count)
                flags |= HISTORY_GENRE_NONE;
            uint8_t *r = rows + i * 12;
            hb_put32(r, raw[i]);
            hb_put16(r + 4, count ? first : 0);
            r[6] = count;
            r[7] = flags;
            hb_put32(r + 8, 0);
        }
        total = 32 + (size_t)strings * 12 + n_values * 4 + n_members * 2;
        d = hb_take(total);
        if (!d)
            return false;
        memset(d, 0, 32);
        memcpy(d + 32, rows, (size_t)strings * 12);
        uint8_t *p = d + 32 + (size_t)strings * 12;
        for (uint32_t i = 0; i < n_values; i++, p += 4)
        {
            hb_put16(p, values[i] & 0xffff);
            p[2] = values[i] >> 16;
            p[3] = 0;
        }
        for (uint32_t i = 0; i < n_members; i++, p += 2)
            hb_put16(p, members[i]);
        hb_put32(d + 16, n_values);
        hb_put32(d + 20, n_members);
        hb_put32(d + 24, hb.songs.crc);
        hb_put32(d + 28, *table_crc);
        hb_head(d, total, HISTORY_MAGIC('R','W','G','E'), 1, 32, strings);
        if (!hb_write_file(HISTORY_GENRES_FILE, d, total))
            return false;
    }
    /* each song's members, by its string */
    const uint8_t *rows = d + 32;
    const uint32_t n_values = hb_le32(d + 16), n_members = hb_le32(d + 20);
    const uint8_t *vals = rows + (size_t)strings * 12;
    const uint8_t *mem = vals + n_values * 4;
    genres.members = hb_take(n_members * sizeof(uint16_t) + 2);
    if (!genres.members)
        return false;
    for (uint32_t i = 0; i < n_members; i++)
    {
        const uint16_t vi = hb_le16(mem + i * 2);
        genres.members[i] = vi < n_values ? hb_le16(vals + vi * 4)
                                          : GENRE_NO_SHOWN;
    }
    for (uint32_t s = 0; s < n; s++)
    {
        const uint32_t g = hb_le32(hb_song(&hb.songs, s) + HB_S_GENRE);
        uint32_t lo = 0, hi = strings;
        while (lo < hi)
        {
            const uint32_t mid = (lo + hi) / 2;
            if (hb_le32(rows + mid * 12) < g)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo < strings && hb_le32(rows + lo * 12) == g)
        {
            const uint8_t *r = rows + lo * 12;
            genres.first[s] = hb_le16(r + 4);
            genres.n[s] = r[6];
            genres.flags[s] = r[7];
            if (genres.first[s] + genres.n[s] > n_members)
                genres.n[s] = 0;
        }
        else
        {
            genres.first[s] = 0;
            genres.n[s] = 0;
            genres.flags[s] = HISTORY_GENRE_NONE;
        }
    }
    return true;
}

/* ratios.dat: of the time heard to the length, for the estimates: learned
   from the plays logged, again when those grew by a tenth or the year
   turned (report.md 4.3) */
#define RATIO_GLOBAL_START   60948u   /* 0.93 x 65536, before enough plays */
#define RATIO_PLAYS_MIN      200      /* logged plays to learn from */
#define RATIO_K_ARTIST       7200000u /* ms: 2 hours */
#define RATIO_K_SONG         1800000u /* ms: 30 minutes */

static uint16_t *ratio;

/* the artists, each once, by the key of their name */
static uint32_t *artist_keys;
static uint32_t n_artist_keys;

static uint32_t artist_index(uint32_t key)
{
    uint32_t lo = 0, hi = n_artist_keys;
    while (lo < hi)
    {
        const uint32_t mid = (lo + hi) / 2;
        if (artist_keys[mid] < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static bool ratios_make(int year, uint32_t *stamp)
{
    const uint32_t n = hb.songs.count;
    ratio = hb_take((n + 1) * sizeof(uint16_t));
    uint32_t *song_key = hb_take((n + 1) * sizeof(uint32_t));
    artist_keys = hb_take((n + 1) * sizeof(uint32_t));
    if (!ratio || !song_key || !artist_keys)
        return false;
    for (uint32_t s = 0; s < n; s++)
        song_key[s] = artist_keys[s] =
            hb_key(hb_name(&hb.songs,
                           hb_le32(hb_song(&hb.songs, s) + HB_S_ARTIST)));
    qsort(artist_keys, n, sizeof(uint32_t), cmp_u32);
    n_artist_keys = 0;
    for (uint32_t i = 0; i < n; i++)
        if (!n_artist_keys || artist_keys[n_artist_keys - 1] != artist_keys[i])
            artist_keys[n_artist_keys++] = artist_keys[i];

    /* the logged plays: counted, of a song of music of known length */
    uint32_t logged = 0;
    for (int y = 0; y < HB_YEARS_MAX; y++)
    {
        const uint8_t *data = hb.plays[y];
        if (!data || hb.plays_size[y] < HB_PLAYS_HEAD
            || hb_le32(data) != HISTORY_MAGIC('R','W','H','P'))
            continue;
        const uint32_t records = (hb.plays_size[y] - HB_PLAYS_HEAD) / HB_RECORD;
        for (uint32_t i = 0; i < records; i++)
        {
            const uint8_t *r = data + HB_PLAYS_HEAD + i * HB_RECORD;
            if (!(r[14] & HISTORY_COUNTED))
                continue;
            const uint32_t s = resolve(hb_le64(r));
            if (s == HB_NO_SONG)
                continue;
            const uint8_t *e = hb_song(&hb.songs, s);
            if (hb_le32(e + HB_S_LENGTH)
                && !(hb_le16(e + HB_S_FLAGS) & HISTORY_SONG_NOT_MUSIC)
                && !(genres.flags[s] & HISTORY_GENRE_NOT_MUSIC))
                logged++;
        }
    }
    const size_t mark = hb_mark();
    uint8_t *old;
    const ssize_t osize = load_file(HISTORY_RATIOS_FILE, &old, 0);
    const bool valid = cache_valid(old, osize, HISTORY_MAGIC('R','W','R','A'),
                                   1, 32)
                       && osize == 32 + (ssize_t)(hb_le32(old + 8)
                                                  + hb_le32(old + 16)) * 8;
    const uint32_t learned = valid ? hb_le32(old + 24) : 0;
    const bool due = !valid || hb_le32(old + 28) != (uint32_t)year
                     || (logged > learned
                         && (uint64_t)logged * 10 >= (uint64_t)learned * 11);
    uint8_t *d = old;
    size_t total = osize;
    if (due)
    {
        hb_release(mark);
        /* heard and length of each song's and artist's counted plays */
        uint64_t *h_s = hb_take((n + 1) * 16);
        uint64_t *h_a = hb_take((n_artist_keys + 1) * 16);
        if (!h_s || !h_a)
            return false;
        memset(h_s, 0, (n + 1) * 16);
        memset(h_a, 0, (n_artist_keys + 1) * 16);
        uint64_t H = 0, D = 0;
        for (int y = 0; y < HB_YEARS_MAX; y++)
        {
            const uint8_t *data = hb.plays[y];
            if (!data || hb.plays_size[y] < HB_PLAYS_HEAD
                || hb_le32(data) != HISTORY_MAGIC('R','W','H','P'))
                continue;
            const uint32_t records =
                (hb.plays_size[y] - HB_PLAYS_HEAD) / HB_RECORD;
            for (uint32_t i = 0; i < records; i++)
            {
                const uint8_t *r = data + HB_PLAYS_HEAD + i * HB_RECORD;
                if (!(r[14] & HISTORY_COUNTED))
                    continue;
                const uint32_t s = resolve(hb_le64(r));
                if (s == HB_NO_SONG)
                    continue;
                const uint8_t *e = hb_song(&hb.songs, s);
                const uint32_t len = hb_le32(e + HB_S_LENGTH);
                if (!len || (hb_le16(e + HB_S_FLAGS) & HISTORY_SONG_NOT_MUSIC)
                    || (genres.flags[s] & HISTORY_GENRE_NOT_MUSIC))
                    continue;
                const uint64_t heard = (uint64_t)hb_le16(r + 12) * 1000;
                h_s[s * 2] += heard;
                h_s[s * 2 + 1] += len;
                const uint32_t a = artist_index(song_key[s]);
                h_a[a * 2] += heard;
                h_a[a * 2 + 1] += len;
                H += heard;
                D += len;
            }
        }
        const uint32_t g = logged >= RATIO_PLAYS_MIN && D
                           ? (uint32_t)MIN(H * 65536 / D, 0xffffffffull)
                           : RATIO_GLOBAL_START;
        const uint32_t g15 = MIN(g / 2, 65535u);
        uint32_t songs = 0, artists = 0;
        if (logged >= RATIO_PLAYS_MIN)
        {
            for (uint32_t s = 0; s < n; s++)
                songs += h_s[s * 2 + 1] != 0;
            for (uint32_t a = 0; a < n_artist_keys; a++)
                artists += h_a[a * 2 + 1] != 0;
        }
        total = 32 + (size_t)(songs + artists) * 8;
        d = hb_take(total);
        if (!d)
            return false;
        memset(d, 0, total);
        uint8_t *p = d + 32;
        uint16_t *ra = hb_take((n_artist_keys + 1) * sizeof(uint16_t));
        if (!ra)
            return false;
        for (uint32_t a = 0; a < n_artist_keys; a++)
            ra[a] = h_a[a * 2 + 1] && logged >= RATIO_PLAYS_MIN
                    ? MIN((h_a[a * 2] * 32768 + (uint64_t)RATIO_K_ARTIST * g15)
                          / (h_a[a * 2 + 1] + RATIO_K_ARTIST), 65535u)
                    : g15;
        for (uint32_t s = 0; s < n && logged >= RATIO_PLAYS_MIN; s++)
        {
            if (!h_s[s * 2 + 1])
                continue;
            const uint32_t a = artist_index(song_key[s]);
            const uint32_t q = MIN((h_s[s * 2] * 32768
                                    + (uint64_t)RATIO_K_SONG * ra[a])
                                   / (h_s[s * 2 + 1] + RATIO_K_SONG), 65535u);
            hb_put32(p, s);
            hb_put16(p + 4, q);
            p += 8;
        }
        for (uint32_t a = 0; a < n_artist_keys && logged >= RATIO_PLAYS_MIN; a++)
        {
            if (!h_a[a * 2 + 1])
                continue;
            hb_put32(p, artist_keys[a]);
            hb_put16(p + 4, ra[a]);
            p += 8;
        }
        hb_put32(d + 16, artists);
        hb_put32(d + 20, g);
        hb_put32(d + 24, logged);
        hb_put32(d + 28, year);
        hb_head(d, total, HISTORY_MAGIC('R','W','R','A'), 1, 32, songs);
        if (!hb_write_file(HISTORY_RATIOS_FILE, d, total))
            return false;
    }
    /* each song's: its own, else its artist's, else the whole's */
    const uint32_t songs = hb_le32(d + 8), artists = hb_le32(d + 16);
    const uint32_t g15 = MIN(hb_le32(d + 20) / 2, 65535u);
    const uint8_t *rs = d + 32, *rart = rs + songs * 8;
    for (uint32_t s = 0; s < n; s++)
    {
        uint32_t lo = 0, hi = artists;
        while (lo < hi)
        {
            const uint32_t mid = (lo + hi) / 2;
            if (hb_le32(rart + mid * 8) < song_key[s])
                lo = mid + 1;
            else
                hi = mid;
        }
        ratio[s] = lo < artists && hb_le32(rart + lo * 8) == song_key[s]
                   ? hb_le16(rart + lo * 8 + 4) : g15;
    }
    for (uint32_t i = 0; i < songs; i++)
    {
        const uint32_t s = hb_le32(rs + i * 8);
        if (s < n)
            ratio[s] = hb_le16(rs + i * 8 + 4);
    }
    *stamp = hb_le32(d + 12);
    return true;
}

/* the colours of Cover Flow's slides: when it changes, their pictures may
   have */
static uint32_t colours_crc(uint8_t *buf, size_t bufsize)
{
    uint32_t size, crc;
    if (!file_crc(ROCKBOX_DIR "/itunesdb_colours.dat", &size, &crc, buf,
                  bufsize))
        return 0;
    return crc ^ size;
}

/* state.dat */
static bool state_write(struct hb_input *in, uint32_t ratios_stamp)
{
    const int years = in->first_year ? in->last_year - in->first_year + 1 : 0;
    const size_t total = HISTORY_STATE_HEAD + (size_t)years * HISTORY_STATE_ROW;
    uint8_t *d = hb_take(total);
    if (!d)
        return false;
    memset(d, 0, HISTORY_STATE_HEAD);
    if (years)
        memcpy(d + HISTORY_STATE_HEAD, in->rows,
               (size_t)years * HISTORY_STATE_ROW);
    hb_put32(d + HISTORY_ST_BUILT, hb.now);
    hb_put32(d + HISTORY_ST_CURRENT, in->current);
    hb_put32(d + HISTORY_ST_SONGS_CRC, hb.songs.crc);
    hb_put32(d + HISTORY_ST_SONGS_COUNT, hb.songs.count);
    hb_put32(d + HISTORY_ST_NAMES_SIZE, hb.songs.pool_used);
    hb_put32(d + HISTORY_ST_MAC_SIZE, hb.mac_size);
    hb_put32(d + HISTORY_ST_MAC_CRC, hb.mac_crc);
    hb_put32(d + HISTORY_ST_FIRST_SIZE, hb.first_size);
    hb_put32(d + HISTORY_ST_FIRST_CRC, hb.first_crc);
    hb_put32(d + HISTORY_ST_TABLE_CRC, in->table_crc);
    hb_put32(d + HISTORY_ST_DB_ID, db_stamp(hb.commitid, hb.db_strings));
    hb_put32(d + HISTORY_ST_DB_ENTRIES, hb.entries);
    hb_put32(d + HISTORY_ST_IDS_SIZE, hb.ids_size);
    hb_put32(d + HISTORY_ST_IDS_CRC, hb.ids_crc);
    hb_put32(d + HISTORY_ST_COLOURS, in->colours_crc);
    hb_put32(d + HISTORY_ST_ALLTIME, in->alltime_stamp);
    hb_put32(d + HISTORY_ST_ALLTIME_SIZE, in->alltime_size);
    hb_put32(d + HISTORY_ST_ART_ALL, in->art_all_stamp);
    hb_put32(d + HISTORY_ST_ART_ALL_SIZE, in->art_all_size);
    hb_put32(d + HISTORY_ST_RATIOS, ratios_stamp);
    hb_head(d, total, HISTORY_MAGIC('R','W','S','T'), 1, HISTORY_STATE_HEAD,
            years);
    return hb_write_file(HISTORY_STATE_FILE, d, total);
}

/* What every phase does first: the clock, the folder, .new files */
static bool begin(void *buf, size_t size, bool (*stop)(void), bool phase_a)
{
    if (!global_settings.listening_history)
        return false;
    arena_init(buf, size);
    memset(&hb, 0, sizeof(hb));
    hb.stop = stop;
    hb.phase_a = phase_a;
    hb.now = history_now(&hb.now_year);
    /* the plays waiting in memory, to the files first */
    history_flush();
    mkdir(HISTORY_DIR);
    recover();
    hb.bufs = hb_take(TAGCACHE_HISTORY_BUFS);
    hb.entries = tagcache_history_entries(&hb.commitid, &hb.db_strings);
    return hb.bufs != NULL;
}

static void note_short(const char *what)
{
    health_note("history: %s short of memory (%lu KB)", what,
                (unsigned long)(arena_size / 1024));
}

/* Phase A */
void history_phase_a(void *buf, size_t size, bool (*stop)(void))
{
    const long start = current_tick;
    if (!begin(buf, size, stop, true))
        return;
    bool ok = plays_load() && ids_load();
    const uint32_t entries = hb.entries > 0 ? hb.entries : 0;
    ok = ok && songs_load(MIN(hb.n_keys, entries), hb.db_strings);
    if (!ok)
    {
        note_short("phase A");
        return;
    }
    keys_resolve();
    uint32_t open = 0;
    for (uint32_t k = 0; k < hb.n_keys; k++)
        open += hb.key_song[k] == HB_NO_SONG;
    if (open && entries)
    {
        if (db_pass() && !hb_short)
            ok = songs_save();
        else
            ok = false;
    }
    health_note("history: phase A %ld.%ld s, %lu of %lu KB, plays %lu B, "
                "%lu keys open, %lu songs%s",
                (current_tick - start) / HZ, (current_tick - start) % HZ * 10 / HZ,
                (unsigned long)(arena_peak / 1024),
                (unsigned long)(arena_size / 1024),
                (unsigned long)hb.plays_bytes, (unsigned long)open,
                (unsigned long)hb.songs.count,
                ok ? "" : hb_short ? ", short of memory" : ", not saved");
}

/* The counts snapshot: the Mac's plays since the last sync, by Finder's
   counts less the iPod's counted plays */
static struct
{
    struct map dbid;             /* to its row */
    uint32_t *count;
    uint64_t *ids;
    uint32_t n, cap;
} snap;

static bool snap_want(struct tagcache_history_entry *e, void *data)
{
    (void)data;
    const uint64_t dbid = ids_dbid(e->hash);
    if (!dbid || snap.n >= snap.cap
        || map_get(&snap.dbid, dbid) != HB_NO_SONG)
        return false;
    snap.ids[snap.n] = dbid;
    snap.count[snap.n] = MAX(e->playcount, 0);
    map_put(&snap.dbid, dbid, snap.n, false);
    snap.n++;
    return false;
}

static void snap_take(struct tagcache_history_entry *e, void *data)
{
    (void)e;
    (void)data;
}

static int cmp_row16(const void *a, const void *b)
{
    return cmp_pair(a, b);
}

void history_snapshot(void *buf, size_t size, bool (*stop)(void))
{
    const long start = current_tick;
    if (!begin(buf, size, stop, false))
        return;
    bool ok = plays_load() && ids_load() && songs_load(0, 0);
    const uint32_t entries = hb.entries > 0 ? hb.entries : 0;
    memset(&snap, 0, sizeof(snap));
    snap.cap = entries + 16;
    snap.count = hb_take(snap.cap * sizeof(uint32_t));
    snap.ids = hb_take(snap.cap * sizeof(uint64_t));
    ok = ok && snap.count && snap.ids && map_init(&snap.dbid, snap.cap);
    if (!ok)
    {
        note_short("snapshot");
        return;
    }
    keys_resolve();
    if (!entries || !tagcache_history_pass(snap_want, snap_take, NULL, hb.bufs,
                                           stop))
        return;
    /* the iPod's counted plays of each, by its paths now and before */
    uint32_t *ipod = hb_take((snap.n + 1) * sizeof(uint32_t));
    if (!ipod)
    {
        note_short("snapshot");
        return;
    }
    memset(ipod, 0, (snap.n + 1) * sizeof(uint32_t));
    for (uint32_t k = 0; k < hb.n_keys; k++)
    {
        uint64_t dbid = ids_dbid(hb.key[k]);
        if (!dbid && hb.key_song[k] != HB_NO_SONG)
        {
            const uint8_t *e = hb_song(&hb.songs, hb.key_song[k]);
            if (hb_le16(e + HB_S_FLAGS) & HISTORY_SONG_FINDER)
                dbid = hb_le64(e + HB_S_ID);
        }
        const uint32_t i = map_get(&snap.dbid, dbid);
        if (i != HB_NO_SONG)
            ipod[i] += hb.key_counted[k];
    }
    /* the last snapshot's counts */
    uint8_t *old;
    const ssize_t osize = load_file(HISTORY_COUNTS_FILE, &old, 0);
    const bool have_old = cache_valid(old, osize,
                                      HISTORY_MAGIC('R','W','C','N'), 1, 32)
                          && osize == 32 + (ssize_t)hb_le32(old + 8) * 16;
    const uint32_t old_n = have_old ? hb_le32(old + 8) : 0;
    const uint32_t then = have_old ? hb_le32(old + 16) : 0;
    /* macplays.dat's whole rows; one whose head isn't whole is begun again
       if there are rows to write */
    int fd = open(HISTORY_MACPLAYS_FILE, O_RDWR);
    uint32_t have = 0, last_serial = 0;
    if (fd >= 0)
    {
        uint8_t mh[24];
        const off_t fsize = ffilesize(fd);
        if (fsize >= 16 && read(fd, mh, 16) == 16
            && hb_le32(mh) == HISTORY_MAGIC('R','W','M','P'))
        {
            have = (fsize - 16) / 24;
            if (have && lseek(fd, 16 + (off_t)(have - 1) * 24, SEEK_SET) >= 0
                && read(fd, mh, 24) == 24)
                last_serial = hb_le32(mh + 20);
        }
        else
        {
            close(fd);
            fd = -1;
        }
    }
    /* each snapshot's number, in its rows. Rows numbered after counts.dat
       are of a snapshot cut short before its counts were written: they are
       made again from the same counts. Without counts.dat, no rows are
       made, and the number follows every row's. */
    const uint32_t serial = have_old ? hb_le32(old + 20) + 1 : last_serial + 1;
    uint32_t keep = have;
    if (have_old)
    {
        uint8_t r[24];
        while (keep && lseek(fd, 16 + (off_t)(keep - 1) * 24, SEEK_SET) >= 0
               && read(fd, r, 24) == 24 && hb_le32(r + 20) == serial)
            keep--;
    }
    uint8_t *rows = hb_take((size_t)(old_n + 1) * 24);
    uint8_t *d = hb_take(32 + (size_t)snap.n * 16);
    if (!rows || !d)
    {
        if (fd >= 0)
            close(fd);
        note_short("snapshot");
        return;
    }
    uint32_t n_rows = 0, mac_plays = 0;
    for (uint32_t i = 0; i < old_n; i++)
    {
        const uint8_t *r = old + 32 + i * 16;
        const uint32_t j = map_get(&snap.dbid, hb_le64(r));
        if (j == HB_NO_SONG)
            continue;
        const int64_t rise = (int64_t)snap.count[j] - hb_le32(r + 8);
        const int64_t mine = (int64_t)ipod[j] - hb_le32(r + 12);
        const int64_t mac = rise - mine;
        if (mac <= 0)
            continue;
        uint8_t *m = rows + n_rows++ * 24;
        hb_put64(m, hb_le64(r));
        hb_put32(m + 8, then);
        hb_put32(m + 12, hb.now);
        hb_put16(m + 16, MIN(mac, 65535));
        hb_put16(m + 18, 0);
        hb_put32(m + 20, serial);
        mac_plays += MIN(mac, 65535);
    }
    if (fd >= 0 && keep < have && !n_rows)
        ftruncate(fd, 16 + (off_t)keep * 24);
    if (n_rows)
    {
        have = keep;
        if (fd < 0)
        {
            fd = open(HISTORY_MACPLAYS_FILE, O_RDWR | O_CREAT | O_TRUNC, 0666);
            uint8_t head[16];
            memset(head, 0, 16);
            hb_put32(head, HISTORY_MAGIC('R','W','M','P'));
            hb_put16(head + 4, 1);
            hb_put16(head + 6, 16);
            if (fd >= 0 && write(fd, head, 16) != 16)
            {
                close(fd);
                remove(HISTORY_MACPLAYS_FILE);
                fd = -1;
            }
        }
        const off_t at = 16 + (off_t)have * 24;
        ok = fd >= 0 && ftruncate(fd, at) == 0 && lseek(fd, at, SEEK_SET) == at
             && write(fd, rows, n_rows * 24) == (ssize_t)(n_rows * 24);
        if (fd >= 0)
        {
            if (!ok)
                ftruncate(fd, at);
            close(fd);
            fd = -1;
        }
        if (!ok)
        {
            /* the counts as they were: the next snapshot finds the rise */
            health_note("history: snapshot not written");
            return;
        }
    }
    if (fd >= 0)
        close(fd);
    /* the counts now, for the next */
    memset(d, 0, 32);
    for (uint32_t i = 0; i < snap.n; i++)
    {
        uint8_t *r = d + 32 + i * 16;
        hb_put64(r, snap.ids[i]);
        hb_put32(r + 8, snap.count[i]);
        hb_put32(r + 12, ipod[i]);
    }
    qsort(d + 32, snap.n, 16, cmp_row16);
    hb_put32(d + 16, hb.now);
    hb_put32(d + 20, serial);
    hb_head(d, 32 + (size_t)snap.n * 16, HISTORY_MAGIC('R','W','C','N'), 1,
            32, snap.n);
    ok = write_parts(HISTORY_COUNTS_FILE, (const void *[]){ d },
                     (const size_t[]){ 32 + (size_t)snap.n * 16 }, 1, true);
    health_note("history: snapshot %ld.%ld s, %lu songs, %lu Mac plays in "
                "%lu rows%s", (current_tick - start) / HZ,
                (current_tick - start) % HZ * 10 / HZ,
                (unsigned long)snap.n, (unsigned long)mac_plays,
                (unsigned long)n_rows, ok ? "" : ", counts not written");
}

/* Phase B */
static volatile int build_state = HISTORY_BUILD_IDLE;
static volatile bool cancel_asked;

void history_build(void *buf, size_t size, bool (*stop)(void),
                   volatile int *done, volatile int *total)
{
    const long start = current_tick;
    *done = 0;
    *total = 8;
    if (!begin(buf, size, stop, false))
    {
        if (global_settings.listening_history)
            note_short("report");
        build_state = HISTORY_BUILD_FAILED;
        return;
    }
    int result = HISTORY_BUILD_FAILED;
    const char *why = "short of memory";
    const uint32_t entries = hb.entries > 0 ? hb.entries : 0;
    uint32_t ratios_stamp = 0, table_crc = 0;
    struct hb_input in;
    memset(&in, 0, sizeof(in));
    if (!plays_load() || !ids_load() || !sources_load())
        goto out;
    (*done)++;
    /* a song a database entry at most, its names at most the database's */
    if (!songs_load(entries, hb.db_strings + MIN(hb.n_keys, entries) * 32))
        goto out;
    hb.cap_cand = entries + 16;
    hb.cand = hb_take(hb.cap_cand * sizeof(*hb.cand));
    if (!hb.cand)
        goto out;
    keys_resolve();
    (*done)++;
    if (stopped())
    {
        result = HISTORY_BUILD_CANCELLED;
        goto out;
    }
    /* the database as it is: no pass while a commit is under way */
    if (entries)
    {
        if (!db_pass())
        {
            result = stopped() ? HISTORY_BUILD_CANCELLED : HISTORY_BUILD_FAILED;
            why = "database busy";
            goto out;
        }
        if (hb_short)
            goto out;
        songs_gone();
        tags_read(NULL);
        if (hb_short)
            goto out;
        if (stopped())
        {
            result = HISTORY_BUILD_CANCELLED;
            goto out;
        }
    }
    (*done)++;
    why = "disk full";
    if (!songs_save())
        goto out;
    keys_resolve();
    if (!firstseen_add())
        goto out;
    hb.n_cand = 0;
    (*done)++;
    if (!index_write())
        goto out;
    in.current = hb.now ? hb.now_year : hb.last_year;
    if (!genres_make(&table_crc) || !ratios_make(in.current, &ratios_stamp))
    {
        why = hb_short ? "short of memory" : "disk full";
        goto out;
    }
    (*done)++;
    if (stopped())
    {
        result = HISTORY_BUILD_CANCELLED;
        goto out;
    }
    /* the years */
    in.songs = &hb.songs;
    in.genres = &genres;
    in.ratio = ratio;
    in.resolve = resolve;
    in.song_of_id = song_of_id;
    in.plays = (const uint8_t *const *)hb.plays;
    in.plays_size = hb.plays_size;
    in.plays_crc = hb.plays_crc;
    in.mac = hb.mac;
    in.mac_rows = hb.mac_rows;
    in.first = hb.first;
    in.first_rows = hb.first_rows;
    in.table_crc = table_crc;
    in.created = hb.songs.created;
    {
        uint8_t *cbuf = hb_take(4096);
        in.colours_crc = cbuf ? colours_crc(cbuf, 4096) : 0;
    }
    in.stop = stop;
    in.done = done;
    in.total = total;
    uint8_t *state;
    const ssize_t ssize = load_file(HISTORY_STATE_FILE, &state, 0);
    if (cache_valid(state, ssize, HISTORY_MAGIC('R','W','S','T'), 1,
                    HISTORY_STATE_HEAD))
    {
        in.state = state;
        in.state_size = ssize;
    }
    if (!hb_years(&in))
    {
        result = stopped() ? HISTORY_BUILD_CANCELLED : HISTORY_BUILD_FAILED;
        why = hb_short ? "short of memory" : "disk full";
        goto out;
    }
    why = "disk full";
    if (!state_write(&in, ratios_stamp))
        goto out;
    result = HISTORY_BUILD_DONE;
out:
    if (hb_short)
        why = "short of memory";
    {
        const long t = current_tick - start;
        health_note("history: report %ld.%ld s, %lu of %lu KB, plays %lu B, "
                    "%lu songs%s%s", t / HZ, t % HZ * 10 / HZ,
                    (unsigned long)(arena_peak / 1024),
                    (unsigned long)(arena_size / 1024),
                    (unsigned long)hb.plays_bytes,
                    (unsigned long)hb.songs.count,
                    result == HISTORY_BUILD_DONE ? ""
                    : result == HISTORY_BUILD_CANCELLED ? ", cancelled" : ", ",
                    result == HISTORY_BUILD_FAILED ? why : "");
        if (in.rebuilt[0])
            health_note("history: made%s", in.rebuilt);
    }
    build_state = result;
}

/* The check, the request and the cancel, for the screen */
static bool stale_file(const char *name, uint32_t size, uint32_t crc,
                       uint8_t *buf, size_t bufsize)
{
    uint32_t s, c;
    if (!file_crc(name, &s, &c, buf, bufsize))
        return size != 0;
    return s != size || c != crc;
}

static bool size_differs(const char *name, uint32_t size)
{
    int fd = open(name, O_RDONLY);
    if (fd < 0)
        return size != 0;
    const off_t s = ffilesize(fd);
    close(fd);
    return (uint32_t)s != size;
}

bool history_report_stale(void)
{
    uint8_t buf[512];
    uint8_t head[HISTORY_STATE_HEAD];
    if (!global_settings.listening_history)
        return false;
    int fd = open(HISTORY_STATE_FILE, O_RDONLY);
    if (fd < 0)
        return true;
    const off_t size = ffilesize(fd);
    bool stale = size < HISTORY_STATE_HEAD
                 || read(fd, head, HISTORY_STATE_HEAD) != HISTORY_STATE_HEAD
                 || hb_le32(head) != HISTORY_MAGIC('R','W','S','T')
                 || hb_le16(head + 4) != 1
                 || hb_le16(head + 6) != HISTORY_STATE_HEAD
                 || size != HISTORY_STATE_HEAD
                            + (off_t)hb_le32(head + 8) * HISTORY_STATE_ROW;
    uint32_t crc = crc_32(head + 16, HISTORY_STATE_HEAD - 16, 0xffffffff);
    const uint32_t years = stale ? 0 : hb_le32(head + 8);
    /* the rows, a few at a time, into the buffer's crc */
    for (uint32_t i = 0; i < years && !stale; i++)
    {
        uint8_t row[HISTORY_STATE_ROW];
        if (read(fd, row, sizeof(row)) != sizeof(row))
        {
            stale = true;
            break;
        }
        crc = crc_32(row, sizeof(row), crc);
    }
    close(fd);
    if (stale || crc != hb_le32(head + 12))
        return true;

    /* the year it was made for */
    int year;
    const uint32_t now = history_now(&year);
    if (now && (uint32_t)year != hb_le32(head + HISTORY_ST_CURRENT))
        return true;
    /* each plays file, and each year's caches */
    bool have[HB_YEARS_MAX];
    memset(have, 0, sizeof(have));
    DIR *dir = opendir(HISTORY_DIR);
    if (dir)
    {
        struct dirent *e;
        while ((e = readdir(dir)))
        {
            int y;
            char rest[8];
            if (strlen(e->d_name) == 14 && !strncmp(e->d_name, "plays-", 6)
                && sscanf(e->d_name + 6, "%4d%7s", &y, rest) == 2
                && !strcmp(rest, ".dat") && y >= 2000
                && y < 2000 + HB_YEARS_MAX)
                have[y - 2000] = true;
        }
        closedir(dir);
    }
    /* with the clock unset, the year it was made for is the last with
       plays */
    if (!now)
    {
        int last = 0;
        for (int y = 0; y < HB_YEARS_MAX; y++)
            if (have[y])
                last = 2000 + y;
        if ((uint32_t)last != hb_le32(head + HISTORY_ST_CURRENT))
            return true;
    }
    fd = open(HISTORY_STATE_FILE, O_RDONLY);
    if (fd < 0 || lseek(fd, HISTORY_STATE_HEAD, SEEK_SET) != HISTORY_STATE_HEAD)
    {
        if (fd >= 0)
            close(fd);
        return true;
    }
    char path[MAX_PATH];
    for (uint32_t i = 0; i < years && !stale; i++)
    {
        uint8_t row[HISTORY_STATE_ROW];
        if (read(fd, row, sizeof(row)) != sizeof(row))
        {
            stale = true;
            break;
        }
        const int y = hb_le16(row);
        if (y < 2000 || y >= 2000 + HB_YEARS_MAX)
        {
            stale = true;
            break;
        }
        snprintf(path, sizeof(path), HISTORY_DIR "/plays-%04d.dat", y);
        stale = stale_file(path, hb_le32(row + HISTORY_SR_PLAYS_SIZE),
                           hb_le32(row + HISTORY_SR_PLAYS_CRC), buf,
                           sizeof(buf));
        have[y - 2000] = false;
        if (!stale && hb_le32(row + HISTORY_SR_STAMP))
        {
            snprintf(path, sizeof(path), HISTORY_DIR "/year-%04d.dat", y);
            stale = size_differs(path, hb_le32(row + HISTORY_SR_SIZE));
#ifdef ITUNESDB_HAVE_ART
            snprintf(path, sizeof(path), HISTORY_DIR "/art-%04d.dat", y);
            stale |= size_differs(path, hb_le32(row + HISTORY_SR_ART_SIZE));
#endif
        }
    }
    close(fd);
    for (int y = 0; y < HB_YEARS_MAX && !stale; y++)
        stale = have[y]; /* a plays file the report hasn't */
    if (stale)
        return true;
    uint8_t sh[32];
    fd = open(HISTORY_SONGS_FILE, O_RDONLY);
    stale = fd < 0 ? hb_le32(head + HISTORY_ST_SONGS_COUNT) != 0
            : read(fd, sh, 32) != 32
              || hb_le32(sh + 12) != hb_le32(head + HISTORY_ST_SONGS_CRC)
              || hb_le32(sh + 8) != hb_le32(head + HISTORY_ST_SONGS_COUNT);
    if (fd >= 0)
        close(fd);
    if (stale
        || stale_file(HISTORY_MACPLAYS_FILE, hb_le32(head + HISTORY_ST_MAC_SIZE),
                      hb_le32(head + HISTORY_ST_MAC_CRC), buf, sizeof(buf))
        || stale_file(HISTORY_FIRST_FILE, hb_le32(head + HISTORY_ST_FIRST_SIZE),
                      hb_le32(head + HISTORY_ST_FIRST_CRC), buf, sizeof(buf))
        || stale_file(ITUNESDB_IDS_FILE, hb_le32(head + HISTORY_ST_IDS_SIZE),
                      hb_le32(head + HISTORY_ST_IDS_CRC), buf, sizeof(buf))
        || size_differs(HISTORY_ALLTIME_FILE,
                        hb_le32(head + HISTORY_ST_ALLTIME_SIZE)))
        return true;
#ifdef ITUNESDB_HAVE_ART
    if (size_differs(HISTORY_ART_ALL_FILE, hb_le32(head + HISTORY_ST_ART_ALL_SIZE))
        || colours_crc(buf, sizeof(buf)) != hb_le32(head + HISTORY_ST_COLOURS))
        return true;
#endif
    /* the genre table's head crc */
    fd = open(HISTORY_GENRE_TABLE, O_RDONLY);
    uint32_t table = 0;
    if (fd >= 0)
    {
        if (read(fd, sh, 16) == 16)
            table = hb_le32(sh + 12);
        close(fd);
    }
    if (table != hb_le32(head + HISTORY_ST_TABLE_CRC))
        return true;
    /* the database: another commit, strings or count of songs */
    int32_t commitid;
    size_t strings;
    const long entries = tagcache_history_entries(&commitid, &strings);
    return db_stamp(commitid, strings) != hb_le32(head + HISTORY_ST_DB_ID)
           || (uint32_t)MAX(entries, 0) != hb_le32(head + HISTORY_ST_DB_ENTRIES);
}

int history_request(bool *music_stopped)
{
    *music_stopped = false;
    if (!global_settings.listening_history)
        return HISTORY_REQUEST_OFF;
    if (build_state == HISTORY_BUILD_RUNNING)
        return HISTORY_REQUEST_BUILDING;
    if (!history_report_stale())
        return HISTORY_REQUEST_FRESH;
    /* Stopped as Stop does: audio_stop() comes back once the audio thread
       has stopped it (audio_stop_playback()), its Fade on Stop over and its
       place noted for Play. Paused counts as playing: the memory taken
       stops it anyway. */
    if ((audio_status() & AUDIO_STATUS_PLAY) || audio_reload_held())
    {
        audio_stop();
        *music_stopped = true;
    }
    /* a start queued behind it, by the dock or a car: stopped again */
    const long until = current_tick + 2 * HZ;
    while (audio_status() || audio_reload_held())
    {
        if (TIME_AFTER(current_tick, until))
            return HISTORY_REQUEST_BUSY;
        audio_stop();
        *music_stopped = true;
        sleep(HZ / 20);
    }
    cancel_asked = false;
    build_state = HISTORY_BUILD_RUNNING;
    if (!tagcache_history_request())
    {
        build_state = HISTORY_BUILD_IDLE;
        return HISTORY_REQUEST_BUSY;
    }
    return HISTORY_REQUEST_BUILDING;
}

int history_build_state(int *done, int *total)
{
    const int state = build_state;
    if (state == HISTORY_BUILD_RUNNING)
    {
        if (tagcache_get_import(done, total) != TAGCACHE_IMPORT_HISTORY)
            *done = *total = 0;
    }
    else
        *done = *total = 0;
    return state;
}

void history_build_cancel(void)
{
    cancel_asked = true;
}

bool history_build_cancelled(void)
{
    return cancel_asked;
}

void history_build_began(void)
{
    build_state = HISTORY_BUILD_RUNNING;
}

/* a request the thread turned away before history_build(), which sets
   its own */
void history_build_ended(int state)
{
    build_state = state;
}

void history_build_dropped(void)
{
    if (build_state == HISTORY_BUILD_RUNNING)
        build_state = HISTORY_BUILD_CANCELLED;
}

#endif /* HAVE_LISTENING_HISTORY */
