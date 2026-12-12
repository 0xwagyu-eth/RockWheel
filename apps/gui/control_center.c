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
#include "control_center.h"

#ifdef HAVE_CONTROL_CENTER
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "file_write.h"
#include "lcd.h"
#include "font.h"
#include "button.h"
#include "backlight.h"
#include "action.h"
#include "settings.h"
#include "settings_list.h"
#include "lang.h"
#include "language.h"
#include "misc.h"
#include "list.h"
#include "menu.h"
#include "line.h"
#include "screen_access.h"
#include "viewport.h"
#include "statusbar-skinned.h"
#include "ui_theme.h"
#include "transition.h"
#include "wheel_policy.h"
#include "skin_engine/skin_engine.h"
#include "skin_engine/menu_cover.h"
#include "volume_limit.h"
#include "audio.h"
#include "sound.h"
#include "onplay.h"
#include "splash.h"
#include "plugin.h"
#include "appevents.h"
#include "night_mode.h"
#include "menus/exported_menus.h"
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
#include "brightness_strip.h"
#include "brightness_glyphs.h"
#endif
#if defined(UI_THEME_HAS_CLASSIC_7G) && defined(USB_IPOD_IDENTITY) \
    && defined(UI_CLASSIC_5G_POWER)
#include "classic5g_power.h"
#include "control_center_glyphs.h"
/* Classic (7G)'s pages, on its About's ground (cc7g_*) */
#define CC_7G
#endif

extern void lcd_alpha_bitmap_part(const unsigned char *src, int src_x,
                                  int src_y, int stride, int x, int y,
                                  int width, int height);
extern const struct menu_item_ex main_menu_;

#define CC_FILE ROCKBOX_DIR "/control_center.txt"

/** page 2's rows: Settings' own items, by their config names **/

/* as many as two screens of rows; a key of the file at most so long */
#define CC_ROWS 16
#define CC_KEY 40

/* the rows of Settings that aren't a setting of their own, a folder or a
   screen with a value beside its name: by the config name of the setting
   they show (Night Mode's, Backlight's timer), or a name of their own where
   that is none (the sleep timer's, which counts down) */
static const struct {
    const struct menu_item_ex *item;
    const char *key;
} named_rows[] = {
    { &ipod_eq_row, "eq enabled" },
    { &night_menu, "night mode" },
#ifdef HAVE_BACKLIGHT
    { &backlight_folder, "backlight timeout" },
#endif
    { &sleep_timer_item, "sleep timer" },
#if CONFIG_TUNER
    { &radio_region_item, "fm_region" },
#endif
};

/* Settings' rows that don't come here: those whose change reloads fonts or
   skins and so stops the music a moment, a gap over Now Playing: the theme,
   and Large Lyrics, which loads its font (gui/lyrics.c); and the
   brightness, page 1's */
static bool key_kept_out(const char *key)
{
    return !strcmp(key, "ui theme") || !strcmp(key, "large lyrics")
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
        || !strcmp(key, "brightness")
#endif
        ;
}

/* the six rows that left Now Playing's menu, as it opens first */
static const char *const default_keys[] = {
    "volume limit", "eq enabled", "replaygain type",
#if defined(HAVE_ALBUMART) && (LCD_DEPTH >= 16)
    "cover colours",
#endif
    "dark theme", "night mode",
};

static const struct menu_item_ex *rows[CC_ROWS];
static int row_count;
/* changed since the file was written: written with the settings */
static bool rows_dirty;

/* a row's key: its setting's config name, or named_rows[]'s; NULL for one
   that can't come here */
static const char *row_key(const struct menu_item_ex *item)
{
    for (unsigned i = 0; i < ARRAYLEN(named_rows); i++)
        if (named_rows[i].item == item)
            return named_rows[i].key;
    const int type = item->flags & MENU_TYPE_MASK;
    if (type != MT_SETTING && type != MT_SETTING_W_TEXT)
        return NULL;
    const struct settings_list *s = find_setting(item->variable);
    if (!s || !s->cfg_name || key_kept_out(s->cfg_name))
        return NULL;
    return s->cfg_name;
}

/* Settings' rows from menu down, its folders' and theirs, for each of keys
   still not found: its item where its key is one. named_rows[]' first, as
   a folder's key is the setting in it too (Backlight's timer) */
static void find_rows(const struct menu_item_ex *menu, const char *const *keys,
                      int n, const struct menu_item_ex **found, int depth)
{
    const int count = MENU_GET_COUNT(menu->flags);
    for (int i = 0; i < count; i++)
    {
        const struct menu_item_ex *item = menu->submenus[i];
        const char *key = row_key(item);
        if (key)
        {
            for (int k = 0; k < n; k++)
                if (!found[k] && !strcmp(key, keys[k]))
                    found[k] = item;
        }
        if ((item->flags & MENU_TYPE_MASK) == MT_MENU && depth < 4)
            find_rows(item, keys, n, found, depth + 1);
    }
}

static void resolve(const char *const *keys, int n)
{
    const struct menu_item_ex *found[CC_ROWS];
    n = MIN(n, CC_ROWS);
    memset(found, 0, sizeof(found));
    for (unsigned i = 0; i < ARRAYLEN(named_rows); i++)
        for (int k = 0; k < n; k++)
            if (!found[k] && !strcmp(named_rows[i].key, keys[k]))
                found[k] = named_rows[i].item;
    find_rows(&main_menu_, keys, n, found, 0);
    row_count = 0;
    for (int k = 0; k < n; k++)
    {
        if (!found[k])
            continue;
        bool twice = false;
        for (int j = 0; j < row_count; j++)
            twice |= rows[j] == found[k];
        if (!twice)
            rows[row_count++] = found[k];
    }
}

/* the item of Settings the row's key names, as the file is read: the same
   row, for a row that can come here */
static bool row_addable(const struct menu_item_ex *item)
{
    const char *key = row_key(item);
    if (!key)
        return false;
    const struct menu_item_ex *found = NULL;
    find_rows(&main_menu_, &key, 1, &found, 0);
    for (unsigned i = 0; i < ARRAYLEN(named_rows); i++)
        if (!strcmp(named_rows[i].key, key))
            found = named_rows[i].item;
    return found == item;
}

static int row_index(const struct menu_item_ex *item)
{
    for (int i = 0; i < row_count; i++)
        if (rows[i] == item)
            return i;
    return -1;
}

/* The file: a config name a line, in page 2's order. None: the defaults, the
   file not written until the rows change. One that can be read: of its
   first sixteen lines with a name, the names that this firmware has, in
   their order, the others and a name twice left out; empty, or none of its
   names known, page 2 empty, as after every row was removed. What a cut in
   its writing left beside it put right first (fw_recover()) */
void control_center_init(void)
{
    static char buf[CC_ROWS * CC_KEY + 64];
    const char *keys[CC_ROWS];
    int n = 0;
    fw_recover(CC_FILE);
    const int fd = open(CC_FILE, O_RDONLY);
    if (fd < 0)
    {
        for (unsigned i = 0; i < ARRAYLEN(default_keys); i++)
            keys[n++] = default_keys[i];
        resolve(keys, n);
        rows_dirty = false;
        return;
    }
    const ssize_t got = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    buf[got > 0 ? got : 0] = '\0';
    char *save = NULL;
    for (char *line = strtok_r(buf, "\r\n", &save); line && n < CC_ROWS;
         line = strtok_r(NULL, "\r\n", &save))
    {
        while (*line == ' ' || *line == '\t')
            line++;
        char *end = line + strlen(line);
        while (end > line && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = '\0';
        if (*line && *line != '#')
            keys[n++] = line;
    }
    resolve(keys, n);
    rows_dirty = false;
}

void control_center_reset(void)
{
    const char *keys[CC_ROWS];
    int n = 0;
    for (unsigned i = 0; i < ARRAYLEN(default_keys); i++)
        keys[n++] = default_keys[i];
    resolve(keys, n);
    rows_dirty = true;
}

/* The text whole before the first write: nothing else runs on this core
   until the write yields, the rows' changes included. Written beside the
   file, which it replaces once whole (FW_KEEP): the rows are chosen, not
   made again, and a file cut short would be read as fewer of them, an empty
   one as none. On the storage thread (flush_config_block_callback()), as
   the marks' save (itunesdb_save_flags()): w static, off its stack */
void control_center_flush(void)
{
    static char text[CC_ROWS * CC_KEY + 16];
    static struct fw w;
    if (!rows_dirty)
        return;
    rows_dirty = false;
    size_t len = 0;
    for (int i = 0; i < row_count && len < sizeof(text); i++)
    {
        const char *key = row_key(rows[i]);
        if (key)
            len += snprintf(text + len, sizeof(text) - len, "%s\n", key);
    }
    len = MIN(len, sizeof(text) - 1);
    const bool ok = fw_open(&w, CC_FILE, FW_KEEP, NULL, 0)
                    && fw_put(&w, text, len);
    if (!fw_close(&w, ok))
        rows_dirty = true;
}

static void rows_changed(void)
{
    rows_dirty = true;
    settings_save();
}

/** drawing: the pieces of either look **/

static bool showing;
static struct viewport cv; /* the whole screen, its font as each text needs */

static unsigned mix(unsigned a, unsigned b, int pct)
{
    const int ar = RGB_UNPACK_RED(a), ag = RGB_UNPACK_GREEN(a), ab = RGB_UNPACK_BLUE(a);
    return LCD_RGBPACK(ar + ((int)RGB_UNPACK_RED(b) - ar) * pct / 100,
                       ag + ((int)RGB_UNPACK_GREEN(b) - ag) * pct / 100,
                       ab + ((int)RGB_UNPACK_BLUE(b) - ab) * pct / 100);
}

static int text_w(const char *s, int font)
{
    int w, h;
    font_getstringsize((const unsigned char *)s, &w, &h, font);
    return w;
}

static int font_h(int font)
{
    return font_get(font)->height;
}

/* x of something w wide from the left, mirrored in a language written from
   the right */
static int place(int x, int w)
{
    return lang_is_rtl() ? LCD_WIDTH - x - w : x;
}

static void text_at(int x, int y, const char *s, int font, unsigned colour)
{
    cv.font = font;
    lcd_set_viewport(&cv);
    lcd_set_foreground(colour);
    lcd_set_drawmode(DRMODE_FG);
    lcd_putsxy(place(x, text_w(s, font)), y, (const unsigned char *)s);
    lcd_set_drawmode(DRMODE_SOLID);
}

/* text fitted to room, an ellipsis where it's cut */
static void text_fit(int x, int y, const char *s, int font, int room, unsigned colour)
{
    char fitted[MAX_PATH];
    const char *t = line_fit(s, font, room, fitted, sizeof(fitted));
    if (t)
        text_at(x, y, t, font, colour);
}

static void fill(int x, int y, int w, int h, unsigned colour)
{
    lcd_set_viewport(&cv);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(colour);
    lcd_fillrect(place(x, w), y, w, h);
}

/* the values, in the words Now Playing and Settings have */
static const char *volume_text(char *buf, size_t size)
{
    const int percent = volume_percent();
    if (volume_limit_step() < VOLUME_LIMIT_NONE)
    {
        char limit[16];
        snprintf(buf, size, "%d/%s", percent, format_volume_limit(limit, sizeof(limit)));
    }
    else
        snprintf(buf, size, "%d%%", percent);
    return buf;
}

static int volume_fill(int width)
{
    return (skin_volume_share() * width + 500) / 1000;
}

#ifdef HAVE_BACKLIGHT_BRIGHTNESS
static const char *bright_text(char *buf, size_t size)
{
    snprintf(buf, size, "%d%%", brightness_percent(global_settings.brightness));
    return buf;
}

static int bright_fill(int width)
{
    return (global_settings.brightness * width + MAX_BRIGHTNESS_SETTING / 2)
           / MAX_BRIGHTNESS_SETTING;
}
#endif

static const char *shuffle_text(void)
{
    switch (global_settings.playlist_shuffle)
    {
        case SHUFFLE_SONGS:         return str(LANG_SONGS);
        case SHUFFLE_ALBUMS:        return str(LANG_ALBUMS);
        case SHUFFLE_EXCEPT_ALBUMS: return str(LANG_EXCEPT_ALBUMS);
        default:                    return str(LANG_OFF);
    }
}

static const char *repeat_text(void)
{
    switch (global_settings.repeat_mode)
    {
        case REPEAT_ALL: return str(LANG_ALL);
        case REPEAT_ONE: return str(LANG_REPEAT_ONE);
        default:         return str(LANG_OFF);
    }
}

/** page 1's controls **/

enum {
    C_VOLUME,
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    C_BRIGHTNESS,
#endif
    C_SHUFFLE,
    C_REPEAT,
    C_COUNT
};
/* the bars' rows over the tiles' one */
#define BAR_ROWS (C_SHUFFLE)

/* a choice setting to its next value or the one before, along order, as
   Settings sets it: its callback too, which does it to the list playing */
static bool step_choice(int *value, const int *order, int n, int steps)
{
    int i = 0;
    while (i < n - 1 && order[i] != *value)
        i++;
    const int to = MAX(MIN(i + (steps > 0 ? 1 : -1), n - 1), 0);
    if (to == i)
        return false;
    *value = order[to];
    const struct settings_list *s = find_setting(value);
    if (s && s->choice_setting->option_callback)
        s->choice_setting->option_callback(*value);
    settings_save();
    return true;
}

static bool step(int control, int steps)
{
    switch (control)
    {
        case C_VOLUME:
        {
            const int old = global_status.volume;
            adjust_volume(steps);
            return global_status.volume != old;
        }
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
        case C_BRIGHTNESS:
        {
            const int value = MAX(MIN(global_settings.brightness + steps,
                                      MAX_BRIGHTNESS_SETTING), MIN_BRIGHTNESS_SETTING);
            if (value == global_settings.brightness)
                return false;
            global_settings.brightness = value;
            backlight_set_brightness(value);
            return true;
        }
#endif
        case C_SHUFFLE:
        {
            static const int order[] = { SHUFFLE_OFF, SHUFFLE_SONGS, SHUFFLE_ALBUMS,
                                         SHUFFLE_EXCEPT_ALBUMS };
            return step_choice(&global_settings.playlist_shuffle, order,
                               ARRAYLEN(order), steps);
        }
        case C_REPEAT:
        {
            static const int order[] = { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE };
            return step_choice(&global_settings.repeat_mode, order,
                               ARRAYLEN(order), steps);
        }
    }
    return false;
}

/* what page 1 shows, to draw it again when anything of it changed under it,
   as the volume by a remote or Night Mode's hour */
struct shown {
    int volume, limit, brightness, shuffle, repeat, bar;
};

static void shown_now(struct shown *s)
{
    s->volume = global_status.volume;
    s->limit = volume_limit_step();
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    s->brightness = global_settings.brightness;
#else
    s->brightness = 0;
#endif
    s->shuffle = global_settings.playlist_shuffle;
    s->repeat = global_settings.repeat_mode;
#ifdef CC_7G
    s->bar = classic5g_title_bar_state();
#else
    s->bar = 0;
#endif
}

/** page dots **/

/* the dots, 6 px, 12.5 apart, as Smart Mixes' (smart_mix.c) */
#define PAGE_DOT 6
static const unsigned char page_dot[PAGE_DOT][PAGE_DOT] = {
    {   6, 146, 241, 241, 146,   6 },
    { 146, 255, 255, 255, 255, 146 },
    { 241, 255, 255, 255, 255, 241 },
    { 241, 255, 255, 255, 255, 241 },
    { 146, 255, 255, 255, 255, 146 },
    {   6, 146, 241, 241, 146,   6 },
};

/* the theme's two dots in the middle of rows top to top + h, over its
   ground, the page's darker; a language written from the right has page 1
   at the right */
static void theme_dots(int top, int h, int page)
{
    const unsigned gr = ui_colour(UI_COLOUR_GROUND);
    fill(0, top, LCD_WIDTH, h, gr);
    const unsigned on = mix(gr, ui_colour(UI_COLOUR_TEXT), 80);
    const unsigned off = mix(gr, ui_colour(UI_COLOUR_TEXT), 25);
    const int y0 = top + (h - PAGE_DOT) / 2;
    lcd_set_viewport(NULL);
    for (int i = 0; i < 2; i++)
    {
        const int cx10 = LCD_WIDTH * 10 / 2 + (2 * i - 1) * 125 / 2;
        const int left = place((cx10 - 10 * PAGE_DOT / 2 + 5) / 10, PAGE_DOT);
        const unsigned ink = i == page ? on : off;
        for (int y = 0; y < PAGE_DOT; y++)
            for (int x = 0; x < PAGE_DOT; x++)
            {
                if (!page_dot[y][x])
                    continue;
                lcd_set_foreground(mix(gr, ink, page_dot[y][x] * 100 / 255));
                lcd_drawpixel(left + x, y0 + y);
            }
    }
}

/** the themes' page 1: their list's look **/

/* the screen under the status line, a list's row, the dots' row */
struct geom {
    int top, height, row_h, dots_top, dots_h;
};

static const char *no_name(int i, void *d, char *b, size_t n)
{
    (void)i; (void)d; (void)n;
    b[0] = '\0';
    return b;
}

static void geom_get(struct geom *g, const struct viewport *vp)
{
    struct gui_synclist l;
    gui_synclist_init(&l, no_name, NULL, false, 1, NULL);
    g->row_h = l.line_height[SCREEN_MAIN];
    g->top = vp->y;
    g->height = vp->height;
    const int rows = MAX(g->height / g->row_h - 1, 3);
    g->dots_top = g->top + rows * g->row_h;
    g->dots_h = g->top + g->height - g->dots_top;
}

/* Settings' own selection where the theme has one (Modern's pale row, its
   name in the accent): the Control Center's are settings */
static bool sel_settings(void)
{
    return ui_metric(UI_METRIC_SETTINGS_SELECTION);
}

/* the theme's selected row over the rectangle, as line.c draws a list's */
static void selection(int x, int y, int w, int h)
{
    if (sel_settings())
    {
        fill(x, y, w, h, ui_colour(UI_COLOUR_SETTINGS_SELECTOR));
        return;
    }
    struct viewport vp = cv;
    vp.x = place(x, w);
    vp.y = y;
    vp.width = w;
    vp.height = h;
    vp.font = FONT_UI;
    struct screen *display = &screens[SCREEN_MAIN];
    struct viewport *last = display->set_viewport(&vp);
    display->set_background(ui_colour(UI_COLOUR_GROUND));
    struct line_desc ld = LINE_DESC_DEFINIT;
    ld.height = h;
    ld.style = STYLE_GRADIENT;
    ld.line_color = global_settings.lss_color;
    ld.line_end_color = global_settings.lse_color;
    ld.text_color = global_settings.lst_color;
    display->put_line(0, 0, &ld, "");
    display->set_viewport(last);
}

static unsigned sel_text(void)
{
    return sel_settings() ? (unsigned)ui_colour(UI_COLOUR_ACCENT)
                          : (unsigned)global_settings.lst_color;
}

static unsigned name_colour(bool selected)
{
    return selected ? sel_text() : ui_colour(UI_COLOUR_TEXT);
}

static unsigned value_colour(bool selected)
{
    return selected && !sel_settings() ? sel_text() : ui_theme_settings_value();
}

static int value_font(void)
{
    const int f = font_find(ui_font_file(UI_FONT_MENU_VALUE));
    return f < 0 ? FONT_UI : f;
}

/* a list's hairline under a row, where the theme has them, else a faint one */
static unsigned rule_colour(void)
{
    return ui_metric(UI_METRIC_ROW_RULE) ? ui_colour(UI_COLOUR_ROW_RULE)
           : mix(ui_colour(UI_COLOUR_GROUND), ui_colour(UI_COLOUR_TEXT), 14);
}

/* a sign drawn in one colour by its alpha, from the top row's colour to the
   foot's */
static void alpha_sign(const unsigned char *alpha, int w, int h, int x, int y,
                       unsigned top, unsigned foot)
{
    lcd_set_viewport(NULL);
    lcd_set_drawmode(DRMODE_FG);
    x = place(x, w);
    for (int row = 0; row < h; row++)
    {
        lcd_set_foreground(mix(top, foot, h > 1 ? row * 100 / (h - 1) : 0));
        lcd_alpha_bitmap_part(alpha, 0, row, w, x, y + row, w, 1);
    }
    lcd_set_drawmode(DRMODE_SOLID);
}

#ifdef HAVE_BACKLIGHT_BRIGHTNESS
/* a sun as the brightness slider's (brightness_strip.c): Classic's in its
   speakers' greys, another theme's in its grey, the selection's text's on
   the selection */
static void theme_sun(const unsigned char *alpha, int size, int x, int y, bool on_sel)
{
    unsigned top, foot;
    if (on_sel && !sel_settings())
        top = foot = sel_text();
    else if (ui_theme_classic_family())
    {
        const bool dark = ui_theme_dark();
        top = dark ? LCD_RGBPACK(0xf2, 0xf2, 0xf6) : LCD_RGBPACK(0x5a, 0x5d, 0x63);
        foot = dark ? LCD_RGBPACK(0xb8, 0xbc, 0xc4) : LCD_RGBPACK(0x1e, 0x20, 0x24);
    }
    else
        top = foot = ui_colour(UI_COLOUR_GROUP_TEXT);
    alpha_sign(alpha, size, size, x, y, top, foot);
}
#endif

/* a colour's luminance, 0 to 255 */
static int lum_of(unsigned p)
{
    return ((int)RGB_UNPACK_RED(p) * 30 + (int)RGB_UNPACK_GREEN(p) * 59
            + (int)RGB_UNPACK_BLUE(p) * 11) / 100;
}

/* Now Playing's speakers, "v" and "V", where its skin has them */
static const struct bitmap *speaker(int i)
{
    int x, y;
    return skin_volume_image(i ? "V" : "v", &x, &y);
}

/* a speaker at x, y: as Now Playing has it, or on the selection in the
   selection's text, by its alpha where it has one, else by how far each
   pixel is from its ground's, its corner's (white in a light look, black in
   a dark one), the ground and the transparent colour left out */
static void theme_speaker(const struct bitmap *bm, int x, int y, bool on_sel)
{
    x = place(x, bm->width);
    if (!on_sel || sel_settings())
    {
        struct screen *display = &screens[SCREEN_MAIN];
        struct viewport *last = display->set_viewport(NULL);
        display->bmp_part(bm, 0, 0, x, y, bm->width, bm->height);
        display->set_viewport(last);
        return;
    }
    const unsigned ink = sel_text();
    lcd_set_viewport(NULL);
    if (bm->alpha_offset > 0)
    {
        lcd_set_drawmode(DRMODE_FG);
        lcd_set_foreground(ink);
        lcd_alpha_bitmap_part(bm->data + bm->alpha_offset, 0, 0,
                              ALIGN_UP(bm->width, 2), x, y, bm->width, bm->height);
        lcd_set_drawmode(DRMODE_SOLID);
        return;
    }
    const fb_data *src = (const fb_data *)bm->data;
    const unsigned corner = FB_UNPACK_SCALAR_LCD(src[0]);
    const int ground = corner == (unsigned)TRANSPARENT_COLOR ? 255 : lum_of(corner);
    for (int r = 0; r < bm->height; r++)
        for (int c = 0; c < bm->width; c++)
        {
            const unsigned p = FB_UNPACK_SCALAR_LCD(src[r * bm->width + c]);
            if (p == (unsigned)TRANSPARENT_COLOR)
                continue;
            const int pct = abs(lum_of(p) - ground) * 100 / 255;
            if (pct <= 0)
                continue;
            fb_data *d = FBADDR(x + c, y + r);
            *d = FB_SCALARPACK_LCD(mix(FB_UNPACK_SCALAR_LCD(*d), ink, pct));
        }
}

static int colour_dist(unsigned a, unsigned b)
{
    return abs((int)RGB_UNPACK_RED(a) - (int)RGB_UNPACK_RED(b))
           + abs((int)RGB_UNPACK_GREEN(a) - (int)RGB_UNPACK_GREEN(b))
           + abs((int)RGB_UNPACK_BLUE(a) - (int)RGB_UNPACK_BLUE(b));
}

static unsigned px(int x, int y)
{
    return FB_UNPACK_SCALAR_LCD(*FBADDR(x, y));
}

/* the bar's fill just drawn from x on a selected row, where it is of the
   selection's colour (Neo's red on its red): the track drawn whole, and its
   first filled columns in the selection's text, each pixel as much as the
   track's is apart from the ground there */
static void fill_on_selection(int x, int y, int w, int rows, int filled)
{
    if (filled <= 0 || y < 1)
        return;
    const int mid = y + rows / 2;
    if (colour_dist(px(x + filled / 2, mid), px(x + filled / 2, y - 1)) > 48)
        return;
    theme_bar_draw(x, y, w, rows, 0);
    const unsigned ink = sel_text();
    for (int c = x; c < x + filled; c++)
    {
        const unsigned ground = px(c, y - 1);
        const int track = MAX(colour_dist(px(x + w / 2, mid), ground), 1);
        for (int r = y; r < y + rows; r++)
        {
            const int pct = MIN(colour_dist(px(c, r), ground) * 100 / track, 100);
            *FBADDR(c, r) = FB_SCALARPACK_LCD(mix(ground, ink, pct));
        }
    }
}

/* the pixels from x, y, w by h, the other way round: the theme's bar, which
   fills from the left, filled from the right as the rest is mirrored */
static void mirror_rect(int x, int y, int w, int h)
{
    for (int r = y; r < y + h; r++)
        for (int a = x, b = x + w - 1; a < b; a++, b--)
        {
            const fb_data t = *FBADDR(a, r);
            *FBADDR(a, r) = *FBADDR(b, r);
            *FBADDR(b, r) = t;
        }
}

/* a bar's row: its name and value on top, the bar under them between its
   two signs, the theme's bar (theme_bar_draw()) */
static void theme_bar_row(int control, int y, int h, bool selected)
{
    const int w = LCD_WIDTH;
    const int inset = MAX(ui_metric(UI_METRIC_TEXT_INSET), 6) + 2;
    if (selected)
        selection(0, y, w, h);
    else
        fill(0, y, w, h, ui_colour(UI_COLOUR_GROUND));
    char buf[24];
    const char *name, *value;
    int left_w, right_w;
    const struct bitmap *spk[2] = { NULL, NULL };
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    if (control == C_BRIGHTNESS)
    {
        name = str(LANG_BRIGHTNESS);
        value = bright_text(buf, sizeof(buf));
        left_w = BRIGHTNESS_SUN_SMALL;
        right_w = BRIGHTNESS_SUN_LARGE;
    }
    else
#endif
    {
        (void)control;
        name = str(LANG_VOLUME);
        value = volume_text(buf, sizeof(buf));
        spk[0] = speaker(0);
        spk[1] = speaker(1);
        left_w = spk[0] ? spk[0]->width : 0;
        right_w = spk[1] ? spk[1]->width : 0;
    }
    const int nf = FONT_UI, vf = value_font();
    const int text_top = y + (h / 2 - font_h(nf)) / 2 + 3;
    const int value_w = text_w(value, vf);
    text_fit(inset, text_top, name, nf, w - 2 * inset - value_w - 8,
             name_colour(selected));
    text_at(w - inset - value_w, text_top + font_h(nf) - font_h(vf) - 1, value, vf,
            value_colour(selected));
    const int gap = 8;
    const int bx = inset + left_w + gap;
    const int bw = w - 2 * inset - left_w - right_w - 2 * gap;
    const int rows = theme_bar_rows(bw);
    const int mid = y + h / 2 + (h / 2) / 2;
    int filled = volume_fill(bw);
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    if (control == C_BRIGHTNESS)
        filled = bright_fill(bw);
#endif
    lcd_set_viewport(NULL);
    theme_bar_draw(place(bx, bw), mid - rows / 2, bw, rows, filled);
    if (selected && !sel_settings())
        fill_on_selection(place(bx, bw), mid - rows / 2, bw, rows, filled);
    if (lang_is_rtl())
        mirror_rect(place(bx, bw), mid - rows / 2, bw, rows);
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    if (control == C_BRIGHTNESS)
    {
        theme_sun(brightness_sun_small_alpha, BRIGHTNESS_SUN_SMALL, inset,
                  mid - BRIGHTNESS_SUN_SMALL / 2, selected);
        theme_sun(brightness_sun_large_alpha, BRIGHTNESS_SUN_LARGE,
                  w - inset - right_w, mid - BRIGHTNESS_SUN_LARGE / 2, selected);
        return;
    }
#endif
    if (spk[0])
        theme_speaker(spk[0], inset, mid - spk[0]->height / 2, selected);
    if (spk[1])
        theme_speaker(spk[1], w - inset - right_w, mid - spk[1]->height / 2, selected);
}

/* the tiles' names, and every value they can show */
static const int tile_names[] = { LANG_SHUFFLE, LANG_REPEAT };
static const int tile_values[] = { LANG_OFF, LANG_SONGS, LANG_ALBUMS,
                                   LANG_EXCEPT_ALBUMS, LANG_ALL, LANG_REPEAT_ONE };

static bool tile_fits(int font, const int *ids, int n, int room)
{
    for (int i = 0; i < n; i++)
        if (text_w(str(ids[i]), font) > room)
            return false;
    return true;
}

/* the tiles' font for their names, or for their values: the theme's, or
   where one of them doesn't fit a tile in it, any value they can show (the
   iPod photo's tiles, in a long language), the largest of the theme's
   smaller ones that they all fit, its rows' second lines' or its hints', or
   else the smallest. Both tiles alike, and as the values change */
static int tile_font(int font, const int *ids, int n, int room)
{
    if (tile_fits(font, ids, n, room))
        return font;
    const int smaller[] = {
        font_find(ui_font_file(UI_FONT_SUBLINE)),
        font_find(ui_font_file(UI_FONT_HINT)),
    };
    int best = -1, smallest = font;
    for (unsigned i = 0; i < ARRAYLEN(smaller); i++)
    {
        const int f = smaller[i];
        if (f < 0 || font_h(f) >= font_h(font))
            continue;
        if (font_h(f) < font_h(smallest))
            smallest = f;
        if (tile_fits(f, ids, n, room) && (best < 0 || font_h(f) > font_h(best)))
            best = f;
    }
    return best >= 0 ? best : smallest;
}

/* a tile's name, in font, in room: where Shuffle doesn't fit, the
   language's shorter word for it (German's Zufall for Zufallswiedergabe)
   rather than one cut short */
static const char *tile_name(int control, int font, int room)
{
    if (control != C_SHUFFLE)
        return str(LANG_REPEAT);
    const char *name = str(LANG_SHUFFLE), *shorter = str(LANG_SHUFFLE_ITEM);
    const int w = text_w(name, font);
    return w > room && text_w(shorter, font) < w ? shorter : name;
}

/* a tile: its name over its value, each in the middle, cut short with "…"
   if it doesn't fit even so */
static void theme_tile(int control, int x, int y, int w, int h, bool selected)
{
    if (selected)
        selection(x, y, w, h);
    else
        fill(x, y, w, h, ui_colour(UI_COLOUR_GROUND));
    const char *value = control == C_SHUFFLE ? shuffle_text() : repeat_text();
    const int room = LCD_WIDTH / 2 - 4;
    const int nf = tile_font(FONT_UI, tile_names, ARRAYLEN(tile_names), room);
    const int vf = tile_font(value_font(), tile_values, ARRAYLEN(tile_values), room);
    const char *name = tile_name(control, nf, room);
    const int ty = y + (h - font_h(nf) - font_h(vf)) / 2;
    char fitted[MAX_PATH];
    const char *n = line_fit(name, nf, room, fitted, sizeof(fitted));
    if (n)
        text_at(x + (w - text_w(n, nf)) / 2, ty, n, nf, name_colour(selected));
    const char *v = line_fit(value, vf, room, fitted, sizeof(fitted));
    if (v)
        text_at(x + (w - text_w(v, vf)) / 2, ty + font_h(nf), v, vf,
                value_colour(selected));
}

/* the rows' tops, each h high, evenly in the room from top to foot: three,
   or two without the brightness */
static int row_top(int top, int foot, int h, int row)
{
    const int n = BAR_ROWS + 1;
    const int gap = (foot - top - n * h) / (n + 1);
    return n == 3 ? top + row * h : top + gap + row * (h + gap);
}

static void theme_page1(const struct geom *g, int sel)
{
    const int h = (g->dots_top - g->top) / 3;
    fill(0, g->top, LCD_WIDTH, g->height, ui_colour(UI_COLOUR_GROUND));
    for (int r = 0; r < BAR_ROWS; r++)
    {
        const int y = row_top(g->top, g->dots_top, h, r);
        theme_bar_row(r, y, h, sel == r);
        if (sel != r && sel != r + 1)
            fill(0, y + h - 1, LCD_WIDTH, 1, rule_colour());
    }
    const int y = row_top(g->top, g->dots_top, h, BAR_ROWS);
    theme_tile(C_SHUFFLE, 0, y, LCD_WIDTH / 2, h, sel == C_SHUFFLE);
    theme_tile(C_REPEAT, LCD_WIDTH / 2, y, LCD_WIDTH - LCD_WIDTH / 2, h,
               sel == C_REPEAT);
    if (sel != C_SHUFFLE && sel != C_REPEAT)
        fill(LCD_WIDTH / 2, y + 6, 1, h - 12, rule_colour());
    theme_dots(g->dots_top, g->dots_h, 0);
}

#ifdef CC_7G
/** Classic (7G)'s pages, on its About's ground, as stock 2.0.5's screens of
    Settings that have one: white text in Inter Bold 17, About's capsule for
    the bars, the signs white going light grey with a shadow under them, the
    selected control in a dark glass box as stock's Brightness's **/

#define CC7G_TOP        CLASSIC7G_SETTINGS_TOP
/* page 1's controls: their boxes from CC7G_X, CC7G_W wide, CC7G_H high,
   CC7G_GAP apart, between CC7G_TOP + 4 and CC7G_FOOT */
#define CC7G_X          8
#define CC7G_W          (LCD_WIDTH - 2 * CC7G_X)
#define CC7G_H          58
#define CC7G_GAP        4
#define CC7G_FOOT       208
/* in a box: the name from CC7G_NAME_X, the value ending at CC7G_W - it,
   their capitals' foot CC7G_NAME_FOOT down; the bar CC7G_BAR_Y down,
   CC7G_BAR_H high, between the signs, CC7G_SIGN_GAP from each */
#define CC7G_NAME_X     12
#define CC7G_NAME_FOOT  21
#define CC7G_BAR_Y      31
#define CC7G_BAR_H      14
#define CC7G_SIGN_GAP   7
/* a tile's name's capitals' foot, its value's */
#define CC7G_TILE_NAME  23
#define CC7G_TILE_VALUE 46
#define CC7G_BOX_R8     80 /* the box's corners, in eighths */
/* About's dots */
#define CC7G_DOT        6
#define CC7G_DOT_PITCH  13
#define CC7G_DOT_Y      220

#define CC7G_GLOSS_PCT  35

static int font_7g(void)
{
    const int font = font_find(ui_font_file(UI_FONT_HEADER_ARTIST));
    return font >= 0 ? font : FONT_UI;
}

static unsigned rgb(int r, int g, int b)
{
    return LCD_RGBPACK(r, g, b);
}

static unsigned get_px(int x, int y)
{
    return FB_UNPACK_SCALAR_LCD(*FBADDR(x, y));
}

static void put_px(int x, int y, unsigned c)
{
    *FBADDR(x, y) = FB_SCALARPACK_LCD(c);
}

/* under moved a sixteenths of the way to over */
static unsigned blend(unsigned under, unsigned over, int a)
{
    if (a >= 16)
        return over;
    if (a <= 0)
        return under;
    return mix(under, over, a * 100 / 16);
}

/* How much of the pixel at px, py, from a rectangle's top left, is inside
   it: w by h, its corners rounded to r8 eighths of a pixel; in sixteenths,
   by 4x4 points of the pixel (About's) */
static int cover(int px, int py, int w, int h, int r8)
{
    if (px < 0 || py < 0 || px >= w || py >= h)
        return 0;
    const int w8 = 8 * w, h8 = 8 * h;
    r8 = MIN(r8, 4 * MIN(w, h));
    if ((8 * px >= r8 && 8 * (px + 1) <= w8 - r8)
        || (8 * py >= r8 && 8 * (py + 1) <= h8 - r8))
        return 16;
    int n = 0;
    for (int k = 0; k < 16; k++)
    {
        const int sx = 8 * px + 2 * (k & 3) + 1;
        const int sy = 8 * py + 2 * (k >> 2) + 1;
        const int dx = sx - MAX(r8, MIN(sx, w8 - r8));
        const int dy = sy - MAX(r8, MIN(sy, h8 - r8));
        n += dx * dx + dy * dy <= r8 * r8;
    }
    return n;
}

/* the dark glass box, over the ground there: a third of a black, a white
   rim of a pixel round it, and a sheen over its top half */
static void glass_box(int x, int y, int w, int h)
{
    x = place(x, w);
    for (int py = 0; py < h; py++)
        for (int px = 0; px < w; px++)
        {
            const int a = cover(px, py, w, h, CC7G_BOX_R8);
            if (!a)
                continue;
            unsigned c = get_px(x + px, y + py);
            const unsigned under = c;
            c = mix(c, rgb(12, 14, 18), 58);
            if (py < h / 2)
                c = mix(c, LCD_WHITE, 6 * (h / 2 - py) / (h / 2));
            const int inner = cover(px - 1, py - 1, w - 2, h - 2, CC7G_BOX_R8 - 8);
            c = blend(c, mix(under, LCD_WHITE, py < h / 2 ? 34 : 18), a - inner);
            put_px(x + px, y + py, blend(under, c, a));
        }
}

/* About's capsule: the kind's colours in the filled part, light over half
   and darker under, the light's top whiter; the free space's grey after it;
   About's gloss */
struct kind_7g {
    unsigned light[2], dark[2];
};

static const struct kind_7g volume_kind = {
    { LCD_RGBPACK(148, 190, 231), LCD_RGBPACK(140, 178, 222) },
    { LCD_RGBPACK(99, 162, 222), LCD_RGBPACK(90, 142, 206) },
};
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
static const struct kind_7g bright_kind = {
    { LCD_RGBPACK(239, 199, 107), LCD_RGBPACK(231, 186, 90) },
    { LCD_RGBPACK(231, 170, 49), LCD_RGBPACK(206, 158, 41) },
};
#endif

static unsigned kind_row(const struct kind_7g *k, int row, int rows)
{
    const int half = rows / 2;
    if (row < half)
        return mix(mix(k->light[0], LCD_WHITE, 15), k->light[1],
                   half > 1 ? row * 100 / (half - 1) : 0);
    return mix(k->dark[0], mix(k->dark[1], LCD_BLACK, 8),
               rows - half > 1 ? (row - half) * 100 / (rows - half - 1) : 0);
}

static unsigned free_row(int row, int rows)
{
    if (row == rows - 1)
        return rgb(189, 190, 189);
    return mix(rgb(247, 243, 247), rgb(206, 207, 206), row * 100 / MAX(rows - 2, 1));
}

static void capsule(int x, int y, int w, int h, int filled, const struct kind_7g *k)
{
    const int left = place(x, w);
    const bool rtl = lang_is_rtl();
    const int gloss_h = h * 42 / 100 - 2;
    for (int py = 0; py < h; py++)
    {
        const unsigned on = kind_row(k, py, h), off = free_row(py, h);
        for (int px = 0; px < w; px++)
        {
            const int a = cover(px, py, w, h, 4 * h);
            if (!a)
                continue;
            const int along = rtl ? w - 1 - px : px;
            unsigned c = along < filled ? on : off;
            if (py < gloss_h + 2)
                c = blend(c, LCD_WHITE,
                          cover(px - 2, py - 2, w - 4, gloss_h, 2 * h) * CC7G_GLOSS_PCT / 100);
            put_px(left + px, y + py, blend(get_px(left + px, y + py), c, a));
        }
    }
}

/* a sign white going light grey, its shadow a pixel under it a little
   darker than the ground there */
static void sign_7g(const unsigned char *alpha, int w, int h, int x, int y)
{
    lcd_set_viewport(NULL);
    lcd_set_drawmode(DRMODE_FG);
    const int sx = place(x, w);
    for (int row = 0; row < h; row++)
    {
        lcd_set_foreground(mix(get_px(sx + w / 2, y + row + 1), LCD_BLACK, 45));
        lcd_alpha_bitmap_part(alpha, 0, row, w, sx, y + row + 1, w, 1);
    }
    lcd_set_drawmode(DRMODE_SOLID);
    alpha_sign(alpha, w, h, x, y, LCD_WHITE, rgb(196, 201, 208));
}

/* white, its capitals' foot at foot */
static void text_7g(int x, int foot, const char *s, int font)
{
    text_at(x, foot + 1 - (int)font_get(font)->ascent, s, font, LCD_WHITE);
}

static void text_7g_fit(int x, int foot, const char *s, int room)
{
    char fitted[MAX_PATH];
    const char *t = line_fit(s, font_7g(), room, fitted, sizeof(fitted));
    if (t)
        text_7g(x, foot, t, font_7g());
}

static void dots_7g(int page)
{
    const int x0 = (LCD_WIDTH - CC7G_DOT_PITCH - CC7G_DOT) / 2;
    for (int i = 0; i < 2; i++)
    {
        const unsigned c = i == page ? LCD_WHITE : rgb(33, 40, 41);
        const int x = place(x0 + i * CC7G_DOT_PITCH, CC7G_DOT);
        for (int py = 0; py < CC7G_DOT; py++)
            for (int px = 0; px < CC7G_DOT; px++)
            {
                const int a = cover(px, py, CC7G_DOT, CC7G_DOT, 4 * CC7G_DOT);
                if (a)
                    put_px(x + px, CC7G_DOT_Y + py,
                           blend(get_px(x + px, CC7G_DOT_Y + py), c, a));
            }
    }
}

static void bar_7g(void)
{
    lcd_set_viewport(NULL);
    classic7g_settings_bar(str(LANG_CONTROL_CENTER), FONT_UI);
}

/* a bar's box: the name and the value, the bar between its signs */
static void bar_box_7g(int control, int y, bool selected)
{
    if (selected)
        glass_box(CC7G_X, y, CC7G_W, CC7G_H);
    char buf[24];
    const char *name, *value;
    const unsigned char *small, *large;
    int small_w, large_w;
    const struct kind_7g *kind;
    int filled_of_1000;
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    if (control == C_BRIGHTNESS)
    {
        name = str(LANG_BRIGHTNESS);
        value = bright_text(buf, sizeof(buf));
        small = brightness_sun_small_alpha;
        large = brightness_sun_large_alpha;
        small_w = BRIGHTNESS_SUN_SMALL;
        large_w = BRIGHTNESS_SUN_LARGE;
        kind = &bright_kind;
        filled_of_1000 = bright_fill(1000);
    }
    else
#endif
    {
        (void)control;
        name = str(LANG_VOLUME);
        value = volume_text(buf, sizeof(buf));
        small = cc_speaker_small_alpha;
        large = cc_speaker_large_alpha;
        small_w = CC_SPEAKER_SMALL_W;
        large_w = CC_SPEAKER_LARGE_W;
        kind = &volume_kind;
        filled_of_1000 = volume_fill(1000);
    }
    const int font = font_7g();
    const int right = CC7G_X + CC7G_W - CC7G_NAME_X;
    const int value_w = text_w(value, font);
    text_7g_fit(CC7G_X + CC7G_NAME_X, y + CC7G_NAME_FOOT, name,
                right - value_w - 10 - CC7G_X - CC7G_NAME_X);
    text_7g(right - value_w, y + CC7G_NAME_FOOT, value, font);
    const int mid = y + CC7G_BAR_Y + CC7G_BAR_H / 2;
    const int sx = CC7G_X + CC7G_NAME_X - 2;
    const int lx = CC7G_X + CC7G_W - CC7G_NAME_X + 2 - large_w;
    const int bx = sx + small_w + CC7G_SIGN_GAP;
    const int bw = lx - CC7G_SIGN_GAP - bx;
    sign_7g(small, small_w, small_w, sx, mid - small_w / 2);
    sign_7g(large, large_w, large_w, lx, mid - large_w / 2);
    capsule(bx, y + CC7G_BAR_Y, bw, CC7G_BAR_H,
            (filled_of_1000 * bw + 500) / 1000, kind);
}

static void tile_7g(int control, int x, int y, int w, bool selected)
{
    if (selected)
        glass_box(x, y, w, CC7G_H);
    const char *value = control == C_SHUFFLE ? shuffle_text() : repeat_text();
    const unsigned char *sign = control == C_SHUFFLE ? cc_shuffle_alpha : cc_repeat_alpha;
    char fitted[MAX_PATH];
    /* the sign and the name together in the middle, in the one font of the
       page: a name too long its shorter word (tile_name()), or else cut
       short with "…", as a stock iPod's are */
    const int sign_gap = 6;
    const int room = w - 12;
    const int name_room = room - CC_SHUFFLE_W - sign_gap;
    const int nf = font_7g(), vf = nf;
    const char *name = tile_name(control, nf, name_room);
    const char *n = line_fit(name, nf, name_room, fitted, sizeof(fitted));
    const int nw = n ? text_w(n, nf) : 0;
    const int start = x + (w - CC_SHUFFLE_W - sign_gap - nw) / 2;
    sign_7g(sign, CC_SHUFFLE_W, CC_SHUFFLE_H, start,
            y + CC7G_TILE_NAME - 12 - (CC_SHUFFLE_H - 12) / 2);
    if (n)
        text_7g(start + CC_SHUFFLE_W + sign_gap, y + CC7G_TILE_NAME, n, nf);
    const char *v = line_fit(value, vf, room, fitted, sizeof(fitted));
    if (v)
        text_7g(x + (w - text_w(v, vf)) / 2, y + CC7G_TILE_VALUE, v, vf);
}

static int box_top_7g(int row)
{
    const int n = BAR_ROWS + 1;
    const int room = CC7G_FOOT - (CC7G_TOP + 4);
    const int used = n * CC7G_H + (n - 1) * CC7G_GAP;
    return CC7G_TOP + 4 + (room - used) / 2 + row * (CC7G_H + CC7G_GAP);
}

static void page1_7g(int sel)
{
    lcd_set_viewport(NULL);
    bar_7g();
    classic7g_settings_ground(0, CC7G_TOP, LCD_WIDTH, LCD_HEIGHT, CLASSIC7G_GROUND_PLAIN);
    for (int r = 0; r < BAR_ROWS; r++)
        bar_box_7g(r, box_top_7g(r), sel == r);
    const int y = box_top_7g(BAR_ROWS);
    const int half = (CC7G_W - CC7G_GAP) / 2;
    tile_7g(C_SHUFFLE, CC7G_X, y, half, sel == C_SHUFFLE);
    tile_7g(C_REPEAT, CC7G_X + CC7G_W - half, y, half, sel == C_REPEAT);
    dots_7g(0);
}
#endif /* CC_7G */

static bool look_7g(void)
{
#ifdef CC_7G
    return global_settings.ui_theme == UI_THEME_CLASSIC_7G;
#else
    return false;
#endif
}

/** page 1's loop **/

enum {
    CC_CLOSE = -1,  /* Menu */
    CC_PAGE1 = -2,
    CC_PAGE2 = -3,
    CC_ROW_MENU = -4,
    CC_AGAIN = -5,
};

/* the click wheel's buttons held, not its turns */
static int buttons_down(void)
{
    return button_status() & ~(BUTTON_SCROLL_BACK | BUTTON_SCROLL_FWD);
}

/* a system event, which closes it and goes on to the screen under it */
static bool system_event(int button)
{
    return button != BUTTON_REDRAW && (button & (SYS_EVENT | BUTTON_MULTIMEDIA));
}

static void click(int button)
{
    keyclick_click(true, button);
}

static int page1_sel;

static void page1_draw(const struct geom *g)
{
    if (look_7g())
    {
#ifdef CC_7G
        page1_7g(page1_sel);
#endif
    }
    else
        theme_page1(g, page1_sel);
    lcd_set_viewport(NULL);
    lcd_update();
}

static void page1_theme_drawn(unsigned short id, void *data, void *g)
{
    (void)id;
    (void)data;
    page1_draw(g);
}

/* held, the buttons down as it came, their repeats and releases taken
   too: an event, or what's next */
static int page1_run(int *held)
{
    struct viewport vp;
    struct geom g;
    const bool own = look_7g();
    /* the theme's status line with the title, in the themes that draw it */
    sb_set_persistent_title(str(LANG_CONTROL_CENTER), Icon_NOICON, SCREEN_MAIN);
    viewportmanager_theme_enable(SCREEN_MAIN, !own, &vp);
    geom_get(&g, &vp);
    struct shown was;
    shown_now(&was);
    page1_draw(&g);
    /* the page again over the theme drawn whole, which clears the screen
       under its status line, as a list is (list.c) */
    if (!own)
        add_event_ex(GUI_EVENT_NEED_UI_UPDATE, false, page1_theme_drawn, &g);
    int pressed = 0;
    int ret = CC_CLOSE;
    while (true)
    {
        /* the status line's clock and battery, as get_action() has them */
        if (!own)
            send_event(GUI_EVENT_ACTIONUPDATE, NULL);
#ifdef HAVE_WHEEL_ACCELERATION
        /* the volume's steps as Now Playing's, half as far */
        button_wheel_fine(page1_sel == C_VOLUME);
#endif
        const int button = button_get_w_tmo(HZ / 2);
        struct shown now;
        shown_now(&now);
        if (memcmp(&now, &was, sizeof(now)))
        {
            was = now;
            page1_draw(&g);
        }
        if (button == BUTTON_NONE)
            continue;
        if (button == BUTTON_REDRAW)
        {
            page1_draw(&g);
            continue;
        }
        if (system_event(button))
        {
            ret = button;
            break;
        }
        const int keys = button & ~(BUTTON_REL | BUTTON_REPEAT);
        if (keys & (BUTTON_SCROLL_BACK | BUTTON_SCROLL_FWD))
        {
            const unsigned int data = button_get_data();
            int steps = wheel_event_steps(data);
            /* the volume's as Now Playing takes them, six at most; the
               others a value a step */
            if (page1_sel == C_VOLUME)
                steps = MIN(steps, 6);
            if (step(page1_sel, keys & BUTTON_SCROLL_FWD ? steps : -steps))
            {
                click(button);
                shown_now(&was);
                page1_draw(&g);
            }
            continue;
        }
#if defined(BUTTON_RC_VOL_UP) && defined(BUTTON_RC_VOL_DOWN)
        if ((keys == BUTTON_RC_VOL_UP || keys == BUTTON_RC_VOL_DOWN)
            && !(button & BUTTON_REL))
        {
            step(C_VOLUME, keys == BUTTON_RC_VOL_UP ? 2 : -2);
            shown_now(&was);
            page1_draw(&g);
            continue;
        }
#endif
        if (button & BUTTON_REPEAT)
        {
            /* Menu held, as a list's: out */
            if (keys == BUTTON_MENU && !(*held & BUTTON_MENU))
                break;
            continue;
        }
        if (!(button & BUTTON_REL))
        {
            pressed |= keys;
            continue;
        }
        /* a release: of a press of its own; one held as it came lets go */
        if (*held & keys)
        {
            *held &= ~keys;
            continue;
        }
        if (!(pressed & keys))
            continue;
        pressed &= ~keys;
        click(keys);
        if (keys == BUTTON_SELECT)
        {
            page1_sel = (page1_sel + 1) % C_COUNT;
            page1_draw(&g);
        }
        else if (keys == BUTTON_MENU)
            break;
        else if (keys == (lang_is_rtl() ? BUTTON_LEFT : BUTTON_RIGHT))
        {
            ret = CC_PAGE2;
            break;
        }
        else if (keys == BUTTON_PLAY)
        {
            if (audio_status() & AUDIO_STATUS_PAUSE)
                audio_resume();
            else if (audio_status() & AUDIO_STATUS_PLAY)
                audio_pause();
        }
    }
    if (!own)
        remove_event_ex(GUI_EVENT_NEED_UI_UPDATE, page1_theme_drawn, &g);
    viewportmanager_theme_undo(SCREEN_MAIN, false);
    return ret;
}

/** page 2 **/

static int p2_exit;
static int p2_event;
static int p2_row;          /* the row whose menu held Select asked for */
static int p2_moving = -1;  /* the row being moved, its index in rows[] */
static int p2_moved_from;   /* where it was, in */
static const struct menu_item_ex *p2_was[CC_ROWS]; /* the order before it */
static struct geom p2_geom;
static struct viewport p2_vp[NB_SCREENS];
/* page 2's do_menu() list, its folders' too, while it's open */
static struct gui_synclist *p2_list;
#ifdef CC_7G
static fb_data *p2_ground; /* Classic (7G)'s, the list's backdrop */
static char p2_title[64];  /* the list's, in the bar */
static int p2_bar = -1;    /* the bar's play, pause and battery drawn */
#endif

static int p2_callback(int action, const struct menu_item_ex *this_item,
                       struct gui_synclist *list);
static struct menu_callback_with_desc p2_desc = { p2_callback, NULL, Icon_NOICON };
static struct menu_item_ex p2_menu = {
    MT_MENU | MENU_HAS_DESC, { .submenus = rows }, { .callback_and_desc = &p2_desc }
};

bool control_center_menu(const struct menu_item_ex *menu)
{
    return menu == &p2_menu;
}

bool control_center_shows(void)
{
    return showing;
}

static bool p2_light(void)
{
#ifdef CC_7G
    return p2_ground != NULL;
#else
    return false;
#endif
}

int control_center_list_band(const struct gui_synclist *list)
{
    return showing && list == p2_list && list->data == &p2_menu ? p2_geom.dots_h : 0;
}

void control_center_draw_band(const struct viewport *band)
{
    struct viewport *last = lcd_set_viewport(NULL);
#ifdef CC_7G
    if (p2_ground)
    {
        for (int y = band->y; y < band->y + band->height && y < LCD_HEIGHT; y++)
            memcpy(FBADDR(0, y), p2_ground + y * LCD_WIDTH, LCD_WIDTH * sizeof(fb_data));
        dots_7g(1);
        lcd_set_viewport(last);
        return;
    }
#endif
    theme_dots(band->y, band->height, 1);
    lcd_set_viewport(last);
}

bool control_center_list_light(const struct gui_synclist *list, unsigned *value)
{
    if (!showing || list != p2_list || !p2_light())
        return false;
    *value = LCD_RGBPACK(0xdd, 0xe6, 0xf0);
    return true;
}

#ifdef CC_7G
static int p2_white(int selected_item, void *data)
{
    (void)selected_item; (void)data;
    return LCD_WHITE;
}

/* the bar with the list's title, for it or for a change of its play, pause
   or battery */
static void p2_bar_draw(bool anew)
{
    const int state = classic5g_title_bar_state();
    if (!anew && state == p2_bar)
        return;
    p2_bar = state;
    struct viewport *last = lcd_set_viewport(NULL);
    classic7g_settings_bar(p2_title, FONT_UI);
    lcd_update_rect(0, 0, LCD_WIDTH, CC7G_TOP);
    lcd_set_viewport(last);
}

#endif /* CC_7G */

/* Before each draw of page 2's list, or of a folder's in it, as each time
   it's set up anew (init_menu_lists()), the theme's look for it given back:
   in Classic (7G) on the ground, the backdrop again, which a screen of the
   theme's took off, its rows in white, its title in the bar */
void control_center_before_draw(struct gui_synclist *list)
{
#ifdef CC_7G
    if (!showing || list != p2_list || !p2_ground)
        return;
    lcd_set_backdrop(p2_ground);
    list->callback_get_item_color = p2_white;
    const bool titled = list->title != NULL;
    if (titled)
    {
        strlcpy(p2_title, P2STR((const unsigned char *)list->title), sizeof(p2_title));
        list->title = NULL;
    }
    p2_bar_draw(titled);
#else
    (void)list;
#endif
}

/* the visible rows' positions in rows[]: those whose callback doesn't hide
   them, as init_menu_lists() asks (Cover Colours in a theme without it) */
static bool row_shown(const struct menu_item_ex *item)
{
    menu_callback_type cb = (item->flags & (MENU_HAS_DESC | MENU_DYNAMIC_DESC))
                            ? item->callback_and_desc->menu_callback
                            : item->menu_callback;
    return !cb || cb(ACTION_REQUEST_MENUITEM, item, NULL) != ACTION_EXIT_MENUITEM;
}

/* the shown row after (dir 1) or before (-1) the one at index in rows[],
   -1 for none */
static int shown_next(int index, int dir)
{
    for (int i = index + dir; i >= 0 && i < row_count; i += dir)
        if (row_shown(rows[i]))
            return i;
    return -1;
}

static int p2_callback(int action, const struct menu_item_ex *this_item,
                       struct gui_synclist *list)
{
    (void)this_item;
    if (!list)
        return action;
    if (action == ACTION_ENTER_MENUITEM)
    {
        p2_list = list;
        gui_synclist_set_empty_text(list, (const unsigned char *)
                                    str(LANG_CONTROL_CENTER_EMPTY));
        return action;
    }
#ifdef CC_7G
    if (p2_light())
        p2_bar_draw(false);
#endif
    const int sel = list->nb_items ? menu_selected_row(list) : -1;
    if (p2_moving >= 0)
    {
        const int m = p2_moving;
        int to = -1;
        switch (action)
        {
            case ACTION_STD_NEXT: case ACTION_STD_NEXTREPEAT:
                to = shown_next(m, 1);
                break;
            case ACTION_STD_PREV: case ACTION_STD_PREVREPEAT:
                to = shown_next(m, -1);
                break;
            /* not ACTION_REDRAW: do_menu() would then do the button too,
               the selection a row on, or the row opened */
            case ACTION_STD_OK:
                p2_moving = -1;
                rows_changed();
                return ACTION_NONE;
            case ACTION_STD_CANCEL:
                /* back where it was */
                memcpy(rows, p2_was, sizeof(rows));
                p2_moving = -1;
                p2_exit = CC_AGAIN;
                p2_row = p2_moved_from;
                return ACTION_STD_CANCEL;
            default:
                if (system_event(action))
                {
                    p2_moving = -1;
                    rows_changed();
                    break;
                }
                return action;
        }
        if (p2_moving < 0)
            goto events;
        if (to >= 0)
        {
            const struct menu_item_ex *t = rows[m];
            rows[m] = rows[to];
            rows[to] = t;
            p2_moving = to;
            const int pos = gui_synclist_get_sel_pos(list)
                            + (to > m ? 1 : -1);
            gui_synclist_select_item(list, pos);
            gui_synclist_draw(list);
        }
        return ACTION_NONE;
    }
events:
    if (action != ACTION_REDRAW && system_event(action))
    {
        p2_event = action;
        p2_exit = CC_CLOSE;
        return ACTION_STD_CANCEL;
    }
    switch (action)
    {
        case ACTION_LIST_SKIPPREV:
        case ACTION_LIST_SKIPNEXT:
            if (action == (lang_is_rtl() ? ACTION_LIST_SKIPNEXT : ACTION_LIST_SKIPPREV))
            {
                p2_exit = CC_PAGE1;
                return ACTION_STD_CANCEL;
            }
            return ACTION_NONE;
        case ACTION_STD_OK:
            return sel >= 0 ? action : ACTION_NONE;
        case ACTION_STD_CONTEXT:
            if (sel < 0)
                return ACTION_NONE;
            p2_exit = CC_ROW_MENU;
            p2_row = sel;
            return ACTION_STD_CANCEL;
        /* Play held, which goes to Now Playing from a menu: not from here */
        case ACTION_TREE_STOP:
        case ACTION_TREE_WPS:
            return ACTION_NONE;
        case ACTION_STD_CANCEL:
            if (!p2_exit)
                p2_exit = CC_CLOSE;
            break;
    }
    return action;
}

/* a row's name, as Settings shows it, for its menu's title */
static const char *row_name(const struct menu_item_ex *item, char *buf, size_t size)
{
    const int type = item->flags & MENU_TYPE_MASK;
    buf[0] = '\0';
    if ((item->flags & MENU_DYNAMIC_DESC) && type != MT_SETTING_W_TEXT)
    {
        const char *n = item->menu_get_name_and_icon->list_get_name(-1,
            item->menu_get_name_and_icon->list_get_name_data, buf, size);
        if (n && n != buf)
            snprintf(buf, size, "%s", P2STR((const unsigned char *)n));
    }
    else if (type == MT_SETTING || type == MT_SETTING_W_TEXT)
    {
        if (type == MT_SETTING_W_TEXT)
            snprintf(buf, size, "%s", P2STR(item->callback_and_desc->desc));
        else
        {
            const struct settings_list *s = find_setting(item->variable);
            if (s && s->lang_id >= 0)
                snprintf(buf, size, "%s", str(s->lang_id));
        }
    }
    else if (item->flags & MENU_HAS_DESC)
        snprintf(buf, size, "%s", P2STR(item->callback_and_desc->desc));
    char *tab = strchr(buf, '\t');
    if (tab)
        *tab = '\0';
    return buf;
}

/* a menu of strings under a row's name, as a held Select's: what's chosen,
   or GO_TO_PREVIOUS */
static int strings_menu(const struct menu_item_ex *row, const char **strings, int n)
{
    static char name[64];
    row_name(row, name, sizeof(name));
    static struct menu_callback_with_desc desc;
    desc.menu_callback = onplay_cancel_callback;
    desc.desc = (unsigned char *)name;
    desc.icon_id = Icon_NOICON;
    static struct menu_item_ex m;
    m.flags = MT_RETURN_ID | MENU_HAS_DESC | MENU_ITEM_COUNT(n);
    m.strings = strings;
    m.callback_and_desc = &desc;
    return do_menu(&m, NULL, NULL, false);
}

/* page 2's list, under the title, the dots under it */
static int page2_run(int *selected)
{
    /* the keys that came here let go first: the list acts on releases */
    while (buttons_down())
    {
        const int button = button_get_w_tmo(HZ / 10);
        if (system_event(button))
            return button;
    }
    struct viewport vp;
    viewportmanager_theme_enable(SCREEN_MAIN, !look_7g(), &vp);
    geom_get(&p2_geom, &vp);
    viewportmanager_theme_undo(SCREEN_MAIN, false);
    FOR_NB_SCREENS(i)
        p2_vp[i] = vp;
    bool hide = false;
#ifdef CC_7G
    if (p2_light())
    {
        /* the whole screen under the bar, the dots' band as About's */
        viewport_set_fullscreen(&p2_vp[SCREEN_MAIN], SCREEN_MAIN);
        p2_vp[SCREEN_MAIN].y = CC7G_TOP;
        p2_vp[SCREEN_MAIN].height = LCD_HEIGHT - CC7G_TOP;
        p2_vp[SCREEN_MAIN].fg_pattern = LCD_WHITE;
        p2_vp[SCREEN_MAIN].bg_pattern = LCD_BLACK;
        /* whole rows over a band of the dots' rows and as much under them
           at least */
        const int room = LCD_HEIGHT - CC7G_TOP;
        const int rows_fit = (room - 2 * (LCD_HEIGHT - CC7G_DOT_Y)
                              + CC7G_DOT) / p2_geom.row_h;
        p2_geom.dots_h = room - rows_fit * p2_geom.row_h;
        hide = true;
    }
#endif
    p2_desc.desc = ID2P(LANG_CONTROL_CENTER);
    p2_menu.flags = MT_MENU | MENU_HAS_DESC | MENU_ITEM_COUNT(row_count);
    p2_exit = 0;
    p2_event = 0;
    const int r = do_menu(&p2_menu, selected, hide ? p2_vp : NULL, hide);
    /* the list gone: another made where it was isn't it */
    if (p2_list)
        gui_synclist_set_empty_text(p2_list, NULL);
    p2_list = NULL;
    if (r == MENU_ATTACHED_USB)
        return SYS_USB_CONNECTED;
    if (p2_event)
        return p2_event;
    if (r == GO_TO_PREVIOUS_MUSIC || r == GO_TO_WPS)
        return ACTION_TREE_WPS;
    return p2_exit ? p2_exit : CC_CLOSE;
}

/* held Select's on a row of page 2: Remove, Move, Cancel, as Up Next's */
static int row_menu(int index)
{
    static const char *strings[3];
    strings[0] = (const char *)ID2P(LANG_REMOVE);
    strings[1] = (const char *)ID2P(LANG_MOVE);
    strings[2] = (const char *)ID2P(LANG_CANCEL_0);
    const int r = strings_menu(rows[index], strings, 3);
    if (r == MENU_ATTACHED_USB)
        return SYS_USB_CONNECTED;
    if (r == 0)
    {
        for (int i = index; i + 1 < row_count; i++)
            rows[i] = rows[i + 1];
        row_count--;
        rows_changed();
    }
    else if (r == 1)
    {
        memcpy(p2_was, rows, sizeof(rows));
        p2_moving = p2_moved_from = index;
    }
    return 0;
}

/** Settings' held Select **/

bool control_center_settings_context(const struct menu_item_ex *item)
{
    if (!item || showing || !row_addable(item))
        return false;
    const int at = row_index(item);
    /* page 2 full: said, as Smart Mixes says it is */
    if (at < 0 && row_count >= CC_ROWS)
    {
        splashf(HZ * 2, "%s", str(LANG_CONTROL_CENTER_FULL));
        return true;
    }
    static const char *strings[2];
    /* ID2P() doesn't bracket its argument */
    const int id = at >= 0 ? LANG_REMOVE_FROM_CONTROL_CENTER
                           : LANG_ADD_TO_CONTROL_CENTER;
    strings[0] = (const char *)ID2P(id);
    strings[1] = (const char *)ID2P(LANG_CANCEL_0);
    if (strings_menu(item, strings, 2) != 0)
        return true;
    if (at >= 0)
    {
        for (int i = at; i + 1 < row_count; i++)
            rows[i] = rows[i + 1];
        row_count--;
    }
    else
        rows[row_count++] = item;
    rows_changed();
    return true;
}

/** the whole **/

/* a setting changed on page 2 over a browser's list: loaded again as it
   closes (tree.c) */
static bool list_stale;

bool control_center_settings_changed(void)
{
    const bool was = list_stale;
    list_stale = false;
    return was;
}

int control_center_run(int held, int context)
{
    fb_data *spare;
    fb_data *keep = transition_lend(&spare);
    if (!keep)
        return ACTION_NONE;
    showing = true;
    viewport_set_fullscreen(&cv, SCREEN_MAIN);
    /* place() mirrors in a language written from the right: the viewport
       doesn't again */
    cv.flags &= ~VP_FLAG_ALIGNMENT_MASK;
    /* a list's rule for its clicks, set for the list's own wheel, isn't
       the Control Center's */
    keyclick_set_callback(NULL, NULL);
    if (held)
        click(held);
    /* the pane's cover, a frame on its way to the display from the COP */
    menu_cover_wait();
    struct viewport *last_vp = lcd_set_viewport(NULL);
    memcpy(keep, FBADDR(0, 0), LCD_WIDTH * LCD_HEIGHT * sizeof(fb_data));
    /* the whole screen's viewport as the screen under it left it, which the
       drawing here changes (classic7g_settings_bar()'s font): a plugin draws
       on in it, as Cover Flow its caption */
    const int vp_font = lcd_getfont(), vp_mode = lcd_get_drawmode();
    const unsigned vp_fg = lcd_get_foreground(), vp_bg = lcd_get_background();
    fb_data *const backdrop = lcd_get_backdrop();
    const unsigned int theme = night_mode_theme_serial();
    const unsigned int sessions = usb_session_count();
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    const int brightness = global_settings.brightness;
#endif
    /* the title and its icon as they were */
    static char title[80];
    const char *const title_now = sb_get_title(SCREEN_MAIN);
    const bool title_persistent = sb_get_persistent_title(SCREEN_MAIN) != NULL;
    const int icon = sb_get_icon(SCREEN_MAIN) - 2;
    if (title_persistent)
        strlcpy(title, title_now, sizeof(title));
    /* a theme changed in it as on the screen under it, where that can: else
       once that screen, or another that can, shows. Its colours change at
       once anywhere (night_mode_colours_changed()) */
    const bool theme_waits = plugin_is_running()
                             || !night_mode_theme_can_change(context);
    night_mode_hold_theme(theme_waits);
    sb_skin_keep_info_vp();
    /* the screen under it on its own: its scrolling lines and the pane's
       cover stopped, as for a plugin's screen; its list, which the theme
       drawn whole would draw again, title and all, left alone */
    viewportmanager_theme_enable(SCREEN_MAIN, false, NULL);
    gui_synclist_skin_redraw_off();
    const bool was_wide = menu_wide();
    menu_set_wide_later(true);
    menu_state_save();

    int ret = ACTION_REDRAW;
    int page = 1, sel2 = 0;
    bool p2_changed = false;
    page1_sel = C_VOLUME;
    p2_moving = -1;
    while (true)
    {
        if (page == 1)
        {
            const int r = page1_run(&held);
            if (r == CC_PAGE2)
            {
                page = 2;
                continue;
            }
            if (r != CC_CLOSE)
                ret = r;
            break;
        }
#ifdef CC_7G
        p2_ground = NULL;
        if (look_7g() && spare)
        {
            /* the ground drawn on the frame, taken as the list's backdrop */
            lcd_set_viewport(NULL);
            classic7g_settings_ground(0, 0, LCD_WIDTH, LCD_HEIGHT, CLASSIC7G_GROUND_PLAIN);
            memcpy(spare, FBADDR(0, 0), LCD_WIDTH * LCD_HEIGHT * sizeof(fb_data));
            p2_ground = spare;
        }
#endif
        const uint32_t crc = settings_crc();
        const int r = page2_run(&sel2);
        p2_changed |= settings_crc() != crc;
#ifdef CC_7G
        p2_ground = NULL;
        lcd_set_backdrop(NULL);
#endif
        if (r == CC_PAGE1)
        {
            page = 1;
            continue;
        }
        if (r == CC_ROW_MENU)
        {
            const int m = row_menu(p2_row);
            if (m)
            {
                ret = m;
                break;
            }
            sel2 = MAX(MIN(p2_row, row_count - 1), 0);
            continue;
        }
        if (r == CC_AGAIN)
        {
            sel2 = p2_row;
            continue;
        }
        if (r != CC_CLOSE)
            ret = r;
        break;
    }
    p2_moving = -1;

    menu_state_restore();
    if (!was_wide)
        menu_set_wide_later(false);
    /* the theme or its colours changed meanwhile: the screen under it drawn
       anew in them where it draws itself again (night_mode_theme_can_change()),
       else given back as it was, and the theme's part of it drawn again */
    const bool changed = night_mode_theme_serial() != theme;
    const bool as_it_was = !changed || theme_waits;
    /* the lists' viewport beside the pane, Music's or the main menu's, which
       the theme drawn in the whole width meanwhile chose otherwise: else the
       list under it, drawn next, took the whole width, and the pane drawn
       over its end then, without its title */
    if (as_it_was)
        sb_skin_restore_info_vp();
    viewportmanager_theme_undo(SCREEN_MAIN, false);
    /* the screen under it as it was, or else drawn in the new theme by its
       own redraw */
    lcd_set_viewport(NULL);
    if (as_it_was)
    {
        memcpy(FBADDR(0, 0), keep, LCD_WIDTH * LCD_HEIGHT * sizeof(fb_data));
        lcd_set_backdrop(backdrop);
    }
    if (changed && viewportmanager_theme_enabled(SCREEN_MAIN))
    {
        /* given back in colours changed meanwhile: round its lists in them
           (toggle_theme()), as a change of them elsewhere does
           (ui_theme_set_colour()), and its list drawn again whole */
        if (as_it_was)
            viewportmanager_theme_changed(THEME_STATUSBAR);
        /* the lists' viewport as the theme chooses it now, before the screen
           under it draws itself in it, and the theme's own parts that the
           screen doesn't draw again (the rule under the bar over a list in
           the whole width): the theme drawn so at once (as photos.rock
           does), twice. The first drawing's change of the viewport turns the
           theme off and on inside it (sb_skin_get_info_vp()), which stops the
           pane's slideshow it has just placed; the second places it again,
           for good */
        menu_set_wide(was_wide);
        menu_set_wide(was_wide);
    }
    lcd_set_viewport(NULL);
    if (as_it_was)
    {
        lcd_setfont(vp_font);
        lcd_set_drawmode(vp_mode);
        lcd_set_foreground(vp_fg);
        lcd_set_background(vp_bg);
    }
    lcd_update();
    if (title_persistent)
        sb_set_persistent_title(title, icon, SCREEN_MAIN);
    else
        sb_set_title_text(title_now, icon, SCREEN_MAIN);
    lcd_set_viewport(last_vp);
    transition_give_back();
    night_mode_hold_theme(false);
    showing = false;
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    /* as the Brightness slider saves it */
    if (global_settings.brightness != brightness)
        settings_save();
#endif
    /* the list under it, as Covers in Lists changes its rows; kept until
       tree.c takes it */
    const int activity = get_current_activity();
    list_stale |= p2_changed && (activity == ACTIVITY_DATABASEBROWSER
                                 || activity == ACTIVITY_FILEBROWSER
                                 || activity == ACTIVITY_PLAYLISTBROWSER);

    /* a USB connection's screen on page 2 (a row's own, or its list's): the
       screen under it leaves as after one of its own */
    if (usb_session_count() != sessions)
    {
        usb_session_handled_inside();
        ret = SYS_USB_CONNECTED;
    }
    /* the buttons still down let go before anything else is read: their
       repeats and releases go nowhere */
    while (!system_event(ret) && (buttons_down() || !button_queue_empty()))
    {
        const int button = buttons_down() ? button_get_w_tmo(HZ / 10)
                                          : button_get(false);
        if (system_event(button))
            ret = button;
    }
    return ret;
}

#endif /* HAVE_CONTROL_CENTER */
