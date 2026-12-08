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
/* The Music pane's slideshow (menu_slideshow.h), as a stock iPod classic's
 * frames have it (firmware 2.0.1 and 2.0.5): each album's picture at its own
 * size behind the pane, 160 by 240 (the iPod photo's 110 by 176), moving in
 * legs of 99 steps of half a pixel, one every 70 ms by the clock, 49.5 px
 * each way it moves. A leg goes one of eight ways, drawn at random of those
 * the whole leg has room for: across, up or down, or between them at 45
 * degrees. It starts 5 px in from
 * the sides it moves away from, in the middle of a way it doesn't move. Then
 * comes a cross-fade of 0.70 s, 10 frames on the same clock, the old picture
 * moving on and the new one held where it starts. A leg that ends before the
 * next picture is read is followed by another from where it stands, a way
 * drawn at random of those with room for a whole leg from there, the same
 * one too; back the way it came only if no other has. So is a single
 * album's picture at each leg's end.
 * Which picture: on the classic Finder's 1060 frame as it is stored, 320 px a
 * side, with room every way, as stock's; on the Video and the iPod photo the
 * larger frame of the album's cover (itunesdb_find_large_of()), Finder's or
 * Updating Library's, as high as the screen, 240 or 176 px, with room only
 * across; so is Updating Library's on the classic. Else the frame the menus
 * show, the Video's 200 px, the classic's 128 px or the photo's 140 px:
 * one with less room than a leg moves across all it has, one narrower than
 * the pane stands in its middle, between bands of the pane's ground.
 * The albums are listed at Updating Library (slideshow.idx). The pictures
 * are read, never decoded, by the album cover reader's thread into two (one
 * shown, the next), and only from flash or a disk that spins. Each frame is
 * mixed anew from its picture: each way the picture is larger than the pane,
 * each pixel 3 parts of one and 1 of its neighbour's or 1 and 3, as Moving
 * Cover's are, so that every frame is as soft as the others (9, 3, 3 and 1
 * of four where it is larger both ways). That is on the scroll thread while
 * the UI waits, a few rows at a time, given up as a key comes; the Video's
 * COP sends the frame as it sends Moving Cover's steps, the classic's one
 * core and the iPod photo's CPU send it at once. It moves only while the
 * screen is lit, and with nothing playing for a minute after the last key;
 * its clock stops meanwhile, and it goes on with the same picture where it
 * was, from the main menu to Music's and back too where Music's menu has the
 * pane (not the iPod photo's). */

#include "config.h"
#include <string.h>
#include <stdlib.h>
#include "string-extra.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "core_alloc.h"
#include "lcd.h"
#include "backlight.h"
#include "button.h"
#include "action.h"
#include "audio.h"
#include "settings.h"
#include "plugin.h"
#include "rbpaths.h"
#include "itunesdb.h"
#include "tagcache.h"
#include "album_years.h"
#include "album_header.h"
#include "health_log.h"
#include "transition.h"
#include "screen_access.h"
#include "gui/ui_theme.h"
#include "menu_cover.h"
#include "menu_slideshow.h"
#include "skin_display.h"

#ifdef HAVE_MENU_SLIDESHOW

/* the pane's size, 160 by 240 (the iPod photo's 110 by 176), and a
   picture's at most: the classic's 1060 frame unreduced, 320, as stored at
   four thirds of what the menus' pane takes (itunesdb.h); else the screen's
   height, 240 (the photo's 176) */
#define PANE_W      (LCD_WIDTH / 2)
#define PANE_H      LCD_HEIGHT
#ifdef ITUNESDB_LARGE_REDUCED
#define SIDE        (ITUNESDB_LARGE_SIDE * 4 / 3)
#else
#define SIDE        LCD_HEIGHT
#endif
#define PICTURE_BYTES (SIDE * SIDE * (int)sizeof(fb_data))

#define FRAME_TICKS 7       /* a half pixel's step every 70 ms */
#define LEG_FRAMES  99      /* the steps of a leg */
#define FADE_FRAMES 10      /* the cross-fade's, 0.70 s */
#define MARGIN2     10      /* half pixels in from the side it starts at */
#define POLL        (HZ / 10) /* the longest sleep, and the clock's most at a look */
/* drawn and sent this ahead of being shown, by the display's tick: a
   cross-fade's frame is two pictures' mixed */
#define LATENCY     3
#define PART_ROWS   24      /* the rows a frame is mixed by, between keys */
/* with nothing playing it moves this long after the last key, as Moving
   Cover's song to resume: else for as long as the screen is lit */
#define REST        (60 * HZ)
#define AGAIN       (2 * HZ) /* a read given up or failed: not asked before */

/** The index: slideshow.idx, made at Updating Library **/

/* Its header, then each album's with a picture to show, in the order of
   the table of years, by its cover's song (album_header_cover_song()):
   made from memory, no picture looked at, as the rows' covers' first pass
   is; the picture's place found as it's read. An entry is read as a
   picture is: nothing of it kept in memory. Made whole beside it, put in
   its place; again as the database, its albums or their covers change
   (slideshow.todo) */
#define SLIDES_FILE    ROCKBOX_DIR "/slideshow.idx"
#define SLIDES_NEW     ROCKBOX_DIR "/slideshow.new"
#define SLIDES_TODO    ROCKBOX_DIR "/slideshow.todo"
#define SLIDES_MAGIC   0x53535752 /* "RWSS" */
#define SLIDES_VERSION 1

struct slides_header {
    uint32_t magic, version;
    int32_t commitid;   /* of the database it was made of */
    uint32_t albums;    /* album_years_count() then */
    uint32_t table;     /* album_years_hash() then */
    uint32_t count;     /* of entries, int32_t songs */
};

#define ENTRIES_AT ((off_t)sizeof(struct slides_header))

/** State **/

/* the two pictures' block, taken with the theme, only without music; and
   the reader's search for a song's file and its name, too large for its
   thread's stack */
static struct {
    int handle;
    fb_data *pixels[2];
    struct tagcache_search *tcs;
    char *song_path;
    bool refused;           /* no room: not again until music has played */
} mem;
#define MEM_BYTES (2 * PICTURE_BYTES + sizeof(struct tagcache_search) + 4 \
                   + MAX_PATH)

/* a picture held, and where the pane shows it; each pair across, then down */
#define ACROSS 0
#define DOWN   1
static struct picture {
    bool has;
    short width, height;
    short room2[2];         /* half pixels it can move by: twice its size
                               less the pane's; <= 0 not larger, still in
                               the middle */
    short pos2[2];          /* the pane's left and top in it, in half
                               pixels */
    signed char dir[2];     /* its leg's way: -1, 0 or 1 */
    short steps;            /* those it moves of its leg's LEG_FRAMES */
    short moved;            /* frames of its leg gone */
} pic[2];
static int cur;             /* the one shown; the other is the next */
static int fade;            /* 0, or the cross-fade's frame shown, of
                               FADE_FRAMES */

/* where the skin drew it last: the screen's rectangle and its viewport,
   compared only */
static struct {
    bool placed;
    const struct viewport *vp;
    int x0, y0, x1, y1;
    int top;                /* the pane's row 0 on the screen */
    /* the screen's rectangles of the pictures of the frame last drawn
       (compose()), each its own and with its share of the mix: in a
       cross-fade the place's ground round the one may be in the other's
       rows or columns, mixed with it */
    struct menu_slideshow_rect picture[2];
    short pictures;
} place;

static long clock_ticks;    /* the slideshow's clock, running while it moves */
static long frames;         /* its frames gone by */
static long last_look;
static bool going;
static bool redraw;         /* a frame given up for a key: drawn at the next look */
static long due_tick;       /* the tick the next frame is due */

/* the reader's: one picture asked at a time, numbered, as a cancel leaves
   the one being read unshown */
static struct {
    volatile bool to_read, reading;
    volatile unsigned wanted;
    int slot;
    long back_off;
    long asked;             /* the tick %?LP was last asked, as the pane shows Music */
    bool asked_once;        /* asked since the boot: nothing read before, as
                               in the first second, which a tick of 0 would
                               have taken for an ask */
    bool none;              /* the index has no picture to read, or none of
                               its pictures could be: not asked again until
                               it's made again, the database's commit id is
                               another than none_commit, or Updating Library
                               finds it current (none_clear()) */
    int32_t none_commit;    /* the database's commit id as none was set */
    int failed;             /* reads in a row that failed */
} job;

/* The order: a stride through the entries, a random start and a step
   prime to their count, so that each comes once before any comes again;
   then another. The reader's alone */
static struct {
    int32_t commitid;
    uint32_t count, at, stride, left, last;
} order;

/* not rand(), whose sequence a playlist's shuffle goes by */
static uint32_t random_next(void)
{
    static uint32_t x;
    if (!x)
        x = 2463534242u ^ ((uint32_t)current_tick * 2654435761u);
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

static uint32_t gcd(uint32_t a, uint32_t b)
{
    while (b)
    {
        const uint32_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static uint32_t order_next(const struct slides_header *h)
{
    if (order.commitid != h->commitid || order.count != h->count
        || order.left == 0)
    {
        const uint32_t n = h->count;
        order.commitid = h->commitid;
        order.count = n;
        order.left = n;
        order.at = random_next() % n;
        /* far from 1 and from n - 1, which go through the albums' own order */
        order.stride = 1;
        if (n > 2)
        {
            order.stride = n > 8 ? n / 4 + random_next() % (n / 2)
                                 : 1 + random_next() % (n - 1);
            while (gcd(order.stride, n) != 1)
                order.stride = order.stride % (n - 1) + 1;
        }
        /* not the one just shown first again */
        if (n > 1 && order.at == order.last)
            order.at = (order.at + order.stride) % n;
    }
    const uint32_t i = order.at;
    order.at = (order.at + order.stride) % order.count;
    order.left--;
    order.last = i;
    return i;
}

/** The legs **/

/* The eight ways a leg goes, of the pane over the picture, across and down
   (1 rightwards or downwards: the picture moves left or up on the screen).
   The two across come first: a picture with room only across (the Video's)
   draws its side as random_next() & 1, 1 rightwards, as a leg across less
   room does */
#define WAYS 8
static const signed char ways[WAYS][2] = {
    { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 },
    { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 },
};

/* where a whole leg starts, on a way with room2 for one: MARGIN2 in from the
   side it moves from, or as near that as the room has it */
static int leg_margin(int room2)
{
    return MIN(MARGIN2, (room2 - LEG_FRAMES) / 2);
}

/* whether the picture has room for a whole leg the way w: from the sides it
   moves from (from_side), else from where it stands, ending no nearer an
   edge than a leg starts */
static bool leg_fits(const struct picture *p, const signed char *w,
                     bool from_side)
{
    for (int a = ACROSS; a <= DOWN; a++)
    {
        if (!w[a])
            continue;
        if (p->room2[a] < LEG_FRAMES)
            return false;
        if (from_side)
            continue;
        const int margin = leg_margin(p->room2[a]);
        const int end = p->pos2[a] + w[a] * LEG_FRAMES;
        if (end < margin || end > p->room2[a] - margin)
            return false;
    }
    return true;
}

/* one of the ways that fit, at random, but the one not wanted (NULL for
   none); -1 if none fits */
static int leg_draw(const struct picture *p, bool from_side,
                    const signed char *except)
{
    int fit[WAYS], n = 0;
    for (int k = 0; k < WAYS; k++)
        if ((!except || ways[k][ACROSS] != except[ACROSS]
             || ways[k][DOWN] != except[DOWN])
            && leg_fits(p, ways[k], from_side))
            fit[n++] = k;
    return n ? fit[random_next() % n] : -1;
}

/* Where a picture just read starts, and its first leg's way, of those it has
   room for a whole leg: MARGIN2 in from the sides it moves from, in the
   middle of a way it doesn't move. With room for none: across all the room
   it has the way it has more, from a side at random; narrower than the pane
   both ways, it stands in the middle. The reader's */
static void leg_begin(struct picture *p)
{
    p->room2[ACROSS] = 2 * (p->width - PANE_W);
    p->room2[DOWN] = 2 * (p->height - PANE_H);
    for (int a = ACROSS; a <= DOWN; a++)
    {
        p->pos2[a] = MAX(p->room2[a], 0) / 2;
        p->dir[a] = 0;
    }
    p->moved = 0;
    p->steps = 0;
    const int k = leg_draw(p, true, NULL);
    if (k >= 0)
    {
        p->steps = LEG_FRAMES;
        for (int a = ACROSS; a <= DOWN; a++)
        {
            p->dir[a] = ways[k][a];
            if (p->dir[a])
            {
                const int margin = leg_margin(p->room2[a]);
                p->pos2[a] = p->dir[a] > 0 ? margin : p->room2[a] - margin;
            }
        }
        return;
    }
    const int a = p->room2[DOWN] > p->room2[ACROSS] ? DOWN : ACROSS;
    if (p->room2[a] <= 0)
        return;
    p->steps = p->room2[a];
    if (random_next() & 1)
    {
        p->dir[a] = 1;
        p->pos2[a] = 0;
    }
    else
    {
        p->dir[a] = -1;
        p->pos2[a] = p->room2[a];
    }
}

/* A leg's end with no next picture to fade to: another leg from where it
   stands, a way that fits drawn at random, but back the way it came only if
   none other fits; a picture with room for less than a leg goes back across
   it. The scroll thread's, or the UI's: random_next() is the reader's too,
   all of them on one core and none with a yield in it */
static void leg_turn(struct picture *p)
{
    p->moved = 0;
    const signed char back[2] = { -p->dir[ACROSS], -p->dir[DOWN] };
    const int k = p->steps == LEG_FRAMES ? leg_draw(p, false, back) : -1;
    for (int a = ACROSS; a <= DOWN; a++)
        p->dir[a] = k >= 0 ? ways[k][a] : back[a];
}

/** Reading the pictures, on the album cover reader's thread **/

static bool read_at(int fd, off_t at, void *buf, size_t size)
{
    return lseek(fd, at, SEEK_SET) == at && read(fd, buf, size) == (ssize_t)size;
}

static bool head_ok(const struct slides_header *h)
{
    return h->magic == SLIDES_MAGIC && h->version == SLIDES_VERSION;
}

/* the album's picture: Finder's larger frame, the classic's as it is stored
   (320 px), the Video's and the iPod photo's as high as the screen (240 and
   176 px), or the one made of the song's own picture at that size; else the
   frame the menus show alone; false for none */
static bool picture_load(int32_t song, fb_data *pixels, int *width,
                         int *height)
{
    struct itunesdb_art art;
    if (album_header_find_art(song, &art) <= 0)
        return false;
    char *path = mem.song_path;
    if (!tagcache_search(mem.tcs, tag_title))
        return false;
    const bool named = tagcache_retrieve(mem.tcs, song, tag_filename, path,
                                         MAX_PATH);
    tagcache_search_finish(mem.tcs);
    if (!named)
        return false;
    struct itunesdb_large_art large;
    const bool found = itunesdb_find_large_of(path, &art, &large);
#ifdef ITUNESDB_LARGE_REDUCED
    /* loaded unreduced, its stored size four thirds of the one find() gives,
       and its stored rows told noise as the Video's frames are */
    if (found && large.reduced)
    {
        large.reduced = false;
        large.width = large.width / 3 * 4;
        large.height = large.height / 3 * 4;
    }
#endif
    if (found && large.width > 0 && large.height > 0
        && large.width <= SIDE && large.height <= SIDE
        && (!large.turned || large.width == large.height))
    {
        *width = large.width;
        *height = large.height;
        return itunesdb_load_large_art(&large, pixels) > 0;
    }
    if (art.width <= 0 || art.height <= 0
        || art.width > SIDE || art.height > SIDE)
        return false;
    *width = art.width;
    *height = art.height;
    return itunesdb_load_art_rows(&art, 0, art.height, pixels) > 0;
}

/* the next picture of the order into the slot's pixels; false if it
   couldn't be, none if the index has none, or is of another database, as
   before Updating Library after USB; later if the database isn't there to
   tell: until its header is read, as in a boot's first seconds, its
   commit id reads 0, and every index would be another's */
static bool picture_read(int slot, struct picture *p, bool *none,
                         bool *later)
{
    *none = false;
    *later = !tagcache_is_usable();
    if (*later)
        return false;
    const int fd = open(SLIDES_FILE, O_RDONLY);
    if (fd < 0)
    {
        *none = true;
        return false;
    }
    struct slides_header h;
    int32_t song = -1;
    bool ok = read_at(fd, 0, &h, sizeof(h)) && head_ok(&h)
              && h.count > 0 && h.commitid == tagcache_get_commitid();
    if (!ok)
        *none = true;
    else
    {
        const uint32_t i = order_next(&h);
        ok = read_at(fd, ENTRIES_AT + (off_t)i * sizeof(song), &song,
                     sizeof(song)) && song >= 0;
    }
    close(fd);
    int width, height;
    if (!ok || !picture_load(song, mem.pixels[slot], &width, &height))
        return false;
    p->width = width;
    p->height = height;
    leg_begin(p);
    return true;
}

bool menu_slideshow_to_read(void)
{
    return job.to_read;
}

/* none, as the database's commit id has it now */
static void none_set(void)
{
    job.none_commit = tagcache_get_commitid();
    job.none = true;
}

/* asked again: only with no read asked or running, whose end may set it */
static void none_clear(void)
{
    if (job.to_read || job.reading)
        return;
    job.none = false;
    job.failed = 0;
}

void menu_slideshow_read(void)
{
    const unsigned wanted = job.wanted;
    const int slot = job.slot;
    job.to_read = false;
    /* not into one let go, nor one that has its picture */
    if (!mem.pixels[slot] || pic[slot].has)
        return;
    /* a disk that has stopped since the ask isn't woken */
    if (!menu_cover_disk_free())
    {
        job.back_off = current_tick + AGAIN;
        return;
    }
    /* the block is let go only once this is false */
    job.reading = true;
    struct picture p;
    memset(&p, 0, sizeof(p));
    bool none, later;
    const bool ok = picture_read(slot, &p, &none, &later);
    job.reading = false;
    if (wanted != job.wanted)
        return;
    /* the database's header not read yet: neither none nor a failure */
    if (later)
    {
        job.back_off = current_tick + AGAIN;
        return;
    }
    if (none)
    {
        none_set();
        return;
    }
    if (!ok)
    {
        health_tally("slideshow pictures not read");
        job.back_off = current_tick + AGAIN;
        /* every one tried and none read: not again until it's made again,
           or the database or Updating Library has it asked again */
        if (++job.failed > (int)MAX(order.count, 4u))
            none_set();
        return;
    }
    job.failed = 0;
    p.has = true;
    pic[slot] = p;
}

void menu_slideshow_read_cancel(void)
{
    if (job.to_read || job.reading)
        job.back_off = current_tick + AGAIN;
    job.to_read = false;
    job.wanted++;
}

/* On the scroll thread: the reader asked for the picture shown if there's
   none, else for the next, as the pane shows Music or did a moment ago */
static void look(void)
{
    if (!mem.handle || job.to_read || job.reading
        || TIME_BEFORE(current_tick, job.back_off)
        || plugin_is_running())
        return;
    /* nothing read before the database's header is, which the index's
       commit id is compared with (picture_read()). Not by
       tagcache_get_stat(): its dircache info waits for the file system's
       lock, which a read spinning the disk up holds */
    if (!tagcache_is_usable())
        return;
    /* none as another database had it, as before a commit or USB: asked
       again */
    if (job.none)
    {
        if (tagcache_get_commitid() == job.none_commit)
            return;
        none_clear();
    }
    if (!place.placed
        && (!job.asked_once || !TIME_BEFORE(current_tick, job.asked + HZ)))
        return;
    /* with a single album no next: a new leg at each end (leg_turn()) */
    int slot = -1;
    if (!pic[cur].has)
        slot = cur;
    else if (!pic[cur ^ 1].has && !fade && order.count != 1)
        slot = cur ^ 1;
    if (slot < 0 || !menu_cover_disk_free())
        return;
    if (!menu_cover_reader_slot())
    {
        job.back_off = current_tick + AGAIN;
        return;
    }
    job.slot = slot;
    job.to_read = true;
    if (!album_header_reader_start_beside())
    {
        job.to_read = false;
        job.back_off = current_tick + AGAIN;
    }
}

/** The frames **/

#if LCD_PIXELFORMAT == RGB565 && defined(ROCKBOX_LITTLE_ENDIAN)
/* the three colours at once, apart in a word with room over each for a sum
   of four or a product by 32, as menu_cover.c's */
#define MIX_APART 0x07e0f81fu
#define MIX_ROUND 0x00401002u   /* 2 in each, to round a sum of 4 */
#define MIX_ROUND16 0x01004008u /* 8 in each, a sum of 16 */
static inline uint32_t apart(fb_data pixel)
{
    return (pixel | (uint32_t)pixel << 16) & MIX_APART;
}

static inline fb_data packed(uint32_t c)
{
    c &= MIX_APART;
    return c | c >> 16;
}

static inline fb_data quarter(fb_data a, fb_data b)
{
    return packed((3 * apart(a) + apart(b) + MIX_ROUND) >> 2);
}

/* a quarter of a pixel on from a each way, b across and c down from it, d
   both: 9 parts of a, 3 of b and of c, 1 of d */
static inline fb_data quarter2(fb_data a, fb_data b, fb_data c, fb_data d)
{
    return packed((9 * apart(a) + 3 * (apart(b) + apart(c)) + apart(d)
                   + MIX_ROUND16) >> 4);
}

/* b's share k of 32 */
static inline fb_data mixed(fb_data a, fb_data b, unsigned k)
{
    return packed((apart(a) * (32 - k) + apart(b) * k) >> 5);
}
#else
static fb_data mix_by(fb_data a, fb_data b, unsigned k, unsigned of)
{
    const unsigned ca = FB_UNPACK_SCALAR_LCD(a), cb = FB_UNPACK_SCALAR_LCD(b);
    return FB_SCALARPACK_LCD(LCD_RGBPACK_LCD(
        (RGB_UNPACK_RED_LCD(ca) * (of - k) + RGB_UNPACK_RED_LCD(cb) * k + of / 2) / of,
        (RGB_UNPACK_GREEN_LCD(ca) * (of - k) + RGB_UNPACK_GREEN_LCD(cb) * k + of / 2) / of,
        (RGB_UNPACK_BLUE_LCD(ca) * (of - k) + RGB_UNPACK_BLUE_LCD(cb) * k + of / 2) / of));
}

static inline fb_data quarter(fb_data a, fb_data b)
{
    return mix_by(a, b, 1, 4);
}

static fb_data quarter2(fb_data a, fb_data b, fb_data c, fb_data d)
{
    const unsigned ca = FB_UNPACK_SCALAR_LCD(a), cb = FB_UNPACK_SCALAR_LCD(b),
                   cc = FB_UNPACK_SCALAR_LCD(c), cd = FB_UNPACK_SCALAR_LCD(d);
#define MIX4(part) ((9 * part(ca) + 3 * (part(cb) + part(cc)) + part(cd) + 8) / 16)
    return FB_SCALARPACK_LCD(LCD_RGBPACK_LCD(MIX4(RGB_UNPACK_RED_LCD),
                                             MIX4(RGB_UNPACK_GREEN_LCD),
                                             MIX4(RGB_UNPACK_BLUE_LCD)));
#undef MIX4
}

static inline fb_data mixed(fb_data a, fb_data b, unsigned k)
{
    return mix_by(a, b, k, 32);
}
#endif

/* The pane's row r of a picture where it shows it, n pixels into dst: each
   way the picture is larger than the pane, a quarter of a pixel on from the
   half pixel the pane's left or top is at (3 parts of the pixel there and
   1 of the next, or, at the half between two pixels, 1 of the first and 3
   of the second); the other way in its middle; the ground's pixels where
   the picture isn't */
static void picture_row(fb_data *dst, const struct picture *p,
                        const fb_data *pixels, int r, int n,
                        const fb_data *ground)
{
    const int w = p->width;
    /* the row of 3 parts, and of 1 where it's taller than the pane: the
       picture's last row, where the pane ends at it, its own */
    const fb_data *row, *other = NULL;
    if (p->room2[DOWN] > 0)
    {
        const int y = p->pos2[DOWN] / 2 + r;
        const int next = y + 1 < p->height ? y + 1 : y;
        const bool odd = p->pos2[DOWN] & 1;
        row = pixels + (odd ? next : y) * w;
        other = pixels + (odd ? y : next) * w;
    }
    else
    {
        const int y = r - (PANE_H - p->height) / 2;
        if (y < 0 || y >= p->height)
        {
            if (ground)
                memcpy(dst, ground, n * sizeof(fb_data));
            else
                memset(dst, 0, n * sizeof(fb_data));
            return;
        }
        row = pixels + y * w;
    }
    if (p->room2[ACROSS] <= 0)
    {
        /* in the middle, still, the ground either side */
        const int left = (PANE_W - w) / 2;
        for (int i = 0; i < n; i++)
        {
            const int x = i - left;
            dst[i] = x < 0 || x >= w ? (ground ? ground[i] : 0)
                   : other ? quarter(row[x], other[x]) : row[x];
        }
        return;
    }
    const int at = p->pos2[ACROSS] / 2;
    const fb_data *src = row + at;
    /* the picture's last column, where the pane ends at it, its own */
    const int whole = at + n >= w ? n - 1 : n;
    if (other)
    {
        const fb_data *src2 = other + at;
        if (p->pos2[ACROSS] & 1)
        {
            for (int i = 0; i < whole; i++)
                dst[i] = quarter2(src[i + 1], src[i], src2[i + 1], src2[i]);
        }
        else
        {
            for (int i = 0; i < whole; i++)
                dst[i] = quarter2(src[i], src[i + 1], src2[i], src2[i + 1]);
        }
        if (whole < n)
            dst[n - 1] = quarter(src[n - 1], src2[n - 1]);
        return;
    }
    if (p->pos2[ACROSS] & 1)
    {
        for (int i = 0; i < whole; i++)
            dst[i] = quarter(src[i + 1], src[i]);
    }
    else
    {
        for (int i = 0; i < whole; i++)
            dst[i] = quarter(src[i], src[i + 1]);
    }
    if (whole < n)
        dst[n - 1] = src[n - 1];
}

/* p's part of the place's rectangle as picture_row() draws it, n columns
   from the place's left: between the bands of the pane's ground, and all n
   columns but for a picture narrower than the pane, in its middle; its
   share of 32 in the frame's mix */
static void picture_rect(const struct picture *p, int n, int share,
                         struct menu_slideshow_rect *rect)
{
    rect->share = share;
    const int top = place.top + (PANE_H - p->height) / 2;
    const int left = p->room2[ACROSS] <= 0
                     ? place.x0 + (PANE_W - p->width) / 2 : place.x0;
    const int right = p->room2[ACROSS] <= 0 ? left + p->width
                                            : place.x0 + n;
    rect->x0 = MAX(left, place.x0);
    rect->x1 = MIN(right, place.x0 + n);
    rect->y0 = MAX(top, place.y0);
    rect->y1 = MIN(top + p->height, place.y1);
}

/* The frame of now into the framebuffer where it's placed, PART_ROWS at a
   time; with keys, given up as one comes: false then, the rows drawn as the
   whole frame has them, the pane's wall's shadow, its glass and the list's
   shadow over them, which a slide may take as they are (transition_begin(),
   Cover Flow's start) before the frame is drawn whole */
static bool compose(bool keys)
{
    static fb_data next_row[PANE_W];
    extern struct frame_buffer_t lcd_framebuffer_default;
    fb_data *const fb = lcd_framebuffer_default.fb_ptr;
    const int n = MIN(place.x1 - place.x0, PANE_W);
    const fb_data *backdrop = lcd_get_backdrop();
    const struct picture *a = &pic[cur], *b = &pic[cur ^ 1];
    const unsigned k = (32 * fade + FADE_FRAMES / 2) / FADE_FRAMES;
    /* the pictures it has, as below, each in its own rectangle with its
       share of the mix, b's k: for the list's shadow, which darkens their
       part of each pixel, the backdrop's colour too, and none of the
       ground's, round them or mixed with the other (menu_cover.c) */
    int pictures = 0;
    if (!(fade && k >= 32))
        picture_rect(a, n, fade ? 32 - k : 32, &place.picture[pictures++]);
    if (fade && k > 0)
        picture_rect(b, n, k, &place.picture[pictures++]);
    place.pictures = pictures;
    for (int y = place.y0; y < place.y1; y++)
    {
        if (keys && (y - place.y0) % PART_ROWS == 0 && y > place.y0
            && !button_queue_empty())
        {
            menu_cover_shade(place.x0, place.y0, y);
            cover_glass_part(place.x0, place.y0, place.x1 - place.x0,
                             place.y1 - place.y0, 0, y);
            menu_cover_shadow_rows(place.x0, place.y0, place.x1, y);
            return false;
        }
        fb_data *dst = fb + y * LCD_FBWIDTH + place.x0;
        const fb_data *ground = backdrop ? backdrop + y * LCD_FBWIDTH + place.x0
                                         : NULL;
        const int r = y - place.top;
        if (fade && k >= 32)
            picture_row(dst, b, mem.pixels[cur ^ 1], r, n, ground);
        else
            picture_row(dst, a, mem.pixels[cur], r, n, ground);
        if (fade && k > 0 && k < 32)
        {
            picture_row(next_row, b, mem.pixels[cur ^ 1], r, n, ground);
            for (int i = 0; i < n; i++)
                dst[i] = mixed(dst[i], next_row[i], k);
        }
    }
    /* the pane's wall's shadow and its glass over the frame, where the
       theme's pane is a recess behind glass (Dieter's), as over the song's
       cover there (menu_cover_shade(), cover_glass()); none in the others */
    menu_cover_shade(place.x0, place.y0, place.y1);
    cover_glass(place.x0, place.y0, place.x1 - place.x0, place.y1 - place.y0, 0);
    return true;
}

/* A frame of the clock: the picture shown a step on; at its leg's end the
   cross-fade to the next, or, without it yet, another leg (leg_turn()); the
   cross-fade a frame on, the old picture moving on as far as its room goes,
   and at its end the next shown, the old one's slot to be read into */
static void frame_advance(void)
{
    struct picture *p = &pic[cur];
    if (fade)
    {
        if (p->steps > 0)
            for (int a = ACROSS; a <= DOWN; a++)
                if (p->dir[a])
                    p->pos2[a] = MAX(0, MIN(p->room2[a],
                                            p->pos2[a] + p->dir[a]));
        if (++fade > FADE_FRAMES)
        {
            p->has = false;
            cur ^= 1;
            fade = 0;
            pic[cur].moved = 0;
        }
        return;
    }
    if (p->moved < p->steps)
        for (int a = ACROSS; a <= DOWN; a++)
            p->pos2[a] += p->dir[a];
    if (++p->moved < LEG_FRAMES)
        return;
    if (pic[cur ^ 1].has)
        fade = 1;
    else
        leg_turn(p);
}

static bool live(void)
{
    return place.placed && mem.handle && pic[cur].has
        && menu_cover_pane_shown()
        && ((audio_status() & AUDIO_STATUS_PLAY)
            || !TIME_AFTER(current_tick, action_last_tick() + REST))
        && !transition_active() && !plugin_is_running()
#if defined(HAVE_LCD_ENABLE) || defined(HAVE_LCD_SLEEP)
        && lcd_active()
#endif
#ifdef HAVE_BACKLIGHT
        && is_backlight_on(true)
#endif
        ;
}

/* The frames due by its clock gone by, and the frame of now drawn and sent,
   unless a key comes first: false if it isn't sent */
static bool step(long now)
{
    const long due = clock_ticks / FRAME_TICKS;
    if (due == frames && !redraw)
        return true;
    if (!menu_cover_send_free())
        return false;
    if (due < frames)
        frames = due;
    while (frames < due)
    {
        frame_advance();
        frames++;
    }
    if (!compose(true))
    {
        redraw = true;
        return false;
    }
    redraw = false;
    /* shown LATENCY after it was due, not as the thread woke or the frame
       was ready: the steps go evenly */
    const bool on_time = !TIME_AFTER(due_tick, now)
                         && !TIME_AFTER(now, due_tick + LATENCY);
    menu_cover_send_pane(place.x0, place.y0, place.x1, place.y1,
                         (on_time ? due_tick : now) + LATENCY);
    return true;
}

long menu_slideshow_tick(void)
{
    look();
    const long now = current_tick;
    const bool on = live();
    if (on && going)
        clock_ticks += MIN(now - last_look, POLL);
    last_look = now;
    going = on;
    if (!on)
    {
        menu_cover_boost(false);
        return POLL;
    }
    /* boosted while it moves, as Moving Cover is for its steps: a frame
       every 70 ms, of two pictures mixed in a cross-fade, beside the
       decoder (its cost is for the device's RAM marks to tell) */
    menu_cover_boost(true);
    const long until = FRAME_TICKS - clock_ticks % FRAME_TICKS;
    /* the UI first: between the wheel's steps, with nothing in its queue */
    if (!action_waiting() || !button_queue_empty())
        return 2;
    if (!step(now))
        return 1;
    due_tick = now + until;
    return MIN(until, POLL);
}

/* A list's frame drawn, the UI busy with the wheel: the frame due with it,
   as Moving Cover's step (menu_cover_frame_step()), rather than standing
   through the turns and then jumping */
void menu_slideshow_frame_step(void)
{
    if (!going || action_waiting() || !live())
        return;
    const long now = current_tick;
    if (step(now))
        due_tick = now + FRAME_TICKS - clock_ticks % FRAME_TICKS;
}

/** The skin's part **/

bool menu_slideshow_shows(void)
{
    job.asked = current_tick;
    job.asked_once = true;
    return mem.handle && pic[cur].has;
}

void menu_slideshow_draw(struct screen *display, const struct viewport *vp,
                         const char *label)
{
    if (strcmp(label, "slideshow") || display->screen_type != SCREEN_MAIN
        || !mem.handle || !pic[cur].has)
        return;
    place.vp = vp;
    place.x0 = MAX(vp->x, 0);
    place.x1 = MIN(MIN(vp->x + vp->width, vp->x + PANE_W), LCD_WIDTH);
    place.y0 = MAX(vp->y, 0);
    place.y1 = MIN(vp->y + vp->height, LCD_HEIGHT);
    place.top = vp->y;
    if (place.x1 <= place.x0 || place.y1 <= place.y0)
        return;
    /* the frame of now, at once, with the rest of the screen */
    struct viewport *last = display->set_viewport(NULL);
    compose(false);
    display->set_viewport(last);
    menu_cover_pane_anew(place.x0, place.y0, place.x1, place.y1);
    place.placed = true;
    redraw = false;
}

void menu_slideshow_stop(void)
{
    place.placed = false;
}

bool menu_slideshow_hidden(const struct viewport *vp)
{
    return place.placed && vp == place.vp;
}

bool menu_slideshow_area(int *x0, int *y0, int *x1, int *y1)
{
    if (!place.placed)
        return false;
    *x0 = place.x0;
    *y0 = place.y0;
    *x1 = place.x1;
    *y1 = place.y1;
    return true;
}

int menu_slideshow_pictures(struct menu_slideshow_rect rect[2])
{
    if (!place.placed)
        return 0;
    for (int i = 0; i < place.pictures; i++)
        rect[i] = place.picture[i];
    return place.pictures;
}

/** Memory **/

bool menu_slideshow_held(void)
{
    return mem.handle > 0;
}

/* As the theme and Album Art have it, and on the iPod photo Cover Beside
   Menu, without which its main menu has no pane: let go with any off; taken
   with all on, only without music, which would stop for it */
void menu_slideshow_memory(void)
{
    const bool wanted = ui_theme_slideshow()
                        && global_settings.album_art != AA_OFF
#ifdef UI_MAIN_MENU_PANE
                        && global_settings.menu_pane
#endif
                        ;
    if (!wanted)
    {
        mem.refused = false;
        if (!mem.handle)
            return;
        place.placed = false;
        menu_cover_boost(false);
        /* nothing asked or running as this ends */
        for (;;)
        {
            menu_slideshow_read_cancel();
            if (!job.reading)
                break;
            sleep(1);
        }
        pic[0].has = pic[1].has = false;
        fade = 0;
        mem.pixels[0] = mem.pixels[1] = NULL;
        mem.tcs = NULL;
        mem.song_path = NULL;
        mem.handle = core_free(mem.handle);
        health_note("slideshow: its pictures' memory let go");
        return;
    }
    /* a refusal is forgotten as music plays: each stop of it tries once */
    if (audio_status())
        mem.refused = false;
    if (mem.handle || mem.refused || audio_status())
        return;
    const int handle = core_alloc_ex(MEM_BYTES, &buflib_ops_locked);
    if (handle > 0)
    {
        mem.handle = handle;
        mem.pixels[0] = core_get_data(handle);
        mem.pixels[1] = mem.pixels[0] + SIDE * SIDE;
        mem.tcs = (void *)ALIGN_UP((uintptr_t)(mem.pixels[1] + SIDE * SIDE), 4);
        mem.song_path = (char *)(mem.tcs + 1);
        job.none = false;
        job.failed = 0;
        health_note("slideshow: its pictures' memory taken, %d bytes",
                    (int)MEM_BYTES);
    }
    else
    {
        mem.refused = true;
        health_note("slideshow: no room for its pictures");
    }
}

/** Making the index, at Updating Library **/

void menu_slideshow_forget(void)
{
    close(open(SLIDES_TODO, O_WRONLY | O_CREAT | O_TRUNC, 0666));
}

bool menu_slideshow_stale(void)
{
    /* none without the database in memory to make it from */
    const struct tagcache_stat *tc = tagcache_get_stat();
    if (!tc->ready || !tc->ramcache)
        return false;
    if (file_exists(SLIDES_TODO))
        return true;
    struct slides_header h;
    const int fd = open(SLIDES_FILE, O_RDONLY);
    bool made = fd >= 0 && read(fd, &h, sizeof(h)) == sizeof(h) && head_ok(&h)
                && h.commitid == tagcache_get_commitid();
    if (fd >= 0)
        close(fd);
    /* and of the table of years as made now, whose albums' numbers move
       without the database changing, as list_covers_stale() has it */
    if (made && album_years_ready())
        made = h.albums == (uint32_t)album_years_count()
               && h.table == album_years_hash()
               && album_header_cover_table_current();
    /* current, so not made again, whose end would have it asked again: a
       none set meanwhile, as by reads that all failed, is asked again here */
    if (made && job.none)
        none_clear();
    return !made;
}

#define WRITE_ENTRIES 64
void menu_slideshow_make(void (*progress)(int done, int total),
                         bool (*go_on)(void))
{
    /* nothing read from the old one meanwhile */
    album_header_reader_wait();
    const long started = current_tick;
    const int count = MAX(album_years_count(), 0);
    const int fd = open(SLIDES_NEW, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    struct slides_header h = {
        .magic = SLIDES_MAGIC, .version = SLIDES_VERSION,
        .commitid = tagcache_get_commitid(),
        .albums = count, .table = album_years_hash(),
    };
    bool ok = write(fd, &h, sizeof(h)) == sizeof(h);
    /* the other threads let run every 16 albums; a search a song, the
       whole of it of one database or not kept */
    int32_t songs[WRITE_ENTRIES];
    int n = 0;
    bool stopped = false;
    cpu_boost(true);
    for (int no = 0; ok && no < count && !stopped; no++)
    {
        if ((no & 15) == 0)
        {
            progress(no, count);
            stopped = !go_on();
            yield();
        }
        /* a name's compilations are one album, with the first's cover */
        const int compilations = album_years_compilation_first(no);
        if (compilations >= 0 && compilations != no)
            continue;
        const int32_t song = album_header_cover_song(no);
        if (song < 0 || album_header_song_cover(song) <= 0)
            continue;
        songs[n++] = song;
        h.count++;
        if (n == WRITE_ENTRIES)
        {
            ok = write(fd, songs, sizeof(songs)) == sizeof(songs);
            n = 0;
        }
    }
    cpu_boost(false);
    if (ok && n > 0)
        ok = write(fd, songs, n * sizeof(*songs))
             == (ssize_t)(n * sizeof(*songs));
    ok = ok && !stopped && h.commitid == tagcache_get_commitid()
         && lseek(fd, 0, SEEK_SET) == 0
         && write(fd, &h, sizeof(h)) == sizeof(h);
    close(fd);
    if (!ok)
    {
        remove(SLIDES_NEW);
        return;
    }
    remove(SLIDES_FILE);
    if (rename(SLIDES_NEW, SLIDES_FILE) < 0)
    {
        remove(SLIDES_NEW);
        return;
    }
    remove(SLIDES_TODO);
    /* read from the new one's pictures from here, its order new (the
       reader has ended, above) */
    job.none = false;
    job.failed = 0;
    order.count = 0;
    health_note("slideshow: %lu albums' pictures of %d, in %ld ms",
                (unsigned long)h.count, count,
                (current_tick - started) * 1000 / HZ);
}

#endif /* HAVE_MENU_SLIDESHOW */
