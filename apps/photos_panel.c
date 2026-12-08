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
#include <stdint.h>
#include <string.h>
#include "config.h"
#include "core_alloc.h"
#include "crc32.h"
#include "dir.h"
#include "file.h"
#include "plugin.h"
#include "system.h"
#include "string-extra.h"
#include "photos_panel.h"
#include "mh_walk.h"
#include "misc.h"
#include "kernel.h"
#include "viewport.h"
#include "skin_engine/skin_engine.h"
#include "skin_engine/menu_slideshow.h"
#ifdef HAVE_PHOTOS_SLIDES
#include <stdio.h>
#include <stdlib.h>
#include "audio.h"
#include "hang.h"
#include "album_header.h"
#include "health_log.h"
#endif

#define PHOTOS_DIR "/Photos"
#define PHOTO_DB_NAME "Photo Database"
#define STAMP_FILE ROCKBOX_DIR "/photos_panel.dat"

static int remembered_count = -1;

static uint32_t le32(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The place of the section with the list of images, and its sizes, or -1.
   The sections walked as mh_walk.h has it: on the UI thread, which a loop of
   them would hold. */
static off_t images_section(int fd, uint32_t *header, uint32_t *total)
{
    unsigned char h[24];
    if (read(fd, h, sizeof(h)) != sizeof(h) || memcmp(h, "mhfd", 4))
        return -1;
    const off_t end = record_end(0, h, MH_FILE_END);
    off_t pos = next_record(0, le32(h + 4), end);
    const int sections = le32(h + 20);
    for (int i = 0; i < sections; i++)
    {
        /* lseek()'s -1 for a failure would pass for a pos of -1 */
        if (pos < 0 || lseek(fd, pos, SEEK_SET) != pos
            || read(fd, h, 14) != 14 || memcmp(h, "mhsd", 4))
            return -1;
        const off_t next = record_end(pos, h, end);
        if (next < 0)
            return -1;
        *header = le32(h + 4);
        *total = le32(h + 8);
        if (h[12] == 1)
            return pos;
        pos = next;
    }
    return -1;
}

/* Reads no more of the database than the count in the header of its list of images */
int photos_count(void)
{
    unsigned char h[12];
    int count = 0;
    uint32_t header, total;
    const int fd = open(PHOTOS_DIR "/" PHOTO_DB_NAME, O_RDONLY);
    if (fd < 0)
        return 0;
    const off_t pos = images_section(fd, &header, &total);
    if (pos >= 0 && lseek(fd, pos + header, SEEK_SET) == pos + (off_t)header
        && read(fd, h, 12) == 12 && !memcmp(h, "mhli", 4))
        count = le32(h + 8);
    close(fd);
    return count;
}

/* Finder writes the database again at every sync, with its header and the albums a little
   different, but the list of images byte for byte the same when the photos are. This
   tells them apart, 0 if it can't. */
static uint32_t images_hash(void)
{
    enum { BUF_SIZE = 16384 };
    uint32_t hash = 0, header, total;
    const int fd = open(PHOTOS_DIR "/" PHOTO_DB_NAME, O_RDONLY);
    if (fd < 0)
        return 0;
    const off_t pos = images_section(fd, &header, &total);
    const int handle = pos >= 0 ? core_alloc(BUF_SIZE) : 0;
    if (handle > 0)
    {
        core_pin(handle);
        char *buf = core_get_data(handle);
        cpu_boost(true);
        hash = 0xffffffff;
        lseek(fd, pos, SEEK_SET);
        while (total > 0)
        {
            const ssize_t got = read(fd, buf, MIN(total, BUF_SIZE));
            if (got <= 0)
            {
                hash = 0;
                break;
            }
            hash = crc_32(buf, got, hash);
            total -= got;
        }
        cpu_boost(false);
        core_unpin(handle);
        core_free(handle);
    }
    close(fd);
    return hash;
}

int photos_panel_count(void)
{
    if (remembered_count < 0)
        remembered_count = photos_count();
    return remembered_count;
}

/* Size and time of the database, both 0 without one */
static void database_stamp(uint32_t stamp[2])
{
    stamp[0] = stamp[1] = 0;
    DIR *dir = opendir(PHOTOS_DIR);
    if (!dir)
        return;
    struct dirent *entry;
    while ((entry = readdir(dir)))
    {
        if (strcasecmp(entry->d_name, PHOTO_DB_NAME))
            continue;
        struct dirinfo info = dir_get_info(dir, entry);
        stamp[0] = info.size;
        stamp[1] = info.mtime;
        break;
    }
    closedir(dir);
}

/* How the collages are made, in their stamp: those made another way, as on
   the panel's gradient of one theme, or without the albums', are made again
   once */
#define PANEL_VERSION 3

static void write_stamp(const uint32_t stamp[2], uint32_t hash)
{
    const uint32_t all[4] = { stamp[0], stamp[1], hash, PANEL_VERSION };
    whole_file_write(STAMP_FILE, all, sizeof(all));
}

static bool panel_stale(const uint32_t now[2])
{
    uint32_t made[4] = { 0, 0, 0, 0 };
    const int fd = open(STAMP_FILE, O_RDONLY);
    if (fd >= 0)
    {
        if (read(fd, made, sizeof(made)) != sizeof(made)
            || made[3] != PANEL_VERSION)
            made[0] = made[1] = made[2] = 0;
        close(fd);
    }
    /* Not stale with the database as it was when the collages were made, or
       with none and nothing made of one. Written again, its albums may be
       others with the same photos: photos_panel_update() finds what there
       is to make. */
    return memcmp(now, made, 2 * sizeof(*now)) != 0;
}

static bool panel_update(const uint32_t now[2], void (*making)(void))
{
    uint32_t made[4] = { 0, 0, 0, 0 };
    remembered_count = -1;
    const int fd = open(STAMP_FILE, O_RDONLY);
    if (fd >= 0)
    {
        if (read(fd, made, sizeof(made)) != sizeof(made)
            || made[3] != PANEL_VERSION)
            made[2] = 0;
        close(fd);
    }
    const uint32_t hash = images_hash();

    if (photos_panel_count() > 0 && made[2] && hash == made[2]
        && file_exists(PHOTOS_PANEL_FILE))
    {
        /* Finder writes the database again at every sync: with the same
           photos the main menu's collage and the skins stay, and where there
           are albums' collages they are made again only if the plugin reads
           other albums than they were made of */
#ifdef HAVE_PHOTOS_ALBUM_PANELS
        plugin_load(PLUGIN_APPS_DIR "/photos.rock", PHOTOS_PANELS_MAKE);
        /* not made, as for want of room, the plugin leaves no file of them:
           tried again at the next boot, the stamp as it was */
        if (file_exists(PHOTOS_PANELS_FILE))
#endif
            write_stamp(now, hash);
        return false;
    }
    if (photos_panel_count() > 0)
    {
        /* other photos: the collages are made, which takes a while and
           is said; a sync that wrote the same photos again says nothing */
        if (making)
            making();
        /* the old one put aside: a load refused, as with a plugin open, left
           it there, and its stamp was written as if it were made again */
        remove(PHOTOS_PANEL_FILE ".old"); /* of a make cut short */
        rename(PHOTOS_PANEL_FILE, PHOTOS_PANEL_FILE ".old");
        plugin_load(PLUGIN_APPS_DIR "/photos.rock", PHOTOS_PANEL_MAKE);
        /* it's tried again at the next boot */
        if (!file_exists(PHOTOS_PANEL_FILE))
        {
            rename(PHOTOS_PANEL_FILE ".old", PHOTOS_PANEL_FILE);
            return false;
        }
        remove(PHOTOS_PANEL_FILE ".old");
#ifdef HAVE_PHOTOS_ALBUM_PANELS
        /* The main menu's made and the albums' not: the stamp of these
           photos and of no database's time, so that the next boot tries the
           albums' alone again. The skins are loaded for the new collage. */
        if (!file_exists(PHOTOS_PANELS_FILE))
        {
            const uint32_t none[2] = { 0, 0 };
            write_stamp(none, hash);
            return true;
        }
#endif
    }
    else
    {
        /* no photos: the skins only if they have a collage to lose, not at
           every sync that writes an empty database again */
        const bool had = file_exists(PHOTOS_PANEL_FILE);
        remove(PHOTOS_PANEL_FILE);
        remove(PHOTOS_PANELS_FILE);
        write_stamp(now, hash);
        return had;
    }

    write_stamp(now, hash);
    return true;
}

#ifdef HAVE_PHOTOS_SLIDES
/** The list of the photos' screens, for the main menu's Photos pane **/

/* Its header, then where each photo's frame of PHOTOS_SLIDE_FORMAT is, of
   the screen's size, in the order of the database's list of images: those
   without one left out. Made whole beside it, put in its place; again as the
   database's stamp changes. With no database, a list of none of its stamp. */
#define SLIDES_NEW     ROCKBOX_DIR "/photos_slides.new"
#define SLIDES_MAGIC   0x50535752 /* "RWSP" */
#define SLIDES_VERSION 2          /* 2: the frames' way in the header */
#define SLIDE_BYTES    (PHOTOS_SLIDE_W * PHOTOS_SLIDE_H * (int)sizeof(fb_data))

/* How the frames lie, as plugins/photos.c's screen_way: turned or not, each
   little-endian, then big-endian. The 1024's are the screen's rows. */
enum {
    WAY_ANTICLOCKWISE,  /* the frame's row m the screen's column W - 1 - m,
                           top down: the iPod photo's description's way */
    WAY_CLOCKWISE,      /* row m column m, bottom up */
    WAY_ROWS,           /* the screen's rows */
    WAY_TURNS
};
#define WAYS (2 * WAY_TURNS)

struct slides_header {
    uint32_t magic, version;
    uint32_t stamp[2];      /* database_stamp() of the database it lists */
    uint32_t format;        /* PHOTOS_SLIDE_FORMAT */
    uint32_t count;         /* of entries */
    uint32_t way;           /* how the frames lie, WAY_* above */
    uint32_t told;          /* the photo of the list, counted from 1, that
                               told it (tell_way()); 0 for none: the
                               description's, or the 1024's rows */
};

struct slide {
    uint32_t offset;        /* in Thumbs/F<format>_<file>.ithmb */
    uint32_t file;
};

static unsigned slides_id;

unsigned photos_slides_id(void)
{
    return slides_id;
}

static bool slides_head_ok(const struct slides_header *h,
                           const uint32_t now[2])
{
    return h->magic == SLIDES_MAGIC && h->version == SLIDES_VERSION
           && h->format == PHOTOS_SLIDE_FORMAT
#ifdef PHOTOS_SLIDE_TURNED
           && h->way < WAYS
#else
           && h->way == WAY_ROWS
#endif
           && h->stamp[0] == now[0] && h->stamp[1] == now[1];
}

static bool slides_stale(const uint32_t now[2])
{
    struct slides_header h;
    const int fd = open(PHOTOS_SLIDES_FILE, O_RDONLY);
    const bool made = fd >= 0 && read(fd, &h, sizeof(h)) == sizeof(h)
                      && slides_head_ok(&h, now);
    if (fd >= 0)
        close(fd);
    /* found current: a list found to have no photo is asked again */
    slides_id++;
    return !made;
}

/* The database through a window of it, as plugins/photos.c's db_get(): the
   records' headers where the walk needs them, most within what's read. Its
   buffer taken at Updating Library without music, else a sector's on the
   stack */
#define WINDOW_BIG   16384
#define WINDOW_SMALL 512
#define WINDOW_ALIGN 512
struct window {
    int fd;
    unsigned char *buf;
    int size;
    off_t pos;
    int len;
};

static const unsigned char *window_get(struct window *w, off_t pos, int len)
{
    /* the end not past 2^31, which the 32-bit sum below would wrap */
    if (len > w->size || pos < 0 || pos > 0x7fffffff - (off_t)len)
        return NULL;
    if (pos < w->pos || pos + len > w->pos + w->len)
    {
        /* from the sector it begins in, where it fits so */
        off_t start = pos & ~(off_t)(WINDOW_ALIGN - 1);
        if (pos + len > start + w->size)
            start = pos;
        if (lseek(w->fd, start, SEEK_SET) != start)
            return NULL;
        w->pos = start;
        w->len = read(w->fd, w->buf, w->size);
        if (w->len < (int)(pos - start) + len)
        {
            w->len = 0;
            return NULL;
        }
    }
    return w->buf + (pos - w->pos);
}

/* N of the name ":Thumbs:F1024_N.ithmb" in the mhod at pos, within end,
   UTF-16 or not, as plugins/photos.c's ithmb_number(): 0 for none */
static uint32_t frame_file(struct window *w, off_t pos, off_t end)
{
    enum { NAME_MOST = 96 };
    const unsigned char *p = pos >= 0 ? window_get(w, pos, 36) : NULL;
    if (!p || memcmp(p, "mhod", 4) || record_end(pos, p, end) < 0)
        return 0;
    const uint32_t total = le32(p + 8);
    const bool wide = p[28] == 2;
    const uint32_t len = total > 36 ? MIN(MIN(le32(p + 24), total - 36),
                                          (uint32_t)NAME_MOST) : 0;
    p = window_get(w, pos + 36, len);
    if (!p)
        return 0;
    /* the digits after the last '_' */
    uint32_t n = 0;
    bool digits = false;
    const uint32_t unit = wide ? 2 : 1;
    for (uint32_t i = 0; i + unit <= len; i += unit)
    {
        const unsigned c = wide ? (unsigned)(p[i] | p[i + 1] << 8) : p[i];
        if (c == '_')
        {
            n = 0;
            digits = true;
        }
        else if (digits && c >= '0' && c <= '9')
            n = n < 1000 ? n * 10 + (c - '0') : n;
        else
            digits = false;
    }
    return n > 0 && n < 256 ? n : 0;
}

/* The iPod photo's 1015, 130x88, fitted, which Finder writes upright and
   little-endian, as the description RockWheel's USB mode gives it has:
   what tell_way() holds a frame against */
#define REF_FORMAT 1015
#define REF_W      130
#define REF_H      88
#define WAY_TRIES  8 /* photos tried at most, as plugins/photos.c */

struct way_ref {
    struct slide slide;     /* the photo's frame */
    uint32_t offset;        /* its 1015, in Thumbs/F1015_<file>.ithmb */
    uint32_t file;
    int x, y, w, h;         /* the picture in the 1015, without its bars */
    uint32_t no;            /* the photo's of the list, from 1 */
};

/* the photo's frame of the format at the screen's size, from the mhii at
   pos, which ends at end: where it is; false for none. With ref, where its
   1015 is too, ref->file 0 for none. */
static bool slide_of(struct window *w, off_t pos, off_t end,
                     struct slide *slide, struct way_ref *ref)
{
    const unsigned char *p = window_get(w, pos, 20);
    if (!p || memcmp(p, "mhii", 4))
        return false;
    if (ref)
        ref->file = 0;
    bool found = false;
    const int children = le32(p + 12);
    off_t child = next_record(pos, le32(p + 4), end);
    for (int i = 0; i < children && child >= 0; i++)
    {
        p = window_get(w, child, 14);
        const off_t next = p && !memcmp(p, "mhod", 4)
                           ? record_end(child, p, end) : -1;
        if (next < 0)
            break;
        /* a thumbnail's, its mhni within it (p let go as more is read) */
        if ((p[12] | p[13] << 8) == 2)
        {
            const off_t at = next_record(child, le32(p + 4), next);
            const unsigned char *q = at >= 0 ? window_get(w, at, 36) : NULL;
            const off_t q_end = q && !memcmp(q, "mhni", 4)
                                ? record_end(at, q, next) : -1;
            const uint32_t format = q_end >= 0 ? le32(q + 16) : 0;
            if (!found && format == PHOTOS_SLIDE_FORMAT
                && le32(q + 24) == SLIDE_BYTES)
            {
                slide->offset = le32(q + 20);
                const off_t name = next_record(at, le32(q + 4), q_end);
                slide->file = frame_file(w, name, q_end);
                if (slide->file == 0)
                    return false;
                found = true;
            }
#ifdef PHOTOS_SLIDE_TURNED
            /* as plugins/photos.c's parse_mhni() takes it, the picture's
               place in it inside the 130x88 */
            else if (ref && format == REF_FORMAT
                     && le32(q + 24) == REF_W * REF_H * sizeof(fb_data))
            {
                const int vpad = (int16_t)(q[28] | q[29] << 8);
                const int hpad = (int16_t)(q[30] | q[31] << 8);
                const int height = (int16_t)(q[32] | q[33] << 8);
                const int width = (int16_t)(q[34] | q[35] << 8);
                const uint32_t offset = le32(q + 20);
                if (hpad >= 0 && vpad >= 0 && width > 0 && height > 0
                    && hpad + width <= REF_W && vpad + height <= REF_H)
                {
                    const off_t name = next_record(at, le32(q + 4), q_end);
                    ref->file = frame_file(w, name, q_end);
                    ref->offset = offset;
                    ref->x = hpad;
                    ref->y = vpad;
                    ref->w = width;
                    ref->h = height;
                }
            }
#endif
        }
        if (found && (!ref || ref->file > 0))
            break;
        child = next;
    }
    return found;
}

/* a whole frame of bytes at offset in the file, the file's end not before
   it and the offset within 2^31, which lseek()'s -1 of a failure would pass
   for as a 32-bit off_t: the file at it, else -1 */
static int frame_open(const char *path, uint32_t offset, int32_t bytes)
{
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    const off_t size = ffilesize(fd);
    if (offset > (uint32_t)(INT32_MAX - bytes) || size < 0
        || (off_t)offset + bytes > size
        || lseek(fd, offset, SEEK_SET) != (off_t)offset)
    {
        close(fd);
        return -1;
    }
    return fd;
}

#ifdef PHOTOS_SLIDE_TURNED
/* Told by photos, as plugins/photos.c's tell_screen_way(), reproduced here
   in the core, which can't call the plugin's, and read through a buffer
   rather than of the whole frame in memory, so that it's told with music
   playing too: the 9 parts of the middle half of the photo's 1015 against
   the same of its frame read each way, the nearest taken when it's clearly
   so. Of WAY_TRIES photos at most, else, and with none of a 1015, the
   description's. */

/* each of the screen's x (or y) from from, size long: its part's column (or
   row), 0 to 2, of the middle half, or -1 outside it */
static void parts_of(int8_t *of, int len, int from, int size)
{
    memset(of, -1, len);
    for (int j = 0; j < 3; j++)
        for (int u = from + size / 4 + j * size / 6;
             u < from + size / 4 + (j + 1) * size / 6; u++)
            if (u >= 0 && u < len)
                of[u] = j;
}

/* their pixels in each part, as middle_parts() has them */
static void parts_count(const int8_t *cols, int width, const int8_t *rows,
                        int height, int n[9])
{
    memset(n, 0, 9 * sizeof(*n));
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            if (rows[y] >= 0 && cols[x] >= 0)
                n[rows[y] * 3 + cols[x]]++;
}

static void add_pixel(int sum[3], unsigned p)
{
    sum[0] += (p >> 11) << 3;
    sum[1] += ((p >> 5) & 63) << 2;
    sum[2] += (p & 31) << 3;
}

/* The sums of the parts, of the 1015's (frame false: upright and
   little-endian, as it's stored) or of the frame's read each way, of the
   file at offset through buf, size at a time: false if it's not read
   whole */
static bool parts_sum(const char *path, uint32_t offset, bool frame,
                      const int8_t *cols, const int8_t *rows,
                      unsigned char *buf, int size, int sum[][9][3])
{
    const int width = frame ? PHOTOS_SLIDE_W : REF_W;
    const int height = frame ? PHOTOS_SLIDE_H : REF_H;
    const int32_t bytes = width * height * 2;
    const int fd = frame_open(path, offset, bytes);
    if (fd < 0)
        return false;
    memset(sum, 0, (frame ? WAYS : 1) * sizeof(*sum));
    /* the pixel's place as stored: turned, column c of row m, rows of
       PHOTOS_SLIDE_H pixels; as the screen's rows, x of row y */
    int m = 0, c = 0, x = 0, y = 0;
    bool ok = true;
    for (int32_t done = 0; ok && done < bytes; )
    {
        const int part = MIN(size & ~1, bytes - done);
        if (read(fd, buf, part) != part)
        {
            ok = false;
            break;
        }
        for (int k = 0; k < part; k += 2)
        {
            const unsigned p = buf[k] | buf[k + 1] << 8;
            if (!frame)
            {
                if (rows[y] >= 0 && cols[x] >= 0)
                    add_pixel(sum[0][rows[y] * 3 + cols[x]], p);
            }
            else
            {
                const unsigned q = (p << 8 | p >> 8) & 0xffff;
                /* anticlockwise: the screen's x W - 1 - m, y c; clockwise:
                   x m, y H - 1 - c; rows: x, y */
                const int at[WAY_TURNS][2] = {
                    { PHOTOS_SLIDE_W - 1 - m, c },
                    { m, PHOTOS_SLIDE_H - 1 - c },
                    { x, y },
                };
                for (int t = 0; t < WAY_TURNS; t++)
                {
                    const int u = at[t][0], v = at[t][1];
                    if (rows[v] >= 0 && cols[u] >= 0)
                    {
                        const int i = rows[v] * 3 + cols[u];
                        add_pixel(sum[t][i], p);
                        add_pixel(sum[t + WAY_TURNS][i], q);
                    }
                }
                if (++c == PHOTOS_SLIDE_H)
                {
                    c = 0;
                    m++;
                }
            }
            if (++x == width)
            {
                x = 0;
                y++;
            }
        }
        done += part;
    }
    close(fd);
    return ok;
}

/* The way the frame of ref's photo lies, told by its 1015, through buf of
   size; -1 if it doesn't tell, -2 if one of them isn't read */
static int tell_way(const struct way_ref *ref, unsigned char *buf, int size)
{
    char path[48];
    int8_t cols[PHOTOS_SLIDE_W], rows[PHOTOS_SLIDE_H];
    int n[9], sum[WAYS][9][3], ref_parts[9][3];

    parts_of(cols, REF_W, ref->x, ref->w);
    parts_of(rows, REF_H, ref->y, ref->h);
    parts_count(cols, REF_W, rows, REF_H, n);
    snprintf(path, sizeof(path), PHOTOS_DIR "/Thumbs/F%d_%lu.ithmb",
             REF_FORMAT, (unsigned long)ref->file);
    if (!parts_sum(path, ref->offset, false, cols, rows, buf, size, sum))
        return -2;
    for (int i = 0; i < 9; i++)
        for (int k = 0; k < 3; k++)
            ref_parts[i][k] = n[i] ? sum[0][i][k] / n[i] : 0;

    /* its picture's place on the screen: the 1015's fitted the same way */
    int w = PHOTOS_SLIDE_W, h = PHOTOS_SLIDE_H;
    if (ref->w * PHOTOS_SLIDE_H >= ref->h * PHOTOS_SLIDE_W)
        h = MAX(PHOTOS_SLIDE_W * ref->h / ref->w, 4);
    else
        w = MAX(PHOTOS_SLIDE_H * ref->w / ref->h, 4);
    parts_of(cols, PHOTOS_SLIDE_W, (PHOTOS_SLIDE_W - w) / 2, w);
    parts_of(rows, PHOTOS_SLIDE_H, (PHOTOS_SLIDE_H - h) / 2, h);
    parts_count(cols, PHOTOS_SLIDE_W, rows, PHOTOS_SLIDE_H, n);
    snprintf(path, sizeof(path), PHOTOS_DIR "/Thumbs/F%d_%lu.ithmb",
             PHOTOS_SLIDE_FORMAT, (unsigned long)ref->slide.file);
    if (!parts_sum(path, ref->slide.offset, true, cols, rows, buf, size, sum))
        return -2;

    int best = -1, best_diff = 0, second_diff = 0;
    for (int way = 0; way < WAYS; way++)
    {
        int diff = 0;
        for (int i = 0; i < 9; i++)
            for (int k = 0; k < 3; k++)
                diff += abs((n[i] ? sum[way][i][k] / n[i] : 0)
                            - ref_parts[i][k]);
        if (best < 0 || diff < best_diff)
        {
            /* the first way has no runner-up yet: any other one sets it */
            second_diff = best < 0 ? 0x7fffffff : best_diff;
            best = way;
            best_diff = diff;
        }
        else if (diff < second_diff)
            second_diff = diff;
    }
    /* near, 40 a channel at most, and twice as near as any other way: a
       picture much alike turned round, or of one colour, doesn't tell */
    return best_diff <= 9 * 3 * 40 && 2 * best_diff < second_diff ? best : -1;
}
#endif /* PHOTOS_SLIDE_TURNED */

/* On the UI's thread, at Updating Library: the list made anew of the
   database as now, the other threads let run every 32 photos; on the iPod
   photo the way its frames lie told after */
static void slides_make(const uint32_t now[2])
{
    const long started = current_tick;
    struct slides_header h = {
        .magic = SLIDES_MAGIC, .version = SLIDES_VERSION,
        .stamp = { now[0], now[1] }, .format = PHOTOS_SLIDE_FORMAT,
        .way = WAY_ROWS, .told = 0,
    };
#ifdef PHOTOS_SLIDE_TURNED
    h.way = WAY_ANTICLOCKWISE;
    struct way_ref refs[WAY_TRIES];
    int refs_n = 0;
#endif
    /* nothing read from the old one meanwhile (photos_slide_read()) */
    album_header_reader_wait();
    const int out = open(SLIDES_NEW, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (out < 0)
        return;
    bool ok = write(out, &h, sizeof(h)) == sizeof(h);
    unsigned char small[WINDOW_SMALL];
    struct window w = { .fd = -1, .buf = small, .size = sizeof(small),
                        .pos = 0, .len = 0 };
    const int handle = audio_status() ? 0 : core_alloc(WINDOW_BIG);
    if (handle > 0)
    {
        core_pin(handle);
        w.buf = core_get_data(handle);
        w.size = WINDOW_BIG;
    }
    w.fd = open(PHOTOS_DIR "/" PHOTO_DB_NAME, O_RDONLY);
    uint32_t header, total;
    const off_t section = w.fd >= 0 ? images_section(w.fd, &header, &total)
                                    : -1;
    if (section >= 0)
    {
        /* images_section() found the section within the file */
        const off_t end = section + total;
        const off_t list = next_record(section, header, end);
        const unsigned char *p = list >= 0 ? window_get(&w, list, 12) : NULL;
        if (p && !memcmp(p, "mhli", 4))
        {
            const uint32_t count = le32(p + 8);
            off_t at = next_record(list, le32(p + 4), end);
            struct slide slides[32];
            int n = 0;
            cpu_boost(true);
            for (uint32_t i = 0; ok && at >= 0 && i < count; i++)
            {
                if ((i & 31) == 31)
                {
                    yield();
                    hang_ui_alive();
                }
                p = window_get(&w, at, 12);
                const off_t next = p && !memcmp(p, "mhii", 4)
                                   ? record_end(at, p, end) : -1;
                if (next < 0)
                    break;
#ifdef PHOTOS_SLIDE_TURNED
                /* the first photos with a 1015 too, to tell the way by */
                struct way_ref ref;
                struct way_ref *const want = refs_n < WAY_TRIES ? &ref : NULL;
#else
                struct way_ref *const want = NULL;
#endif
                if (slide_of(&w, at, next, &slides[n], want))
                {
                    h.count++;
#ifdef PHOTOS_SLIDE_TURNED
                    if (want && ref.file > 0)
                    {
                        ref.slide = slides[n];
                        ref.no = h.count;
                        refs[refs_n++] = ref;
                    }
#endif
                    if (++n == (int)ARRAYLEN(slides))
                    {
                        ok = write(out, slides, sizeof(slides))
                             == sizeof(slides);
                        n = 0;
                    }
                }
                at = next;
            }
            cpu_boost(false);
            if (ok && n > 0)
                ok = write(out, slides, n * sizeof(*slides))
                     == (ssize_t)(n * sizeof(*slides));
        }
    }
    if (w.fd >= 0)
        close(w.fd);
#ifdef PHOTOS_SLIDE_TURNED
    /* through the window's buffer, free now: told by the first that tells */
    int tried = 0;
    cpu_boost(true);
    for (int i = 0; ok && i < refs_n && !h.told; i++, tried++)
    {
        hang_ui_alive();
        const int way = tell_way(&refs[i], w.buf, w.size);
        if (way >= 0)
        {
            h.way = way;
            h.told = refs[i].no;
        }
        yield();
    }
    cpu_boost(false);
#endif
    if (handle > 0)
    {
        core_unpin(handle);
        core_free(handle);
    }
    ok = ok && lseek(out, 0, SEEK_SET) == 0
         && write(out, &h, sizeof(h)) == sizeof(h);
    close(out);
    if (!ok)
    {
        remove(SLIDES_NEW);
        return;
    }
    remove(PHOTOS_SLIDES_FILE);
    if (rename(SLIDES_NEW, PHOTOS_SLIDES_FILE) < 0)
    {
        remove(SLIDES_NEW);
        return;
    }
    slides_id++;
    health_note("photos' slides: %lu of the database's, in %ld ms",
                (unsigned long)h.count, (current_tick - started) * 1000 / HZ);
#ifdef PHOTOS_SLIDE_TURNED
    health_note("photos' slides: their frames' way %lu, told by photo %lu"
                " of %d tried (0: by none, the description's way)",
                (unsigned long)h.way, (unsigned long)h.told, tried);
#endif
}

#define SLIDE_PART_ROWS 48 /* the screen's rows read at a time, 30 KiB of
                              320 pixels */

int photos_slide_read(uint32_t (*pick)(uint32_t count, unsigned id),
                      fb_data *pixels, fb_data *stage, bool (*go_on)(void))
{
    uint32_t now[2];
    database_stamp(now);
    struct slides_header h;
    struct slide slide;
    int fd = open(PHOTOS_SLIDES_FILE, O_RDONLY);
    if (fd < 0)
        return PHOTOS_SLIDE_NONE;
    if (read(fd, &h, sizeof(h)) != sizeof(h) || !slides_head_ok(&h, now)
        || h.count == 0)
    {
        close(fd);
        return PHOTOS_SLIDE_NONE;
    }
    const uint32_t i = pick(h.count, slides_id);
    const off_t at = (off_t)sizeof(h) + (off_t)i * sizeof(slide);
    const bool found = i < h.count && lseek(fd, at, SEEK_SET) == at
                       && read(fd, &slide, sizeof(slide)) == sizeof(slide);
    close(fd);
    if (!found)
        return PHOTOS_SLIDE_FAILED;
    char path[48];
    snprintf(path, sizeof(path), PHOTOS_DIR "/Thumbs/F%d_%lu.ithmb",
             PHOTOS_SLIDE_FORMAT, (unsigned long)slide.file);
    fd = frame_open(path, slide.offset, SLIDE_BYTES);
    if (fd < 0)
        return PHOTOS_SLIDE_FAILED;
    int result = PHOTOS_SLIDE_READ;
    /* big-endian: each pixel's bytes the other way round */
    const bool swap = h.way >= WAY_TURNS;
#ifdef PHOTOS_SLIDE_TURNED
    const int turn = h.way % WAY_TURNS;
    /* turned: the frame's row m the screen's column W - 1 - m, top down, or
       column m, bottom up, a stage of them at a time */
    const int stored_row = PHOTOS_SLIDE_H * sizeof(fb_data);
    for (int m = 0; turn != WAY_ROWS && result == PHOTOS_SLIDE_READ
                    && m < PHOTOS_SLIDE_W; m += PHOTOS_SLIDE_STAGE_ROWS)
    {
        if (m && !go_on())
        {
            result = PHOTOS_SLIDE_GIVEN_UP;
            break;
        }
        const int rows = MIN(PHOTOS_SLIDE_STAGE_ROWS, PHOTOS_SLIDE_W - m);
        if (read(fd, stage, rows * stored_row) != rows * stored_row)
        {
            result = PHOTOS_SLIDE_FAILED;
            break;
        }
        for (int k = 0; k < rows; k++)
        {
            const fb_data *from = stage + k * PHOTOS_SLIDE_H;
            const bool anticlockwise = turn == WAY_ANTICLOCKWISE;
            fb_data *to = pixels + (anticlockwise
                                    ? PHOTOS_SLIDE_W - 1 - (m + k) : m + k);
            for (int y = 0; y < PHOTOS_SLIDE_H; y++)
            {
                const fb_data v = from[anticlockwise ? y
                                                     : PHOTOS_SLIDE_H - 1 - y];
                to[y * PHOTOS_SLIDE_W] = swap ? (fb_data)(v << 8 | v >> 8) : v;
            }
        }
    }
    if (turn == WAY_ROWS)
#else
    (void)stage;
#endif
    {
        /* the screen's rows, read into place */
        const int row = PHOTOS_SLIDE_W * sizeof(fb_data);
        for (int y = 0; result == PHOTOS_SLIDE_READ && y < PHOTOS_SLIDE_H;
             y += SLIDE_PART_ROWS)
        {
            if (y && !go_on())
            {
                result = PHOTOS_SLIDE_GIVEN_UP;
                break;
            }
            const int rows = MIN(SLIDE_PART_ROWS, PHOTOS_SLIDE_H - y);
            fb_data *to = pixels + y * PHOTOS_SLIDE_W;
            if (read(fd, to, rows * row) != rows * row)
                result = PHOTOS_SLIDE_FAILED;
            for (int k = 0; swap && k < rows * PHOTOS_SLIDE_W; k++)
                to[k] = (fb_data)(to[k] << 8 | to[k] >> 8);
        }
    }
    close(fd);
    return result;
}
#endif /* HAVE_PHOTOS_SLIDES */

bool photos_panel_stale(void)
{
    uint32_t now[2];
    database_stamp(now);
    bool stale = panel_stale(now);
#ifdef HAVE_PHOTOS_SLIDES
    /* not ||: each one's stamp is looked at, the list found current too */
    stale |= slides_stale(now);
#endif
    return stale;
}

bool photos_panel_update(void (*making)(void))
{
    uint32_t now[2];
    database_stamp(now);
    bool made = false;
    if (panel_stale(now))
        made = panel_update(now, making);
#ifdef HAVE_PHOTOS_SLIDES
    if (slides_stale(now))
        slides_make(now);
#endif
    return made;
}

static int shown_count = -1;

int photos_panel_shown_count(void)
{
    return shown_count >= 0 ? shown_count : photos_panel_count();
}

bool photos_panel_show(const fb_data *pixels, int count)
{
    if (pixels && !skin_photos_panel_put(pixels, PHOTOS_PANEL_W, PHOTOS_PANEL_H))
        return false;
    if (!pixels && count != 0)
        return false;
    shown_count = count;
    /* the list beside it is drawn over the theme next, by the event the theme
       drawn whole sends, and the two go on the screen together */
    viewportmanager_redraw_unshown();
    return true;
}

void photos_panel_show_end(void)
{
    shown_count = -1;
}

/* as the cover beside the menus has it (disk_free() in menu_cover.c) */
bool photos_panel_disk_free(void)
{
    return disk_free_for_ui(2 * HZ);
}
