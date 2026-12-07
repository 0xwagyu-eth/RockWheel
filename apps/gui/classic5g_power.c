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

/* Classic (5G)'s USB and charging screens as a stock 5G's: on the white
   ground under 1.3's title bar, the red prohibition sign over "Do not
   disconnect.", or the big green battery with its bolt or its plug; with
   Dark Theme on the dark look's ground under its dark bar. And that title
   bar alone, as the theme's skin has it, for Cover Flow
   (classic5g_title_bar()); in Classic (7G), that theme's bar
   (classic7g_bar_art.h, themes/tools/make_classic7g_theme.py).

   The bar's gradient is dithered here as the theme's backdrop has it; the
   pictures are classic5g_power_art.h's runs of pixels
   (themes/tools/make_classic5g_theme.py), written into the frame buffer
   as they are, each look's its own. Nothing is allocated, as these screens
   show while music plays, and nothing is read from the disk, which the
   computer may have: the callers read the words' glyphs into their fonts'
   caches before. */

#include "config.h"
#include "classic5g_power.h"

#if defined(USB_IPOD_IDENTITY) && defined(UI_CLASSIC_5G_POWER)
#include "system.h"
#include "lcd.h"
#include "font.h"
#include "settings.h"
#include "viewport.h"
#include "power.h"
#include "powermgmt.h"
#include "status.h"
#include "string-extra.h"
#include "skin_engine/skin_display.h"
#include "classic5g_power_art.h"
#ifdef UI_THEME_HAS_CLASSIC_7G
#include "language.h"
#include "classic7g_bar_art.h"
#endif

/* 1.3's title bar: rows 0-22 from the look's top to its foot, row 23 its
   line; the battery's place in it is the art's */
#define BAR_ROWS        23
/* the words' caps end on this row, the sign's and the battery's under
   them alike */
#define WORDS_CAPS_FOOT 191

/* the look drawn in, light or dark (classic5g_looks): Dark Theme's as a
   screen is drawn, Cover Flow's bar's as the plugin started (bar_dark) */
static const struct classic5g_look *look = &classic5g_looks[0];

/* the theme's look as the plugin started, dark or light, as Cover Flow takes
   its ground then (pf_light) and keeps it: Night Mode's schedule can turn
   Dark Theme over while it shows, and the theme waits for it to be left */
static bool bar_dark;

static void look_now(void)
{
    look = &classic5g_looks[ui_theme_dark() ? 1 : 0];
}

static unsigned colour(unsigned long rgb)
{
    return LCD_RGBPACK(rgb >> 16, (rgb >> 8) & 0xff, rgb & 0xff);
}

bool classic5g_power(void)
{
    return ui_metric(UI_METRIC_POWER_5G);
}

/* the 4x4 ordered dither of the theme's backdrop and selection (line.c's
   gradient_dithered(), classic_power.c's dither565()) */
static const unsigned char bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6,
                                         3, 11, 1, 9, 15, 7, 13, 5 };

/* level of a channel on a bar's row, in sixteenths: from top to foot,
   rounded */
static int bar_level(int top, int foot, int row)
{
    return (16 * top * (BAR_ROWS - 1) + 16 * (foot - top) * row
            + (BAR_ROWS - 1) / 2) / (BAR_ROWS - 1);
}

static void bar(void)
{
    const unsigned long top = look->top, foot = look->foot;
    for (int y = 0; y < BAR_ROWS; y++)
    {
        const int r = bar_level(top >> 16, foot >> 16, y);
        const int g = bar_level((top >> 8) & 0xff, (foot >> 8) & 0xff, y);
        const int b = bar_level(top & 0xff, foot & 0xff, y);
        fb_data four[4];
        for (int q = 0; q < 4; q++)
        {
            const int d = (2 * bayer[((y & 3) << 2) | q] + 1) * 4080;
            four[q] = FB_RGBPACK_LCD(MIN((r * 992 + d) / 130560, 31),
                                     MIN((g * 2016 + d) / 130560, 63),
                                     MIN((b * 992 + d) / 130560, 31));
        }
        fb_data *p = FBADDR(0, y);
        for (int x = 0; x < LCD_WIDTH; x++)
            p[x] = four[x & 3];
    }
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(colour(look->line));
    lcd_hline(0, LCD_WIDTH - 1, BAR_ROWS);
}

static void ground(void)
{
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(colour(look->ground));
    lcd_fillrect(0, BAR_ROWS + 1, LCD_WIDTH, LCD_HEIGHT - BAR_ROWS - 1);
}

/* a picture's runs over what is there */
static void draw_runs(const unsigned short *w)
{
    while (w[0] != CLASSIC5G_RUN_END)
    {
        const int n = w[2] & ~CLASSIC5G_RUN_REPEAT;
        fb_data *p = FBADDR(w[0], w[1]);
        if (w[2] & CLASSIC5G_RUN_REPEAT)
        {
            const fb_data c = FB_RGBPACK_LCD(w[3] >> 11, (w[3] >> 5) & 63,
                                             w[3] & 31);
            for (int i = 0; i < n; i++)
                p[i] = c;
            w += 4;
        }
        else
        {
            for (int i = 0; i < n; i++)
                p[i] = FB_RGBPACK_LCD(w[3 + i] >> 11, (w[3 + i] >> 5) & 63,
                                      w[3 + i] & 31);
            w += 3 + n;
        }
    }
}

/* in the ink given, with its cell's top left at x, y, in every language: the
   whole screen's viewport is aligned right in Arabic and Hebrew, which would
   mirror x, and the art isn't mirrored */
static void text_in(const char *s, int font, int x, int y, unsigned ink)
{
    struct viewport *vp = lcd_current_viewport;
    const unsigned int flags = vp->flags;
    vp->flags &= ~VP_FLAG_ALIGNMENT_MASK;
    lcd_setfont(font);
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(ink);
    lcd_putsxy(x, y, (const unsigned char *)s);
    lcd_set_drawmode(DRMODE_SOLID);
    vp->flags = flags;
}

/* in the look's ink, black in the light one */
static void text_at(const char *s, int font, int x, int y)
{
    text_in(s, font, x, y, colour(look->ink));
}

/* with its middle at the screen's */
static void text_centred(const char *s, int font, int y)
{
    int width;
    font_getstringsize(s, &width, NULL, font);
    text_at(s, font, (LCD_WIDTH - width) / 2, y);
}

/* s into fitted, cut with an ellipsis to room px if it's wider */
static void fit(char *fitted, size_t size, const char *s, int font, int room)
{
    int width;
    strmemccpy(fitted, s, size);
    font_getstringsize(fitted, &width, NULL, font);
    if (width > room)
        skin_fit_with_ellipsis(fitted, strlen(fitted), size, font, room);
}

/* in the title bar's line, as the theme's skin has its title */
static void title(const char *s, int font)
{
    text_centred(s, font, 0);
}

/* under the picture, the caps' foot on WORDS_CAPS_FOOT */
static void words(const char *s, int font)
{
    if (s)
        text_centred(s, font, WORDS_CAPS_FOOT + 1 - font_get(font)->ascent);
}

void classic5g_usb_draw(const char *name, int name_font, bool charging,
                        bool ejected, const char *s, int words_font)
{
    look_now();
    bar();
    draw_runs(charging ? look->bar_charging : look->bar_charged);
    title(name, name_font);
    ground();
    if (!ejected)
        draw_runs(look->sign);
    words(s, words_font);
}

void classic5g_car_frame(const char *name, int name_font)
{
    look_now();
    bar();
    title(name, name_font);
    ground();
}

void classic5g_charge_draw(const char *s, int title_font, bool charging,
                           const char *line, int words_font)
{
    look_now();
    bar();
    title(s, title_font);
    ground();
    draw_runs(look->battery);
    draw_runs(charging ? look->bolt : look->plug);
    words(line, words_font);
}

/* What the skin's bar shows (Classic-5G.sbs): with the charger in, the
   battery charging or charged; else the level of its 23 frames' 21 (%bl:
   the first for an unknown level, the last two of 100 % alike), in columns
   of the battery; and play or pause, nothing when stopped (%mp) */
#define BAR_PLAYING     1
#define BAR_PAUSED      2
#define BAR_CHARGING    (1 << 2)
#define BAR_CHARGED     (2 << 2)
#define BAR_LEVEL_SHIFT 4
#define BAR_LEVELS      20

int classic5g_title_bar_state(void)
{
    int state;
    const int mode = current_playmode();
    if (mode == STATUS_STOP)
        state = 0;
    else if (mode == STATUS_PAUSE || mode == STATUS_RECORD_PAUSE
             || mode == STATUS_RADIO_PAUSE)
        state = BAR_PAUSED;
    else
        state = BAR_PLAYING;
#if CONFIG_CHARGING
    if (charger_input_state == CHARGER)
        return state | (charging_state() ? BAR_CHARGING : BAR_CHARGED);
#endif
    const int level = battery_level();
    if (level > 0)
        state |= MIN(BAR_LEVELS, (BAR_LEVELS + 2) * level / 100)
                 << BAR_LEVEL_SHIFT;
    return state;
}

/* the battery's level in its columns: all of them full, in the ends'
   green at the ends; red at 2 and less */
static void bar_battery(int level)
{
    const int cols = level >= BAR_LEVELS ? BAR_LEVELS + 1 : level;
    const unsigned short *tone = level <= 2 ? CLASSIC5G_BATTERY_RED
                                            : CLASSIC5G_BATTERY_GREEN;
    for (int row = 0; row < 10; row++)
    {
        fb_data *p = FBADDR(CLASSIC5G_BATTERY_X, CLASSIC5G_BATTERY_Y + row);
        for (int x = 0; x < cols; x++)
        {
            const unsigned short c = cols == BAR_LEVELS + 1
                                     && (x == 0 || x == BAR_LEVELS)
                                     ? CLASSIC5G_BATTERY_GREEN_END[row]
                                     : tone[row];
            p[x] = FB_RGBPACK_LCD(c >> 11, (c >> 5) & 63, c & 31);
        }
    }
}

#ifdef UI_THEME_HAS_CLASSIC_7G
static fb_data rgb565(unsigned short c)
{
    return FB_RGBPACK_LCD(c >> 11, (c >> 5) & 63, c & 31);
}

/* Classic (7G)'s, as its skin has it across the screen, in the look the
   plugin started with (Classic-7G-Dark.sbs's when dark): its rows, the
   battery, play or pause and the title from the left of its room, or from
   the right in Arabic and Hebrew, in the skin's font, which it has loaded
   (or the one given). The viewport's font as it was after: Cover Flow
   writes its names in it */
static void title_bar_7g(const char *s, int font, int state)
{
    const struct classic7g_bar *look = &classic7g_bar_looks[bar_dark ? 1 : 0];
    for (int y = 0; y < CLASSIC7G_BAR_ROWS; y++)
    {
        fb_data four[4];
        for (int q = 0; q < 4; q++)
            four[q] = rgb565(look->rows[y][q]);
        fb_data *p = FBADDR(0, y);
        for (int x = 0; x < LCD_WIDTH; x++)
            p[x] = four[x & 3];
    }
    if (state & BAR_CHARGING)
        draw_runs(look->charging);
    else if (state & BAR_CHARGED)
        draw_runs(look->charged);
    else
    {
        const int level = state >> BAR_LEVEL_SHIFT;
        const int fill = classic7g_battery_fill[level];
        const unsigned short *tone = level <= 2 ? look->red : look->green;
        draw_runs(look->battery);
        for (int row = 0; row < 10; row++)
        {
            fb_data *p = FBADDR(CLASSIC7G_BATTERY_X, CLASSIC7G_BATTERY_Y + row);
            for (int x = 0; x < CLASSIC7G_BATTERY_COLS; x++)
                p[x] = rgb565(x < fill ? tone[row]
                              : x == fill ? look->end[row]
                              : look->empty[row]);
        }
    }
    if (state & BAR_PLAYING)
        draw_runs(look->play);
    else if (state & BAR_PAUSED)
        draw_runs(look->pause);
    const int own = font_find(FONT_DIR "/" CLASSIC7G_TITLE_FONT);
    if (own >= 0)
        font = own;
    char fitted[64];
    int width;
    fit(fitted, sizeof(fitted), s, font, CLASSIC7G_TITLE_ROOM);
    font_getstringsize(fitted, &width, NULL, font);
    const int vp_font = lcd_current_viewport->font;
    text_in(fitted, font, lang_is_rtl() ? CLASSIC7G_TITLE_X + CLASSIC7G_TITLE_ROOM - width
                                        : CLASSIC7G_TITLE_X,
            CLASSIC7G_TITLE_Y,
            LCD_RGBPACK((look->ink >> 11) * 255 / 31, ((look->ink >> 5) & 63) * 255 / 63,
                        (look->ink & 31) * 255 / 31));
    lcd_setfont(vp_font);
}
#endif

void classic5g_title_bar_start(void)
{
    bar_dark = RGB_UNPACK_GREEN(ui_colour(UI_COLOUR_GROUND)) < 128;
}

void classic5g_title_bar(const char *s, int font)
{
    const int state = classic5g_title_bar_state();
#ifdef UI_THEME_HAS_CLASSIC_7G
    if (global_settings.ui_theme == UI_THEME_CLASSIC_7G)
    {
        title_bar_7g(s, font, state);
        return;
    }
#endif
    look = &classic5g_looks[bar_dark ? 1 : 0];
    bar();
    if (state & BAR_CHARGING)
        draw_runs(look->bar_charging);
    else if (state & BAR_CHARGED)
        draw_runs(look->bar_charged);
    else
    {
        draw_runs(look->bar_battery);
        bar_battery(state >> BAR_LEVEL_SHIFT);
    }
    if (state & BAR_PLAYING)
        draw_runs(look->bar_play);
    else if (state & BAR_PAUSED)
        draw_runs(look->bar_pause);
    /* in the room between the icons, as the skin's title */
    char fitted[64];
    fit(fitted, sizeof(fitted), s, font, CLASSIC5G_TITLE_ROOM);
    title(fitted, font);
}

#endif
