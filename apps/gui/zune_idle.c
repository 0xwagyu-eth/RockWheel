/***************************************************************************
 * Zune's idle screen (zune_idle.h).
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
#include "system.h"
#include "zune_idle.h"

#ifdef UI_THEME_HAS_ZUNE
#include <string.h>
#include "audio.h"
#include "backlight.h"
#include "button.h"
#include "font.h"
#include "kernel.h"
#include "lang.h"
#include "language.h"
#include "lcd.h"
#include "misc.h"
#include "rbpaths.h"
#include "string-extra.h"
#include "transition.h"
#include "zune_home.h"

/* The cover over the whole screen, as the words are drawn over it */
static fb_data back[LCD_WIDTH * LCD_HEIGHT];

/* A line of words: how much of each pixel they cover, in the headings' font,
   drawn scale times as large; what is past MASK_W is left out. */
#define MASK_W 800
#define MASK_H 56
static struct words {
    const int scale;
    const int alpha;    /* of 32 */
    const int speed;    /* pixels a second */
    const bool from_end;/* begins at the far end of its way */
    int width, height;  /* of the mask, 0 for no words */
    int top;            /* on the screen */
    unsigned char mask[MASK_H][MASK_W];
} artist = { .scale = 3, .alpha = 13, .speed = 20 },
  song = { .scale = 2, .alpha = 30, .speed = 10, .from_end = true };

#define MARGIN      12
#define DRIFT_LEAST 48  /* words as wide as the screen move this far too */
#define FADE_TICKS  (HZ * 4 / 10)
/* ticks a frame: a pixel each for the artist */
#if defined(IPOD_VIDEO)
#define FRAME_TICKS (HZ / 10)
#else
#define FRAME_TICKS (HZ / 20)
#endif

static char shown[MAX_PATH];    /* the song it is of */
static long began;              /* the drift, less the time it stood still */
static long stood;              /* the light went out then, 0 while it is on */
static long next_frame;

static const struct mp3entry *song_playing(void)
{
    const struct mp3entry *const id3 = audio_status() & AUDIO_STATUS_PLAY
                                       ? audio_current_track() : NULL;
    return id3 && id3->path[0] ? id3 : NULL;
}

/* The text into the mask, drawn on the framebuffer's top rows a screen's
   width at a time: they're the caller's to draw over, and nothing waits
   meanwhile, so the display never shows them */
static void words_set(struct words *w, const char *text, int font)
{
    struct viewport vp;
    w->width = w->height = 0;
    if (!text || !*text)
        return;
    memset(&vp, 0, sizeof(vp));
    lcd_init_viewport(&vp);
    vp.x = vp.y = 0;
    vp.width = LCD_WIDTH;
    vp.font = font;
    struct viewport *const last = lcd_set_viewport(&vp);
    int width, height;
    lcd_getstringsize((const unsigned char *)text, &width, &height);
    vp.height = height = MIN(height, MASK_H);
    width = MIN(width, MASK_W);
    lcd_set_foreground(LCD_WHITE);
    lcd_set_background(LCD_BLACK);
    lcd_set_drawmode(DRMODE_SOLID);
    fb_data *const backdrop = lcd_get_backdrop();
    lcd_set_backdrop(NULL);
    for (int from = 0; from < width; from += LCD_WIDTH)
    {
        lcd_clear_viewport();
        lcd_putsxy(-from, 0, (const unsigned char *)text);
        for (int y = 0; y < height; y++)
        {
            const fb_data *const row = FBADDR(0, y);
            for (int x = 0; x < MIN(LCD_WIDTH, width - from); x++)
                w->mask[y][from + x] =
                    (FB_UNPACK_SCALAR_LCD(row[x]) >> 5 & 0x3f) * 255 / 63;
        }
    }
    lcd_set_backdrop(backdrop);
    lcd_set_viewport(last);
    w->width = width;
    w->height = height;
}

/* the cover's middle over the screen, two fifths as bright; the theme's
   accent, darker to the foot, without one. Scattered as zune_home.c's */
static void back_set(void)
{
    static const unsigned char order[4][4] = {
        { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 },
    };
    int width, height;
    const fb_data *const art = zune_home_cover(&width, &height);
    const int side = art ? MIN(width, height) : 0;
    const unsigned accent = ui_colour(UI_COLOUR_ACCENT);
    /* the cover's side as wide as the screen, in 1/256ths */
    const unsigned step = side > 1 ? (side - 1) * 256 / LCD_WIDTH : 0;
    const int left = (width - side) / 2;
    const int top = (height - side) / 2;
    for (int y = 0; y < LCD_HEIGHT; y++)
    {
        fb_data *const out = back + y * LCD_WIDTH;
        const unsigned v = (y + (LCD_WIDTH - LCD_HEIGHT) / 2) * step;
        const fb_data *const row = side > 1 ?
            art + left + (top + (v >> 8)) * width : NULL;
        const unsigned fy = v & 0xff;
        for (int x = 0; x < LCD_WIDTH; x++)
        {
            unsigned r, g, b, bright = 102;
            if (row)
            {
                const unsigned u = x * step, fx = u & 0xff;
                const fb_data *const p = row + (u >> 8);
                const unsigned a00 = FB_UNPACK_SCALAR_LCD(p[0]);
                const unsigned a01 = FB_UNPACK_SCALAR_LCD(p[1]);
                const unsigned a10 = FB_UNPACK_SCALAR_LCD(p[width]);
                const unsigned a11 = FB_UNPACK_SCALAR_LCD(p[width + 1]);
#define MEAN(shift, most) \
    ((((a00 >> shift & most) * (256 - fx) + (a01 >> shift & most) * fx) \
      * (256 - fy) + ((a10 >> shift & most) * (256 - fx) \
                      + (a11 >> shift & most) * fx) * fy) >> 8)
                r = MEAN(11, 0x1f);
                g = MEAN(5, 0x3f);
                b = MEAN(0, 0x1f);
#undef MEAN
            }
            else
            {
                r = (accent >> 11) << 8;
                g = (accent >> 5 & 0x3f) << 8;
                b = (accent & 0x1f) << 8;
                bright = 190 - y * 130 / LCD_HEIGHT;
            }
            const unsigned more = order[y & 3][x & 3] * 4096;
            r = (r * bright + more) >> 16;
            g = (g * bright + more) >> 16;
            b = (b * bright + more) >> 16;
            out[x] = FB_SCALARPACK(r << 11 | g << 5 | b);
        }
    }
}

static void song_set(const struct mp3entry *id3)
{
    int font = font_find(FONT_DIR "/Zune-Heading.fnt");
    if (font < 0)
        font = lcd_getfont();
    strmemccpy(shown, id3->path, sizeof(shown));
    const char *const by = id3->artist && *id3->artist ? id3->artist
                                                       : id3->albumartist;
    const char *name = id3->title && *id3->title ? id3->title
                       : strrchr(id3->path, '/') + 1;
    words_set(&artist, by, font);
    words_set(&song, name, font);
    artist.top = 6;
    song.top = LCD_HEIGHT - 8 - song.height * song.scale;
    back_set();
    began = current_tick;
    if (stood)
        stood = current_tick;
}

/* RGB565's three channels apart in 32 bits, to blend all at once */
static inline unsigned spread(unsigned c)
{
    return (c | c << 16) & 0x07e0f81f;
}

static inline fb_data mixed(unsigned from, unsigned to, unsigned part)
{
    const unsigned f = spread(from);
    const unsigned m = (f + (((spread(to) - f) * part) >> 5)) & 0x07e0f81f;
    return FB_SCALARPACK((m | m >> 16) & 0xffff);
}

/* where the words' left end is now: from one margin to the other and back */
static int words_x(const struct words *w, long ticks)
{
    const int width = w->width * w->scale;
    int from = MARGIN, to = LCD_WIDTH - MARGIN - width;
    if (to > from)
    {
        const int swap = from;
        from = to;
        to = swap;
    }
    if (from - to < DRIFT_LEAST)
        to = from - DRIFT_LEAST;
    const int way = from - to;
    int at = (int)((int64_t)ticks * w->speed / HZ % (2 * way));
    if (w->from_end)
        at = (at + way) % (2 * way);
    return at < way ? from - at : to + at - way;
}

/* The words over what the framebuffer has: each four neighbours of the mask
   are the corners of a square of scale by scale pixels, the squares without
   any passed over. Their edges are made steeper, which enlarging softens */
static void words_draw(const struct words *w, long ticks)
{
    const int s = w->scale;
    const int left = words_x(w, ticks);
    for (int j = 0; j + 1 < w->height; j++)
    {
        const unsigned char *const m0 = w->mask[j], *const m1 = w->mask[j + 1];
        const int y0 = w->top + j * s;
        for (int i = MAX(0, -left / s - 1); i + 1 < w->width; i++)
        {
            const int x0 = left + i * s;
            if (x0 >= LCD_WIDTH)
                break;
            const int a = m0[i], b = m0[i + 1], c = m1[i], d = m1[i + 1];
            if (!(a | b | c | d))
                continue;
            for (int v = 0; v < s; v++)
            {
                const int y = y0 + v;
                if (y < 0 || y >= LCD_HEIGHT)
                    continue;
                fb_data *const out = FBADDR(0, y);
                const int l = a * (2 * s - 2 * v - 1) + c * (2 * v + 1);
                const int r = b * (2 * s - 2 * v - 1) + d * (2 * v + 1);
                for (int u = 0; u < s; u++)
                {
                    const int x = x0 + u;
                    if (x < 0 || x >= LCD_WIDTH)
                        continue;
                    int cover = (l * (2 * s - 2 * u - 1) + r * (2 * u + 1))
                                / (4 * s * s);
                    cover = (cover - 104) * s / 2 + 128;
                    if (cover <= 0)
                        continue;
                    const int part = MIN(cover, 255) * w->alpha / 255;
                    if (part > 0)
                        out[x] = mixed(FB_UNPACK_SCALAR_LCD(out[x]), 0xffff, part);
                }
            }
        }
    }
}

static void frame_draw(void)
{
    const long ticks = (stood ? stood : current_tick) - began;
    memcpy(FBADDR(0, 0), back, sizeof(back));
    words_draw(&artist, ticks);
    words_draw(&song, ticks);
}

void zune_idle_open(void)
{
    const struct mp3entry *const id3 = song_playing();
    if (!id3)
        return;
    struct viewport *const last = lcd_set_viewport(NULL);
    stood = is_backlight_on(true) ? 0 : current_tick;
    /* what it fades from; none lent, or none to see it, and it's there at
       once */
    fb_data *const from = stood ? NULL : transition_spare();
    if (from)
        memcpy(from, FBADDR(0, 0), LCD_WIDTH * LCD_HEIGHT * sizeof(fb_data));
    song_set(id3);
    cpu_boost(true);
    const long start = current_tick;
    long now = start;
    while (from && now - start < FADE_TICKS && button_queue_empty())
    {
        const unsigned part = (now - start) * 32 / FADE_TICKS;
        frame_draw();
        fb_data *const out = FBADDR(0, 0);
        for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++)
            out[i] = mixed(FB_UNPACK_SCALAR_LCD(from[i]),
                           FB_UNPACK_SCALAR_LCD(out[i]), part);
        lcd_update();
        sleep(1);
        now = current_tick;
    }
    cpu_boost(false);
    frame_draw();
    lcd_update();
    next_frame = current_tick + FRAME_TICKS;
    lcd_set_viewport(last);
}

void zune_idle_draw(bool whole)
{
    const struct mp3entry *const id3 = song_playing();
    if (!id3)
        return;
    const bool lit = is_backlight_on(true);
    if (lit && stood)
    {
        began += current_tick - stood;
        stood = 0;
    }
    else if (!lit && !stood)
        stood = current_tick;
    const bool other = strcmp(shown, id3->path);
    if (!whole && !other && (!lit || TIME_BEFORE(current_tick, next_frame)))
        return;
    struct viewport *const last = lcd_set_viewport(NULL);
    const long start = current_tick;
    if (other)
        song_set(id3);
    frame_draw();
    lcd_update();
    lcd_set_viewport(last);
    /* half of the time at least for the music and the rest */
    next_frame = MAX(start + FRAME_TICKS, 2 * current_tick - start);
}

int zune_idle_wait(int wait)
{
    if (stood)
        return wait;
    return MIN(wait, MAX(1, next_frame - current_tick));
}
#endif /* UI_THEME_HAS_ZUNE */
