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
#include <time.h>
#include "file.h"
#include "kernel.h"
#include "core_alloc.h"
#include "plugin.h"
#include "audio.h"
#include "playlist.h"
#include "string-extra.h"
#include "timefuncs.h"
#include "rbpaths.h"
#include "tagcache.h"
#include "itunesdb.h"
#include "smart_playlists.h"
#include "splash.h"
#include "lang.h"
#include "library_playlists.h"
#include "root_menu.h"
#include "file_write.h"
#include "crc32.h"
#include "version.h"
#include "misc.h"
#include "dir.h"
#include <limits.h>

/* Live smart playlists, as the stock firmware keeps them: a song rated five
   stars on the iPod is in "5 Stars" at once, one played in "Recently Played",
   songs copied outside Finder's folder too. Their rules are read at the import,
   and their songs worked out from the database as it is: those still in them
   where they were, those new placed among them by the column the Mac shows
   it by (lp_merge()); by another column, those new at the end, or a limited
   one's all in the limit's order once its songs change. Into their indexes,
   which their screens show; their files are written from those after a
   sync, or as one starts to play. A playlist with a rule of another kind,
   as of names or the date added, stays as Finder wrote it. The iPod's own,
   by conditions of their own (below), are worked out with them. */

#define SMART_FILE    ROCKBOX_DIR "/itunesdb_smart.dat"
#define SMART_MAGIC   0x534d5254 /* "SMRT" */
#define SMART_VERSION 2

struct smart_head {
    uint32_t magic, version, count;
};

/* each playlist: a field no longer used, its path's length, when Finder
   last changed it, and its rules; then its path */
struct smart_record {
    uint64_t unused;
    uint32_t path_len;
    uint32_t time;
    struct smart_rules rules;
};

/* iTunesDB's fields and actions, as libgpod and the iPodLinux wiki name them */
#define F_TIME       0x0d   /* length, ms */
#define F_PLAYCOUNT  0x16
#define F_LASTPLAYED 0x17   /* a date */
#define F_RATING     0x19   /* 20 a star */
#define F_KIND       0x3c   /* media kind, bits */

#define A_IS         0x00000001
#define A_GREATER    0x00000010
#define A_LESS       0x00000040
#define A_RANGE      0x00000100
#define A_IN_LAST    0x00000200
#define A_AND        0x00000400
#define A_NOT        0x02000000

#define LIMIT_MINUTES 1
#define LIMIT_SONGS   3
#define LIMIT_HOURS   4

#define SORT_RANDOM   0x02
#define SORT_ADDED    0x10   /* most recently added: the iPod's own only */
#define SORT_PLAYS    0x14
#define SORT_PLAYED   0x15
#define SORT_RATING   0x17
#define SORT_REVERSE  0x80000000u

/* seconds from 1904, iTunes' dates, to 1970 */
#define MAC_EPOCH     2082844800LL
/* last played values from here on are times, below they are serials */
#define LASTPLAYED_TIME 0x40000000L

bool smart_rules_supported(const struct smart_rules *r)
{
    if (r->count > SMART_RULES_MAX)
        return false;
    if (r->check_rules)
    {
        for (int i = 0; i < r->count; i++)
        {
            const uint32_t field = r->rule[i].field;
            const uint32_t action = r->rule[i].action & ~A_NOT;
            if (r->rule[i].action & ~(A_NOT | 0xffff))
                return false; /* of strings */
            /* not yet by when last played: the import takes the Mac's
               dates (itunesdb.c take_lastplayed()), but lists by them wait
               for a check of their own against Finder's; nor by length,
               whose unit isn't known for sure */
            switch (field)
            {
                case F_PLAYCOUNT:
                case F_RATING:
                    if (action != A_IS && action != A_GREATER && action != A_LESS
                        && action != A_RANGE)
                        return false;
                    break;
                case F_KIND:
                    if (action != A_AND)
                        return false;
                    break;
                default:
                    return false;
            }
        }
    }
    if (r->check_limits)
    {
        if (r->limit_type != LIMIT_SONGS && r->limit_type != LIMIT_MINUTES
            && r->limit_type != LIMIT_HOURS)
            return false;
        const uint32_t sort = r->limit_sort & ~SORT_REVERSE;
        if (sort != SORT_RANDOM && sort != SORT_PLAYS && sort != SORT_RATING)
            return false;
    }
    return true;
}

/* The import's: a file of the smart playlists it wrote, the old one until the
   new one is whole, made again by the next import if lost (FW_CACHE); a
   write() each, as it was */
static struct fw import_out = { .fd = -1 };
static uint32_t import_count;
static bool import_ok;

void smart_import_begin(void)
{
    import_count = 0;
    struct smart_head head = { SMART_MAGIC, SMART_VERSION, 0 };
    import_ok = fw_open(&import_out, SMART_FILE, FW_CACHE, NULL, 0)
                && fw_put(&import_out, &head, sizeof(head));
}

void smart_import_note(const char *file, uint32_t time,
                       const struct smart_rules *rules)
{
    if (import_out.fd < 0 || !import_ok || !smart_rules_supported(rules))
        return;
    struct smart_record rec;
    memset(&rec, 0, sizeof(rec));
    rec.path_len = strlen(file);
    rec.time = time;
    rec.rules = *rules;
    import_ok = fw_put(&import_out, &rec, sizeof(rec))
                && fw_put(&import_out, file, rec.path_len);
    import_count++;
}

void smart_import_end(bool complete)
{
    if (import_out.fd < 0)
        return;
    struct smart_head head = { SMART_MAGIC, SMART_VERSION, import_count };
    if (import_ok)
        import_ok = fw_seek(&import_out, 0)
                    && fw_put(&import_out, &head, sizeof(head));
    fw_close(&import_out, complete && import_ok);
}


/* What a pass over the database gives of each song: its numbers */
struct sp_entry {
    int32_t idx;            /* in the database */
    int32_t length;         /* ms */
    uint32_t last;          /* Mac time, 0 for none */
    uint16_t plays;
    uint8_t rating;         /* 0..100, as iTunes has it */
    uint8_t kind;           /* iTunes' bits */
};

#define FLAG_MATCH 1
#define FLAG_KEPT  2

/* The iPod's own smart playlists. Their conditions follow SMART_OWN_HEAD on
   the second line of their files and go on over each line after it that
   begins with SMART_OWN_MORE, joined byte for byte: "key=value;key=value",
   each value a list "a,b,c" of which any one is met, and every key met for
   a song to be in it:
       genre=Indie,Indie Pop   its genre, as Music > Genres has it, the case
                               of a Latin letter aside, as the database's
       artist=a,b              its artist or its album artist, so too
       years=2010-2019,2001    its year in one of them; a song of none, never
       added=30                added on one of the last 30 days by the
                               clock, today the first; never without a date
       rating=0,4,5            its stars, a half one down but half a
                               star one; 0 for none only
       plays=0, 1-4 or 10-     its plays, within
       limit=50                at most so many, chosen by
       order=random | most_played | least_played | highest_rated |
             lowest_rated | newest | oldest
                               random without one; those alike in the
                               database's order, and those without a
                               date added last by newest and by oldest
   Music only, as iTunes makes a smart playlist new. A comma, a semicolon or
   a percent sign of a name is written %2C, %3B and %25. A key twice, or one
   or a value this version doesn't know, as a later one's may be, leaves the
   playlist as its file has it. Nothing by when last played yet, as
   smart_rules_supported() takes no such rule of Finder's either.
   A line the firmware writes has OWN_PART_MAX bytes of them at most, so
   that every reader of a playlist passes over it whole as a comment; one
   made by hand may be longer, and is written so when its file next is
   (smart_own_copy_head()). What OWN_FILE keeps of them, and the hash a
   playlist's rules are known right by, are of the text joined: the same
   rules over other lines are the same. */
/* longer conditions, or more values of a key, as the editor never makes:
   not live */
#define OWN_LINE_MAX  4096  /* the conditions' text, with its end */
#define OWN_NAMES_MAX 64
#define OWN_YEARS_MAX 64

struct own_names {
    const char *name[OWN_NAMES_MAX];    /* sorted, cmp_name()'s order */
    int count;
};

/* whether the last song's name of a tag, by its place in the tag's file, was
   one of them: the next song's is most often the same */
struct name_seen {
    long key;
    bool met;
};

struct own_rules {
    struct own_names genre, artist;
    struct name_seen genre_seen, artist_seen, albumartist_seen;
    int years;
    int16_t year_from[OWN_YEARS_MAX], year_to[OWN_YEARS_MAX];
    int32_t added;          /* days, 0 for any */
    uint8_t stars;          /* bit n for n stars, bit 0 for none; 0 for any */
    bool plays;
    uint32_t plays_from, plays_to;
    struct smart_rules limit; /* its limit and order, as Finder's have them */
};

/* What a pass has for the own ones, in its buffer: the line, the conditions
   made of it, which point into it, and a tag's text read from memory */
struct sp_fixed {
    char line[OWN_LINE_MAX];
    char tag[TAGCACHE_BUFSZ];
    struct own_rules own;
};
#define SP_FIXED ALIGN_UP(sizeof(struct sp_fixed), 8)
#define SP_BLOCK 8192

/* today, as days of the clock's local seconds, which tag_dateadded's are */
#define DAY_NO_CLOCK (-1)

static struct {
    struct sp_entry *entries;   /* as the database has them, by idx */
    uint32_t *chosen;           /* a limit's, in its order */
    uint8_t *flags;
    struct lp_song *songs;      /* a playlist's, as it had them and has them */
    char *in;                   /* its file read, if it has no index yet */
    size_t in_size;
    struct sp_fixed *fixed;
    int count, max;
    bool overflow;
    int64_t now;                /* Mac time, 0 if the clock isn't set */
    int32_t today;              /* or DAY_NO_CLOCK */
} sp;

static int32_t day_now(void)
{
#if CONFIG_RTC
    struct tm *tm = get_time();
    if (valid_time(tm))
        return (int32_t)(mktime(tm) / 86400);
#endif
    return DAY_NO_CLOCK;
}

static void read_entry(int idx_id, const char *filename,
                       const struct tagcache_numbers *n, void *data)
{
    (void)filename;
    (void)data;
    if (sp.count >= sp.max)
    {
        sp.overflow = true;
        return;
    }
    struct sp_entry *e = &sp.entries[sp.count++];
    e->idx = idx_id;
    e->length = n->length;
    e->last = n->lastplayed >= LASTPLAYED_TIME ?
              (uint32_t)(n->lastplayed + MAC_EPOCH) : 0;
    e->plays = MIN(n->playcount, 0xffff);
    e->rating = MIN(n->rating, 10) * 10;
    static const uint8_t kinds[] = { 0x01, 0x04, 0x08 };
    e->kind = n->kind >= 0 && n->kind < 3 ? kinds[n->kind] : 0x01;
}

/* the song of this entry of the database, or -1 */
static int entry_of(uint32_t idx)
{
    int lo = 0, hi = sp.count - 1;
    while (lo <= hi)
    {
        const int mid = (lo + hi) / 2;
        const uint32_t at = sp.entries[mid].idx;
        if (at == idx)
            return mid;
        if (at < idx)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

static bool rule_met(const struct smart_rule *r, const struct sp_entry *e)
{
    int64_t v;
    switch (r->field)
    {
        case F_TIME:        v = e->length; break;
        case F_PLAYCOUNT:   v = e->plays; break;
        case F_RATING:      v = e->rating; break;
        case F_LASTPLAYED:  v = e->last; break;
        case F_KIND:        v = e->kind; break;
        default:            return false;
    }
    const bool negated = r->action & A_NOT;
    bool met;
    switch (r->action & ~A_NOT)
    {
        case A_IS:      met = v == r->from; break;
        case A_GREATER: met = v > r->from; break;
        case A_LESS:    met = v < r->from; break;
        case A_RANGE:
            met = v >= MIN(r->from, r->to) && v <= MAX(r->from, r->to);
            break;
        case A_IN_LAST:
            /* not without the time now */
            met = sp.now && v && v > sp.now + r->from_date * r->from_units;
            break;
        case A_AND:     met = (v & r->from) != 0; break;
        default:        met = false; break;
    }
    return met != negated;
}

static bool rules_met(const struct smart_rules *r, const struct sp_entry *e)
{
    if (!r->check_rules || r->count == 0)
        return true;
    for (int i = 0; i < r->count; i++)
    {
        const bool met = rule_met(&r->rule[i], e);
        if (r->any && met)
            return true;
        if (!r->any && !met)
            return false;
    }
    return !r->any;
}

/* names alike but for the case of their Latin letters are one, as the
   database keeps them (tempbuf_insert()) and Music lists them */
static int cmp_name(const void *a, const void *b)
{
    return strcasecmp(*(const char *const *)a, *(const char *const *)b);
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* The next of a list's values, its escapes undone in place, or NULL at its
   end; and bad for an empty one or a bad escape, %00 too */
static char *next_value(char **list, bool *bad)
{
    char *s = *list;
    if (!s)
        return NULL;
    char *end = strchr(s, ',');
    if (end)
    {
        *end = '\0';
        *list = end + 1;
    }
    else
        *list = NULL;
    char *out = s;
    for (const char *in = s; *in; in++)
    {
        if (*in != '%')
        {
            *out++ = *in;
            continue;
        }
        const int hi = hex_digit(in[1]);
        const int lo = hi >= 0 ? hex_digit(in[2]) : -1;
        if (lo < 0 || (hi | lo) == 0)
        {
            *bad = true;
            return NULL;
        }
        *out++ = hi << 4 | lo;
        in += 2;
    }
    *out = '\0';
    if (!*s)
    {
        *bad = true;
        return NULL;
    }
    return s;
}

/* digits alone, nine at most */
static bool number(const char *s, long *v)
{
    long n = 0;
    int digits = 0;
    for (; *s; s++, digits++)
    {
        if (*s < '0' || *s > '9' || digits == 9)
            return false;
        n = n * 10 + (*s - '0');
    }
    *v = n;
    return digits > 0;
}

/* "a-b" or "a" into from and to; "a-" too, with open, to as far as it goes */
static bool span(char *s, long *from, long *to, bool open)
{
    char *dash = strchr(s, '-');
    if (dash)
        *dash++ = '\0';
    if (!number(s, from))
        return false;
    if (!dash)
        *to = *from;
    else if (!*dash && open)
        *to = LONG_MAX;
    else if (!number(dash, to) || *to < *from)
        return false;
    return true;
}

/* A line's conditions into o, pointing into the line, which they change:
   false for one this version can't take */
static bool own_parse(char *line, struct own_rules *o)
{
    static const char *const keys[] = {
        "genre", "artist", "years", "added", "rating", "plays", "limit",
        "order" };
    enum { K_GENRE, K_ARTIST, K_YEARS, K_ADDED, K_RATING, K_PLAYS, K_LIMIT,
           K_ORDER };
    static const char *const orders[] = {
        "random", "most_played", "least_played", "highest_rated",
        "lowest_rated", "newest", "oldest" };
    static const uint32_t sorts[] = {
        SORT_RANDOM, SORT_PLAYS, SORT_PLAYS | SORT_REVERSE, SORT_RATING,
        SORT_RATING | SORT_REVERSE, SORT_ADDED, SORT_ADDED | SORT_REVERSE };
    memset(o, 0, sizeof(*o));
    o->genre_seen.key = o->artist_seen.key = o->albumartist_seen.key = LONG_MIN;
    unsigned seen = 0;
    long limit = 0;
    int order = 0;
    bool bad = false;
    for (char *part = line, *next; part; part = next)
    {
        next = strchr(part, ';');
        if (next)
            *next++ = '\0';
        if (!*part)
            continue;
        char *list = strchr(part, '=');
        if (!list || !list[1])
            return false;
        *list++ = '\0';
        unsigned k = 0;
        while (k < ARRAYLEN(keys) && strcmp(part, keys[k]))
            k++;
        if (k == ARRAYLEN(keys) || (seen & 1u << k))
            return false;
        seen |= 1u << k;
        int values = 0;
        char *v;
        while ((v = next_value(&list, &bad)))
        {
            long a, b;
            values++;
            switch (k)
            {
                case K_GENRE:
                case K_ARTIST:
                {
                    struct own_names *n = k == K_GENRE ? &o->genre : &o->artist;
                    if (n->count == OWN_NAMES_MAX)
                        return false;
                    n->name[n->count++] = v;
                    break;
                }
                case K_YEARS:
                    if (o->years == OWN_YEARS_MAX || !span(v, &a, &b, false)
                        || a < 1 || b > 9999)
                        return false;
                    o->year_from[o->years] = a;
                    o->year_to[o->years++] = b;
                    break;
                case K_ADDED:
                    if (values > 1 || !number(v, &a) || a < 1)
                        return false;
                    o->added = a;
                    break;
                case K_RATING:
                    if (!number(v, &a) || a > 5)
                        return false;
                    o->stars |= 1u << a;
                    break;
                case K_PLAYS:
                    if (values > 1 || !span(v, &a, &b, true))
                        return false;
                    o->plays = true;
                    o->plays_from = a;
                    o->plays_to = b;
                    break;
                case K_LIMIT:
                    if (values > 1 || !number(v, &a) || a < 1 || a > LP_MAX)
                        return false;
                    limit = a;
                    break;
                case K_ORDER:
                {
                    unsigned i = 0;
                    while (i < ARRAYLEN(orders) && strcmp(v, orders[i]))
                        i++;
                    if (values > 1 || i == ARRAYLEN(orders))
                        return false;
                    order = i;
                    break;
                }
            }
        }
        if (bad)
            return false;
    }
    qsort(o->genre.name, o->genre.count, sizeof(*o->genre.name), cmp_name);
    qsort(o->artist.name, o->artist.count, sizeof(*o->artist.name), cmp_name);
    if (limit)
    {
        o->limit.check_limits = 1;
        o->limit.limit_type = LIMIT_SONGS;
        o->limit.limit_value = limit;
        o->limit.limit_sort = sorts[order];
    }
    return true;
}

/* what reads the database's memory for each song, more than its numbers */
static bool own_needs_ram(const struct own_rules *o)
{
    return o->genre.count || o->artist.count || o->years || o->added
           || (o->limit.check_limits
               && (o->limit.limit_sort & ~SORT_REVERSE) == SORT_ADDED);
}

static bool own_by_plays(const struct own_rules *o)
{
    const uint32_t sort = o->limit.limit_sort & ~SORT_REVERSE;
    return o->plays || (o->limit.check_limits
                        && (sort == SORT_PLAYS || sort == SORT_RANDOM));
}

/* s one of the names, by halves (the firmware's library has no bsearch()) */
static bool name_in(const struct own_names *n, const char *s)
{
    int lo = 0, hi = n->count;
    while (lo < hi)
    {
        const int mid = (lo + hi) / 2;
        const int c = strcasecmp(s, n->name[mid]);
        if (!c)
            return true;
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return false;
}

/* a song's name of a tag is one of them, from the database's memory */
static bool name_met(struct name_seen *seen, const struct own_names *n,
                     int idx, int tag)
{
    const long key = tagcache_sort_key(idx, tag);
    if (key != seen->key)
    {
        seen->key = key;
        seen->met = tagcache_get_string(idx, tag, sp.fixed->tag,
                                        sizeof(sp.fixed->tag))
                    && name_in(n, sp.fixed->tag);
    }
    return seen->met;
}

static bool own_met(struct own_rules *o, const struct sp_entry *e)
{
    if (e->kind != 0x01) /* music, as read_entry() gives it */
        return false;
    /* 0 for none only: half a star, 10, is one */
    const int stars = e->rating ? MAX(1, e->rating / 20) : 0;
    if (o->stars && !(o->stars & 1u << stars))
        return false;
    if (o->plays && (e->plays < o->plays_from || e->plays > o->plays_to))
        return false;
    if (o->years)
    {
        const long year = tagcache_get_numeric_ram(e->idx, tag_year);
        int i = 0;
        while (i < o->years && (year < o->year_from[i] || year > o->year_to[i]))
            i++;
        if (i == o->years)
            return false;
    }
    if (o->added)
    {
        const long added = tagcache_get_numeric_ram(e->idx, tag_dateadded);
        if (added <= 0 || added / 86400 <= sp.today - o->added)
            return false;
    }
    if (o->genre.count
        && !name_met(&o->genre_seen, &o->genre, e->idx, tag_genre))
        return false;
    if (o->artist.count
        && !name_met(&o->artist_seen, &o->artist, e->idx, tag_artist)
        && !name_met(&o->albumartist_seen, &o->artist, e->idx, tag_albumartist))
        return false;
    return true;
}

/* the order of a limit: most first, or least with its top bit */
static uint32_t limit_sort;

static int64_t sort_key(const struct sp_entry *e)
{
    switch (limit_sort & ~SORT_REVERSE)
    {
        case SORT_PLAYS:  return e->plays;
        case SORT_PLAYED: return e->last;
        case SORT_RATING: return e->rating;
        /* from memory, as own_needs_ram() has it */
        case SORT_ADDED:  return tagcache_get_numeric_ram(e->idx, tag_dateadded);
        default:          return 0;
    }
}

static int cmp_limit(const void *a, const void *b)
{
    const uint32_t i = *(const uint32_t *)a, j = *(const uint32_t *)b;
    const int64_t x = sort_key(&sp.entries[i]);
    const int64_t y = sort_key(&sp.entries[j]);
    /* a song without a date added after those with one, either way */
    if ((limit_sort & ~SORT_REVERSE) == SORT_ADDED && (x <= 0) != (y <= 0))
        return x <= 0 ? 1 : -1;
    const int c = (x > y) - (x < y);
    if (c)
        return (limit_sort & SORT_REVERSE) ? c : -c;
    /* those alike as the database has them, the same each time */
    return (i > j) - (i < j);
}

/* how much of the limit a song takes, and all of it */
static int64_t limit_part(const struct smart_rules *r, const struct sp_entry *e)
{
    return r->limit_type == LIMIT_SONGS ? 1 : e->length;
}

static int64_t limit_whole(const struct smart_rules *r)
{
    switch (r->limit_type)
    {
        case LIMIT_MINUTES: return (int64_t)r->limit_value * 60 * 1000;
        case LIMIT_HOURS:   return (int64_t)r->limit_value * 3600 * 1000;
        default:            return r->limit_value;
    }
}

/* The songs a playlist has, by the database as it is, from the n it had in
   sp.songs: those still in it where they were, as many as *kept, then the
   new ones, with no line in its file, which lp_merge() places by sort, the
   column the Mac shows it by. A limit's are chosen in its order, a random
   one's from those it had first; if they're others than it had and
   lp_merge() doesn't take the column, all go in the limit's order, none
   kept. How many. By own's conditions for one of the iPod's own, its limit
   in r. */
static int choose(const struct smart_rules *r, struct own_rules *own, int n,
                  uint32_t sort, int *kept)
{
    const int most = MIN(sp.max, LP_MAX);
    for (int i = 0; i < sp.count; i++)
    {
        if (own)
        {
            sp.flags[i] = own_met(own, &sp.entries[i]) ? FLAG_MATCH : 0;
            /* from memory, a few reads a song: the music let play */
            if ((i & 255) == 255)
            {
                library_update_poll();
                yield();
            }
        }
        else
            sp.flags[i] = rules_met(r, &sp.entries[i]) ? FLAG_MATCH : 0;
    }
    if (!r->check_limits)
    {
        int out = 0;
        for (int i = 0; i < n; i++)
        {
            const int e = entry_of(sp.songs[i].idx);
            if (e >= 0 && sp.flags[e] == FLAG_MATCH)
            {
                sp.flags[e] |= FLAG_KEPT;
                sp.songs[out++] = sp.songs[i];
            }
        }
        *kept = out;
        for (int e = 0; e < sp.count && out < most; e++)
        {
            if (sp.flags[e] == FLAG_MATCH)
            {
                sp.songs[out].idx = sp.entries[e].idx;
                sp.songs[out].line = LP_NO_LINE;
                out++;
            }
        }
        return out;
    }

    limit_sort = r->limit_sort;
    const bool random = (r->limit_sort & ~SORT_REVERSE) == SORT_RANDOM;
    int chosen = 0, had = 0;
    if (random)
    {
        /* those it has first, so that it doesn't change each time */
        for (int i = 0; i < n; i++)
        {
            const int e = entry_of(sp.songs[i].idx);
            if (e >= 0 && sp.flags[e] == FLAG_MATCH)
            {
                sp.flags[e] |= FLAG_KEPT;
                sp.chosen[chosen++] = e;
            }
        }
        had = chosen;
    }
    for (int e = 0; e < sp.count; e++)
    {
        if (sp.flags[e] == FLAG_MATCH)
            sp.chosen[chosen++] = e;
    }
    if (random)
    {
        for (int i = chosen - 1; i > had; i--)
        {
            const int j = had + rand() % (i - had + 1);
            const uint32_t t = sp.chosen[i];
            sp.chosen[i] = sp.chosen[j];
            sp.chosen[j] = t;
        }
    }
    else
        qsort(sp.chosen, chosen, sizeof(uint32_t), cmp_limit);
    const int64_t whole = limit_whole(r);
    int64_t used = 0;
    int fit = 0;
    for (int i = 0; i < chosen && fit < most; i++)
    {
        const int64_t part = limit_part(r, &sp.entries[sp.chosen[i]]);
        if (used + part > whole)
        {
            if (r->limit_type == LIMIT_SONGS)
                break;
            continue; /* a shorter one may fit still */
        }
        used += part;
        sp.chosen[fit++] = sp.chosen[i];
    }
    /* those it had among them as they were, their lines with them */
    for (int i = 0; i < sp.count; i++)
        sp.flags[i] &= ~FLAG_KEPT;
    for (int i = 0; i < fit; i++)
        sp.flags[sp.chosen[i]] |= FLAG_KEPT;
    int out = 0;
    for (int i = 0; i < n; i++)
    {
        const int e = entry_of(sp.songs[i].idx);
        if (e >= 0 && (sp.flags[e] & FLAG_KEPT))
        {
            sp.flags[e] &= ~FLAG_KEPT; /* once */
            sp.songs[out++] = sp.songs[i];
        }
    }
    *kept = out;
    if (out == fit && out == n)
        return fit; /* the same songs */
    const bool by_column = lp_column_orders(sort);
    if (!by_column)
        out = *kept = 0;
    for (int i = 0; i < fit; i++)
    {
        if (!by_column || (sp.flags[sp.chosen[i]] & FLAG_KEPT))
        {
            sp.songs[out].idx = sp.entries[sp.chosen[i]].idx;
            sp.songs[out].line = LP_NO_LINE;
            out++;
        }
    }
    return out;
}

/* a hash of the songs in their order, for whether they changed */
static uint64_t songs_hash(int n)
{
    uint64_t h = 0xcbf29ce484222325ull ^ (uint64_t)n;
    for (int i = 0; i < n; i++)
        h = (h ^ sp.songs[i].idx) * 0x100000001b3ull;
    return h;
}

static uint64_t fnv_add(uint64_t h, uint32_t w)
{
    return (h ^ w) * 0x100000001b3ull;
}

static uint64_t fnv_bytes(uint64_t h, const void *data, size_t bytes)
{
    const uint8_t *p = data;
    for (; bytes > 0; p++, bytes--)
        h = fnv_add(h, *p);
    return h;
}

#define FNV_START 0xcbf29ce484222325ull

/* When each was last seen to be right, as of this boot: the changes to ratings
   and to plays then, by its place in the rules file, the iPod's own after
   them by theirs in OWN_FILE. Those by ratings alone needn't be looked at
   after a song played. */
#define SMART_KNOWN 64
static struct {
    long ratings, plays;
    int commitid;           /* of the database then: a commit has other songs */
    bool known, by_plays;
    /* one of the iPod's own by the date added, right on that day only: the
       clock's day then, DAY_NO_CLOCK without a clock, which leaves it as it
       is until there's one */
    bool dated;
    int32_t day;
    /* With known, what KNOWN_FILE keeps of it: whether its playlist was
       there with rules worked out here, its record's hash in the rules file,
       and its index's as left (index_hash()). */
    bool live;
    uint64_t rule, index;
    /* KNOWN_FILE says it was right, of the songs' numbers as they are now:
       right still if its record and its index are as they were then */
    bool saved;
} checked[SMART_KNOWN];
/* the first of the iPod's own in it, after Finder's, as the last pass had
   them */
static uint32_t own_slot;

/* Finder's count as checked[]'s places are laid out by. Another, as with
   the rules file replaced without an import, moves the iPod's own: those
   from the first place that changed looked at again. */
static void slots_for(uint32_t finder)
{
    if (finder == own_slot)
        return;
    for (uint32_t i = MIN(finder, own_slot); i < SMART_KNOWN; i++)
        checked[i].known = false;
    own_slot = finder;
}

/* Which were right, kept between boots (checked[] is lost at a switch off):
   written at the end of a whole pass at Updating Library, the boot's, USB's
   or the import's; read at the next one's start, for those right then, if
   the file is whole and of this firmware, and the songs' numbers are as
   the rules read them then. Never written from a list opened (smart_prepare())
   nor during playback, which doesn't run them. */
#define KNOWN_FILE    ROCKBOX_DIR "/smart_known.dat"
#define KNOWN_MAGIC   0x4e4b4d53 /* "SMKN" */
/* Raised with any change of what the file holds or means, of the key, the
   records or the hashes in them: the key's firmware is crc_32() of
   rbversion, which two builds of one revision on one day share */
#define KNOWN_VERSION 2

/* The library the pass read: every song read_entry() took, by what the
   rules and limits read of it */
struct known_key {
    uint32_t firmware;      /* crc_32() of rbversion */
    int32_t commitid;
    int32_t entries;        /* tagcache_entry_count() */
    uint32_t count;         /* the songs */
    uint64_t set;           /* each one's idx, length and kind */
    uint64_t ratings;       /* idx and rating */
    uint64_t plays;         /* idx, plays and last played: of those by plays */
};

/* The file: this, then records of known_record, then a 64-bit sum of all
   before it (fnv_bytes()) */
struct known_head {
    uint32_t magic, version;
    struct known_key key;
    uint32_t records;       /* the rules file's first, then OWN_FILE's, as
                               checked[] has them: SMART_KNOWN at most */
    uint32_t unused;
};

struct known_record {
    uint64_t rule, index;   /* as checked[] has them */
    uint32_t flags;         /* KNOWN_* */
    uint32_t day;           /* with KNOWN_DATED, checked[]'s; else 0 */
};
#define KNOWN_RIGHT    1
#define KNOWN_BY_PLAYS 2
#define KNOWN_LIVE     4
#define KNOWN_DATED    8

/* the sum of the file as read, 0 for none: written again only if other */
static uint64_t known_read_sum;

static void known_key_now(struct known_key *k, int commitid)
{
    memset(k, 0, sizeof(*k));
    k->firmware = crc_32(rbversion, strlen(rbversion), 0xffffffff);
    k->commitid = commitid;
    k->entries = tagcache_entry_count();
    k->count = sp.count;
    uint64_t set = FNV_START, ratings = FNV_START, plays = FNV_START;
    for (int i = 0; i < sp.count; i++)
    {
        const struct sp_entry *e = &sp.entries[i];
        set = fnv_add(fnv_add(fnv_add(set, e->idx), e->length), e->kind);
        ratings = fnv_add(fnv_add(ratings, e->idx), e->rating);
        plays = fnv_add(fnv_add(fnv_add(plays, e->idx), e->plays), e->last);
    }
    k->set = set;
    k->ratings = ratings;
    k->plays = plays;
}

/* a record of the rules file, as its outcome goes by it */
static uint64_t rule_hash(const struct smart_record *rec, const char *file)
{
    return fnv_bytes(fnv_bytes(FNV_START, rec, sizeof(*rec)), file,
                     rec->path_len);
}

/* an index as lp_index_read() gives it, as choose() and lp_merge() read it */
static uint64_t index_hash(int n, const struct lp_state *state)
{
    uint64_t h = fnv_add(fnv_add(FNV_START, n), state->sort);
    for (int i = 0; i < n; i++)
        h = fnv_add(fnv_add(h, sp.songs[i].idx), sp.songs[i].line);
    return h;
}

static bool rules_by_plays(const struct smart_rules *r)
{
    if (r->check_limits)
    {
        const uint32_t sort = r->limit_sort & ~SORT_REVERSE;
        if (sort == SORT_PLAYS || sort == SORT_PLAYED || sort == SORT_RANDOM)
            return true;
    }
    for (int i = 0; r->check_rules && i < r->count; i++)
    {
        if (r->rule[i].field == F_PLAYCOUNT || r->rule[i].field == F_LASTPLAYED)
            return true;
    }
    return false;
}

static bool still_known(int i)
{
    return i < SMART_KNOWN && checked[i].known
           && checked[i].commitid == tagcache_get_commitid()
           && checked[i].ratings == tagcache_runtime_generation(true)
           && (!checked[i].by_plays
               || checked[i].plays == tagcache_runtime_generation(false))
           && (!checked[i].dated || checked[i].day == day_now());
}

/* need bytes of buf at its first 8-byte boundary, NULL if they don't fit:
   buf, sp.in, comes after the songs' flags, a byte each, at any address,
   and the ARM's loads and stores of a word need one of 4 */
static void *known_room(void *buf, size_t size, size_t need)
{
    char *at = (char *)ALIGN_UP((uintptr_t)buf, 8);
    const size_t skip = at - (char *)buf;
    return size >= skip && size - skip >= need ? at : NULL;
}

/* KNOWN_FILE's records into checked[], for those not known right now, if
   it's of the library as key has it: each one's saved, if it was right then
   and its plays, for one by them, are as they were. buf for the records. */
static void known_load(const struct known_key *key, void *buf, size_t size)
{
    known_read_sum = 0;
    for (int i = 0; i < SMART_KNOWN; i++)
        checked[i].saved = false;
    const int fd = open(KNOWN_FILE, O_RDONLY);
    if (fd < 0)
        return;
    struct known_head head;
    uint64_t kept;
    bool ok = read(fd, &head, sizeof(head)) == sizeof(head)
              && head.magic == KNOWN_MAGIC && head.version == KNOWN_VERSION
              && head.records <= SMART_KNOWN;
    const ssize_t bytes = ok ? head.records * sizeof(struct known_record) : 0;
    struct known_record *rec = ok ? known_room(buf, size, bytes) : NULL;
    ok = ok && rec && read(fd, rec, bytes) == bytes
         && read(fd, &kept, sizeof(kept)) == sizeof(kept)
         && kept == fnv_bytes(fnv_bytes(FNV_START, &head, sizeof(head)), rec,
                              bytes);
    close(fd);
    if (!ok)
        return;
    known_read_sum = kept;
    if (head.key.firmware != key->firmware || head.key.commitid != key->commitid
        || head.key.entries != key->entries || head.key.count != key->count
        || head.key.set != key->set || head.key.ratings != key->ratings)
        return;
    for (uint32_t i = 0; i < head.records; i++)
    {
        if (still_known(i) || !(rec[i].flags & KNOWN_RIGHT))
            continue;
        const bool by_plays = rec[i].flags & KNOWN_BY_PLAYS;
        if (by_plays && head.key.plays != key->plays)
            continue;
        checked[i].saved = true;
        checked[i].by_plays = by_plays;
        checked[i].dated = rec[i].flags & KNOWN_DATED;
        checked[i].day = checked[i].dated ? (int32_t)rec[i].day : 0;
        checked[i].live = rec[i].flags & KNOWN_LIVE;
        checked[i].rule = rec[i].rule;
        checked[i].index = rec[i].index;
    }
}

/* the i-th record, as right now or not */
static void known_record_of(int i, struct known_record *rec)
{
    memset(rec, 0, sizeof(*rec));
    if (still_known(i))
    {
        rec->flags = KNOWN_RIGHT | (checked[i].by_plays ? KNOWN_BY_PLAYS : 0)
                     | (checked[i].live ? KNOWN_LIVE : 0)
                     | (checked[i].dated ? KNOWN_DATED : 0);
        rec->day = checked[i].dated ? (uint32_t)checked[i].day : 0;
        rec->rule = checked[i].rule;
        rec->index = checked[i].index;
    }
}

/* Those right now, the rules file's first and then OWN_FILE's, into
   KNOWN_FILE, of the library as key has it, unless it has that already:
   the file made whole in buf, then written at once */
static void known_save(const struct known_key *key, uint32_t records,
                       void *buf, size_t size)
{
    const uint32_t n = MIN(records, SMART_KNOWN);
    const size_t bytes = sizeof(struct known_head)
                         + n * sizeof(struct known_record);
    struct known_head *head = known_room(buf, size, bytes + sizeof(uint64_t));
    if (!head)
        return;
    memset(head, 0, sizeof(*head));
    head->magic = KNOWN_MAGIC;
    head->version = KNOWN_VERSION;
    head->key = *key;
    head->records = n;
    struct known_record *rec = (struct known_record *)(head + 1);
    for (uint32_t i = 0; i < n; i++)
        known_record_of(i, &rec[i]);
    const uint64_t sum = fnv_bytes(FNV_START, head, bytes);
    if (sum == known_read_sum)
        return;
    memcpy((char *)head + bytes, &sum, sizeof(sum));
    /* a full disk only leaves the lists to be run again at the next pass */
    struct fw w;
    const bool ok = fw_open(&w, KNOWN_FILE, FW_OPTIONAL, NULL, 0)
                    && fw_put(&w, head, bytes + sizeof(sum));
    if (fw_close(&w, ok))
        known_read_sum = sum;
}

/* the place of each in the rules file, from the second on */
static bool next_record(int fd, off_t *pos, struct smart_record *rec,
                        char *file, size_t size)
{
    if (lseek(fd, *pos, SEEK_SET) != *pos
        || read(fd, rec, sizeof(*rec)) != sizeof(*rec)
        || rec->path_len >= size
        || read(fd, file, rec->path_len) != (ssize_t)rec->path_len)
        return false;
    file[rec->path_len] = '\0';
    *pos += sizeof(*rec) + rec->path_len;
    return true;
}

bool smart_import_keep(const char *file)
{
    if (import_out.fd < 0 || !import_ok)
        return false;
    const int fd = open(SMART_FILE, O_RDONLY);
    if (fd < 0)
        return false;
    bool found = false;
    struct smart_head head;
    if (read(fd, &head, sizeof(head)) == sizeof(head)
        && head.magic == SMART_MAGIC && head.version == SMART_VERSION)
    {
        char name[MAX_PATH];
        off_t pos = sizeof(head);
        struct smart_record rec;
        for (uint32_t i = 0; i < head.count
                             && next_record(fd, &pos, &rec, name, sizeof(name)); i++)
        {
            if (lp_same_file(name, file))
            {
                smart_import_note(file, rec.time, &rec.rules);
                found = true;
                break;
            }
        }
    }
    close(fd);
    return found;
}

/* The file of the iPod's own, OWN_FILE: which they are, and each one's line
   as the pass that found it read it, with its file's size and time then, by
   which the line is read again from the file only if that changed. Made by
   Updating Library's whole pass over the playlists (smart_own_begin()); made
   again if lost, as a cache is, that pass not skipped then. */
#define OWN_FILE    ROCKBOX_DIR "/smart_own.dat"
#define OWN_MAGIC   0x574f4d53 /* "SMOW" */
#define OWN_VERSION 2

struct own_head {
    uint32_t magic, version, count, unused;
    uint64_t sum;           /* fnv_bytes() of the records after it */
};

/* then its path and its line, without their ends */
struct own_record {
    uint32_t path_len, line_len;
    uint32_t size, time;
    uint32_t flags;
};

/* a line of its head holds more than OWN_PART_MAX bytes of its conditions,
   as one made by hand may: written as the firmware writes it at the next
   whole pass, if live (run_one()) */
#define OWN_RAW 1

/* the file, at its first record, or -1; one whose records aren't of the sum
   in its head, as damaged, taken for none, and so made again */
static int own_open(struct own_head *head)
{
    const int fd = open(OWN_FILE, O_RDONLY);
    if (fd < 0)
        return -1;
    bool ok = read(fd, head, sizeof(*head)) == sizeof(*head)
              && head->magic == OWN_MAGIC && head->version == OWN_VERSION;
    uint64_t sum = FNV_START;
    char block[128];
    ssize_t n = 0;
    while (ok && (n = read(fd, block, sizeof(block))) > 0)
        sum = fnv_bytes(sum, block, n);
    if (!ok || n < 0 || sum != head->sum
        || lseek(fd, sizeof(*head), SEEK_SET) != sizeof(*head))
    {
        close(fd);
        return -1;
    }
    return fd;
}

/* the record at pos, its line into line if not NULL */
static bool own_next(int fd, off_t *pos, struct own_record *rec, char *file,
                     size_t size, char *line)
{
    if (lseek(fd, *pos, SEEK_SET) != *pos
        || read(fd, rec, sizeof(*rec)) != sizeof(*rec)
        || rec->path_len >= size || rec->line_len >= OWN_LINE_MAX
        || read(fd, file, rec->path_len) != (ssize_t)rec->path_len)
        return false;
    file[rec->path_len] = '\0';
    if (line)
    {
        if (read(fd, line, rec->line_len) != (ssize_t)rec->line_len)
            return false;
        line[rec->line_len] = '\0';
    }
    *pos += sizeof(*rec) + rec->path_len + rec->line_len;
    return true;
}

/* A head's conditions read as a stream of bytes: the second line's after
   SMART_OWN_HEAD, then each next line's after SMART_OWN_MORE, their '\r'
   left out; through a block of the caller's */
struct head_in {
    int fd;
    char *block;
    ssize_t size, n, at;
};

static int head_byte(struct head_in *h)
{
    if (h->at == h->n)
    {
        h->n = read(h->fd, h->block, h->size);
        h->at = 0;
        if (h->n <= 0)
        {
            h->n = 0;
            return -1;
        }
    }
    return (unsigned char)h->block[h->at++];
}

/* whether the bytes next are s, those taken */
static bool head_starts(struct head_in *h, const char *s)
{
    for (; *s; s++)
    {
        if (head_byte(h) != (unsigned char)*s)
            return false;
    }
    return true;
}

/* The lines of conditions as the firmware writes them: SMART_OWN_HEAD, then
   SMART_OWN_MORE, each with OWN_PART_MAX bytes of them at most, so that a
   line is under 256 bytes, which every reader of a playlist takes whole as
   a comment (lp_insert_playlist()'s 520, read_line()'s MAX_PATH) */
#define OWN_PART_MAX 200

/* Each byte of a file's conditions to put(), which false stops: false if
   the file isn't one of this version, or they're longer than any. With raw,
   whether a line of them is longer than the firmware writes. */
static bool head_read(const char *file, char *block, size_t size,
                      bool (*put)(void *data, char c), void *data, bool *raw)
{
    struct head_in h = { .fd = open_utf8(file, O_RDONLY), .block = block,
                         .size = size };
    if (h.fd < 0)
        return false;
    int c = head_starts(&h, "#EXTM3U") ? head_byte(&h) : -1;
    if (c == '\r')
        c = head_byte(&h);
    bool ok = c == '\n' && head_starts(&h, SMART_OWN_HEAD);
    size_t total = 0, line = 0;
    if (raw)
        *raw = false;
    while (ok && (c = head_byte(&h)) >= 0)
    {
        if (c == '\n')
        {
            if (!head_starts(&h, SMART_OWN_MORE))
                break;
            line = 0;
        }
        else if (c != '\r')
        {
            ok = c && ++total < OWN_LINE_MAX && put(data, c);
            if (raw && ++line > OWN_PART_MAX)
                *raw = true;
        }
    }
    close(h.fd);
    return ok;
}

struct text_out {
    char *buf;
    size_t len;
};

static bool text_put(void *data, char c)
{
    struct text_out *t = data;
    t->buf[t->len++] = c;
    return true;
}

/* A file's conditions, joined, into buf, of OWN_LINE_MAX bytes and a block
   after them to read the file through, and whether its head is raw (OWN_RAW):
   false if it isn't one of this version */
static bool own_read_line(const char *file, char *buf, size_t size, bool *raw)
{
    if (size < OWN_LINE_MAX + 512)
        return false;
    struct text_out t = { buf, 0 };
    if (!head_read(file, buf + OWN_LINE_MAX, size - OWN_LINE_MAX, text_put,
                   &t, raw))
        return false;
    buf[t.len] = '\0';
    return true;
}

struct head_out {
    struct fw *out;
    bool first;
    int len;
    char part[OWN_PART_MAX + 1];
};

/* the part's first n bytes as a line, the rest kept for the next */
static bool head_line(struct head_out *w, int n)
{
    const char *mark = w->first ? SMART_OWN_HEAD : SMART_OWN_MORE;
    w->first = false;
    const bool ok = fw_put(w->out, mark, strlen(mark))
                    && fw_put(w->out, w->part, n) && fw_put(w->out, "\n", 1);
    w->len -= n;
    memmove(w->part, w->part + n, w->len);
    return ok;
}

/* a line once there's more than a part: cut after a ',' or a ';' in its
   second half, else before a character, never within one, and before the
   spaces there, which an editor may take off a line's end, unless the
   line would be only spaces */
static bool head_put(void *data, char c)
{
    struct head_out *w = data;
    w->part[w->len++] = c;
    if (w->len <= OWN_PART_MAX)
        return true;
    int n = OWN_PART_MAX;
    while (n > OWN_PART_MAX / 2 && w->part[n - 1] != ','
           && w->part[n - 1] != ';')
        n--;
    if (n == OWN_PART_MAX / 2)
    {
        n = OWN_PART_MAX;
        while (n > 1 && (w->part[n] & 0xc0) == 0x80)
            n--;
        int k = n;
        while (k > 1 && w->part[k - 1] == ' ')
            k--;
        if (w->part[k - 1] != ' ')
            n = k;
    }
    return head_line(w, n);
}

static bool head_any(void *data, char c)
{
    (void)data;
    (void)c;
    return true;
}

bool smart_own_copy_head(const char *file, struct fw *out)
{
    char block[128];
    if (!out)
        return head_read(file, block, sizeof(block), head_any, NULL, NULL);
    struct head_out w = { .out = out, .first = true };
    return fw_put(out, "#EXTM3U\n", 8)
           && head_read(file, block, sizeof(block), head_put, &w, NULL)
           && head_line(&w, w.len);
}

static struct fw own_out = { .fd = -1 };
static struct own_head own_out_head;
static bool own_out_ok;
/* the last pass changed the file: those new or changed in it are worked out
   after it (smart_update_found()) */
static bool own_changed;

void smart_own_begin(void)
{
    if (own_out.fd >= 0)
        fw_close(&own_out, false);
    memset(&own_out_head, 0, sizeof(own_out_head));
    own_out_head.magic = OWN_MAGIC;
    own_out_head.version = OWN_VERSION;
    own_out_head.sum = FNV_START;
    own_out_ok = fw_open(&own_out, OWN_FILE, FW_CACHE, NULL, 0)
                 && fw_put(&own_out, &own_out_head, sizeof(own_out_head));
}

void smart_own_seen(const char *file, long size, long time, char *buf,
                    size_t buf_size)
{
    bool raw;
    if (own_out.fd < 0 || !own_out_ok
        || !own_read_line(file, buf, buf_size, &raw))
        return;
    const struct own_record rec = {
        .path_len = strlen(file), .line_len = strlen(buf),
        .size = size, .time = time, .flags = raw ? OWN_RAW : 0,
    };
    own_out_ok = fw_put(&own_out, &rec, sizeof(rec))
                 && fw_put(&own_out, file, rec.path_len)
                 && fw_put(&own_out, buf, rec.line_len);
    own_out_head.sum = fnv_bytes(fnv_bytes(fnv_bytes(own_out_head.sum, &rec,
                                                     sizeof(rec)),
                                           file, rec.path_len),
                                 buf, rec.line_len);
    own_out_head.count++;
}

void smart_own_end(bool whole)
{
    if (own_out.fd < 0)
        return;
    struct own_head old;
    const int fd = own_open(&old);
    if (fd >= 0)
        close(fd);
    /* written only if other than it was */
    if (!whole || !own_out_ok
        || (fd >= 0 && old.count == own_out_head.count
            && old.sum == own_out_head.sum))
    {
        fw_close(&own_out, false);
        return;
    }
    const bool ok = fw_seek(&own_out, 0)
                    && fw_put(&own_out, &own_out_head, sizeof(own_out_head));
    if (fw_close(&own_out, ok))
    {
        /* their places in it may be others' now, as with one new before
           them, or of other lines: all looked at again, KNOWN_FILE's
           records going by their own lines and indexes */
        for (uint32_t i = own_slot; i < SMART_KNOWN; i++)
            checked[i].known = false;
        own_changed = true;
    }
}

/* What a pass has for all of them: heads in a whole one, at Updating
   Library, which writes those not in the firmware's form */
struct pass {
    bool files, keyed, heads;
    long ratings, plays;
    int commitid;
    const char *playing;
};

/* The i-th, by its rules, or by own's conditions and their limit in rules
   for one of the iPod's own: worked out into its index, and its file as
   run_rules() says. rule is its record's hash, as checked[] has it. Not
   live, one gone or of rules not worked out here: nothing to do, known so,
   not looked at again each boot. raw, one of the iPod's own whose head isn't
   in the firmware's form (OWN_RAW): its file written in a pass for heads,
   even in its order; until it is, as while the music is from it, left not
   known, for the next such pass. */
static void run_one(const struct pass *p, int i, const char *file,
                    const struct smart_rules *rules, struct own_rules *own,
                    uint64_t rule, bool live, bool by_plays, bool dated,
                    bool raw)
{
    bool right = true;
    struct lp_state state;
    int n = -1;
    bool index_read = false;
    uint64_t index = 0;     /* index_hash() of its index as on disk */
    /* right as KNOWN_FILE has it: its record and its playlist as then,
       its index as left, so choose() would leave it so; one by the date
       added of that day. Not one whose file waits to be written
       (state.pending), in a pass for the files, nor one raw in a pass for
       heads: written below. */
    raw = raw && live && p->heads;
    if (p->keyed && i < SMART_KNOWN && checked[i].saved)
    {
        checked[i].saved = false;
        bool same = !raw && checked[i].rule == rule && checked[i].live == live
                    && checked[i].dated == dated
                    && (!dated || checked[i].day == sp.today);
        if (same && live)
        {
            n = lp_index_read(file, sp.songs, sp.max, &state);
            index_read = true;
            same = n >= 0 && !(p->files && state.pending)
                   && index_hash(n, &state) == checked[i].index;
        }
        if (same)
        {
            checked[i].ratings = p->ratings;
            checked[i].plays = p->plays;
            checked[i].commitid = p->commitid;
            checked[i].known = true;
            return;
        }
    }
    if (live)
    {
        if (!index_read)
            n = lp_index_read(file, sp.songs, sp.max, &state);
        const bool fresh = n < 0;
        if (fresh)
            n = lp_index_build(file, sp.songs, sp.max, sp.in, sp.in_size,
                               &state);
        if (n < 0)
            return;
        if (!fresh)
            index = index_hash(n, &state);
        /* the iPod's own listed as Songs, by artist, its songs placed by
           lp_merge() as they come and go: its file has no column of its
           own, and its index made from it says none */
        if (own)
            state.sort = ITUNESDB_SORT_ARTIST;
        const uint64_t before = songs_hash(n);
        int kept;
        n = choose(rules, own, n, state.sort, &kept);
        /* through the limit's list, free after the choice */
        lp_merge(sp.songs, kept, n, state.sort, sp.chosen);
        /* an own one's index of no column, as lp_index_all() made it, written
           again with its column too */
        if (fresh || songs_hash(n) != before || (p->files && state.pending)
            || (own && index != index_hash(n, &state)) || raw)
        {
            /* through the limit's list, free until the next one's
               choice, or the block if that's larger */
            const size_t chosen = sp.max * sizeof(*sp.chosen);
            if ((raw || (p->files && !lp_in_file_order(sp.songs, n, &state)))
                && !lp_same_file(file, p->playing)
                && lp_write_file(file, sp.songs, n, &state,
                                 chosen > sp.in_size ? (void *)sp.chosen
                                                     : (void *)sp.in,
                                 MAX(chosen, sp.in_size)))
                raw = false;
            right = lp_index_write(file, sp.songs, n, &state);
            index = index_hash(n, &state);
        }
    }
    if (i < SMART_KNOWN && right && !raw)
    {
        checked[i].ratings = p->ratings;
        checked[i].plays = p->plays;
        checked[i].commitid = p->commitid;
        checked[i].known = true;
        checked[i].by_plays = by_plays;
        checked[i].dated = dated;
        checked[i].day = sp.today;
        checked[i].live = live;
        checked[i].rule = rule;
        checked[i].index = index;
    }
}

/* The i-th, the iPod's own of that record: its line read again if its file
   changed since the pass that found it, or its head was raw then, as it may
   be no longer, and its conditions made of it. One the database's memory
   isn't there for left as it is, not known, for a pass that has it; one by
   the date added without a clock, known so until there's one. */
static void own_run(const struct pass *p, int i, const char *file,
                    const struct own_record *rec)
{
    char *line = sp.fixed->line;
    long size;
    time_t time;
    bool live = lp_file_stamp(file, &size, &time);
    bool raw = rec->flags & OWN_RAW;
    if (live && ((uint32_t)size != rec->size || (uint32_t)time != rec->time
                 || raw))
    {
        live = own_read_line(file, sp.in, sp.in_size, &raw);
        if (live)
            strmemccpy(line, sp.in, sizeof(sp.fixed->line));
    }
    const uint64_t rule = fnv_bytes(fnv_bytes(FNV_START, file, strlen(file)),
                                    line, strlen(line));
    struct own_rules *own = &sp.fixed->own;
    live = live && own_parse(line, own);
    const bool dated = live && own->added;
    if (live && own_needs_ram(own) && !tagcache_finds_entries())
        return;
    if (dated && sp.today == DAY_NO_CLOCK)
        live = false;
    run_one(p, i, file, &own->limit, own, rule, live,
            live && own_by_plays(own), dated, raw);
}

/* Those of the rules file and the iPod's own not known to be right, or the
   one of that file only: each worked out from the numbers of the database
   in memory, into its index, and with files into its file too, but for the
   one the music is from, which it goes by places in. With Loading on the
   screen if show. */
static void run_rules(char *buf, size_t size, const char *only, bool files,
                      bool show)
{
    struct smart_head head = { 0, 0, 0 };
    int fd = open(SMART_FILE, O_RDONLY);
    if (fd >= 0 && (read(fd, &head, sizeof(head)) != sizeof(head)
                    || head.magic != SMART_MAGIC
                    || head.version != SMART_VERSION))
    {
        close(fd);
        fd = -1;
    }
    /* the own ones' places in checked[] are after Finder's */
    const uint32_t finder = fd >= 0 ? head.count : 0;
    slots_for(finder);
    struct own_head own_head = { 0, 0, 0, 0, 0 };
    const int ofd = own_open(&own_head);
    const uint32_t owns = ofd >= 0 ? own_head.count : 0;
    if (finder + owns == 0)
    {
        if (fd >= 0)
            close(fd);
        if (ofd >= 0)
            close(ofd);
        return;
    }

    /* the buffer: what the own ones have, the songs, a limit's, a byte each,
       a playlist's, and a block to read its file */
    const size_t per = sizeof(struct sp_entry) + sizeof(uint32_t) + 1
                       + sizeof(struct lp_song);
    const size_t block = SP_BLOCK;
    memset(&sp, 0, sizeof(sp));
    buf = (char *)ALIGN_UP((uintptr_t)buf, 8);
    if (size < SP_FIXED + block + 64 * per + 16)
        goto done;
    sp.fixed = (struct sp_fixed *)buf;
    sp.fixed->line[0] = '\0';
    sp.max = (size - SP_FIXED - block - 16) / per;
    sp.entries = (struct sp_entry *)(buf + SP_FIXED);
    sp.songs = (struct lp_song *)(sp.entries + sp.max);
    sp.chosen = (uint32_t *)(sp.songs + sp.max);
    sp.flags = (uint8_t *)(sp.chosen + sp.max);
    sp.in = (char *)(sp.flags + sp.max);
    sp.in_size = block;

    if (show)
        splash(0, ID2P(LANG_WAIT));
    /* the library as the pass reads it: changed meanwhile, KNOWN_FILE isn't
       gone by */
    const int commitid_before = tagcache_get_commitid();
    const long ratings_before = tagcache_runtime_generation(true);
    const long plays_before = tagcache_runtime_generation(false);
    if (!tagcache_read_entries(read_entry, NULL, false) || sp.overflow
        || sp.count == 0)
        goto done;
#if CONFIG_RTC
    {
        struct tm *tm = get_time();
        sp.now = valid_time(tm) ? (int64_t)mktime(tm) + MAC_EPOCH : 0;
    }
#endif
    sp.today = day_now();
    char playing[MAX_PATH];
    playing[0] = '\0';
    if (audio_status() & AUDIO_STATUS_PLAY)
        playlist_get_name(NULL, playing, sizeof(playing));

    const long ratings = tagcache_runtime_generation(true);
    const long plays = tagcache_runtime_generation(false);
    const int commitid = tagcache_get_commitid();
    /* A whole pass, at Updating Library: those KNOWN_FILE says were right
       of these numbers are still, if their records and indexes are as then.
       Into it again at the end. */
    struct known_key key;
    const bool keyed = !only && commitid == commitid_before
                       && ratings == ratings_before && plays == plays_before;
    if (keyed)
    {
        known_key_now(&key, commitid);
        known_load(&key, sp.in, sp.in_size);
    }
    const struct pass p = {
        .files = files, .keyed = keyed, .heads = !only, .ratings = ratings,
        .plays = plays, .commitid = commitid, .playing = playing,
    };
    char file[MAX_PATH];
    off_t pos = sizeof(head);
    struct smart_record rec;
    for (uint32_t i = 0; i < finder
                         && next_record(fd, &pos, &rec, file, sizeof(file)); i++)
    {
        if ((only && !lp_same_file(file, only)) || (!only && still_known(i)))
            continue;
        run_one(&p, i, file, &rec.rules, NULL, rule_hash(&rec, file),
                file_exists(file) && smart_rules_supported(&rec.rules),
                rules_by_plays(&rec.rules), false, false);
        library_update_poll();
        yield();
    }
    pos = sizeof(own_head);
    struct own_record orec;
    for (uint32_t j = 0; j < owns
                         && own_next(ofd, &pos, &orec, file, sizeof(file),
                                     sp.fixed->line); j++)
    {
        const int i = finder + j;
        if ((only && !lp_same_file(file, only)) || (!only && still_known(i)))
            continue;
        own_run(&p, i, file, &orec);
        library_update_poll();
        yield();
    }
    if (keyed)
        known_save(&key, finder + owns, sp.in, sp.in_size);
done:
    if (fd >= 0)
        close(fd);
    if (ofd >= 0)
        close(ofd);
}

/* one at a time: the import's, on the database's thread, and a screen's */
static void run(char *buf, size_t size, const char *only, bool files, bool show)
{
    static bool running;
    if (running)
        return;
    running = true;
    run_rules(buf, size, only, files, show);
    running = false;
}

void smart_update_after_import(void)
{
    const int count = tagcache_entry_count();
    if (count <= 0)
        return;
    /* each one looked at again, of the database just in */
    memset(checked, 0, sizeof(checked));
    const size_t size = (size_t)count * (sizeof(struct sp_entry)
                        + sizeof(uint32_t) + 1 + sizeof(struct lp_song))
                        + SP_FIXED + SP_BLOCK + 64;
    const int handle = core_alloc(size);
    if (handle <= 0)
        return;
    core_pin(handle);
    run(core_get_data(handle), size, NULL, true, false);
    core_unpin(handle);
    core_free(handle);
}

/* whether any isn't known to be right, without reading the database */
static bool any_unknown(const char *only)
{
    char file[MAX_PATH];
    bool unknown = false;
    const int fd = open(SMART_FILE, O_RDONLY);
    struct smart_head head;
    const bool rules = fd >= 0 && read(fd, &head, sizeof(head)) == sizeof(head)
                       && head.magic == SMART_MAGIC
                       && head.version == SMART_VERSION;
    const uint32_t finder = rules ? head.count : 0;
    slots_for(finder);
    if (rules)
    {
        off_t pos = sizeof(head);
        struct smart_record rec;
        for (uint32_t i = 0; i < head.count && !unknown
                             && next_record(fd, &pos, &rec, file, sizeof(file)); i++)
        {
            if (!only || lp_same_file(file, only))
                unknown = !still_known(i);
        }
    }
    if (fd >= 0)
        close(fd);
    struct own_head own_head;
    const int ofd = unknown ? -1 : own_open(&own_head);
    if (ofd >= 0)
    {
        off_t pos = sizeof(own_head);
        struct own_record rec;
        for (uint32_t j = 0; j < own_head.count && !unknown
                             && own_next(ofd, &pos, &rec, file, sizeof(file),
                                         NULL); j++)
        {
            if (!only || lp_same_file(file, only))
                unknown = !still_known(finder + j);
        }
        close(ofd);
    }
    return unknown;
}

void smart_update_at_boot(void)
{
    /* the file of the iPod's own lost or damaged, as with a new firmware:
       made again by the playlists' pass after this, which isn't skipped
       then */
    struct own_head own_head;
    const int ofd = own_open(&own_head);
    if (ofd >= 0)
        close(ofd);
    else
        lp_pass_due();
    if (!tagcache_finds_entries() || !any_unknown(NULL))
        return;
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf)
        return;
    cpu_boost(true);
    run(buf, size, NULL, false, false);
    cpu_boost(false);
}

void smart_update_found(void)
{
    if (!own_changed)
        return;
    own_changed = false;
    smart_update_at_boot();
}

bool smart_prepare(const char *file)
{
    if (!file || !tagcache_finds_entries() || !any_unknown(file))
        return false;
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf)
        return false;
    cpu_boost(true);
    run(buf, size, file, false, true);
    cpu_boost(false);
    return true;
}
