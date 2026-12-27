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
#include "video_osd.h"
#include "font.h"
#include "lang.h"
#include "menu.h"
#include "ui_theme.h"
#include "viewport.h"

/* The bar over a video's foot. Its colours, its font and the kind of its
   progress bar are the theme's, as in Now Playing, light or dark and with the
   user's accent: they are taken from the roles every theme sets
   (gui/ui_theme.h), so one added later has a bar of its colours too. It is
   drawn into rows of its own, once a second at most while a video plays, and
   they are laid over each picture. */

#define PAD         9       /* from the screen's edges */
#define GAP         8       /* between the parts */
#define ICON_W      9
#define ICON_H      11
#define MIDDLE      ((VIDEO_OSD_ROWS + 1) / 2)      /* under the top line */

enum bar_kind
{
    BAR_ROUND,          /* flat, with round ends */
    BAR_KNOB,           /* and a knob: Modern */
    BAR_GLASS,          /* framed, with a glossy fill: both Classics */
    BAR_GLASS_ROUND,    /* with round ends: Glossy Slate */
    BAR_DIAL,           /* a radio's, with a needle: Dieter */
    BAR_THIN,           /* a line: Zune, SNAZZY */
    BAR_DIAMOND,        /* framed, a diamond where it is: Snow Leopard */
    BAR_DOTS,           /* Nothing */
};

struct look
{
    enum bar_kind kind;
    fb_data ground_top, ground_foot, edge;      /* the rows', their top line */
    fb_data text, quiet, line;                  /* line: a frame, a tick */
    fb_data track_top, track_foot;
    fb_data fill_top, fill_foot;                /* what was played */
};

static fb_data rows[VIDEO_OSD_ROWS * LCD_WIDTH] CACHEALIGN_ATTR;
static char video_name[MAX_PATH];
static int bar_font = -1;
static bool with_volume, loading, was_wide;

/* what the rows show */
static struct
{
    bool drawn, paused, volume, knob;
    int theme, dark, percent, fill;
    uint32_t seconds, length;
} shown;

/* ---- the theme ---- */

/* n 16ths of b in a */
static fb_data mix(fb_data a, fb_data b, int n)
{
    const int r = FB_UNPACK_RED(a), g = FB_UNPACK_GREEN(a),
              l = FB_UNPACK_BLUE(a);
    return FB_RGBPACK(r + (FB_UNPACK_RED(b) - r) * n / 16,
                      g + (FB_UNPACK_GREEN(b) - g) * n / 16,
                      l + (FB_UNPACK_BLUE(b) - l) * n / 16);
}

static fb_data colour(enum ui_colour role)
{
    return FB_SCALARPACK(rb->ui_colour(role));
}

static enum bar_kind theme_bar(void)
{
    switch (rb->global_settings->ui_theme)
    {
        case UI_THEME_CLASSIC:
#ifdef UI_THEME_HAS_CLASSIC_5G
        case UI_THEME_CLASSIC_5G:
#endif
            return BAR_GLASS;
        case UI_THEME_MODERN:
            return BAR_KNOB;
        case UI_THEME_DIETER:
            return BAR_DIAL;
#ifdef UI_THEME_HAS_ZUNE
        case UI_THEME_ZUNE:
            return BAR_THIN;
#endif
#ifdef UI_THEME_HAS_SNOW_LEOPARD
        case UI_THEME_SNOW_LEOPARD:
            return BAR_DIAMOND;
#endif
#ifdef UI_THEME_HAS_NOTHING
        case UI_THEME_NOTHING:
            return BAR_DOTS;
#endif
#ifdef UI_THEME_HAS_SLATE
        case UI_THEME_SLATE:
            return BAR_GLASS_ROUND;
#endif
#ifdef UI_THEME_HAS_SNAZZY
        case UI_THEME_SNAZZY:
            return BAR_THIN;
#endif
        default:
            return BAR_ROUND;
    }
}

static void theme_look(struct look *look)
{
    const fb_data ground = colour(UI_COLOUR_GROUND);
    const fb_data text = colour(UI_COLOUR_TEXT);
    const bool dark = FB_UNPACK_GREEN(ground) < 128;

    look->kind = theme_bar();
    look->text = text;
    look->quiet = mix(ground, text, 11);
    look->line = mix(ground, text, 6);
    look->edge = mix(ground, text, 4);
    look->ground_top = look->ground_foot = ground;
    look->track_top = look->track_foot = mix(ground, text, 3);
    look->fill_top = look->fill_foot = colour(UI_COLOUR_ACCENT);
    switch (look->kind)
    {
        case BAR_GLASS:
        case BAR_GLASS_ROUND:
        case BAR_DIAMOND:
            /* a title bar's ground, lit from above, and the selection's
               gloss */
            look->ground_top = mix(ground, text, dark ? 3 : 0);
            look->ground_foot = mix(ground, text, dark ? 0 : 3);
            look->track_top = mix(ground, text, dark ? 0 : 4);
            look->track_foot = mix(ground, text, dark ? 3 : 0);
            look->fill_top = colour(UI_COLOUR_SELECTOR_START);
            look->fill_foot = colour(UI_COLOUR_SELECTOR_END);
            if (look->kind == BAR_DIAMOND)
                look->fill_top = look->fill_foot = look->quiet;
            break;
        case BAR_DIAL:
            look->track_top = mix(ground, text, dark ? 0 : 2);
            look->track_foot = mix(ground, text, 1);
            look->fill_top = look->fill_foot = colour(UI_COLOUR_SIGNAL);
            break;
        default:
            break;
    }
}

static const char *theme_font(void)
{
#ifdef UI_THEME_HAS_NOTHING
    if (rb->global_settings->ui_theme == UI_THEME_NOTHING)
        return rb->ui_font_file(UI_FONT_LIST);  /* its dots */
#endif
    return rb->ui_font_file(UI_FONT_HEADER_COUNTS);
}

/* ---- shapes, smooth at their edges ---- */

enum shape
{
    SHAPE_BOX,
    SHAPE_ROUND,        /* with half circles for ends; a circle if square */
    SHAPE_DIAMOND,
    SHAPE_PLAY,
    SHAPE_PAUSE,
    SHAPE_SPEAKER,
    SHAPE_WAVE,         /* of its sound, to the right */
};

/* whether a point is in it; all in 8ths of a pixel */
static bool shape_has(enum shape shape, int x, int y, int w, int h)
{
    const int half = h / 2, dy = y > half ? y - half : half - y;

    switch (shape)
    {
        case SHAPE_ROUND:
        {
            const int dx = x < half ? half - x :
                           x > w - half ? x - (w - half) : 0;
            return dx * dx + dy * dy <= half * half;
        }
        case SHAPE_DIAMOND:
            return (x > w / 2 ? x - w / 2 : w / 2 - x) * h + dy * w
                   <= w * half;
        case SHAPE_PLAY:
            return dy * w <= (w - x) * half;
        case SHAPE_PAUSE:
            return x < w * 3 / 8 || x >= w - w * 3 / 8;
        case SHAPE_SPEAKER:
            if (x < w * 3 / 8)
                return dy <= h / 5;
            return dy <= h / 5 + (x - w * 3 / 8) * (half - h / 5)
                                 / (w - w * 3 / 8);
        case SHAPE_WAVE:
        {
            const int far = x * x + dy * dy;
            return dy <= x && far <= w * w && far >= (w - 11) * (w - 11);
        }
        default:
            return true;
    }
}

/* Draws a shape, its colour from top to foot, as far as its first cut
   columns. */
static void draw_shape(enum shape shape, int x, int y, int w, int h, int cut,
                       fb_data top, fb_data foot)
{
    for (int r = MAX(0, -y); r < h && y + r < VIDEO_OSD_ROWS; r++)
    {
        const fb_data ink = h > 1 ? mix(top, foot, r * 16 / (h - 1)) : top;
        fb_data *to = rows + (y + r) * LCD_WIDTH + x;

        for (int c = MAX(0, -x); c < MIN(w, cut) && x + c < LCD_WIDTH; c++)
        {
            int in = 16;
            /* between a long bar's ends all of it is in */
            if (shape != SHAPE_BOX
                && !(shape == SHAPE_ROUND && c > h / 2 && c < w - h / 2 - 1))
            {
                in = 0;
                for (int i = 0; i < 16; i++)
                    in += shape_has(shape, c * 8 + (i & 3) * 2 + 1,
                                    r * 8 + (i >> 2) * 2 + 1, w * 8, h * 8);
            }
            if (in == 16)
                to[c] = ink;
            else if (in)
                to[c] = mix(to[c], ink, in);
        }
    }
}

static void draw_box(int x, int y, int w, int h, fb_data ink)
{
    draw_shape(SHAPE_BOX, x, y, w, h, w, ink, ink);
}

/* The bar, its first fill columns played; knob: with one there, of the kinds
   that have no mark of their own. */
static void draw_bar(const struct look *look, int x, int w, int fill, bool knob)
{
    enum shape shape = SHAPE_ROUND;
    int h = 6, y;

    switch (look->kind)
    {
        case BAR_GLASS:
            shape = SHAPE_BOX;
            /* fall through */
        case BAR_GLASS_ROUND:
            h = shape == SHAPE_BOX ? 12 : 10;
            y = MIDDLE - h / 2;
            draw_shape(shape, x, y, w, h, w, look->line, look->line);
            draw_shape(shape, x + 1, y + 1, w - 2, h - 2, w - 2,
                       look->track_top, look->track_foot);
            draw_shape(shape, x + 1, y + 1, w - 2, h - 2, fill - 1,
                       look->fill_top, look->fill_foot);
            if (knob)
                draw_shape(SHAPE_DIAMOND, x + MIN(fill, w - 1) - 8, MIDDLE - 8,
                           17, 17, 17, look->text, look->text);
            return;
        case BAR_DIAL:
            h = 18;
            y = MIDDLE - h / 2;
            draw_shape(SHAPE_BOX, x, y, w, h, w, look->track_top,
                       look->track_foot);
            draw_box(x, y, w, 1, look->edge);
            for (int i = 1; i < 20; i++)
                draw_box(x + w * i / 20, i % 5 ? y + 10 : y + 6, 1,
                         i % 5 ? 4 : 8, look->line);
            draw_box(x + MIN(fill, w - 2), y + 1, 2, h - 2, look->fill_top);
            return;
        case BAR_THIN:
            h = 3;
            shape = SHAPE_BOX;
            break;
        case BAR_DIAMOND:
            h = 7;
            y = MIDDLE - h / 2;
            draw_box(x, y, w, h, look->quiet);
            draw_shape(SHAPE_BOX, x + 1, y + 1, w - 2, h - 2, w - 2,
                       look->track_top, look->track_foot);
            draw_box(x + 1, y + 1, MAX(fill - 1, 0), h - 2, look->line);
            draw_shape(SHAPE_DIAMOND, x + MIN(fill, w - 1) - 6, MIDDLE - 6,
                       13, 13, 13, look->text, look->text);
            return;
        case BAR_DOTS:
            for (int i = 0; i + 2 <= w; i += 4)
                draw_box(x + i, MIDDLE - 1, 2, 2,
                         i < fill ? look->text : look->line);
            draw_shape(SHAPE_ROUND, x + MIN(fill, w - 7), MIDDLE - 3, 7, 7, 7,
                       look->fill_top, look->fill_foot);
            return;
        default:
            break;
    }
    y = MIDDLE - h / 2;
    draw_shape(shape, x, y, w, h, w, look->track_top, look->track_foot);
    draw_shape(shape, x, y, w, h, fill, look->fill_top, look->fill_foot);
    if (look->kind == BAR_KNOB || knob)
        draw_shape(SHAPE_ROUND, x + (w - 12) * fill / w, MIDDLE - 6, 12, 12, 12,
                   look->fill_top, look->fill_foot);
}

/* ---- text ---- */

static void *rows_address(int x, int y)
{
    return rows + y * LCD_WIDTH + x;
}

static struct frame_buffer_t rows_buffer =
{
    .fb_ptr = rows,
    .get_address_fn = rows_address,
    .stride = LCD_WIDTH,
    .elems = VIDEO_OSD_ROWS * LCD_WIDTH,
};

/* over what's there, in the middle of the rows' height */
static void draw_text(int x, const char *text, fb_data ink)
{
    struct viewport vp, *before;
    int h;

    rb->memset(&vp, 0, sizeof(vp));
    vp.width = LCD_WIDTH;
    vp.height = VIDEO_OSD_ROWS;
    vp.font = bar_font >= 0 ? bar_font : FONT_UI;
    vp.drawmode = DRMODE_FG;
    vp.fg_pattern = FB_UNPACK_SCALAR_LCD(ink);
    rb->viewport_set_buffer(&vp, &rows_buffer, SCREEN_MAIN);
    before = rb->lcd_set_viewport(&vp);
    rb->font_getstringsize((const unsigned char *)text, NULL, &h, vp.font);
    rb->lcd_putsxy(x, MIDDLE - h / 2, (const unsigned char *)text);
    rb->lcd_set_viewport(before);
}

static int text_width(const char *text)
{
    int w;

    rb->font_getstringsize((const unsigned char *)text, &w, NULL,
                           bar_font >= 0 ? bar_font : FONT_UI);
    return w;
}

static void time_text(char *text, size_t size, const char *sign,
                      uint32_t seconds)
{
    if (seconds >= 3600)
        rb->snprintf(text, size, "%s%lu:%02lu:%02lu", sign,
                     (unsigned long)(seconds / 3600),
                     (unsigned long)(seconds / 60 % 60),
                     (unsigned long)(seconds % 60));
    else
        rb->snprintf(text, size, "%s%lu:%02lu", sign,
                     (unsigned long)(seconds / 60),
                     (unsigned long)(seconds % 60));
}

/* The room for a time up to the video's length, whatever its digits, so that
   the bar beside it keeps its place. */
static int time_room(const char *sign, uint32_t length)
{
    char text[24];
    int widest = 0;

    for (char digit = '0'; digit <= '9'; digit++)
    {
        time_text(text, sizeof(text), sign, length);
        for (char *p = text; *p; p++)
            if (*p >= '0' && *p <= '9')
                *p = digit;
        widest = MAX(widest, text_width(text));
    }
    return widest;
}

/* ---- the bar ---- */

void video_osd_show_volume(bool on)
{
    with_volume = on;
}

const fb_data *video_osd_bar(bool paused, uint32_t position_ms,
                             uint32_t duration_ms, bool knob)
{
    const uint32_t length = duration_ms / 1000;
    const uint32_t seconds = MIN(position_ms / 1000, length);
    const int percent = with_volume ? rb->volume_percent() : 0;
    const int theme = rb->global_settings->ui_theme;
    const int dark = rb->global_settings->dark_theme;
    const int icon_y = MIDDLE - ICON_H / 2;
    int x = PAD + ICON_W + GAP, right = LCD_WIDTH - PAD, fill;
    static int room, room_left;     /* the times', by the length */
    struct look look;
    char text[24];

    /* the volume has the place of the times too, for a longer bar */
    if (!shown.drawn || shown.length != length || shown.theme != theme)
    {
        room = time_room("", length);
        room_left = time_room("-", length);
    }
    if (with_volume)
    {
        x += 6;
        right -= text_width("100%") + GAP;
        fill = (right - x) * MIN(MAX(percent, 0), 100) / 100;
    }
    else
    {
        x += room + GAP;
        right -= room_left + GAP;
        fill = duration_ms == 0 ? 0 :
            (int)((uint64_t)MIN(position_ms, duration_ms) * (right - x)
                  / duration_ms);
    }
    if (shown.drawn && shown.volume == with_volume && shown.fill == fill
        && shown.theme == theme && shown.dark == dark
        && shown.length == length && shown.paused == paused
        && shown.knob == knob
        && (with_volume ? shown.percent == percent : shown.seconds == seconds))
        return rows;

    theme_look(&look);
    draw_shape(SHAPE_BOX, 0, 0, LCD_WIDTH, VIDEO_OSD_ROWS, LCD_WIDTH,
               look.ground_top, look.ground_foot);
    draw_box(0, 0, LCD_WIDTH, 1, look.edge);
    if (with_volume)
    {
        draw_shape(SHAPE_SPEAKER, PAD, icon_y, 8, ICON_H, 8, look.text,
                   look.text);
        if (percent > 0)
            draw_shape(SHAPE_WAVE, PAD + 6, icon_y, 5, ICON_H, 5, look.text,
                       look.text);
        if (percent >= 50)
            draw_shape(SHAPE_WAVE, PAD + 6, icon_y - 1, 8, ICON_H + 2, 8,
                       look.text, look.text);
        rb->snprintf(text, sizeof(text), "%d%%", percent);
        draw_text(LCD_WIDTH - PAD - text_width(text), text, look.text);
    }
    else
    {
        draw_shape(paused ? SHAPE_PAUSE : SHAPE_PLAY, PAD, icon_y, ICON_W,
                   ICON_H, ICON_W, look.text, look.text);
        time_text(text, sizeof(text), "", seconds);
        draw_text(x - GAP - text_width(text), text, look.text);
        time_text(text, sizeof(text), "-", length - seconds);
        draw_text(LCD_WIDTH - PAD - text_width(text), text, look.quiet);
    }
    draw_bar(&look, x, right - x, fill, knob);

    shown.drawn = true;
    shown.paused = paused;
    shown.volume = with_volume;
    shown.knob = knob;
    shown.theme = theme;
    shown.dark = dark;
    shown.percent = percent;
    shown.fill = fill;
    shown.seconds = seconds;
    shown.length = length;
    return rows;
}

/* ---- the video's name, on the other screens ---- */

void video_osd_open(const char *path)
{
    static struct mp3entry id3;
    const char *name = rb->strrchr(path, '/');
    char *ext;

    rb->strlcpy(video_name, name ? name + 1 : path, sizeof(video_name));
    ext = rb->strrchr(video_name, '.');
    if (ext && ext != video_name)
        *ext = '\0';
    /* the files Finder copies are named by chance: the title */
    if (rb->strcasestr(path, "/iPod_Control/"))
    {
        const bool titled = rb->get_metadata(&id3, -1, path) && id3.title
                            && *id3.title;
        rb->strlcpy(video_name, titled ? id3.title
                                : (const char *)rb->str(LANG_VIDEOS),
                    sizeof(video_name));
    }
    with_volume = loading = false;
    shown.drawn = false;
    bar_font = rb->font_load_ex(theme_font(), 0,
                                rb->global_settings->glyphs_to_cache);
    /* its glyphs are read from the disk here, not while the video plays */
    draw_text(0, "0123456789:-%", 0);
}

void video_osd_loaded(void)
{
    if (!loading)
        return;
    loading = false;
    rb->viewportmanager_theme_undo(SCREEN_MAIN, false);
    if (!was_wide)
        rb->menu_set_wide(false);
}

void video_osd_close(void)
{
    video_osd_loaded();
    if (bar_font >= 0)
        rb->font_unload(bar_font);
    bar_font = -1;
}

void video_osd_loading(void)
{
    const char *left = video_name;
    const char *wait = (const char *)rb->str(LANG_WAIT);
    char line[MAX_PATH];
    static struct viewport vp;      /* the theme's stack keeps it */
    struct viewport *before;
    int h, w, y, lines = 0;

    was_wide = rb->menu_wide();
    if (!was_wide)
        rb->menu_set_wide(true);
    rb->sb_set_persistent_title((const char *)rb->str(LANG_VIDEOS), Icon_NOICON, SCREEN_MAIN);
    rb->viewportmanager_theme_enable(SCREEN_MAIN, true, &vp);
    loading = true;

    before = rb->lcd_set_viewport(&vp);
    rb->screens[SCREEN_MAIN]->clear_viewport();
    vp.font = FONT_UI;
    vp.drawmode = DRMODE_FG;
    vp.fg_pattern = rb->ui_colour(UI_COLOUR_TEXT);
    h = rb->font_get(FONT_UI)->height;
    /* the name in two lines at most, broken at a space */
    y = vp.height / 2 - h * 3 / 2;
    while (*left && lines < 2)
    {
        const int room = vp.width - 2 * PAD;
        int fits = rb->font_fitcopy((const unsigned char *)left,
                                    rb->strlen(left), room, false, FONT_UI);
        int cut = fits;

        if (left[fits] && lines == 0)
        {
            while (cut > 0 && left[cut] != ' ')
                cut--;
            if (cut == 0)
                cut = fits;
        }
        if (cut <= 0)
            break;
        rb->strlcpy(line, left, MIN(cut + 1, (int)sizeof(line)));
        rb->font_getstringsize((const unsigned char *)line, &w, NULL, FONT_UI);
        rb->lcd_putsxy((vp.width - w) / 2, y, (const unsigned char *)line);
        left += cut;
        while (*left == ' ')
            left++;
        y += h;
        lines++;
    }
    vp.fg_pattern = rb->ui_colour(UI_COLOUR_VALUE);
    vp.font = bar_font >= 0 ? bar_font : FONT_UI;
    w = text_width(wait);
    rb->lcd_putsxy((vp.width - w) / 2, y + 6, (const unsigned char *)wait);
    rb->lcd_set_viewport(before);
    rb->lcd_update();
}

static void (*menu_sleeps)(void);

static int menu_events(int action, const struct menu_item_ex *this_item,
                       struct gui_synclist *this_list)
{
    (void)this_item; (void)this_list;
#ifdef SYS_SLEEP_FLUSH
    if (action == SYS_SLEEP_FLUSH)
        menu_sleeps();
#endif
    return action;
}

enum video_osd_choice video_osd_menu(void (*sleeps)(void))
{
    MENUITEM_STRINGLIST(menu, video_name, menu_events,
                        ID2P(LANG_RESUME_PLAYBACK),
                        ID2P(LANG_START_FROM_BEGINNING),
                        ID2P(LANG_MENU_QUIT));
    const bool wide = rb->menu_wide();
    int choice;

    menu_sleeps = sleeps;
    if (!wide)
        rb->menu_set_wide(true);
    rb->button_clear_pressed();
    choice = rb->do_menu(&menu, NULL, NULL, false);
    rb->button_clear_pressed();
    if (!wide)
        rb->menu_set_wide(false);
    if (choice == MENU_ATTACHED_USB)
        return VIDEO_OSD_USB;
    if (choice == VIDEO_OSD_RESTART || choice == VIDEO_OSD_QUIT)
        return choice;
    return VIDEO_OSD_RESUME;
}
