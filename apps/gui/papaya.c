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
#include "papaya.h"
#ifdef UI_THEME_HAS_PAPAYA
#include <stdio.h>
#include "papaya_shapes.h"
#include "screen_access.h"
#include "viewport.h"
#include "settings.h"
#include "audio.h"
#include "font.h"
#include "misc.h"
#include "gui/wps.h"
#include "kernel.h"
#include "skin_engine/skin_engine.h"
#include "skin_engine/skin_display.h"
#include "playlist.h"
#include "string-extra.h"

/* the viewport set, as a canvas whose 0, 0 is the screen's, and its corner */
static struct papaya_canvas canvas_of(struct screen *display, int *x, int *y)
{
    const struct viewport *const vp = *display->current_viewport;
    const struct papaya_canvas c = {
        .pixels = (fb_data *)vp->buffer->get_address_fn(0, 0),
        .stride = LCD_FBWIDTH,
        .x0 = MAX(vp->x, 0), .y0 = MAX(vp->y, 0),
        .x1 = MIN(vp->x + vp->width, LCD_WIDTH),
        .y1 = MIN(vp->y + vp->height, LCD_HEIGHT),
    };
    *x += vp->x;
    *y += vp->y;
    return c;
}

/* its colours: what is played or on, and what is under that */
#define FILL  ui_colour(UI_COLOUR_SELECTOR_START)
#define INK   ui_colour(UI_COLOUR_SELECTOR_TEXT)
#define CARD  ui_colour(UI_COLOUR_GROUP_BAR)
#define TRACK ui_theme_surface(global_settings.dark_theme ? LCD_RGBPACK(0x42, 0x3c, 0x39) \
                                                          : LCD_RGBPACK(0xd6, 0xd3, 0xce))

/* Dial's ring as last drawn: papaya_ring()'s numbers */
static struct { short cx, cy, r16, half16, share; } ring;

void papaya_cover(struct screen *display, int x, int y, int w, int h, bool np)
{
    const struct papaya_canvas c = canvas_of(display, &x, &y);
    const int side = MIN(w, h);
    /* the large one whole but for its corners */
    np = np && side < 180;
    if (np && global_settings.papaya_style == UI_PAPAYA_POSTER)
        papaya_outside(&c, x, y, w, h, PAPAYA_COOKIE, side / 2, global_settings.bg_color);
    else
        papaya_outside(&c, x, y, w, h, PAPAYA_ROUND,
                       np && global_settings.papaya_style == UI_PAPAYA_DIAL ? side / 2
                       : side * 11 / 64, global_settings.bg_color);
    /* the ring goes through the cover's square, and was drawn before it */
    if (np && global_settings.papaya_style == UI_PAPAYA_DIAL && ring.r16 > 0)
        papaya_ring(&c, ring.cx, ring.cy, ring.r16, ring.half16, ring.share,
                    FILL, TRACK, global_settings.bg_color);
}

bool papaya_follow(void)
{
    static long next;
    if (!ui_theme_papaya() || TIME_BEFORE(current_tick, next)
        || !(audio_status() & AUDIO_STATUS_PLAY))
        return false;
    next = current_tick + HZ / 4;
    if (!skin_art_colours_update(skin_get_gwps(WPS, SCREEN_MAIN)->data))
        return false;
    skin_request_full_update(CUSTOM_STATUSBAR);
    viewportmanager_theme_changed(THEME_STATUSBAR);
    return true;
}

bool papaya_np_cover(short to[5], fb_data *pixels)
{
    /* as themes/tools/make_papaya_theme.py places them */
    static const short places[UI_PAPAYA_STYLE_COUNT][2] = {
        { 12, 34 }, { 172, 34 }, { 90, 38 },
    };
    const int style = global_settings.papaya_style, side = PAPAYA_NP_COVER;
    const struct wps_state *const state = get_wps_state();
    if (!ui_theme_papaya() || get_current_activity() != ACTIVITY_WPS
        || state->display_mode == WPS_MODE_ALBUMART
        || wps_text_page(state->display_mode))
        return false;
    to[0] = places[style][0];
    to[1] = places[style][1];
    to[2] = to[3] = side;
    to[4] = style == UI_PAPAYA_TILES ? side * 11 / 64 : side / 2;
    for (int y = 0; y < side; y++)
        memcpy(pixels + y * side, FBADDR(to[0], to[1] + y), side * sizeof(fb_data));
    return true;
}

void papaya_np_cover_back(const short to[5], const fb_data *pixels)
{
    const int side = PAPAYA_NP_COVER;
    for (int y = 0; y < side; y++)
        memcpy(FBADDR(to[0], to[1] + y), pixels + y * side, side * sizeof(fb_data));
}

/* the words in a card at both ends, in the ink given, in the columns from to
   to of the screen alone */
static void card_words(struct screen *display, int x, int y, int w, int h,
                       const char *left, const char *right, unsigned ink,
                       int from, int to)
{
    struct viewport *const vp = *display->current_viewport;
    struct viewport part = *vp;
    from = MAX(from, vp->x);
    to = MIN(to, vp->x + vp->width);
    if (to <= from)
        return;
    part.x = from;
    part.width = to - from;
    part.y = y;
    part.height = h;
    part.flags &= ~VP_FLAG_ALIGNMENT_MASK;
    part.fg_pattern = ink;
    display->set_viewport(&part);
    display->set_drawmode(DRMODE_FG);
    int tw, th;
    display->getstringsize(left, &tw, &th);
    display->putsxy(x + 12 - from, (h - th) / 2, left);
    display->getstringsize(right, &tw, &th);
    display->putsxy(x + w - 12 - tw - from, (h - th) / 2, right);
    display->set_drawmode(DRMODE_SOLID);
    display->set_viewport(vp);
}

void papaya_bar(struct screen *display, int x, int y, int w, int h,
                unsigned long length, unsigned long end, bool level, bool held)
{
    end = MIN(end, length);
    const unsigned share = (uint64_t)end * 4096 / length;
    const struct papaya_canvas c = canvas_of(display, &x, &y);
    const unsigned ground = global_settings.bg_color;

    if (w == h)
    {
        ring.cx = 2 * x + w;
        ring.cy = 2 * y + h;
        ring.r16 = w * 8 - 60;
        ring.half16 = held ? 56 : 40;
        ring.share = (share + 8) / 16;
        papaya_ring(&c, ring.cx, ring.cy, ring.r16, ring.half16, ring.share,
                    FILL, TRACK, ground);
        return;
    }
    /* what is drawn over is the ground again first */
    for (int row = MAX(y, c.y0); row < MIN(y + h, c.y1); row++)
        for (int i = MAX(x, c.x0); i < MIN(x + w, c.x1); i++)
            c.pixels[row * c.stride + i] = ground;
    if (h >= 18)
    {
        const int r = MIN(h / 2, 15);
        /* the part played, at least as wide as its round end */
        const int at = MAX((int)((w * share + 2048) / 4096), 2 * r);
        papaya_fill(&c, x, y, w, h, r, CARD);
        papaya_fill(&c, x, y, at, h, r, FILL);
        const int grip = held ? 5 : 3;
        if (level)
        {
            papaya_fill(&c, x + at - 6 - grip, y + h / 4, grip, h - h / 4 * 2,
                        grip / 2, INK);
            return;
        }
        char left[16], right[17];
        format_time(left, sizeof(left), end);
        right[0] = '-';
        format_time(right + 1, sizeof(right) - 1, length - end);
        /* the handle, once it is clear of the time played */
        const int split = x + at;
        int time_w, time_h;
        display->getstringsize(left, &time_w, &time_h);
        const bool grips = at - 6 - grip > 12 + time_w + 5;
        if (grips)
            papaya_fill(&c, split - 6 - grip, y + h / 4, grip, h - h / 4 * 2,
                        grip / 2, INK);
        card_words(display, x, y, w, h, left, right, INK, x,
                   grips ? split - 6 - grip - 2 : split);
        card_words(display, x, y, w, h, left, right, ui_colour(UI_COLOUR_TEXT),
                   split, x + w);
        return;
    }
    /* a wave up to the handle, a thin line after it */
    const int middle = y + h / 2, grip = held ? 6 : 4;
    const int at = grip / 2 + (int)(((w - grip) * share + 2048) / 4096);
    if (at - grip / 2 - 3 > 2)
    {
        if (level)
            papaya_fill(&c, x, middle - 2, at - grip / 2 - 3, 4, 2, FILL);
        else
            papaya_wave(&c, x, at - grip / 2 - 3, middle, 44, 30, 22, 0, FILL);
    }
    if (w - at - grip / 2 - 3 > 2)
        papaya_fill(&c, x + at + grip / 2 + 3, middle - 2, w - at - grip / 2 - 3, 4, 2,
                    TRACK);
    papaya_fill(&c, x + at - grip / 2, y, grip, h, grip / 2, FILL);
}

/* a triangle pointing right, its left side x and its middle row cy, high
   pixels to the point */
static void triangle(const struct papaya_canvas *c, int x, int cy, int high,
                     unsigned colour)
{
    for (int i = 0; i < high; i++)
    {
        const int half16 = (high - i) * 10 - 5;
        for (int y = cy - high; y <= cy + high; y++)
        {
            const int top = MAX(y * 16, cy * 16 - half16), foot = MIN(y * 16 + 16, cy * 16 + half16);
            fb_data *const p = c->pixels + y * c->stride + x + i;
            if (foot > top)
                *p = papaya_mix(*p, colour, (foot - top) * 4);
        }
    }
}

/* a line of two pixels between two points, given in 16ths, round ends */
static void stroke(const struct papaya_canvas *c, int x0, int y0, int x1, int y1,
                   unsigned colour)
{
    const int dx = x1 - x0, dy = y1 - y0, half = 15;
    const int32_t len2 = dx * dx + dy * dy;
    for (int y = MIN(y0, y1) / 16 - 2; y <= MAX(y0, y1) / 16 + 2; y++)
        for (int x = MIN(x0, x1) / 16 - 2; x <= MAX(x0, x1) / 16 + 2; x++)
        {
            const int px = x * 16 + 8 - x0, py = y * 16 + 8 - y0;
            const int32_t along = len2 ? MIN(MAX((int64_t)(px * dx + py * dy) * 256 / len2, 0), 256)
                                       : 0;
            const int ex = px - dx * along / 256, ey = py - dy * along / 256;
            const int on = (half + 8 - (int)papaya_sqrt(ex * ex + ey * ey)) * 4;
            fb_data *const p = c->pixels + y * c->stride + x;
            if (on > 0)
                *p = papaya_mix(*p, colour, MIN(on, 64));
        }
}

static void strokes(const struct papaya_canvas *c, int x, int y,
                    const signed char (*lines)[4], int n, unsigned colour)
{
    for (int i = 0; i < n; i++)
        stroke(c, x * 16 + lines[i][0] * 8, y * 16 + lines[i][1] * 8,
               x * 16 + lines[i][2] * 8, y * 16 + lines[i][3] * 8, colour);
}

void papaya_buttons(struct screen *display)
{
    const struct viewport *const vp = *display->current_viewport;
    int x = 0, y = 0;
    const struct papaya_canvas c = canvas_of(display, &x, &y);
    const int w = vp->width, h = vp->height, gap = 5;
    const int side = h, wide = w - 2 * (side + gap);
    display->clear_viewport();

    /* play or pause: a disc's ends paused, squarer as it plays */
    const int status = audio_status();
    const bool playing = (status & AUDIO_STATUS_PLAY) && !(status & AUDIO_STATUS_PAUSE);
    papaya_fill(&c, x, y, wide, h, playing ? h * 5 / 16 : h / 2, FILL);
    const int cx = x + wide / 2, cy = y + h / 2;
    if (playing)
    {
        papaya_fill(&c, cx - 7, cy - 8, 5, 16, 2, INK);
        papaya_fill(&c, cx + 2, cy - 8, 5, 16, 2, INK);
    }
    else
        triangle(&c, cx - 5, cy, 14, INK);

    /* the two arrows crossing, and the two that go round: in half pixels
       from the middle */
    static const signed char shuffle[][4] = {
        { -14, -8, -8, -8 }, { -8, -8, 6, 8 }, { 6, 8, 14, 8 },
        { -14, 8, -8, 8 }, { -8, 8, -4, 3 }, { 2, -3, 6, -8 }, { 6, -8, 14, -8 },
        { 14, -8, 9, -13 }, { 14, -8, 9, -3 }, { 14, 8, 9, 13 }, { 14, 8, 9, 3 },
    };
    static const signed char repeat[][4] = {
        { -14, 0, -14, -4 }, { -14, -4, -10, -8 }, { -10, -8, 13, -8 },
        { 13, -8, 8, -13 }, { 13, -8, 8, -3 },
        { 14, 0, 14, 4 }, { 14, 4, 10, 8 }, { 10, 8, -13, 8 },
        { -13, 8, -8, 13 }, { -13, 8, -8, 3 },
    };
    static const signed char one[][4] = { { -2, -2, 1, -4 }, { 1, -4, 1, 4 } };
    const bool shuffled = global_settings.playlist_shuffle;
    const int again = global_settings.repeat_mode;
    int bx = x + wide + gap;
    papaya_fill(&c, bx, y, side, h, h / 2, shuffled ? FILL : CARD);
    strokes(&c, bx + side / 2, cy, shuffle, ARRAYLEN(shuffle),
            shuffled ? INK : ui_colour(UI_COLOUR_QUIET));
    bx += side + gap;
    papaya_fill(&c, bx, y, side, h, h / 2, again != REPEAT_OFF ? FILL : CARD);
    const unsigned ink = again != REPEAT_OFF ? INK : ui_colour(UI_COLOUR_QUIET);
    strokes(&c, bx + side / 2, cy, repeat, ARRAYLEN(repeat), ink);
    if (again == REPEAT_ONE)
        strokes(&c, bx + side / 2, cy, one, ARRAYLEN(one), ink);
}
#endif /* UI_THEME_HAS_PAPAYA */
