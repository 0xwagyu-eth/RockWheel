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
#include "misc.h"
#include "dir.h"
#include "genres.h"
#include "history_cache.h"
#include "metadata.h"
#include "metadata_parsers.h"
#include "button.h"
#include "backlight.h"
#include "viewport.h"
#include "settings.h"
#include "gui/transition.h"
#include "usb_screen.h"
#include "screen_access.h"
#include "thread.h"
#include "hang.h"
#include "health_log.h"
#include "smart_mix.h"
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
   by conditions of their own (below), are worked out with them. Each only
   as its songs are wanted, opened, played, queued or edited (the owner,
   2026-12-06: no work at boot nor at Updating Library): smart_prepare(). */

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
/* raised as an import begins and ends, on the database's thread: it writes
   the rules file and Finder's playlists again, each to be worked out again
   as it next opens (still_known()) */
static volatile unsigned smart_epoch;

void smart_import_begin(void)
{
    smart_epoch++;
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

void smart_forget(void)
{
    smart_epoch++;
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
    smart_epoch++;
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
       genre=Indie,Indie Pop   a genre of its genre's: a name of the genre
                               table (genres.h) is its shown genre, which
                               the tag's genres are looked up and split by,
                               so that "indie" and "Indie / Electronic"
                               are Indie too; and any name is the tag's
                               whole genre, as Music > Genres has it, the
                               case of a Latin letter aside, as the
                               database's
       family=Rock,Electronic  a genre of its genre's in that family of the
                               table, named by its own genre (the table's
                               family word); with genre one condition, met
                               by either
       artist=a,b              its artist or its album artist, the case of
                               a Latin letter aside
       years=2010-2019,2001    its year in one of them; a song of none, never
       added=30                added on one of the last 30 days by the
                               clock, today the first; never without a date
       rating=0,4,5            its stars, a half one down but half a
                               star one; 0 for none only
       plays=0, 1-4 or 10-     its plays, within
       idle=90                 its last play known, more than 90 days ago
                               by the clock; never without a clock
       limit=50                at most so many, chosen by
       order=random | most_played | least_played | highest_rated |
             lowest_rated | newest | oldest | least_recently_played
                               random without one; those alike in the
                               database's order, those without a date
                               added last by newest and by oldest, and
                               those never played first by the last
       mix=on                  a page of its own in Smart Mixes
                               (SMART_OWN_SHOWN), choosing no song; off
                               as none
   Music only, as iTunes makes a smart playlist new. A comma, a semicolon or
   a percent sign of a name is written %2C, %3B and %25. A key twice, or one
   or a value this version doesn't know, as a later one's may be, or a
   family without the table, leaves the playlist as its file has it. The
   editor (smart_editor.c) writes each list's values in order, ranges
   ascending.
   A line the firmware writes has OWN_PART_MAX bytes of them at most, so
   that every reader of a playlist passes over it whole as a comment; one
   made by hand may be longer, and is written so when its file next is
   (smart_own_copy_head()). What OWN_FILE keeps of them is the text
   joined: the same rules over other lines are the same. */
/* longer conditions, or more values of a key, as the editor never makes:
   not live */
#define OWN_LINE_MAX  SMART_OWN_LINE_MAX
#define OWN_NAMES_MAX SMART_OWN_VALUES_MAX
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

/* the table's shown genres a list can name, a bit each */
#define OWN_SHOWN_MAX 4096

struct own_rules {
    struct own_names genre, artist, family;
    struct name_seen artist_seen, albumartist_seen;
    /* genre's names that are the table's, as their shown genres, and
       family's, a bit each: those of a song's genres met (own_resolve()) */
    bool by_table;
    uint8_t shown[OWN_SHOWN_MAX / 8];
    uint32_t families;
    int years;
    int16_t year_from[OWN_YEARS_MAX], year_to[OWN_YEARS_MAX];
    int32_t added;          /* days, 0 for any */
    uint8_t stars;          /* bit n for n stars, bit 0 for none; 0 for any */
    bool plays;
    uint32_t plays_from, plays_to;
    int32_t idle;           /* days, 0 for any */
    struct smart_rules limit; /* its limit and order, as Finder's have them */
};

/* whether a genre string met the conditions, by its place in the genres'
   file (tagcache_sort_key()): as many places as the 13k library has
   strings, four times over */
#define GENRE_SEEN 1024

/* What a pass has for the own ones, in its buffer: the line, the conditions
   made of it, which point into it, and a tag's text read from memory; and
   for the genres, the table read in once (table_tried), the scratch of its
   calls, a string's genres and what each string gave */
struct sp_fixed {
    char line[OWN_LINE_MAX];
    char tag[TAGCACHE_BUFSZ];
    struct own_rules own;
    bool table_tried, table_ok;
    struct genre_table table;
    struct genre_work work;
    char values[1024];
    struct {
        int32_t key;
        int8_t met;         /* -1: no string's yet */
    } genre_seen[GENRE_SEEN];
    uint8_t table_data[GENRE_TABLE_ROOM];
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
    int total;                  /* the database's entries, as it began */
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

static void making_at(int percent);

static void entry_fill(struct sp_entry *e, int idx_id,
                       const struct tagcache_numbers *n)
{
    e->idx = idx_id;
    e->length = n->length;
    e->last = n->lastplayed >= LASTPLAYED_TIME ?
              (uint32_t)(n->lastplayed + MAC_EPOCH) : 0;
    e->plays = MIN(n->playcount, 0xffff);
    e->rating = MIN(n->rating, 10) * 10;
    static const uint8_t kinds[] = { 0x01, 0x04, 0x08 };
    e->kind = n->kind >= 0 && n->kind < 3 ? kinds[n->kind] : 0x01;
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
    entry_fill(&sp.entries[sp.count++], idx_id, n);
    /* the first part of Making Playlist's bar */
    if ((sp.count & 255) == 0 && sp.total > 0)
        making_at(30 * sp.count / sp.total);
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
        "order", "family", "idle", "mix" };
    enum { K_GENRE, K_ARTIST, K_YEARS, K_ADDED, K_RATING, K_PLAYS, K_LIMIT,
           K_ORDER, K_FAMILY, K_IDLE, K_MIX };
    static const char *const orders[] = {
        "random", "most_played", "least_played", "highest_rated",
        "lowest_rated", "newest", "oldest", "least_recently_played" };
    static const uint32_t sorts[] = {
        SORT_RANDOM, SORT_PLAYS, SORT_PLAYS | SORT_REVERSE, SORT_RATING,
        SORT_RATING | SORT_REVERSE, SORT_ADDED, SORT_ADDED | SORT_REVERSE,
        SORT_PLAYED | SORT_REVERSE };
    memset(o, 0, sizeof(*o));
    o->artist_seen.key = o->albumartist_seen.key = LONG_MIN;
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
                case K_FAMILY:
                {
                    struct own_names *n = k == K_GENRE ? &o->genre
                                          : k == K_ARTIST ? &o->artist
                                          : &o->family;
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
                case K_IDLE:
                    if (values > 1 || !number(v, &a) || a < 1)
                        return false;
                    if (k == K_ADDED)
                        o->added = a;
                    else
                        o->idle = a;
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
                case K_MIX:
                    if (values > 1 || (strcmp(v, "on") && strcmp(v, "off")))
                        return false;
                    break;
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

static bool own_by_plays(const struct own_rules *o)
{
    const uint32_t sort = o->limit.limit_sort & ~SORT_REVERSE;
    return o->plays || o->idle || (o->limit.check_limits
                        && (sort == SORT_PLAYS || sort == SORT_RANDOM
                            || sort == SORT_PLAYED));
}

static bool name_in(const struct own_names *n, const char *s);

static char *genre_id3_name(unsigned int n)
{
    return (char *)id3_get_num_genre(n);
}

bool smart_table_read(struct genre_table *t, uint8_t *data, size_t size)
{
    const int fd = open(HISTORY_GENRE_TABLE, O_RDONLY);
    if (fd < 0)
        return false;
    const ssize_t n = read(fd, data, size);
    close(fd);
    const bool ok = n > GENRE_TABLE_HEAD && (size_t)n < size
                    && genre_table_load(t, data, n)
                    && t->crc == crc_32(data + GENRE_TABLE_HEAD,
                                        n - GENRE_TABLE_HEAD, 0xffffffff);
    t->id3_name = genre_id3_name;
    return ok;
}

/* The genre table into the pass's room, once a pass: false without it, or
   damaged */
static bool table_load(struct sp_fixed *f)
{
    if (f->table_tried)
        return f->table_ok;
    f->table_tried = true;
    f->table_ok = smart_table_read(&f->table, f->table_data,
                                   sizeof(f->table_data));
    return f->table_ok;
}

/* A family by the name of its own genre (genre_table.family_word), the
   case of a Latin letter aside: -1 for none */
int smart_family_of(const struct genre_table *t, const char *name)
{
    for (int f = 0; f < GENRE_FAMILIES; f++)
    {
        const char *word = t->family_word[f] == GENRE_NO_SHOWN ? NULL
                           : genre_shown_name(t, t->family_word[f]);
        if (word && !strcasecmp(word, name))
            return f;
    }
    return -1;
}

/* The shown genre a name of the table is, as a list's genre names it: one
   found by the name itself, not by its ending nor a word in it; or
   GENRE_NO_SHOWN */
unsigned smart_shown_of(const struct genre_table *t, struct genre_work *w,
                        const char *name)
{
    const struct genre_found g = genre_lookup(t, w, name, strlen(name));
    return g.how == GENRE_HOW_NAME ? g.shown : GENRE_NO_SHOWN;
}

/* genre's and family's names as the table has them, the strings' places
   forgotten: false for a family without the table, or not its */
static bool own_resolve(struct sp_fixed *f, struct own_rules *o)
{
    for (int i = 0; i < GENRE_SEEN; i++)
        f->genre_seen[i].met = -1;
    o->by_table = false;
    memset(o->shown, 0, sizeof(o->shown));
    o->families = 0;
    if (!o->genre.count && !o->family.count)
        return true;
    /* without the table, the genres by their exact names alone */
    if (!table_load(f))
        return !o->family.count;
    for (int i = 0; i < o->family.count; i++)
    {
        const int family = smart_family_of(&f->table, o->family.name[i]);
        if (family < 0)
            return false;
        o->families |= 1u << family;
    }
    for (int i = 0; i < o->genre.count; i++)
    {
        const unsigned shown = smart_shown_of(&f->table, &f->work,
                                              o->genre.name[i]);
        if (shown < OWN_SHOWN_MAX)
            o->shown[shown / 8] |= 1u << (shown % 8);
    }
    o->by_table = true;
    return true;
}

/* whether one of a song's genres, as the table found it, meets them */
static bool found_met(const struct own_rules *o, struct genre_found g)
{
    return (g.shown < OWN_SHOWN_MAX
            && (o->shown[g.shown / 8] & 1u << (g.shown % 8)))
           || (g.family < GENRE_FAMILIES && (o->families & 1u << g.family));
}

/* whether a song's genre string meets them: by its whole name, else by
   each of its genres in the table */
static bool genre_string_met(struct sp_fixed *f, const struct own_rules *o,
                             const char *s)
{
    if (name_in(&o->genre, s))
        return true;
    if (!o->by_table)
        return false;
    const int n = genre_split(&f->table, &f->work, s, strlen(s), f->values,
                              sizeof(f->values), NULL);
    const char *v = f->values;
    for (int i = 0; i < n; i++, v += strlen(v) + 1)
    {
        if (found_met(o, genre_lookup(&f->table, &f->work, v, strlen(v))))
            return true;
    }
    return false;
}

/* the same of a song, each string worked out once a list, by its place */
static bool genre_met(struct sp_fixed *f, const struct own_rules *o, int idx)
{
    const long key = tagcache_sort_key(idx, tag_genre);
    unsigned slot = ((uint32_t)key * 2654435761u) >> 22;
    for (int probe = 0; probe < 8; probe++, slot = (slot + 1) % GENRE_SEEN)
    {
        if (f->genre_seen[slot].met >= 0 && f->genre_seen[slot].key == key)
            return f->genre_seen[slot].met;
        if (f->genre_seen[slot].met < 0)
            break;
    }
    const bool met = tagcache_get_string(idx, tag_genre, f->tag, sizeof(f->tag))
                     && genre_string_met(f, o, f->tag);
    if (f->genre_seen[slot].met < 0)
    {
        f->genre_seen[slot].key = key;
        f->genre_seen[slot].met = met;
    }
    return met;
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

/* a song's year in one of theirs */
static bool years_met(const struct own_rules *o, long year)
{
    int i = 0;
    while (i < o->years && (year < o->year_from[i] || year > o->year_to[i]))
        i++;
    return i < o->years;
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
    if (o->idle && (!sp.now || !e->last
                    || (int64_t)e->last > sp.now - (int64_t)o->idle * 86400))
        return false;
    if (o->years && !years_met(o, tagcache_get_numeric_ram(e->idx, tag_year)))
        return false;
    if (o->added)
    {
        const long added = tagcache_get_numeric_ram(e->idx, tag_dateadded);
        if (added <= 0 || added / 86400 <= sp.today - o->added)
            return false;
    }
    if ((o->genre.count || o->family.count)
        && !genre_met(sp.fixed, o, e->idx))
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
        /* from memory, which a pass has (run()) */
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
                making_at(30 + 20 * i / sp.count);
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

/* When each was last worked out, as of this boot: the database's commit and
   the changes to ratings and to plays then, by its place in the rules file,
   the iPod's own after them by theirs in OWN_FILE. Opened again while they
   are the same, its index as that left it (smart_index_written()) and
   current, and for one by the date added the day, it isn't worked out
   again; one by ratings alone not after a song played. Lost at a switch
   off: each is worked out as it first opens after a boot. */
#define SMART_KNOWN 64
static struct {
    long ratings, plays;
    int commitid;           /* of the database then: a commit has other songs */
    unsigned epoch;         /* smart_epoch then */
    uint64_t path;          /* itunesdb_path_hash() of its file */
    bool known, by_plays;
    /* one of the iPod's own by the date added, right on that day only */
    bool dated;
    int32_t day;
} checked[SMART_KNOWN];
/* the first of the iPod's own in it, after Finder's, as the last look had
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

/* Which files OWN_FILE has, by their paths' hashes, for the catalogue's
   marks (smart_own_listed()): read as first asked, again after it's
   written; those past OWN_LISTED_MAX unmarked */
#define OWN_LISTED_MAX 128
static struct {
    bool read;
    int count;
    uint64_t path[OWN_LISTED_MAX];
} own_listed;

/* the iPod's own in checked[] looked at again: OWN_FILE changed, their
   places in it maybe others' now, as with one new before them */
static void own_slots_reset(void)
{
    for (uint32_t i = own_slot; i < SMART_KNOWN; i++)
        checked[i].known = false;
    own_listed.read = false;
}

void smart_index_written(const char *file)
{
    const uint64_t path = itunesdb_path_hash(file);
    for (int i = 0; i < SMART_KNOWN; i++)
    {
        if (checked[i].path == path)
            checked[i].known = false;
    }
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
    for (int i = 0; r->check_rules && i < r->count && i < SMART_RULES_MAX; i++)
    {
        if (r->rule[i].field == F_PLAYCOUNT || r->rule[i].field == F_LASTPLAYED)
            return true;
    }
    return false;
}

static bool still_known(int i)
{
    return i >= 0 && i < SMART_KNOWN && checked[i].known
           && checked[i].epoch == smart_epoch
           && checked[i].commitid == tagcache_get_commitid()
           && checked[i].ratings == tagcache_runtime_generation(true)
           && (!checked[i].by_plays
               || checked[i].plays == tagcache_runtime_generation(false))
           && (!checked[i].dated || checked[i].day == day_now());
}

/* the place of each in the rules file, from the second on; a record of
   more rules than smart_import_note() writes is of a damaged file */
static bool next_record(int fd, off_t *pos, struct smart_record *rec,
                        char *file, size_t size)
{
    if (lseek(fd, *pos, SEEK_SET) != *pos
        || read(fd, rec, sizeof(*rec)) != sizeof(*rec)
        || rec->rules.count > SMART_RULES_MAX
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
   Updating Library's whole pass over the playlists (smart_own_begin()), and
   kept so as one is made or edited, renamed, moved or deleted on the iPod
   (own_rewrite()); made again if lost, as a cache is, that pass not skipped
   then. */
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
   as one made by hand may: written as the firmware writes it as it next
   opens, if live (run_one()) */
#define OWN_RAW 1

/* the file's head as this firmware last wrote or read it: read again at
   Updating Library's check (smart_own_check()), as USB may have changed
   it; and the changes since the boot, by which Smart Mixes' pages of them
   are checked again (smart_own_generation()) */
static struct {
    bool known;
    uint32_t count;
    uint64_t sum;
} own_stamp;
static unsigned own_writes;

static void own_stamped(const struct own_head *h)
{
    own_stamp.known = true;
    own_stamp.count = h->count;
    own_stamp.sum = h->sum;
    own_writes++;
}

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

/* the record at pos, its line into line if not NULL; without, the file is
   left at the line's start */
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

/* A record into w, its sum and count into head: its line from line, or
   copied from fd, where own_next() left it */
static bool own_put(struct fw *w, struct own_head *head,
                    const struct own_record *rec, const char *path,
                    const char *line, int fd)
{
    head->sum = fnv_bytes(fnv_bytes(head->sum, rec, sizeof(*rec)), path,
                          rec->path_len);
    head->count++;
    bool ok = fw_put(w, rec, sizeof(*rec)) && fw_put(w, path, rec->path_len);
    if (line)
    {
        head->sum = fnv_bytes(head->sum, line, rec->line_len);
        return ok && fw_put(w, line, rec->line_len);
    }
    char block[128];
    for (uint32_t left = rec->line_len; ok && left > 0; )
    {
        const ssize_t n = read(fd, block, MIN(left, sizeof(block)));
        ok = n > 0 && fw_put(w, block, n);
        if (ok)
        {
            head->sum = fnv_bytes(head->sum, block, n);
            left -= n;
        }
    }
    return ok;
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

/* "#EXTM3U" and its end, the first line of every one of them */
static bool head_first(struct head_in *h)
{
    int c = head_starts(h, "#EXTM3U") ? head_byte(h) : -1;
    if (c == '\r')
        c = head_byte(h);
    return c == '\n';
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
    bool ok = head_first(&h) && head_starts(&h, SMART_OWN_HEAD);
    int c;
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

bool smart_own_read(const char *file, char *buf, size_t size)
{
    bool raw;
    return own_read_line(file, buf, size, &raw);
}

bool smart_own_is(const char *file)
{
    char block[64];
    struct head_in h = { .fd = open_utf8(file, O_RDONLY), .block = block,
                         .size = sizeof(block) };
    if (h.fd < 0)
        return false;
    const bool is = head_first(&h) && head_starts(&h, SMART_OWN_MARK);
    close(h.fd);
    return is;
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

bool smart_own_seen(const char *file, long size, long time, char *buf,
                    size_t buf_size)
{
    bool raw;
    if (!own_read_line(file, buf, buf_size, &raw))
        return false;
    if (own_out.fd < 0 || !own_out_ok)
        return true;
    const struct own_record rec = {
        .path_len = strlen(file), .line_len = strlen(buf),
        .size = size, .time = time, .flags = raw ? OWN_RAW : 0,
    };
    own_out_ok = own_put(&own_out, &own_out_head, &rec, file, buf, -1);
    return true;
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
        own_slots_reset();
        own_stamped(&own_out_head);
    }
}

/* whether OWN_FILE, open as fd with its head h, has file's record, or may
   have it, damaged past where it's read to */
static bool own_has(int fd, const struct own_head *h, const char *file)
{
    char path[MAX_PATH];
    off_t pos = sizeof(*h);
    struct own_record rec;
    for (uint32_t i = 0; i < h->count; i++)
    {
        if (!own_next(fd, &pos, &rec, path, sizeof(path), NULL)
            || lp_same_file(path, file))
            return true;
    }
    return false;
}

/* OWN_FILE written again, on the screen's thread, as one of the iPod's own is
   made, edited, renamed, moved or deleted there: from's record with its path
   to, or left out without to; and with add, its record last, its line line
   and its file's size and time now, any record it had left out. Not written
   if nothing changed, as for any other playlist's from, which is read for
   alone. Lost or damaged, made of add alone, if any, and the next pass over
   the playlists made whole for the others (lp_pass_due()). False if it
   should have been written and wasn't. */
static bool own_rewrite(const char *from, const char *to, const char *add,
                        const char *line)
{
    struct own_head old;
    const int fd = own_open(&old);
    if (fd < 0)
    {
        lp_pass_due();
        if (!add)
            return true;
    }
    else if (!add && !own_has(fd, &old, from))
    {
        close(fd);
        return true;
    }
    struct own_head head = {
        .magic = OWN_MAGIC, .version = OWN_VERSION, .sum = FNV_START,
    };
    struct fw w;
    bool ok = fw_open(&w, OWN_FILE, FW_CACHE, NULL, 0)
              && fw_put(&w, &head, sizeof(head));
    bool changed = fd < 0;
    char path[MAX_PATH];
    off_t pos = sizeof(old);
    struct own_record rec;
    for (uint32_t i = 0; ok && fd >= 0 && i < old.count; i++)
    {
        ok = own_next(fd, &pos, &rec, path, sizeof(path), NULL);
        if (!ok)
            break;
        const char *now = path;
        if ((from && lp_same_file(path, from))
            || (add && lp_same_file(path, add)))
        {
            now = add && lp_same_file(path, add) ? NULL : to;
            changed = true;
        }
        if (!now)
            continue;
        struct own_record out = rec;
        out.path_len = strlen(now);
        ok = own_put(&w, &head, &out, now, NULL, fd);
    }
    if (fd >= 0)
        close(fd);
    long size = 0;
    time_t time = 0;
    if (ok && add)
    {
        ok = lp_file_stamp(add, &size, &time);
        const struct own_record rec = {
            .path_len = strlen(add), .line_len = strlen(line),
            .size = size, .time = time,
        };
        ok = ok && own_put(&w, &head, &rec, add, line, -1);
        changed = true;
    }
    ok = ok && (!changed
                || (fw_seek(&w, 0) && fw_put(&w, &head, sizeof(head))));
    const bool placed = fw_close(&w, ok && changed);
    if (placed)
    {
        own_slots_reset();
        own_stamped(&head);
    }
    return ok && (placed || !changed);
}

void smart_own_moved(const char *from, const char *to)
{
    own_rewrite(from, to, NULL, NULL);
    /* and its page in Smart Mixes, if it has one, with it */
    smart_mix_own_moved(from, to);
}

unsigned smart_own_generation(void)
{
    return own_writes;
}

/* whether a line has the key and value kv, "mix=on", or the key k, "idle":
   parts between ';', as own_parse() reads them */
static bool line_has(const char *line, const char *kv, const char *k)
{
    const size_t kv_len = kv ? strlen(kv) : 0, k_len = k ? strlen(k) : 0;
    for (const char *p = line; p; )
    {
        const char *end = strchr(p, ';');
        const size_t len = end ? (size_t)(end - p) : strlen(p);
        if ((kv && len == kv_len && !strncmp(p, kv, len))
            || (k && len > k_len && p[k_len] == '=' && !strncmp(p, k, k_len)))
            return true;
        p = end ? end + 1 : NULL;
    }
    return false;
}

bool smart_line_shown(const char *line)
{
    return line_has(line, SMART_OWN_SHOWN, NULL);
}

bool smart_line_dated(const char *line)
{
    return line_has(line, NULL, "added") || line_has(line, NULL, "idle");
}

int smart_own_shown(char *buf, size_t size,
                    void (*each)(const char *path, const char *line,
                                 void *data),
                    void *data)
{
    int n = 0;
    struct own_head head;
    const int fd = size >= OWN_LINE_MAX ? own_open(&head) : -1;
    char path[MAX_PATH];
    off_t pos = sizeof(head);
    struct own_record rec;
    for (uint32_t i = 0; fd >= 0 && i < head.count
                         && own_next(fd, &pos, &rec, path, sizeof(path), buf);
         i++)
    {
        if (!smart_line_shown(buf))
            continue;
        n++;
        if (each)
            each(path, buf, data);
    }
    if (fd >= 0)
        close(fd);
    return n;
}

bool smart_own_listed(const char *file)
{
    if (!own_listed.read)
    {
        own_listed.read = true;
        own_listed.count = 0;
        struct own_head head;
        const int fd = own_open(&head);
        char path[MAX_PATH];
        off_t pos = sizeof(head);
        struct own_record rec;
        for (uint32_t i = 0; fd >= 0 && i < head.count
                             && own_listed.count < OWN_LISTED_MAX
                             && own_next(fd, &pos, &rec, path, sizeof(path),
                                         NULL); i++)
            own_listed.path[own_listed.count++] = itunesdb_path_hash(path);
        if (fd >= 0)
            close(fd);
    }
    const uint64_t hash = itunesdb_path_hash(file);
    for (int i = 0; i < own_listed.count; i++)
    {
        if (own_listed.path[i] == hash)
            return true;
    }
    return false;
}

/* "Making Playlist", while one opened is worked out and that takes long: the
   theme's Updating Library screen (usb_screen.c) with those words and a bar,
   the whole screen, on the screen's thread. Drawn only once a quarter second
   has gone and as long again is still to come, by how far the work is, so
   that a quicker one never flashes; then its bar as it moves, and the
   Classics' arrows a step on as on the sync screen, at the first call here
   half a second after the last step (library_screen_turn()): the work's
   progress comes every 256 songs it reads, counts or chooses and every 64 it
   writes, Smart Mixes' rows call after each row made, and a mix's start calls
   again between the steps after its writing. While the thread waits for the
   disk or for the music to start, nothing can turn them. Each call on the
   making's thread, shown or not, also tells the hang catcher that the
   thread goes on (hang_ui_alive()): a making calls in bounded stretches, so
   only one that stops calling for HANG_UI_AWAY_S is taken for a hang. The
   screen under it is the caller's to draw again, whole. */
static struct {
    bool on;                /* this pass may show it */
    bool shown;
    long start;
    int percent;
    /* the making's thread; 0, which no thread is, from making_end() to the
       next begin. The silent making entries_ready() begins for the editor's
       counts has no end: the UI thread's stays until the next begin, the
       calls meanwhile those of the UI's own bounded loops */
    unsigned int thread;
    /* the last call and the longest time between two since the making
       began, for Making Mix's line in health.log (smart_making_end()) */
    long stepped, gap;
    int from, to;           /* the part of the bar of the work now */
    /* Making Mix's, over all a mix's making takes (smart_making_begin()):
       the part of its bar the work now has, each playlist worked out
       within it */
    bool outer;
    int lo, hi;
    /* or Shuffle Songs' words (smart_making_begin_as()), and its line under
       the bar */
    const char *words;
    char line[64];
} making;

/* the screen's one call of usb_screen.c's: its words without Updating
   Library's "(k / n)" of steps, and the line under the bar, if any */
static void making_draw(int percent)
{
    const char *words = making.words ? making.words
        : (const char *)str(making.outer ? LANG_MAKING_MIX : LANG_MAKING_PLAYLIST);
#ifdef USB_IPOD_IDENTITY
    library_screen_show(words, making.line, percent, 0, 0);
#else
    (void)percent;
    splashf(0, "%s", words);
#endif
}

static void making_begin(bool on)
{
    memset(&making, 0, sizeof(making));
    making.on = on;
    making.start = making.stepped = current_tick;
    making.thread = thread_self();
}

static void making_at(int percent)
{
    if (thread_self() != making.thread)
        return;
    /* the thread goes on, for the hang catcher, where a call of another
       thread than the UI's does nothing (hang_ui_alive()) */
    hang_ui_alive();
    making.gap = MAX(making.gap, current_tick - making.stepped);
    making.stepped = current_tick;
    if (!making.on)
    {
        /* one unseen under Updating Library's screen, as Smart Mixes'
           table is made: its arrows a step on, as other steps turn them */
        library_update_poll();
        return;
    }
    if (making.outer)
        percent = making.lo + (making.hi - making.lo) * MAX(percent, 0) / 100;
    percent = MAX(making.percent, MIN(percent, 99));
    if (!making.shown)
    {
        const long gone = current_tick - making.start;
        if (gone < HZ / 4 || percent <= 0
            || (int64_t)gone * (100 - percent) / percent < HZ / 4)
            return;
        making.shown = true;
        making.percent = percent;
        /* not a slide begun from the screen before: this one is shown now */
        transition_drop();
        FOR_NB_SCREENS(i)
            viewportmanager_theme_enable(i, false, NULL);
        making_draw(percent);
        return;
    }
#ifdef USB_IPOD_IDENTITY
    if (percent != making.percent)
        library_screen_bar(percent);
    library_screen_turn();
#endif
    making.percent = percent;
}

/* the part of the bar the work next goes over */
static void making_part(int from, int to)
{
    making.from = from;
    making.to = to;
    making_at(from);
}

/* the playlists' writes, as lp_set_progress() gives them */
static void making_progress(int done, int total)
{
    if (total > 0)
        making_at(making.from + (making.to - making.from) * done / total);
}

/* true if it was shown */
static bool making_end(void)
{
    const bool shown = making.shown;
    if (shown)
    {
        /* as Updating Library's own screen ends (library_work_shown()) */
#if LCD_DEPTH > 1
        lcd_set_background(UI_SETTINGS_GROUND);
        lcd_set_foreground(UI_SETTINGS_TEXT);
#endif
        lcd_clear_display();
        FOR_NB_SCREENS(i)
            viewportmanager_theme_undo(i, true);
    }
    memset(&making, 0, sizeof(making));
    return shown;
}

/* What a pass has for the one it works out: its file written too, in a pass
   to play it; and the library as it read it */
struct pass {
    bool files;
    long ratings, plays;
    int commitid;
    unsigned epoch;
    const char *playing;
};

/* The i-th, by its rules, or by own's conditions and their limit in rules
   for one of the iPod's own: worked out into its index, and its file as the
   pass says. Not live, one gone or of rules not worked out here: nothing to
   do, known so. raw, one of the iPod's own whose head isn't in the
   firmware's form (OWN_RAW): its file written, even in its order; until it
   is, as while the music is from it, left not known. */
static void run_one(const struct pass *p, int i, const char *file,
                    const struct smart_rules *rules, struct own_rules *own,
                    bool live, bool by_plays, bool dated, bool raw)
{
    bool right = true;
    raw = raw && live;
    if (live)
    {
        struct lp_state state;
        int n = lp_index_read(file, sp.songs, sp.max, &state);
        const bool fresh = n < 0;
        if (fresh)
            n = lp_index_build(file, sp.songs, sp.max, sp.in, sp.in_size,
                               &state);
        if (n < 0)
            return;
        const uint64_t index = fresh ? 0 : index_hash(n, &state);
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
            const bool write = (raw || (p->files
                                        && !lp_in_file_order(sp.songs, n,
                                                             &state)))
                               && !lp_same_file(file, p->playing);
            making_part(50, write ? 90 : 100);
            if (write && lp_write_file(file, sp.songs, n, &state,
                                       chosen > sp.in_size ? (void *)sp.chosen
                                                           : (void *)sp.in,
                                       MAX(chosen, sp.in_size)))
                raw = false;
            making_part(write ? 90 : 50, 100);
            right = lp_index_write(file, sp.songs, n, &state);
        }
    }
    /* after the index's write, which smart_index_written() is told of */
    if (i >= 0 && i < SMART_KNOWN && right && !raw)
    {
        checked[i].ratings = p->ratings;
        checked[i].plays = p->plays;
        checked[i].commitid = p->commitid;
        checked[i].epoch = p->epoch;
        checked[i].path = itunesdb_path_hash(file);
        checked[i].known = true;
        checked[i].by_plays = by_plays;
        checked[i].dated = dated;
        checked[i].day = sp.today;
    }
}

/* The i-th, the iPod's own of that record: its line read again if its file
   changed since the register was written, or its head was raw then, as it
   may be no longer, and its conditions made of it. One by the date added
   without a clock, known so until there's one. */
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
    struct own_rules *own = &sp.fixed->own;
    live = live && own_parse(line, own) && own_resolve(sp.fixed, own);
    const bool dated = live && (own->added || own->idle);
    if (dated && sp.today == DAY_NO_CLOCK)
        live = false;
    run_one(p, i, file, &own->limit, own, live, live && own_by_plays(own),
            dated, raw);
}

/* The buffer laid out for a pass: what the own ones have, the songs, a
   limit's, a byte each, a playlist's, and a block to read its file; false
   if it's too small */
static bool sp_room(char *buf, size_t size)
{
    const size_t per = sizeof(struct sp_entry) + sizeof(uint32_t) + 1
                       + sizeof(struct lp_song);
    memset(&sp, 0, sizeof(sp));
    char *at = (char *)ALIGN_UP((uintptr_t)buf, 8);
    if (size < (size_t)(at - buf) + SP_FIXED + SP_BLOCK + 64 * per + 16)
        return false;
    size -= at - buf;
    sp.fixed = (struct sp_fixed *)at;
    sp.fixed->line[0] = '\0';
    sp.fixed->table_tried = false;
    sp.max = (size - SP_FIXED - SP_BLOCK - 16) / per;
    sp.entries = (struct sp_entry *)(at + SP_FIXED);
    sp.songs = (struct lp_song *)(sp.entries + sp.max);
    sp.chosen = (uint32_t *)(sp.songs + sp.max);
    sp.flags = (uint8_t *)(sp.chosen + sp.max);
    sp.in = (char *)(sp.flags + sp.max);
    sp.in_size = SP_BLOCK;
    sp.total = tagcache_entry_count();
    return true;
}

/* the clock now, for the rules by dates */
static void sp_clock(void)
{
#if CONFIG_RTC
    struct tm *tm = get_time();
    sp.now = valid_time(tm) ? (int64_t)mktime(tm) + MAC_EPOCH : 0;
#endif
    sp.today = day_now();
}

/* The editor's counts, through the caller's buffer: the songs' numbers read
   once and kept while the plugin buffer isn't handed out again
   (plugin_buffer_gen(): another user writes over them) and the library is
   as then */
static struct {
    const char *buf;
    size_t size;
    unsigned int gen;
    int commitid;
    long ratings, plays;
    unsigned epoch;
    bool ready;
} counted;

/* whether what counted read is there still: the plugin buffer not handed
   out since */
static bool counted_there(void)
{
    return counted.ready && counted.gen == plugin_buffer_gen();
}

/* file's place among them, its slot in checked[]: Finder's by the rules
   file, then the iPod's own by OWN_FILE; and its record's place in that
   file, OWN_FILE's if own. -1 if it's neither. */
static int slot_of(const char *file, off_t *pos, bool *own)
{
    char path[MAX_PATH];
    int slot = -1;
    struct smart_head head;
    const int fd = open(SMART_FILE, O_RDONLY);
    const bool rules = fd >= 0 && read(fd, &head, sizeof(head)) == sizeof(head)
                       && head.magic == SMART_MAGIC
                       && head.version == SMART_VERSION;
    const uint32_t finder = rules ? head.count : 0;
    slots_for(finder);
    off_t at = sizeof(head);
    struct smart_record rec;
    for (uint32_t i = 0; rules && slot < 0 && i < head.count; i++)
    {
        const off_t was = at;
        if (!next_record(fd, &at, &rec, path, sizeof(path)))
            break;
        if (lp_same_file(path, file))
        {
            slot = i;
            *pos = was;
            *own = false;
        }
    }
    if (fd >= 0)
        close(fd);
    if (slot >= 0)
        return slot;
    struct own_head oh;
    const int ofd = own_open(&oh);
    at = sizeof(oh);
    struct own_record orec;
    for (uint32_t j = 0; ofd >= 0 && slot < 0 && j < oh.count; j++)
    {
        const off_t was = at;
        if (!own_next(ofd, &at, &orec, path, sizeof(path), NULL))
            break;
        if (lp_same_file(path, file))
        {
            slot = finder + j;
            *pos = was;
            *own = true;
        }
    }
    if (ofd >= 0)
        close(ofd);
    return slot;
}

/* The one at slot, whose record is at pos: worked out from the numbers of
   the database in memory, into its index, and with files into its file
   too, but for the one the music is from, which it goes by places in */
static void run_rules(char *buf, size_t size, const char *file, int slot,
                      off_t pos, bool own, bool files)
{
    counted.ready = false;
    if (!sp_room(buf, size))
        return;
    /* the library as the pass reads it: changed meanwhile, the stamps
       taken before say so */
    const struct pass p = {
        .files = files, .ratings = tagcache_runtime_generation(true),
        .plays = tagcache_runtime_generation(false),
        .commitid = tagcache_get_commitid(), .epoch = smart_epoch,
    };
    making_part(0, 30);
    if (!tagcache_read_entries(read_entry, NULL, false) || sp.overflow
        || sp.count == 0)
        return;
    sp_clock();
    char playing[MAX_PATH];
    playing[0] = '\0';
    if (audio_status() & AUDIO_STATUS_PLAY)
        playlist_get_name(NULL, playing, sizeof(playing));
    struct pass q = p;
    q.playing = playing;
    char path[MAX_PATH];
    lp_set_progress(making_progress);
    if (!own)
    {
        const int fd = open(SMART_FILE, O_RDONLY);
        struct smart_record rec;
        if (fd >= 0 && next_record(fd, &pos, &rec, path, sizeof(path))
            && lp_same_file(path, file))
            run_one(&q, slot, path, &rec.rules, NULL,
                    file_exists(path) && smart_rules_supported(&rec.rules),
                    rules_by_plays(&rec.rules), false, false);
        if (fd >= 0)
            close(fd);
    }
    else
    {
        struct own_head oh;
        const int ofd = own_open(&oh);
        struct own_record orec;
        if (ofd >= 0
            && own_next(ofd, &pos, &orec, path, sizeof(path), sp.fixed->line)
            && lp_same_file(path, file))
            own_run(&q, slot, path, &orec);
        if (ofd >= 0)
            close(ofd);
    }
    lp_set_progress(NULL);
}

/* One at a time: a run within a run, as from an event answered under it,
   leaves it as it is */
static bool running;

/* file, if it's one of them and not known to be right, worked out through
   the plugin buffer, on the screen's thread, Making Playlist shown if it
   takes long: true if it was */
/* the passes run() began since the boot: whether sp is of the one just
   asked for (smart_own_write()) */
static unsigned run_passes;

static bool run(const char *file, bool files)
{
    if (running || !file || !file[0] || !tagcache_finds_entries())
        return false;
    off_t pos = 0;
    bool own = false;
    const int slot = slot_of(file, &pos, &own);
    if (slot < 0
        || (still_known(slot) && lp_index_read(file, NULL, 0, NULL) >= 0))
        return false;
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf)
        return false;
    running = true;
    run_passes++;
    const long start = current_tick;
    /* within a mix's making, its screen's: its part of the bar */
    const bool outer = making.outer;
    if (!outer)
        making_begin(true);
    cpu_boost(true);
    run_rules(buf, size, file, slot, pos, own, files);
    cpu_boost(false);
    running = false;
    if (outer)
        return false;
    const bool shown = making_end();
    /* how long one took that showed Making Playlist, for its owner to
       send: its songs, not its name */
    if (shown)
        health_note("smart playlist made in %ld ms, of %d songs read",
                    (current_tick - start) * 1000 / HZ, sp.count);
    return shown;
}

void smart_own_check(void)
{
    /* the file of the iPod's own lost or damaged, as with a new firmware:
       made again by the playlists' pass after this, which isn't skipped
       then */
    struct own_head own_head;
    const int ofd = own_open(&own_head);
    /* and its head as it is now, as USB may have left it: one other than
       this firmware knew of is a change of it */
    const bool was = own_stamp.known;
    const uint32_t was_count = own_stamp.count;
    const uint64_t was_sum = own_stamp.sum;
    own_stamp.known = ofd >= 0;
    if (ofd >= 0)
    {
        close(ofd);
        own_stamp.count = own_head.count;
        own_stamp.sum = own_head.sum;
    }
    else
        lp_pass_due();
    if (was != own_stamp.known
        || (was && (was_count != own_stamp.count || was_sum != own_stamp.sum)))
        own_writes++;
    own_listed.read = false;
}

bool smart_prepare(const char *file, bool files)
{
    return run(file, files);
}

static long mix_making_start;

static void mix_making_begin(bool shown)
{
    making_begin(shown);
    making.outer = true;
    making.hi = 100;
    mix_making_start = current_tick;
    /* boosted to its end, as a playlist's working out is (run()): the
       iPod's CPU runs at 30 MHz unboosted, at 80 boosted. Each begin's boost
       ends in its smart_making_end() */
    cpu_boost(true);
}

void smart_making_begin(void)
{
    mix_making_begin(true);
}

void smart_making_begin_unseen(void)
{
    mix_making_begin(false);
}

void smart_making_begin_as(const char *words, const char *line)
{
    mix_making_begin(true);
    making.words = words;
    strmemccpy(making.line, line ? line : "", sizeof(making.line));
}

bool smart_making_shown(void)
{
    return making.shown;
}

void smart_making_span(int lo, int hi)
{
    making.lo = lo;
    making.hi = hi;
    making.from = 0;
    making.to = 100;
    making_at(0);
}

void smart_making_at(int percent)
{
    making_at(percent);
}

bool smart_making_end(const char *what)
{
    /* the begin's boost, whatever the making's state now */
    cpu_boost(false);
    if (!making.outer)
        return false;
    /* the longest time the making went between two steps (making_at()),
       from its start to its end: each a chance to turn the arrows once the
       screen shows, and the hang catcher's sign that the thread goes on. A
       turn comes at the first step 0.45 s after the last turn, so the
       arrows may stand still for up to that much longer */
    const long gap = MAX(making.gap, current_tick - making.stepped);
    const bool shown = making_end();
    /* as a list's, for its owner to send; none for what NULL */
    if (shown && what)
        health_note("%s made in %ld ms, at most %ld ms between steps", what,
                    (current_tick - mix_making_start) * 1000 / HZ,
                    gap * 1000 / HZ);
    return shown;
}

bool smart_own_playing(const char *file)
{
    char playing[MAX_PATH];
    return (audio_status() & AUDIO_STATUS_PLAY)
           && playlist_get_name(NULL, playing, sizeof(playing))
           && lp_same_file(file, playing);
}

bool smart_own_write(const char *file, const char *line)
{
    if (smart_own_playing(file))
        return false;
    /* whether its page in Smart Mixes is to be made again: told before the
       plugin buffer is taken, which line may be in */
    const bool page = smart_mix_own_due(file, line);
    /* its head of these conditions, and none of its songs yet: those it
       has are chosen again, as of a playlist new */
    struct fw w;
    struct head_out h = { .out = &w, .first = true };
    bool ok = fw_open(&w, file, FW_KEEP, NULL, 0)
              && fw_put(&w, "#EXTM3U\n", 8);
    for (const char *c = line; ok && *c; c++)
        ok = head_put(&h, *c);
    ok = ok && head_line(&h, h.len);
    if (!fw_close(&w, ok))
        return false;
    /* its record not written: Failed, though the file is, which the next
       pass over the playlists finds and records */
    if (!own_rewrite(NULL, NULL, file, line))
    {
        lp_pass_due();
        splashf(HZ, "%s", str(LANG_FAILED));
    }
    /* its songs at once, its file too: a car finds it whole, as it lists
       the iPod's playlists from their files */
    if (!page)
    {
        run(file, true);
        smart_mix_own_made(file, false);
        return true;
    }
    /* and its page in Smart Mixes (the owner's decision, 2026-12-08), under
       the same Making Playlist, a user's action: the songs' part of the bar
       first, then the page's */
    const long start = current_tick;
    smart_making_begin_as(str(LANG_MAKING_PLAYLIST), NULL);
    smart_making_span(0, 70);
    const unsigned passes = run_passes;
    run(file, true);
    /* the songs its pass read, none if run() made none, sp then of
       another */
    const int read = run_passes != passes ? sp.count : -1;
    const long songs = current_tick - start;
    smart_making_span(70, 100);
    smart_mix_own_made(file, true);
    /* as run()'s line, for its owner to send, with the page's part */
    if (smart_making_end(NULL))
    {
        const long page = (current_tick - start - songs) * 1000 / HZ;
        if (read >= 0)
            health_note("smart playlist made in %ld ms, of %d songs read, "
                        "its Smart Mixes page in %ld ms more",
                        songs * 1000 / HZ, read, page);
        else
            health_note("smart playlist's Smart Mixes page made in %ld ms",
                        page);
    }
    return true;
}

/* the ticks entries_ready()'s last call took to read, 0 if it didn't */
static long read_took;

long smart_read_ticks(void)
{
    return read_took;
}

/* The songs' numbers in buf, read once and kept while it's the same buffer
   and the library is as then: false if they can't be. Within a mix's
   making, its bar goes on as they're read */
static bool entries_ready(char *buf, size_t size)
{
    read_took = 0;
    if (running || !tagcache_finds_entries())
        return false;
    /* the stamps before the read: a change meanwhile reads again */
    const unsigned int gen = plugin_buffer_gen();
    const int commitid = tagcache_get_commitid();
    const long ratings = tagcache_runtime_generation(true);
    const long plays = tagcache_runtime_generation(false);
    const unsigned epoch = smart_epoch;
    if (!counted_there() || counted.buf != buf || counted.size != size
        || counted.commitid != commitid || counted.ratings != ratings
        || counted.plays != plays || counted.epoch != epoch)
    {
        counted.ready = false;
        if (!sp_room(buf, size))
            return false;
        if (!making.outer)
            making_begin(false);
        const long at = current_tick;
        const bool got = tagcache_read_entries(read_entry, NULL, false);
        read_took = current_tick - at;
        if (!got || sp.overflow)
            return false;
        counted.buf = buf;
        counted.size = size;
        counted.gen = gen;
        counted.commitid = commitid;
        counted.ratings = ratings;
        counted.plays = plays;
        counted.epoch = epoch;
        counted.ready = true;
    }
    return true;
}

/* the songs of line's conditions, chosen from them: how many, -1 if it
   can't tell */
static int count_choose(const char *line, char *buf, size_t size)
{
    if (!entries_ready(buf, size))
        return -1;
    sp_clock();
    strmemccpy(sp.fixed->line, line, sizeof(sp.fixed->line));
    struct own_rules *own = &sp.fixed->own;
    if (!own_parse(sp.fixed->line, own) || !own_resolve(sp.fixed, own)
        || ((own->added || own->idle) && sp.today == DAY_NO_CLOCK))
        return -1;
    int kept;
    return choose(&own->limit, own, 0, ITUNESDB_SORT_ARTIST, &kept);
}

bool smart_count_songs(const char *line, char *buf, size_t size,
                       int *songs, unsigned long *seconds)
{
    const int n = count_choose(line, buf, size);
    if (n < 0)
        return false;
    /* each song to the second, as the playlist's own sum adds it
       (library_playlists.c song_seconds()), so that the two agree */
    unsigned long sum = 0;
    for (int i = 0; i < n; i++)
    {
        const int e = entry_of(sp.songs[i].idx);
        if (e >= 0 && sp.entries[e].length > 0)
            sum += (sp.entries[e].length + 500) / 1000;
    }
    *songs = n;
    *seconds = sum;
    return true;
}

size_t smart_count_room(void)
{
    const size_t per = sizeof(struct sp_entry) + sizeof(uint32_t) + 1
                       + sizeof(struct lp_song);
    return 8 + SP_FIXED + SP_BLOCK + 16
           + per * ((size_t)MAX(tagcache_entry_count(), 0) + 64);
}

int smart_choose_songs(const char *line, char *buf, size_t size,
                       uint32_t *songs, int max)
{
    const int n = count_choose(line, buf, size);
    for (int i = 0; i < n && i < max; i++)
        songs[i] = sp.songs[i].idx;
    return n;
}

/* smart_choose_masks()'s pass: only the songs that meet own's conditions
   kept, each as read_entry() has it */
static struct own_rules *met_own;

static void read_met(int idx_id, const char *filename,
                     const struct tagcache_numbers *n, void *data)
{
    (void)filename;
    (void)data;
    struct sp_entry e;
    entry_fill(&e, idx_id, n);
    if ((idx_id & 255) == 0 && sp.total > 0)
        making_at(30 * idx_id / sp.total);
    if (sp.overflow || !own_met(met_own, &e))
        return;
    if (sp.count >= sp.max)
        sp.overflow = true;
    else
        sp.entries[sp.count++] = e;
}

int smart_choose_masks(const char *line, char *buf, size_t size,
                       uint8_t *masks, int entries)
{
    /* sp laid out in another buffer than the counts': none of them kept */
    counted.ready = false;
    if (running || !tagcache_finds_entries() || !sp_room(buf, size))
        return -1;
    sp_clock();
    strmemccpy(sp.fixed->line, line, sizeof(sp.fixed->line));
    struct own_rules *own = &sp.fixed->own;
    if (!own_parse(sp.fixed->line, own) || !own_resolve(sp.fixed, own)
        || ((own->added || own->idle) && sp.today == DAY_NO_CLOCK))
        return -1;
    met_own = own;
    if (!tagcache_read_entries(read_met, NULL, false) || sp.overflow)
        return -1;
    /* their limit, as count_choose()'s: all of them meet the rest again */
    int kept;
    const int n = choose(&own->limit, own, 0, ITUNESDB_SORT_ARTIST, &kept);
    memset(masks, 0, entries);
    for (int i = 0; i < n; i++)
    {
        if (sp.songs[i].idx < (uint32_t)entries)
            masks[sp.songs[i].idx] = 1;
    }
    return n;
}

/* a genre string's songs, by its place in the genres' file */
struct genre_run {
    int32_t key;
    int32_t idx;            /* one of them */
    int songs;
};

static int cmp_genre_key(const void *a, const void *b)
{
    const int32_t x = ((const struct lp_song *)a)->line;
    const int32_t y = ((const struct lp_song *)b)->line;
    return (x > y) - (x < y);
}

bool smart_library_counts(char *buf, size_t size, int least,
                          void (*each)(int by, unsigned value,
                                       const char *name, int songs,
                                       void *data),
                          void *data)
{
    if (!entries_ready(buf, size))
        return false;
    /* the decades', as years= has them */
    int decades[32] = { 0 };
    int music = 0;
    for (int i = 0; i < sp.count; i++)
    {
        const struct sp_entry *e = &sp.entries[i];
        if (e->kind != 0x01)
            continue;
        /* each song's genre string by its place, after the music's */
        sp.songs[music].idx = e->idx;
        sp.songs[music++].line = tagcache_sort_key(e->idx, tag_genre);
        const long year = tagcache_get_numeric_ram(e->idx, tag_year);
        if (year >= SMART_DECADE_FIRST && year < SMART_DECADE_FIRST + 320)
            decades[(year - SMART_DECADE_FIRST) / 10]++;
    }
    struct sp_fixed *f = sp.fixed;
    if (music > 0 && table_load(f) && sp.max >= (int)f->table.shown_count)
    {
        /* the songs of each family and each shown genre, a song once in
           each, as family= and genre= choose them: each string split and
           looked up once, its songs counted in all it gives */
        qsort(sp.songs, music, sizeof(*sp.songs), cmp_genre_key);
        int families[GENRE_FAMILIES] = { 0 };
        uint32_t *shown = sp.chosen;
        memset(shown, 0, f->table.shown_count * sizeof(*shown));
        for (int i = 0, end; i < music; i = end)
        {
            end = i + 1;
            while (end < music && sp.songs[end].line == sp.songs[i].line)
                end++;
            if ((int32_t)sp.songs[i].line < 0
                || !tagcache_get_string(sp.songs[i].idx, tag_genre, f->tag,
                                        sizeof(f->tag)))
                continue;
            const int n = genre_split(&f->table, &f->work, f->tag,
                                      strlen(f->tag), f->values,
                                      sizeof(f->values), NULL);
            uint32_t fams = 0;
            unsigned seen[GENRE_MAX_VALUES];
            int seen_count = 0;
            const char *v = f->values;
            for (int k = 0; k < n; k++, v += strlen(v) + 1)
            {
                const struct genre_found g = genre_lookup(&f->table, &f->work,
                                                          v, strlen(v));
                if (g.family < GENRE_FAMILIES)
                    fams |= 1u << g.family;
                if (g.shown >= f->table.shown_count)
                    continue;
                int s = 0;
                while (s < seen_count && seen[s] != g.shown)
                    s++;
                if (s == seen_count && seen_count < GENRE_MAX_VALUES)
                    seen[seen_count++] = g.shown;
            }
            for (int fam = 0; fam < GENRE_FAMILIES; fam++)
                if (fams & 1u << fam)
                    families[fam] += end - i;
            for (int s = 0; s < seen_count; s++)
                shown[seen[s]] += end - i;
            if (((i ^ end) & ~255) != 0)
                making_at(30 + 40 * end / music);
        }
        const struct genre_table *t = &f->table;
        for (int fam = 0; fam < GENRE_FAMILIES; fam++)
        {
            const char *name = t->family_word[fam] == GENRE_NO_SHOWN ? NULL
                               : genre_shown_name(t, t->family_word[fam]);
            if (fam != GENRE_FAMILIES - 1 && name && families[fam] >= least)
                each(SMART_BY_FAMILY, fam, name, families[fam], data);
        }
        for (unsigned g = 0; g < t->shown_count; g++)
        {
            /* the shown genres but a family's own row, which its family's
               has, and those of no family of music, or Other's */
            const uint8_t *rec = t->shown + 8 * g;
            const char *name = genre_shown_name(t, g);
            if ((int)shown[g] >= least && name && rec[4] < GENRE_FAMILIES - 1
                && !(rec[5] & GENRE_SHOWN_FAMILY_WORD))
                each(SMART_BY_GENRE, g, name, shown[g], data);
        }
    }
    for (int d = 0; d < 32; d++)
    {
        if (decades[d] >= least)
            each(SMART_BY_DECADE, SMART_DECADE_FIRST + 10 * d, NULL,
                 decades[d], data);
    }
    return true;
}

/* Smart Mixes' table (smart_mix.c): a row's conditions, as count_choose()
   parses and resolves its line, for the pass over the songs */
struct row_rules {
    char line[SMART_ROW_LINE];
    struct own_rules own;
};

/* the rows of genres or families a genre string meets, a bit each, by its
   place in the genres' file: as many places as the 13k library has strings,
   sixteen times over */
struct row_seen {
    int32_t key;
    int16_t met;            /* -1: no string's yet */
};
#define ROW_SEEN 4096

size_t smart_rows_room(void)
{
    return SMART_ROWS_MAX * sizeof(struct row_rules)
           + ROW_SEEN * sizeof(struct row_seen) + 16;
}

/* Of those in rows, the ones by genres or families an entry's genre string
   meets, as genre_met() tells each: its whole name, or each of its genres
   in the table, the string split once for them all. Each string worked out
   once, by its place */
static unsigned rows_genre_met(struct sp_fixed *f, const struct row_rules *rule,
                               unsigned rows, int idx, struct row_seen *seen)
{
    const long key = tagcache_sort_key(idx, tag_genre);
    unsigned slot = ((uint32_t)key * 2654435761u) >> 20;
    for (int probe = 0; probe < 8; probe++, slot = (slot + 1) % ROW_SEEN)
    {
        if (seen[slot].met >= 0 && seen[slot].key == key)
            return seen[slot].met;
        if (seen[slot].met < 0)
            break;
    }
    unsigned met = 0;
    if (tagcache_get_string(idx, tag_genre, f->tag, sizeof(f->tag)))
    {
        const char *s = f->tag;
        struct genre_found found[GENRE_MAX_VALUES];
        int n = 0;
        bool split = false;
        for (int r = 0; rows >> r; r++)
        {
            if (!(rows & 1u << r))
                continue;
            const struct own_rules *o = &rule[r].own;
            bool in = name_in(&o->genre, s);
            if (!in && o->by_table && !split)
            {
                /* as genre_string_met() splits it */
                split = true;
                n = genre_split(&f->table, &f->work, s, strlen(s), f->values,
                                sizeof(f->values), NULL);
                n = MIN(n, GENRE_MAX_VALUES);
                const char *v = f->values;
                for (int i = 0; i < n; i++, v += strlen(v) + 1)
                    found[i] = genre_lookup(&f->table, &f->work, v, strlen(v));
            }
            for (int i = 0; !in && o->by_table && i < n; i++)
                in = found_met(o, found[i]);
            if (in)
                met |= 1u << r;
        }
    }
    if (seen[slot].met < 0)
    {
        seen[slot].key = key;
        seen[slot].met = met;
    }
    return met;
}

bool smart_rows_masks(char *buf, size_t size, const char *const *lines,
                      int rows, void *room, size_t room_size, uint8_t *masks,
                      int entries, int *counts)
{
    if (rows < 0 || rows > SMART_ROWS_MAX || room_size < smart_rows_room()
        || entries < 0 || !entries_ready(buf, size))
        return false;
    struct row_rules *rule = (struct row_rules *)ALIGN_UP((uintptr_t)room, 8);
    struct row_seen *seen = (struct row_seen *)(rule + SMART_ROWS_MAX);
    struct sp_fixed *f = sp.fixed;
    /* the rows choose() could tell, as count_choose() parses them: those of
       genres or families, and of years, met as own_met() has them, the
       only conditions they have */
    unsigned rows_in = 0, by_genre = 0, by_years = 0;
    for (int r = 0; r < rows; r++)
    {
        struct own_rules *o = &rule[r].own;
        counts[r] = -1;
        if (strlen(lines[r]) >= sizeof(rule[r].line))
            continue;
        strmemccpy(rule[r].line, lines[r], sizeof(rule[r].line));
        if (!own_parse(rule[r].line, o) || !own_resolve(f, o)
            || o->artist.count || o->added || o->stars || o->plays
            || o->limit.check_limits)
            continue;
        counts[r] = 0;
        rows_in |= 1u << r;
        if (o->genre.count || o->family.count)
            by_genre |= 1u << r;
        if (o->years)
            by_years |= 1u << r;
    }
    for (int i = 0; i < ROW_SEEN; i++)
        seen[i].met = -1;
    memset(masks, 0, entries);
    /* in the entries' order, each row's first so many, as choose() takes
       them */
    const int most = MIN(sp.max, LP_MAX);
    for (int i = 0; i < sp.count; i++)
    {
        const struct sp_entry *e = &sp.entries[i];
        if (e->kind != 0x01 || e->idx < 0 || e->idx >= entries)
            continue;
        unsigned met = rows_in;
        if (by_years)
        {
            const long year = tagcache_get_numeric_ram(e->idx, tag_year);
            for (int r = 0; r < rows; r++)
            {
                if ((by_years & 1u << r) && !years_met(&rule[r].own, year))
                    met &= ~(1u << r);
            }
        }
        /* each string's of all the rows by genres, whatever its years */
        if (met & by_genre)
            met &= ~by_genre | rows_genre_met(f, rule, by_genre, e->idx, seen);
        for (int r = 0; r < rows; r++)
        {
            if (!(met & 1u << r))
                continue;
            if (counts[r] < most)
                counts[r]++;
            else
                met &= ~(1u << r);
        }
        masks[e->idx] = met;
        /* from memory, as choose()'s: the steps, and the other threads let
           run */
        if ((i & 255) == 255)
        {
            making_at(100 * i / sp.count);
            yield();
        }
    }
    return true;
}

void smart_years(uint32_t years[SMART_YEARS / 32])
{
    memset(years, 0, SMART_YEARS / 32 * sizeof(*years));
    if (!counted_there())
        return;
    for (int i = 0; i < sp.count; i++)
    {
        if (sp.entries[i].kind != 0x01)
            continue;
        const long year = tagcache_get_numeric_ram(sp.entries[i].idx, tag_year);
        if (year >= SMART_DECADE_FIRST
            && year < SMART_DECADE_FIRST + SMART_YEARS)
        {
            const int n = year - SMART_DECADE_FIRST;
            years[n / 32] |= 1u << (n % 32);
        }
    }
}

bool smart_genre_table(const struct genre_table **table,
                       struct genre_work **work, char **values,
                       size_t *values_size)
{
    if (!counted_there() || !table_load(sp.fixed))
        return false;
    *table = &sp.fixed->table;
    *work = &sp.fixed->work;
    *values = sp.fixed->values;
    *values_size = sizeof(sp.fixed->values);
    return true;
}
