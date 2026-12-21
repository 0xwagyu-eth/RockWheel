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
#include "system.h"
#include "kernel.h"
#include "string-extra.h"
#include "file.h"
#include "lang.h"
#include "action.h"
#include "splash.h"
#include "list.h"
#include "menu.h"
#include "misc.h"
#include "plugin.h"
#include "tagcache.h"
#include "genres.h"
#include "rbunicode.h"
#include "sortkey.h"
#include "font.h"
#include "gui/line.h"
#include "gui/transition.h"
#include "gui/ui_theme.h"
#include "library_playlists.h"
#include "ipod_playlists.h"
#include "smart_playlists.h"
#include "smart_editor.h"

/* The editor holds the conditions within the format's limits
   (smart_playlists.c): it reads them from a file's line and makes the line
   again from them. */
#define VALUES SMART_OWN_VALUES_MAX
#define LINE   SMART_OWN_LINE_MAX

struct names {
    int count;
    const char *name[VALUES];
};

enum {
    BY_RANDOM, BY_MOST_PLAYED, BY_LEAST_PLAYED, BY_HIGHEST_RATED,
    BY_LOWEST_RATED, BY_NEWEST, BY_OLDEST, BY_LEAST_RECENTLY_PLAYED, ORDERS
};
static const char *const order_keys[ORDERS] = {
    "random", "most_played", "least_played", "highest_rated",
    "lowest_rated", "newest", "oldest", "least_recently_played",
};
static const int order_names[ORDERS] = {
    LANG_SMART_BY_RANDOM, LANG_SMART_BY_MOST_PLAYED,
    LANG_SMART_BY_LEAST_PLAYED, LANG_SMART_BY_HIGHEST_RATED,
    LANG_SMART_BY_LOWEST_RATED, LANG_SMART_BY_NEWEST, LANG_SMART_BY_OLDEST,
    LANG_SMART_BY_LEAST_RECENTLY_PLAYED,
};

/* plays_to of an open range, "a-": no upper bound */
#define PLAYS_ON LONG_MAX

/* years= holds the values of two rows, Decades and Years, and a song meets
   the condition through either. A whole decade, as "2010-2019", is Decades';
   any other value is Years' as its single years, but for the whole decades
   in it: "1985-2003" is 1985 to 1989, the 1990s and 2000 to 2003, as the
   editor shows no ranges. */
#define YEAR_LAST    9999
#define YEAR_WORDS   (YEAR_LAST / 32 + 1)
#define DECADE_WORDS (YEAR_LAST / 10 / 32 + 1)

struct years_set {
    uint32_t year[YEAR_WORDS];      /* bit y: the year y */
    uint32_t decade[DECADE_WORDS];  /* bit d: the decade from 10 d */
};

struct ed {
    struct names genre, family, artist;
    /* years= as the file had it or as a list wrote it anew, and set, its years
       as the rows show them (years_expand()) */
    int years;
    int16_t year_from[VALUES], year_to[VALUES];
    struct years_set set;
    struct years_set scratch;   /* the set an open list would write */
    long added;                 /* days, 0 for any */
    uint8_t stars;              /* bit n for n stars, bit 0 for none; 0 any */
    bool plays;
    long plays_from, plays_to;
    long limit;                 /* songs, 0 for none */
    int order;
    bool mix;                   /* Show in Smart Mixes (SMART_OWN_SHOWN) */
    /* Keys the editor doesn't edit, as idle= written by hand or a later
       version's, kept as the file had them and written back after its own. */
    char kept[LINE];
    /* The names' text; a closing list moves it to the other pool
       (names_again()). */
    char pool[2][LINE];
    int pool_now;
    size_t pool_used;
    char line[LINE];            /* the line made of them */
    char was[LINE];             /* the line as the file had it */
    /* The count row's songs and length for the conditions now. */
    bool counted;
    int songs;
    unsigned long seconds;
    char *count_buf, *pick_buf;
    size_t count_size, pick_size;
};

static struct ed *ed;
/* plugin_buffer_gen() when ed was taken; kept outside ed, which the
   buffer's next user overwrites. */
static unsigned int ed_gen;
/* The file edited, NULL for a new one; marked_others() leaves it out. */
static const char *ed_file;

static const char *pool_add(const char *s, size_t len)
{
    if (ed->pool_used + len + 1 > LINE)
        return NULL;
    char *at = ed->pool[ed->pool_now] + ed->pool_used;
    memcpy(at, s, len);
    at[len] = '\0';
    ed->pool_used += len + 1;
    return at;
}

static bool escaped(unsigned char c)
{
    return c == ',' || c == ';' || c == '%' || c < 0x20;
}

/* Copies s to out with ',', ';', '%' and control bytes as %XX. */
static bool put_escaped(char **out, const char *end, const char *s)
{
    for (; *s; s++)
    {
        const unsigned char c = *s;
        if (escaped(c))
        {
            if (end - *out < 4)
                return false;
            *out += snprintf(*out, 4, "%%%02X", c);
        }
        else
        {
            if (end - *out < 2)
                return false;
            *(*out)++ = c;
        }
    }
    **out = '\0';
    return true;
}

static bool put_text(char **out, const char *end, const char *s)
{
    const size_t len = strlen(s);
    if ((size_t)(end - *out) <= len)
        return false;
    memcpy(*out, s, len + 1);
    *out += len;
    return true;
}

static int cmp_names(const void *a, const void *b)
{
    return strcasecmp(*(const char *const *)a, *(const char *const *)b);
}

static bool put_names(char **out, const char *end, const char *key,
                      struct names *n)
{
    if (!n->count)
        return true;
    qsort(n->name, n->count, sizeof(*n->name), cmp_names);
    bool ok = put_text(out, end, key);
    for (int i = 0; ok && i < n->count; i++)
        ok = (i == 0 || put_text(out, end, ","))
             && put_escaped(out, end, n->name[i]);
    return ok && put_text(out, end, ";");
}

/* Makes the line of the conditions with g, f and a as the genres, families
   and artists, each list's values in order and ranges ascending. False if
   it's longer than the format takes. */
static bool line_make_of(char *line, size_t size, struct names *g,
                         struct names *f, struct names *a)
{
    char *out = line;
    const char *end = line + size;
    char num[32];
    *out = '\0';
    bool ok = put_names(&out, end, "genre=", g)
              && put_names(&out, end, "family=", f)
              && put_names(&out, end, "artist=", a);
    if (ok && ed->years)
    {
        /* Sorted by first year, as the list shows them. */
        for (int i = 1; i < ed->years; i++)
        {
            for (int j = i; j > 0 && ed->year_from[j - 1] > ed->year_from[j];
                 j--)
            {
                int16_t t = ed->year_from[j];
                ed->year_from[j] = ed->year_from[j - 1];
                ed->year_from[j - 1] = t;
                t = ed->year_to[j];
                ed->year_to[j] = ed->year_to[j - 1];
                ed->year_to[j - 1] = t;
            }
        }
        ok = put_text(&out, end, "years=");
        for (int i = 0; ok && i < ed->years; i++)
        {
            if (ed->year_from[i] == ed->year_to[i])
                snprintf(num, sizeof(num), "%s%d", i ? "," : "",
                         ed->year_from[i]);
            else
                snprintf(num, sizeof(num), "%s%d-%d", i ? "," : "",
                         ed->year_from[i], ed->year_to[i]);
            ok = put_text(&out, end, num);
        }
        ok = ok && put_text(&out, end, ";");
    }
    if (ok && ed->added)
    {
        snprintf(num, sizeof(num), "added=%ld;", ed->added);
        ok = put_text(&out, end, num);
    }
    if (ok && ed->stars)
    {
        ok = put_text(&out, end, "rating=");
        bool first = true;
        for (int n = 0; ok && n <= 5; n++)
        {
            if (!(ed->stars & 1u << n))
                continue;
            snprintf(num, sizeof(num), "%s%d", first ? "" : ",", n);
            first = false;
            ok = put_text(&out, end, num);
        }
        ok = ok && put_text(&out, end, ";");
    }
    if (ok && ed->plays)
    {
        if (ed->plays_to == PLAYS_ON)
            snprintf(num, sizeof(num), "plays=%ld-;", ed->plays_from);
        else if (ed->plays_to == ed->plays_from)
            snprintf(num, sizeof(num), "plays=%ld;", ed->plays_from);
        else
            snprintf(num, sizeof(num), "plays=%ld-%ld;", ed->plays_from,
                     ed->plays_to);
        ok = put_text(&out, end, num);
    }
    if (ok && ed->limit)
    {
        snprintf(num, sizeof(num), "limit=%ld;order=", ed->limit);
        ok = put_text(&out, end, num)
             && put_text(&out, end, order_keys[ed->order])
             && put_text(&out, end, ";");
    }
    ok = ok && put_text(&out, end, ed->kept);
    if (ok && ed->mix)
        ok = put_text(&out, end, SMART_OWN_SHOWN ";");
    /* Drops the last ';'. */
    if (ok && out > line)
        out[-1] = '\0';
    return ok;
}

static bool line_make(char *line, size_t size)
{
    return line_make_of(line, size, &ed->genre, &ed->family, &ed->artist);
}

static int hex(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Only digits, at most nine, into v. */
static bool digits(const char *s, long *v)
{
    long n = 0;
    int k = 0;
    for (; *s; s++, k++)
    {
        if (*s < '0' || *s > '9' || k == 9)
            return false;
        n = n * 10 + (*s - '0');
    }
    *v = n;
    return k > 0;
}

/* The keys the editor edits; mix= is Show in Smart Mixes. */
static bool key_edited(const char *key)
{
    static const char *const keys[] = {
        "genre", "family", "artist", "years", "added", "rating", "plays",
        "limit", "order", "mix",
    };
    for (size_t i = 0; i < ARRAYLEN(keys); i++)
    {
        if (!strcmp(key, keys[i]))
            return true;
    }
    return false;
}

/* Reads a line's conditions in place, keeping what the engine takes of it
   (the file is of this version, smart_own_read()) and leaving out values it
   wouldn't take. Keys it doesn't edit are kept as they are for the line it
   makes. */
static void line_read(char *line)
{
    for (char *part = line, *next; part; part = next)
    {
        next = strchr(part, ';');
        if (next)
            *next++ = '\0';
        char *list = strchr(part, '=');
        if (!list)
            continue;
        *list++ = '\0';
        if (!key_edited(part))
        {
            /* Fits: the part comes from a line of the same size. */
            const size_t at = strlen(ed->kept);
            snprintf(ed->kept + at, sizeof(ed->kept) - at, "%s=%s;", part,
                     list);
            continue;
        }
        if (!strcmp(part, "mix"))
        {
            ed->mix = !strcmp(list, "on");
            continue;
        }
        for (char *v = list, *more; v; v = more)
        {
            more = strchr(v, ',');
            if (more)
                *more++ = '\0';
            /* Undoes the %XX escapes. */
            char *o = v;
            for (const char *in = v; *in; in++)
            {
                const int hi = *in == '%' ? hex(in[1]) : -1;
                const int lo = hi >= 0 ? hex(in[2]) : -1;
                if (lo >= 0)
                {
                    *o++ = hi << 4 | lo;
                    in += 2;
                }
                else
                    *o++ = *in;
            }
            *o = '\0';
            if (!*v)
                continue;
            struct names *n = !strcmp(part, "genre") ? &ed->genre
                              : !strcmp(part, "family") ? &ed->family
                              : !strcmp(part, "artist") ? &ed->artist : NULL;
            if (n)
            {
                const char *s = n->count < VALUES ? pool_add(v, strlen(v))
                                                  : NULL;
                if (s)
                    n->name[n->count++] = s;
                continue;
            }
            /* A number, "a-b", or "a-" with no upper bound. */
            long a = 0, b = 0;
            char *dash = strchr(v, '-');
            if (dash)
                *dash++ = '\0';
            const bool open = dash && !*dash;
            bool num = digits(v, &a);
            if (dash && !open)
                num = num && digits(dash, &b);
            else
                b = a;
            if (!strcmp(part, "years") && num && !open
                     && ed->years < VALUES && a >= 1 && b <= 9999 && b >= a)
            {
                ed->year_from[ed->years] = a;
                ed->year_to[ed->years++] = b;
            }
            else if (!strcmp(part, "added") && num && !dash && a >= 1)
                ed->added = a;
            else if (!strcmp(part, "rating") && num && !dash && a <= 5)
                ed->stars |= 1u << a;
            else if (!strcmp(part, "plays") && num)
            {
                ed->plays = true;
                ed->plays_from = a;
                ed->plays_to = open ? PLAYS_ON : b;
            }
            else if (!strcmp(part, "limit") && num && !dash && a >= 1)
                ed->limit = MIN(a, LP_MAX);
            else if (!strcmp(part, "order"))
            {
                for (int i = 0; i < ORDERS; i++)
                {
                    if (!strcmp(v, order_keys[i]))
                        ed->order = i;
                }
            }
        }
    }
}

/* Bit sets of years and decades (struct years_set). */
static bool bit(const uint32_t *bits, int n)
{
    return bits[n / 32] & 1u << (n % 32);
}

static void bit_set(uint32_t *bits, int n)
{
    bits[n / 32] |= 1u << (n % 32);
}

/* Returns the first set bit from n on, or -1. */
static int bit_next(const uint32_t *bits, int words, int n)
{
    for (int w = n / 32; w < words; w++, n = w * 32)
    {
        const uint32_t left = bits[w] & (~0u << (n % 32));
        if (left)
            return w * 32 + __builtin_ctz(left);
    }
    return -1;
}

static int bits_count(const uint32_t *bits, int words)
{
    int n = 0;
    for (int w = 0; w < words; w++)
        n += __builtin_popcount(bits[w]);
    return n;
}

/* Adds a years= range to the set, its whole decades as decades. */
static void years_add(struct years_set *s, int from, int to)
{
    for (int y = from; y <= to; )
    {
        if (y % 10 == 0 && y + 9 <= to)
        {
            bit_set(s->decade, y / 10);
            y += 10;
        }
        else
            bit_set(s->year, y++);
    }
}

/* Makes ed->set from ed's years= values. */
static void years_expand(void)
{
    memset(&ed->set, 0, sizeof(ed->set));
    for (int i = 0; i < ed->years; i++)
        years_add(&ed->set, ed->year_from[i], ed->year_to[i]);
}

/* True if the set has the year by itself or by its decade. */
static bool years_in(const struct years_set *s, int y)
{
    return bit(s->year, y) || bit(s->decade, y / 10);
}

/* Writes a set as years= values into from and to: one per decade and per
   year when they fit VALUES; otherwise, which only an older file's ranges
   give, one per run of years. False if even those are more than VALUES. */
static bool years_write(const struct years_set *s, int16_t *from,
                        int16_t *to, int *count)
{
    int n = 0;
    if (bits_count(s->year, YEAR_WORDS) + bits_count(s->decade, DECADE_WORDS)
        <= VALUES)
    {
        for (int y = 1; y <= YEAR_LAST; y++)
        {
            if (y % 10 == 0 && bit(s->decade, y / 10))
            {
                from[n] = y;
                to[n++] = y + 9;
            }
            if (bit(s->year, y))
            {
                from[n] = y;
                to[n++] = y;
            }
        }
    }
    else
    {
        for (int y = 1; y <= YEAR_LAST; y++)
        {
            if (!years_in(s, y))
                continue;
            if (n == VALUES)
                return false;
            from[n] = y;
            while (y < YEAR_LAST && years_in(s, y + 1))
                y++;
            to[n++] = y;
        }
    }
    *count = n;
    return true;
}

/* Which years a value shows: all, Decades' or Years'. */
enum { OF_ALL, OF_DECADES, OF_YEARS };

static int years_count(int of)
{
    return (of != OF_YEARS ? bits_count(ed->set.decade, DECADE_WORDS) : 0)
           + (of != OF_DECADES ? bits_count(ed->set.year, YEAR_WORDS) : 0);
}

/* A row's text in Decades or Years: a decade, or a single year. */
static const char *decade_text(int from, int to, char *buf, size_t size)
{
    if (from == to)
        snprintf(buf, size, "%d", from);
    else
        snprintf(buf, size, str(LANG_SMART_DECADE), from);
    return buf;
}

static const char *stars_text(int n, char *buf, size_t size)
{
    if (!n)
        return str(LANG_SMART_NO_RATING);
    snprintf(buf, size, plural_str(n, LANG_SMART_STARS_ONE,
                                   LANG_SMART_STARS_FEW, LANG_SMART_STARS_MANY),
             n);
    return buf;
}

static const char *added_text(long days, char *buf, size_t size)
{
    if (!days)
        return str(LANG_SMART_VALUE_ANY_ADDED);
    snprintf(buf, size, plural_str(days, LANG_SMART_LAST_DAYS_ONE,
                                   LANG_SMART_LAST_DAYS_FEW,
                                   LANG_SMART_LAST_DAYS_MANY), (int)days);
    return buf;
}

static const char *plays_text(bool any, long from, long to, char *buf,
                              size_t size)
{
    if (any)
        return str(LANG_SMART_VALUE_ANY_PLAYS);
    if (from == 0 && to == 0)
        return str(LANG_SMART_PLAYS_NEVER);
    if (to == PLAYS_ON)
        snprintf(buf, size, str(LANG_SMART_PLAYS_OR_MORE), (int)from);
    else if (from == 0)
        snprintf(buf, size, str(LANG_SMART_PLAYS_FEWER), (int)to + 1);
    else if (from == to)
        snprintf(buf, size, "%ld", from);
    else
        snprintf(buf, size, "%ld-%ld", from, to);
    return buf;
}

static const char *limit_text(long limit, char *buf, size_t size)
{
    if (!limit)
        return str(LANG_SMART_LIMIT_NONE);
    snprintf(buf, size, plural_str(limit, LANG_SMART_SONGS_ONE,
                                   LANG_SMART_SONGS_FEW, LANG_SMART_SONGS_MANY),
             (int)limit);
    return buf;
}

static const char *family_text(const char *family, char *buf, size_t size)
{
    snprintf(buf, size, str(LANG_SMART_ALL_FAMILY), family);
    return buf;
}

/* A value of several joins as many as fit in VALUE_CHARS characters before
   "…", so that the row's name keeps its room, as menu_draw_value_line()
   draws a value whole; ed_draw_row() cuts it shorter where the row has less
   room. A bare value, for a playlist's name, has no "…" and its first item
   whole however long. */
#define VALUE_CHARS 20

struct joined {
    char *buf;
    size_t size, len;
    int chars;
    bool cut;
    bool bare;
    const char *label; /* label phrase of the last count; the next omits it */
};

static void join(struct joined *j, const char *s)
{
    j->label = NULL;
    if (j->cut)
        return;
    const int sep = j->len ? 2 : 0;
    const int chars = utf8length((const unsigned char *)s);
    if (j->len && j->chars + sep + chars > VALUE_CHARS)
    {
        j->cut = true;
        if (!j->bare)
            strlcat(j->buf, "…", j->size);
        return;
    }
    if (sep)
        strlcat(j->buf, ", ", j->size);
    if (chars > VALUE_CHARS && !j->bare)
    {
        /* A single value too long: cut at a character boundary. */
        const int bytes = utf8seek((const unsigned char *)s, VALUE_CHARS - 1);
        const size_t at = strlen(j->buf);
        snprintf(j->buf + at, j->size - at, "%.*s…", bytes, s);
        j->cut = true;
    }
    else
        strlcat(j->buf, s, j->size);
    j->len = strlen(j->buf);
    j->chars += sep + chars;
}

/* True if a count's phrase is a label before the number, "Gwiazdki: %d". */
static bool count_label(const char *phrase)
{
    const char *d = strstr(phrase, "%d");
    return d && !strcmp(d, "%d") && d > phrase
           && (d[-1] == ':' || (d[-1] == ' ' && d - phrase >= 2
                                && d[-2] == ':'));
}

/* Joins a count in its phrase. A label phrase, "Gwiazdki: %d", is written
   once for the counts after it in that phrase: "Gwiazdki: 2, 3". */
static void join_count(struct joined *j, const char *phrase, int n)
{
    const bool label = count_label(phrase);
    char one[64];
    if (label && j->label && !strcmp(j->label, phrase))
        snprintf(one, sizeof(one), "%d", n);
    else
        snprintf(one, sizeof(one), phrase, n);
    join(j, one);
    j->label = label ? phrase : NULL;
}

static const char *genre_value(char *buf, size_t size, bool bare)
{
    if (!ed->genre.count && !ed->family.count)
        return str(LANG_SMART_VALUE_ANY_GENRE);
    struct joined j = { .buf = buf, .size = size, .bare = bare };
    buf[0] = '\0';
    char one[MAX_PATH];
    for (int i = 0; i < ed->family.count; i++)
        join(&j, family_text(ed->family.name[i], one, sizeof(one)));
    for (int i = 0; i < ed->genre.count; i++)
        join(&j, ed->genre.name[i]);
    return buf;
}

static const char *artist_value(char *buf, size_t size, bool bare)
{
    if (!ed->artist.count)
        return str(LANG_SMART_VALUE_ANY_ARTIST);
    struct joined j = { .buf = buf, .size = size, .bare = bare };
    buf[0] = '\0';
    for (int i = 0; i < ed->artist.count; i++)
        join(&j, ed->artist.name[i]);
    return buf;
}

/* Decades' or Years' value, or all the years for a name. With none it is
   Any while the other row has none either, else None, as Any would read as
   any year. */
static const char *years_value(char *buf, size_t size, bool bare, int of)
{
    if (!years_count(of))
    {
        if (of != OF_ALL
            && years_count(of == OF_DECADES ? OF_YEARS : OF_DECADES))
            return str(of == OF_DECADES ? LANG_SMART_VALUE_NONE_DECADES
                                        : LANG_SMART_VALUE_NONE_YEARS);
        return str(of == OF_DECADES ? LANG_SMART_VALUE_ANY_DECADES
                                    : LANG_SMART_VALUE_ANY_YEARS);
    }
    struct joined j = { .buf = buf, .size = size, .bare = bare };
    buf[0] = '\0';
    char one[32];
    /* By first year, a decade before its own years. For a name, runs of years
       join, "1985-1987", and with a label decade phrase, "Évtized: 1990", the
       years come first, as a year after the label would read as a decade. */
    const bool label = of == OF_ALL && count_label(str(LANG_SMART_DECADE));
    int d = of != OF_YEARS ? bit_next(ed->set.decade, DECADE_WORDS, 0) : -1;
    int y = of != OF_DECADES ? bit_next(ed->set.year, YEAR_WORDS, 0) : -1;
    while ((d >= 0 || y >= 0) && !j.cut)
    {
        if (d >= 0 && (y < 0 || (!label && 10 * d <= y)))
        {
            join_count(&j, str(LANG_SMART_DECADE), 10 * d);
            d = bit_next(ed->set.decade, DECADE_WORDS, d + 1);
            continue;
        }
        int last = y;
        while (of == OF_ALL && last < YEAR_LAST
               && bit(ed->set.year, last + 1))
            last++;
        if (last > y)
            snprintf(one, sizeof(one), "%d-%d", y, last);
        else
            snprintf(one, sizeof(one), "%d", y);
        join(&j, one);
        y = bit_next(ed->set.year, YEAR_WORDS, last + 1);
    }
    return buf;
}

static const char *rating_value(char *buf, size_t size, bool bare)
{
    if (!ed->stars)
        return str(LANG_SMART_VALUE_ANY_RATING);
    struct joined j = { .buf = buf, .size = size, .bare = bare };
    buf[0] = '\0';
    for (int n = 0; n <= 5; n++)
    {
        if (!(ed->stars & 1u << n))
            continue;
        if (n)
            join_count(&j, plural_str(n, LANG_SMART_STARS_ONE,
                                      LANG_SMART_STARS_FEW,
                                      LANG_SMART_STARS_MANY), n);
        else
            join(&j, str(LANG_SMART_NO_RATING));
    }
    return buf;
}

static void recount(void)
{
    ed->counted = line_make(ed->line, sizeof(ed->line))
                  && smart_count_songs(ed->line, ed->count_buf,
                                       ed->count_size, &ed->songs,
                                       &ed->seconds);
}

/* True once the plugin buffer was taken from under the editor, as by
   Updating Library after USB: the editor then gives up. */
static bool ed_lost(void)
{
    return plugin_buffer_gen() != ed_gen;
}

enum { ROW_ANY, ROW_FAMILY, ROW_BAR, ROW_VALUE };

struct row {
    const char *name;
    int32_t seek;               /* tag file offset for Quick Scroll, or -1 */
    int32_t from, to;           /* years, stars, days, plays, a limit, an
                                   order: the row's value */
    uint8_t kind;
    bool on;
};

/* In the editor's order of rows from E_GENRE: pick_show() takes
   row - E_GENRE. */
enum {
    PICK_GENRE, PICK_ARTIST, PICK_DECADES, PICK_YEARS, PICK_ADDED,
    PICK_RATING, PICK_PLAYS, PICK_LIMIT, PICK_ORDER,
};

static struct {
    int kind;
    struct row *rows;
    int count, max;
    char *names_end;            /* names grow down from the room's end */
    char *names_low;
    int title;
    /* Any chosen. Only Decades and Years read it: their Any Year also clears
       the other list (pick_kept()). */
    bool any;
} pick;

/* True for Decades' or Years' list, both of years=. */
static bool pick_years(void)
{
    return pick.kind == PICK_DECADES || pick.kind == PICK_YEARS;
}

/* Lists of several values switch On and Off; others choose one, with a
   check mark. */
static bool pick_several(void)
{
    return pick.kind == PICK_GENRE || pick.kind == PICK_ARTIST
           || pick_years() || pick.kind == PICK_RATING;
}

/* How many years= values of the other of Decades and Years stay as this
   list closes: none once Any Year was chosen in it. */
static int pick_kept(void)
{
    if (!pick_years() || pick.any)
        return 0;
    return years_count(pick.kind == PICK_DECADES ? OF_YEARS : OF_DECADES);
}

/* The years Decades' or Years' list would give now, in ed's scratch: its
   values On and the other list's kept ones (pick_kept()). */
static struct years_set *pick_set(void)
{
    struct years_set *s = &ed->scratch;
    const bool decades = pick.kind == PICK_DECADES;
    memset(s, 0, sizeof(*s));
    if (!pick.any && decades)
        memcpy(s->year, ed->set.year, sizeof(s->year));
    else if (!pick.any)
        memcpy(s->decade, ed->set.decade, sizeof(s->decade));
    for (int i = 0; i < pick.count; i++)
    {
        const struct row *r = &pick.rows[i];
        if (r->on && r->kind == ROW_VALUE)
            bit_set(decades ? s->decade : s->year,
                    decades ? r->from / 10 : r->from);
    }
    return s;
}

static struct row *row_add(int kind, const char *name, size_t len)
{
    if (pick.count >= pick.max)
        return NULL;
    struct row *r = &pick.rows[pick.count];
    memset(r, 0, sizeof(*r));
    r->kind = kind;
    r->seek = -1;
    if (name)
    {
        if ((size_t)(pick.names_end - pick.names_low) < len + 1
            || pick.names_end - (len + 1) < (char *)(pick.rows + pick.count + 1))
            return NULL;
        pick.names_end -= len + 1;
        memcpy(pick.names_end, name, len);
        pick.names_end[len] = '\0';
        r->name = pick.names_end;
    }
    pick.count++;
    return r;
}

/* Rows grow from the room's start, their names down from its end. */
static void pick_room(int kind, int title)
{
    memset(&pick, 0, sizeof(pick));
    pick.kind = kind;
    pick.title = title;
    char *room = (char *)ALIGN_UP((uintptr_t)ed->pick_buf, 8);
    const size_t size = ed->pick_size - (room - ed->pick_buf);
    pick.rows = (struct row *)room;
    pick.max = size / sizeof(struct row);
    pick.names_low = room;
    pick.names_end = room + size;
}

/* Rows sort as Music's lists do (sortkey.h). */
static int cmp_rows(const void *a, const void *b)
{
    const struct row *x = a, *y = b;
    return sortkey_compare(x->name, y->name);
}

static int cmp_shown(const void *a, const void *b)
{
    return sortkey_compare(*(const char *const *)a, *(const char *const *)b);
}

static bool name_chosen(const struct names *n, const char *s)
{
    for (int i = 0; i < n->count; i++)
    {
        if (!strcasecmp(n->name[i], s))
            return true;
    }
    return false;
}

/* Chosen names no row has, as a genre the library no longer has, get rows
   of their own, so that they can be turned Off. */
static void rows_of_chosen(const struct names *n, int kind, int first)
{
    for (int i = 0; i < n->count; i++)
    {
        int k = first;
        while (k < pick.count && (pick.rows[k].kind != kind
                                  || strcasecmp(pick.rows[k].name, n->name[i])))
            k++;
        if (k == pick.count)
        {
            struct row *r = row_add(kind, n->name[i], strlen(n->name[i]));
            if (r)
                r->on = true;
        }
    }
}

/* Genre's rows: Any Genre; the table's families the library has, as "All
   Rock"; then under a bar the shown genres it has, Indie and indie as one,
   and its genres the table doesn't know, by their names. Without the table,
   each genre by its name. */
static void genre_rows(void)
{
    const struct genre_table *t = NULL;
    struct genre_work *w = NULL;
    char *values = NULL;
    size_t values_size = 0;
    const bool table = smart_genre_table(&t, &w, &values, &values_size);
    row_add(ROW_ANY, NULL, 0);
    /* A bit for each shown genre seen, at the room's end. */
    const size_t bits = table ? (t->shown_count + 7) / 8 : 0;
    pick.names_end -= bits;
    uint8_t *seen = (uint8_t *)pick.names_end;
    memset(seen, 0, bits);
    uint32_t families = 0;
    struct tagcache_search tcs;
    char tag[TAGCACHE_BUFSZ];
    if (tagcache_search(&tcs, tag_genre))
    {
        while (tagcache_get_next(&tcs, tag, sizeof(tag)))
        {
            const char *s = tcs.result;
            if (!s[0] || !strcmp(s, UNTAGGED))
                continue;
            bool shown = false;
            const int n = table ? genre_split(t, w, s, strlen(s), values,
                                              values_size, NULL) : 0;
            const char *v = values;
            for (int i = 0; i < n; i++, v += strlen(v) + 1)
            {
                const struct genre_found g = genre_lookup(t, w, v, strlen(v));
                if (g.shown < t->shown_count)
                {
                    seen[g.shown / 8] |= 1u << (g.shown % 8);
                    shown = true;
                }
                if (g.family < GENRE_FAMILIES)
                    families |= 1u << g.family;
            }
            if (!shown)
                row_add(ROW_VALUE, s, strlen(s));
            if (!(pick.count & 63))
                yield();
        }
        tagcache_search_finish(&tcs);
    }
    for (uint32_t i = 0; table && i < t->shown_count; i++)
    {
        const char *name = (seen[i / 8] & 1u << (i % 8))
                           ? genre_shown_name(t, i) : NULL;
        if (name)
            row_add(ROW_VALUE, name, strlen(name));
    }
    qsort(pick.rows + 1, pick.count - 1, sizeof(struct row), cmp_rows);
    /* The families by their names and the bar over the genres after them;
       the genres move down for them. */
    const char *family[GENRE_FAMILIES];
    int count = 0;
    for (int f = 0; table && f < GENRE_FAMILIES; f++)
    {
        const char *name = (families & 1u << f)
                           && t->family_word[f] != GENRE_NO_SHOWN
                           ? genre_shown_name(t, t->family_word[f]) : NULL;
        if (name)
            family[count++] = name;
    }
    qsort(family, count, sizeof(*family), cmp_shown);
    const int moved = count ? count + 1 : 0;
    if (moved && pick.count + moved <= pick.max
        && (char *)(pick.rows + pick.count + moved) <= pick.names_end)
    {
        memmove(pick.rows + 1 + moved, pick.rows + 1,
                (pick.count - 1) * sizeof(struct row));
        for (int i = 0; i < moved; i++)
        {
            struct row *r = &pick.rows[1 + i];
            memset(r, 0, sizeof(*r));
            r->seek = -1;
            r->kind = i < count ? ROW_FAMILY : ROW_BAR;
            r->name = i < count ? family[i] : (const char *)str(LANG_GENRES);
        }
        pick.count += moved;
    }
    rows_of_chosen(&ed->family, ROW_FAMILY, 1);
    rows_of_chosen(&ed->genre, ROW_VALUE, 1);
    for (int i = 1; i < pick.count; i++)
    {
        struct row *r = &pick.rows[i];
        if (r->kind == ROW_FAMILY)
            r->on = r->on || name_chosen(&ed->family, r->name);
        else if (r->kind == ROW_VALUE)
            r->on = r->on || name_chosen(&ed->genre, r->name);
    }
}

/* Artist's rows: Any Artist, then every artist in the tag file's order,
   which Music's lists and Quick Scroll use. */
static void artist_rows(void)
{
    row_add(ROW_ANY, NULL, 0);
    struct tagcache_search tcs;
    char tag[TAGCACHE_BUFSZ];
    if (tagcache_search(&tcs, tag_artist))
    {
        while (tagcache_get_next(&tcs, tag, sizeof(tag)))
        {
            const char *s = tcs.result;
            if (!s[0] || !strcmp(s, UNTAGGED))
                continue;
            struct row *r = row_add(ROW_VALUE, s, strlen(s));
            if (!r)
                break;
            r->seek = tcs.result_seek;
            if (!(pick.count & 255))
                yield();
        }
        tagcache_search_finish(&tcs);
    }
    rows_of_chosen(&ed->artist, ROW_VALUE, 1);
    for (int i = 1; i < pick.count; i++)
        pick.rows[i].on = pick.rows[i].on
                          || name_chosen(&ed->artist, pick.rows[i].name);
}

/* Decades' or Years' rows: Any Year, which clears both lists; then by first
   year the decades or years the library has, and those chosen in ed's set
   that it hasn't. An older file's widest ranges give some thousand rows at
   most, which the room holds. */
static void years_rows(void)
{
    const bool decades = pick.kind == PICK_DECADES;
    const int step = decades ? 10 : 1;
    const uint32_t *chosen = decades ? ed->set.decade : ed->set.year;
    uint32_t has[SMART_YEARS / 32];
    smart_years(has);
    row_add(ROW_ANY, NULL, 0);
    for (int n = 1; n * step <= YEAR_LAST; n++)
    {
        const int from = n * step;
        bool in = false;
        for (int y = from; y < from + step; y++)
        {
            const int k = y - SMART_DECADE_FIRST;
            in = in || (k >= 0 && k < SMART_YEARS && bit(has, k));
        }
        const bool on = bit(chosen, n);
        struct row *r = in || on ? row_add(ROW_VALUE, NULL, 0) : NULL;
        if (r)
        {
            r->from = from;
            r->to = from + step - 1;
            r->on = on;
        }
    }
}

static void rating_rows(void)
{
    row_add(ROW_ANY, NULL, 0);
    for (int n = 0; n <= 5; n++)
    {
        struct row *r = row_add(ROW_VALUE, NULL, 0);
        if (r)
        {
            r->from = n;
            r->on = ed->stars & 1u << n;
        }
    }
}

/* Rows of a list of one; a value written by hand that is none of them gets
   a row of its own. */
static void one_rows(const long *values, int count, long now)
{
    bool found = false;
    for (int i = 0; i < count; i++)
    {
        struct row *r = row_add(ROW_VALUE, NULL, 0);
        if (!r)
            return;
        r->from = values[i];
        r->on = values[i] == now;
        found |= r->on;
    }
    if (!found)
    {
        struct row *r = row_add(ROW_VALUE, NULL, 0);
        if (r)
        {
            r->from = now;
            r->on = true;
        }
    }
}

/* Plays' rows: the range of each. */
static const long plays_from[] = { -1, 0, 0, 0, 1, 5, 10, 25 };
static const long plays_to[] = { -1, 0, 4, 9, PLAYS_ON, PLAYS_ON, PLAYS_ON,
                                 PLAYS_ON };

static void plays_rows(void)
{
    bool found = false;
    for (int i = 0; i < (int)ARRAYLEN(plays_from); i++)
    {
        struct row *r = row_add(ROW_VALUE, NULL, 0);
        if (!r)
            return;
        r->from = i;
        r->on = i == 0 ? !ed->plays
                : ed->plays && ed->plays_from == plays_from[i]
                  && ed->plays_to == plays_to[i];
        found |= r->on;
    }
    if (!found)
    {
        struct row *r = row_add(ROW_VALUE, NULL, 0);
        if (r)
        {
            r->from = -1; /* a value written by hand, kept (pick_one()) */
            r->on = true;
        }
    }
}

static const char *row_text(const struct row *r, char *buf, size_t size)
{
    if (r->name && r->kind != ROW_FAMILY)
        return r->name;
    switch (pick.kind)
    {
        case PICK_GENRE:
            if (r->kind == ROW_ANY)
                return str(LANG_SMART_ANY_GENRE);
            return family_text(r->name, buf, size);
        case PICK_ARTIST:
            return str(LANG_SMART_ANY_ARTIST);
        case PICK_DECADES:
        case PICK_YEARS:
            if (r->kind == ROW_ANY)
                return str(LANG_SMART_ANY_YEAR);
            return decade_text(r->from, r->to, buf, size);
        case PICK_RATING:
            if (r->kind == ROW_ANY)
                return str(LANG_SMART_ANY_RATING);
            return stars_text(r->from, buf, size);
        case PICK_ADDED:
            return added_text(r->from, buf, size);
        case PICK_PLAYS:
            if (r->from < 0)
                return plays_text(false, ed->plays_from, ed->plays_to, buf,
                                  size);
            return plays_text(r->from == 0, plays_from[r->from],
                              plays_to[r->from], buf, size);
        case PICK_LIMIT:
            return limit_text(r->from, buf, size);
        default:
            return str(order_names[r->from]);
    }
}

/* Any shows On while none of the list is on; Any Year's, while none of the
   other list's values is kept either. */
static bool pick_any_on(void)
{
    for (int i = 0; i < pick.count; i++)
    {
        if (pick.rows[i].on && pick.rows[i].kind != ROW_ANY)
            return false;
    }
    return !pick_kept();
}

static const char *pick_name(int item, void *data, char *buf, size_t size)
{
    (void)data;
    const struct row *r = &pick.rows[item];
    char text[MAX_PATH];
    const char *name = row_text(r, text, sizeof(text));
    if (r->kind == ROW_BAR)
        snprintf(buf, size, "%s", name);
    else if (pick_several())
    {
        const bool on = r->kind == ROW_ANY ? pick_any_on() : r->on;
        snprintf(buf, size, "%s\t%c%s", name, MENU_SWITCH(on),
                 str(on ? LANG_ON : LANG_OFF));
    }
    else if (r->on)
        snprintf(buf, size, "%s\t%c", name, MENU_CHECK);
    else
        snprintf(buf, size, "%s", name);
    return buf;
}

static bool pick_is_group(int item, void *data)
{
    (void)data;
    return item >= 0 && item < pick.count && pick.rows[item].kind == ROW_BAR;
}

static const char *pick_initial(int item, void *data, char *buf, size_t size)
{
    (void)data;
    if (item < 0 || item >= pick.count || pick.rows[item].seek < 0
        || size < 5)
        return NULL;
    const ucschar_t letter = tagcache_initial(tag_artist,
                                              pick.rows[item].seek);
    if (!letter)
        return NULL;
    *utf8encode(letter, (unsigned char *)buf) = '\0';
    return buf;
}

/* Counts the rows of a kind that are on. */
static int pick_on(int kind)
{
    int n = 0;
    for (int i = 0; i < pick.count; i++)
    {
        if (pick.rows[i].on && pick.rows[i].kind == kind)
            n++;
    }
    return n;
}

/* The bytes the rows of a kind on take in the line, as "key=a,b;"; 0 for
   none. */
static size_t pick_bytes(int kind, const char *key)
{
    size_t bytes = 0;
    char num[32];
    for (int i = 0; i < pick.count; i++)
    {
        const struct row *r = &pick.rows[i];
        if (!r->on || r->kind != kind)
            continue;
        if (pick.kind == PICK_RATING)
            bytes += snprintf(num, sizeof(num), "%d", (int)r->from);
        else
        {
            for (const char *s = r->name; *s; s++)
                bytes += escaped(*s) ? 3 : 1;
        }
        bytes++; /* its ',' or the ';' */
    }
    return bytes ? strlen(key) + bytes : 0;
}

/* Room kept free in the line for Date Added, Plays, Limit and Selected By
   at their longest together, and for Show in Smart Mixes. */
#define LINE_ONE_VALUES 104

/* True if the line of the conditions, with the open list's values as they
   are on now, fits the format's. The rest of the line is made into
   ed->line, which the next count makes again, and the list's part is
   measured. */
static bool pick_fits(void)
{
    struct names none = { .count = 0 };
    struct names *g = &ed->genre, *f = &ed->family, *a = &ed->artist;
    const int years = ed->years;
    int16_t year_from[VALUES], year_to[VALUES];
    const uint8_t stars = ed->stars;
    size_t part;
    switch (pick.kind)
    {
        case PICK_GENRE:
            g = f = &none;
            part = pick_bytes(ROW_VALUE, "genre=")
                   + pick_bytes(ROW_FAMILY, "family=");
            break;
        case PICK_ARTIST:
            a = &none;
            part = pick_bytes(ROW_VALUE, "artist=");
            break;
        case PICK_DECADES:
        case PICK_YEARS:
            /* The rest has years= as the list would write it (pick_take());
               then it is restored. */
            memcpy(year_from, ed->year_from, sizeof(year_from));
            memcpy(year_to, ed->year_to, sizeof(year_to));
            if (!years_write(pick_set(), ed->year_from, ed->year_to,
                             &ed->years))
            {
                memcpy(ed->year_from, year_from, sizeof(year_from));
                memcpy(ed->year_to, year_to, sizeof(year_to));
                ed->years = years;
                return false;
            }
            part = 0;
            break;
        default:
            ed->stars = 0;
            part = pick_bytes(ROW_VALUE, "rating=");
            break;
    }
    const bool made = line_make_of(ed->line, sizeof(ed->line), g, f, a);
    if (pick_years())
    {
        memcpy(ed->year_from, year_from, sizeof(year_from));
        memcpy(ed->year_to, year_to, sizeof(year_to));
    }
    ed->years = years;
    ed->stars = stars;
    const size_t rest = strlen(ed->line);
    /* Each part has its ';', and the line its terminator. */
    return made && (rest ? rest + 1 : 0) + part + LINE_ONE_VALUES < LINE;
}

/* In a list of several, a chosen value's On is drawn as a set value
   (set_value_colour() in menu.c) and Off grey; Any's On is grey too, as the
   condition's default, as on the editor's rows (ed_draw_row()). A list of
   one has a check mark instead. */
static void pick_draw_row(struct list_putlineinfo_t *info)
{
    const int item = info->line;
    menu_draw_value_line_as(info, item >= 0 && item < pick.count
                                  && pick.rows[item].kind != ROW_ANY
                                  && pick.rows[item].on);
}

static int pick_action(int action, struct gui_synclist *lists)
{
    lists->callback_draw_item = pick_draw_row;
    lists->callback_is_group = pick_is_group;
    if (pick.kind == PICK_ARTIST)
        gui_synclist_set_initial_callback(lists, pick_initial);
    if (action != ACTION_STD_OK || !pick_several())
        return action;
    const int item = gui_synclist_get_sel_pos(lists);
    if (item < 0 || item >= pick.count)
        return ACTION_REDRAW;
    struct row *r = &pick.rows[item];
    if (r->kind == ROW_ANY)
    {
        /* Any turns every value Off; in Decades or Years, Any Year clears the
           other list's values too (pick.any). */
        for (int i = 0; i < pick.count; i++)
            pick.rows[i].on = false;
        pick.any = true;
        return ACTION_REDRAW;
    }
    if (!r->on)
    {
        /* On only within VALUES and while all the conditions fit a line of the
           format's size, else Done couldn't write them. Decades and Years share
           years=, so the other list's values count too. */
        const int n = pick_on(r->kind);
        r->on = true;
        const bool fits = n + pick_kept() < VALUES && pick_fits();
        r->on = false;
        if (!fits)
        {
            splashf(HZ, str(LANG_SMART_VALUES_MAX), MIN(n, VALUES));
            return ACTION_REDRAW;
        }
    }
    else if (pick_years())
    {
        /* Off: more years than the editor takes come from an older file's
           ranges and are written as runs of years (years_write()); one more
           gap can make more runs than the format takes. */
        r->on = false;
        const bool fits = pick_fits();
        r->on = true;
        if (!fits)
        {
            splashf(HZ, str(LANG_SMART_VALUES_MAX), VALUES);
            return ACTION_REDRAW;
        }
    }
    r->on = !r->on;
    return ACTION_REDRAW;
}

/* Copies the names on in the list closing into the other pool, with those
   of the lists not opened, and makes that pool the current one. */
static void names_again(int kind)
{
    const int other = !ed->pool_now;
    struct names *lists[3] = { &ed->genre, &ed->family, &ed->artist };
    char *pool = ed->pool[other];
    size_t used = 0;
    for (int l = 0; l < 3; l++)
    {
        struct names *n = lists[l];
        const bool opened = (kind == PICK_GENRE && l < 2)
                            || (kind == PICK_ARTIST && l == 2);
        const int row_kind = l == 1 ? ROW_FAMILY : ROW_VALUE;
        int count = 0;
        const char *name[VALUES];
        if (opened)
        {
            for (int i = 0; i < pick.count && count < VALUES; i++)
            {
                if (pick.rows[i].on && pick.rows[i].kind == row_kind)
                    name[count++] = pick.rows[i].name;
            }
        }
        else
        {
            for (int i = 0; i < n->count; i++)
                name[count++] = n->name[i];
        }
        n->count = 0;
        for (int i = 0; i < count; i++)
        {
            const size_t len = strlen(name[i]);
            if (used + len + 1 > LINE)
                break;
            memcpy(pool + used, name[i], len + 1);
            n->name[n->count++] = pool + used;
            used += len + 1;
        }
    }
    ed->pool_now = other;
    ed->pool_used = used;
}

/* Takes the choice of a list of several into the conditions. */
static void pick_take(void)
{
    switch (pick.kind)
    {
        case PICK_GENRE:
        case PICK_ARTIST:
            names_again(pick.kind);
            break;
        case PICK_DECADES:
        case PICK_YEARS:
        {
            /* Unchanged years keep the line as the file had it, ranges and
               all; changed ones are written anew (years_write()), which fits,
               as the list let the change through. */
            const struct years_set *now = pick_set();
            int16_t from[VALUES], to[VALUES];
            int n;
            if (memcmp(now, &ed->set, sizeof(*now))
                && years_write(now, from, to, &n))
            {
                memcpy(ed->year_from, from, sizeof(from));
                memcpy(ed->year_to, to, sizeof(to));
                ed->years = n;
                years_expand();
            }
            break;
        }
        case PICK_RATING:
            ed->stars = 0;
            for (int i = 0; i < pick.count; i++)
            {
                if (pick.rows[i].on && pick.rows[i].kind == ROW_VALUE)
                    ed->stars |= 1u << pick.rows[i].from;
            }
            break;
    }
}

/* Takes the row chosen in a list of one: true if it's another value. */
static bool pick_one(int item)
{
    const struct row *r = &pick.rows[item];
    switch (pick.kind)
    {
        case PICK_ADDED:
            ed->added = r->from;
            break;
        case PICK_PLAYS:
            if (r->from < 0)
                break;
            ed->plays = r->from > 0;
            ed->plays_from = plays_from[r->from];
            ed->plays_to = plays_to[r->from];
            break;
        case PICK_LIMIT:
            ed->limit = r->from;
            break;
        case PICK_ORDER:
            ed->order = r->from;
            break;
    }
    return !r->on;
}

static const int row_titles[] = {
    LANG_ID3_GENRE, LANG_ID3_ARTIST, LANG_SMART_DECADES, LANG_SMART_YEARS,
    LANG_SMART_DATE_ADDED, LANG_SMART_RATING, LANG_SMART_PLAYS,
    LANG_SMART_LIMIT, LANG_SMART_SELECTED_BY,
};

/* Shows the list of a condition's values: 1 when it closes, 0 if the
   buffer was lost, -1 for USB. */
static int pick_show(int kind)
{
    static const long added[] = { 0, 7, 30, 90, 365 };
    static const long limits[] = { 0, 25, 50, 100, 250, 500, 1000 };
    static const long orders[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    pick_room(kind, row_titles[kind]);
    switch (kind)
    {
        case PICK_GENRE:  genre_rows(); break;
        case PICK_ARTIST: artist_rows(); break;
        case PICK_DECADES:
        case PICK_YEARS:  years_rows(); break;
        case PICK_RATING: rating_rows(); break;
        case PICK_ADDED:  one_rows(added, ARRAYLEN(added), ed->added); break;
        case PICK_PLAYS:  plays_rows(); break;
        case PICK_LIMIT:  one_rows(limits, ARRAYLEN(limits), ed->limit); break;
        default:          one_rows(orders, ARRAYLEN(orders), ed->order); break;
    }
    /* Opens on the first value On, as Settings' lists open on theirs. */
    int first = 0;
    for (int i = 0; i < pick.count; i++)
    {
        if (pick.rows[i].on && pick.rows[i].kind != ROW_ANY)
        {
            first = i;
            break;
        }
    }
    struct simplelist_info info;
    simplelist_info_init(&info, str(pick.title), pick.count, NULL);
    info.get_name = pick_name;
    info.action_callback = pick_action;
    info.title_icon = Icon_NOICON;
    info.timeout = HZ;
    info.selection = first;
    if (simplelist_show_list(&info))
        return -1;
    if (ed_lost())
        return 0;
    if (pick_several())
        pick_take();
    else if (info.selection >= 0 && info.selection < pick.count)
        pick_one(info.selection);
    return 1;
}

enum {
    E_COUNT, E_GENRE, E_ARTIST, E_DECADES, E_YEARS, E_ADDED, E_RATING,
    E_PLAYS, E_LIMIT, E_ORDER, E_MIX, E_DONE,
};

static const char *ed_title;

/* Selected By shows only with a limit. */
static int ed_row(int item)
{
    return !ed->limit && item >= E_ORDER ? item + 1 : item;
}

static int ed_rows(void)
{
    return ed->limit ? E_DONE + 1 : E_DONE;
}

static const char *ed_name(int item, void *data, char *buf, size_t size)
{
    (void)data;
    const int row = ed_row(item);
    char value[MAX_PATH];
    const char *v;
    switch (row)
    {
        case E_COUNT:
        {
            if (!ed->counted)
                return "";
            const struct lp_row_shown shown = {
                .known = true, .count = ed->songs, .seconds = ed->seconds,
            };
            const char *text = lp_rows_text(&shown, buf, size);
            return text ? text : "";
        }
        case E_GENRE:  v = genre_value(value, sizeof(value), false); break;
        case E_ARTIST: v = artist_value(value, sizeof(value), false); break;
        case E_DECADES:
            v = years_value(value, sizeof(value), false, OF_DECADES);
            break;
        case E_YEARS:
            v = years_value(value, sizeof(value), false, OF_YEARS);
            break;
        case E_ADDED:  v = added_text(ed->added, value, sizeof(value)); break;
        case E_RATING: v = rating_value(value, sizeof(value), false); break;
        case E_PLAYS:
            v = plays_text(!ed->plays, ed->plays_from, ed->plays_to, value,
                           sizeof(value));
            break;
        case E_LIMIT:  v = limit_text(ed->limit, value, sizeof(value)); break;
        case E_ORDER:  v = str(order_names[ed->order]); break;
        case E_MIX:
            /* Switches in place, as Settings > Music Menu's rows do. */
            snprintf(buf, size, "%s\t%c%s", str(LANG_SMART_SHOW_IN_MIXES),
                     MENU_SWITCH(ed->mix), str(ed->mix ? LANG_ON : LANG_OFF));
            return buf;
        default:
            return str(LANG_SMART_DONE);
    }
    snprintf(buf, size, "%s\t%s", str(row_titles[row - E_GENRE]), v);
    return buf;
}

static bool ed_is_group(int item, void *data)
{
    (void)data;
    return item == E_COUNT;
}

/* Cuts value to width in font with "…": a value of several after the last
   ", " that fits, a single one within its letters. NULL if not even one
   letter fits. */
static const char *value_fit(const char *value, bool several, int font,
                             int width, char *buf, size_t size)
{
    strlcpy(buf, value, size);
    while (several)
    {
        char *cut = NULL;
        for (char *p = strstr(buf, ", "); p; p = strstr(p + 1, ", "))
            cut = p;
        if (!cut)
            break;
        *cut = '\0';
        const size_t len = strlen(buf);
        strlcat(buf, "…", size);
        int w;
        font_getstringsize((const unsigned char *)buf, &w, NULL, font);
        if (w <= width)
            return buf;
        buf[len] = '\0';
    }
    char first[MAX_PATH];
    strlcpy(first, buf, sizeof(first));
    const char *fit = line_fit(first, font, width, buf, size);
    if (fit == first)
        strlcpy(buf, first, size);
    return fit ? buf : NULL;
}

/* True if a row's value is other than its condition's default: Any, Off,
   Limit's None, Decades' or Years' None and Selected By's Random are drawn
   grey, the others as a set value (set_value_colour() in menu.c). The
   defaults are those the rows' value and text functions show: change both
   together. */
static bool ed_changed(int row)
{
    switch (row)
    {
        case E_GENRE:  return ed->genre.count || ed->family.count;
        case E_ARTIST: return ed->artist.count;
        case E_DECADES: return years_count(OF_DECADES);
        case E_YEARS:  return years_count(OF_YEARS);
        case E_ADDED:  return ed->added;
        case E_RATING: return ed->stars;
        case E_PLAYS:  return ed->plays;
        case E_LIMIT:  return ed->limit;
        case E_ORDER:  return ed->order != BY_RANDOM;
        case E_MIX:    return ed->mix;
        default:       return false;
    }
}

/* Draws a row's value, in the accent if changed (ed_changed()), cut short
   where the row's name would lose its room beside it, so that the name is
   always whole. menu_draw_value_line() draws a value whole and cuts the
   name, as Settings have it, and the iPod Photo's rows are too narrow for
   some languages' longest values, as "Least Recently Played" or VALUE_CHARS
   of several. Each value shows whole in its own list. */
static void ed_draw_row(struct list_putlineinfo_t *info)
{
    const int row = ed_row(info->line);
    const bool changed = ed_changed(row);
    const char *text = info->dsp_text;
    const char *tab = strchr(text, '\t');
    if (!tab || row == E_MIX)
    {
        menu_draw_value_line_as(info, changed);
        return;
    }
    char name[MAX_PATH];
    strlcpy(name, text, MIN((size_t)(tab - text) + 1, sizeof(name)));
    int value_font = font_find(ui_font_file(UI_FONT_MENU_VALUE));
    if (value_font < 0)
        value_font = info->vp->font;
    int name_w, value_w;
    font_getstringsize((const unsigned char *)name, &name_w, NULL,
                       info->vp->font);
    font_getstringsize((const unsigned char *)tab + 1, &value_w, NULL,
                       value_font);
    /* The room menu_draw_value_line() leaves a value on a row without a
       chevron, as the editor's rows are. */
    const int room = info->vp->width - ui_metric(UI_METRIC_VALUE_MARGIN)
                     - info->x - info->item_indent - name_w
                     - ui_metric(UI_METRIC_VALUE_GAP);
    char value[MAX_PATH], line[MAX_PATH];
    const char *fit = value_w > room ?
        value_fit(tab + 1, row == E_GENRE || row == E_ARTIST
                           || row == E_DECADES || row == E_YEARS
                           || row == E_RATING,
                  value_font, room, value, sizeof(value)) : NULL;
    if (!fit)
    {
        menu_draw_value_line_as(info, changed);
        return;
    }
    snprintf(line, sizeof(line), "%s\t%s", name, fit);
    struct list_putlineinfo_t fitted = *info;
    fitted.dsp_text = line;
    menu_draw_value_line_as(&fitted, changed);
}

/* Counts the files marked Show in Smart Mixes other than the one edited,
   reading them through the pick room, which is free on the editor's own
   list. */
static void count_other(const char *path, const char *line, void *data)
{
    (void)line;
    if (!ed_file || !lp_same_file(path, ed_file))
        (*(int *)data)++;
}

static int marked_others(void)
{
    int n = 0;
    smart_own_shown(ed->pick_buf, ed->pick_size, count_other, &n);
    return n;
}

static int ed_action(int action, struct gui_synclist *lists)
{
    lists->callback_draw_item = ed_draw_row;
    lists->callback_is_group = ed_is_group;
    /* Nothing reads ed once the buffer was taken from under it, as by Night
       Mode's theme switch over a folder's menu; ed_show() gives up after the
       list. */
    if (action != ACTION_STD_OK || ed_lost()
        || ed_row(gui_synclist_get_sel_pos(lists)) != E_MIX)
        return action;
    /* Switches in place. On for one more than Smart Mixes has pages for says
       so and stays Off. */
    if (!ed->mix && marked_others() >= SMART_OWN_SHOWN_MAX)
        splashf(HZ * 2, "%s", str(LANG_SMART_MIXES_FULL));
    else
        ed->mix = !ed->mix;
    return ACTION_REDRAW;
}

/* Shows the editor on its conditions, the cursor on row: 1 for Done, 0 for
   Menu or a lost buffer, -1 for USB. */
static int ed_show(int row)
{
    int selection = ed->limit || row < E_ORDER ? row : row - 1;
    for (;;)
    {
        struct simplelist_info info;
        simplelist_info_init(&info, (char *)ed_title, ed_rows(), NULL);
        info.get_name = ed_name;
        info.action_callback = ed_action;
        info.title_icon = Icon_NOICON;
        info.timeout = HZ;
        info.selection = selection;
        if (simplelist_show_list(&info))
            return -1;
        if (info.selection < 0 || ed_lost())
            return 0;
        selection = info.selection;
        const int row = ed_row(selection);
        if (row == E_DONE)
            return 1;
        if (row == E_COUNT || row == E_MIX)
            continue;
        transition_begin(TRANSITION_FORWARD);
        const int r = pick_show(row - E_GENRE);
        if (r < 0)
            return -1;
        if (ed_lost())
            return 0;
        transition_begin(TRANSITION_BACK);
        /* Without a limit, Selected By goes; the cursor stays on Limit. */
        recount();
    }
}

/* Takes the editor's room from the plugin buffer: ed, the count's room and
   at least 64 KB for a list. False if the buffer is smaller. */
static bool ed_take(void)
{
    size_t size;
    char *buf = plugin_get_buffer(&size);
    if (!buf)
        return false;
    char *at = (char *)ALIGN_UP((uintptr_t)buf, 8);
    const size_t count = ALIGN_UP(smart_count_room(), 8);
    const size_t need = (at - buf) + ALIGN_UP(sizeof(struct ed), 8) + count
                        + 64 * 1024;
    if (size < need)
        return false;
    ed = (struct ed *)at;
    memset(ed, 0, sizeof(*ed));
    ed_gen = plugin_buffer_gen();
    ed->count_buf = at + ALIGN_UP(sizeof(struct ed), 8);
    ed->count_size = count;
    ed->pick_buf = ed->count_buf + count;
    ed->pick_size = buf + size - ed->pick_buf;
    return true;
}

/* Makes a name of the conditions for the letter ring to offer: the genres,
   artists and years, "Indie, Indie Pop · 2010s"; else the stars; else Smart
   Playlist. It has no character a file name can't have. */
static void name_make(char *name, size_t size)
{
    name[0] = '\0';
    const char *parts[3];
    int n = 0;
    char g[MAX_PATH], a[MAX_PATH], y[MAX_PATH];
    if (ed->genre.count || ed->family.count)
        parts[n++] = genre_value(g, sizeof(g), true);
    if (ed->artist.count)
        parts[n++] = artist_value(a, sizeof(a), true);
    if (years_count(OF_ALL))
        parts[n++] = years_value(y, sizeof(y), true, OF_ALL);
    if (!n && ed->stars)
        parts[n++] = rating_value(g, sizeof(g), true);
    for (int i = 0; i < n; i++)
    {
        if (i)
            strlcat(name, " · ", size);
        strlcat(name, parts[i], size);
    }
    /* A character a file name can't hold becomes a space, never a second one:
       "Évtized: 2000" names "Évtized 2000". No dot or space comes first, as of
       ".38 Special": a name starting with a dot is hidden, listed nowhere. */
    char *w = name;
    for (const char *c = name; *c; c++)
    {
        const char ch = strchr("/\\:*?\"<>|", *c) || (unsigned char)*c < 0x20
                        ? ' ' : *c;
        if ((w == name && (ch == ' ' || ch == '.'))
            || (ch == ' ' && w[-1] == ' '))
            continue;
        *w++ = ch;
    }
    *w = '\0';
    /* No dot or space at its end either. */
    size_t len = strlen(name);
    while (len > 0 && (name[len - 1] == ' ' || name[len - 1] == '.'))
        name[--len] = '\0';
    if (!name[0])
        strmemccpy(name, str(LANG_SMART_NAME), size);
}

int smart_editor_new(const char *dir, char *made, size_t size)
{
    ed_file = NULL;
    if (!ed_take())
    {
        splashf(HZ, "%s", str(LANG_FAILED));
        return 0;
    }
    ed_title = str(LANG_SMART_NEW_TITLE);
    transition_begin(TRANSITION_FORWARD);
    recount();
    int row = E_GENRE;
    for (;;)
    {
        const int r = ed_show(row);
        if (r <= 0)
        {
            if (r == 0)
                transition_begin(TRANSITION_BACK);
            return r;
        }
        char name[MAX_PATH];
        name_make(name, sizeof(name));
        const int named = ip_new_smart_name(dir, name, made, size);
        if (named < 0)
            return -1;
        if (ed_lost())
            return 0;
        if (named > 0)
            break;
        /* Menu on the letter ring goes back to the conditions as they were, on
           Done, as Menu goes back anywhere. */
        transition_begin(TRANSITION_BACK);
        row = E_DONE;
    }
    if (!line_make(ed->line, sizeof(ed->line))
        || !smart_own_write(made, ed->line))
    {
        splashf(HZ, "%s", str(LANG_FAILED));
        return 0;
    }
    return 1;
}

int smart_editor_edit(const char *file)
{
    ed_file = file;
    if (!ed_take())
    {
        splashf(HZ, "%s", str(LANG_FAILED));
        return 0;
    }
    /* Reads the file through the pick room, which is free yet. */
    if (!smart_own_read(file, ed->pick_buf, ed->pick_size))
        return 0;
    strmemccpy(ed->was, ed->pick_buf, sizeof(ed->was));
    strmemccpy(ed->line, ed->was, sizeof(ed->line));
    line_read(ed->line);
    years_expand();
    /* The title is its name without .m3u8. */
    static char title[MAX_PATH];
    const char *base = strrchr(file, '/');
    strmemccpy(title, base ? base + 1 : file, sizeof(title));
    char *ext = strrchr(title, '.');
    if (ext && ext != title)
        *ext = '\0';
    ed_title = title;
    transition_begin(TRANSITION_FORWARD);
    recount();
    const int r = ed_show(E_GENRE);
    if (r <= 0)
    {
        if (r == 0)
            transition_begin(TRANSITION_BACK);
        return r;
    }
    transition_begin(TRANSITION_BACK);
    /* Unchanged: nothing is written and its songs stay as they are. */
    if (!line_make(ed->line, sizeof(ed->line)) || !strcmp(ed->line, ed->was))
        return 0;
    if (!smart_own_write(file, ed->line))
    {
        splashf(HZ, "%s", str(LANG_FAILED));
        return 0;
    }
    return 1;
}
