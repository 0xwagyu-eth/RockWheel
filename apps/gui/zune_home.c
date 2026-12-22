/***************************************************************************
 * Zune's main menu (zune_home.h).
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
#include "zune_home.h"

#ifdef UI_THEME_HAS_ZUNE
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "font.h"
#include "itunesdb.h"
#include "lang.h"
#include "language.h"
#include "lcd.h"
#include "menu.h"
#include "misc.h"
#include "photos_panel.h"
#include "playback.h"
#include "rbpaths.h"
#include "root_menu.h"
#include "screen_access.h"
#include "string-extra.h"
#include "skin_engine/skin_display.h"
#include "skin_engine/skin_engine.h"
#include "transition.h"

#define WORD_X      12
#define WORD_PITCH  44
#define WORD_CAP    8   /* the first word's capitals' top, under the status row */
#define HINT_X      14
#define HINT_CAP    38  /* the line's, under the word's */
#define HINT_ROOM   18  /* the words after it further down by this */
#define ART_TOP     8
/* of 256: how much of the cover shows at its right end; less on white, where
   a dark one would come up under the words */
#define ART_KEEP    (global_settings.dark_theme ? 120 : 96)
#define ART_RISE    36  /* its first rows come up out of the ground */

extern struct menu_item_ex root_menu_;

/* The cover of the song playing, kept while it plays: from the music's
   buffer if it is there, which it isn't for the song started last (Now
   Playing reads that one itself, playback.c audio_load_albumart()), else
   read once from the iPod's covers */
#define ART_SIZE 200
static struct {
    char song[MAX_PATH];    /* its song, "" for none looked for */
    int width, height;      /* 0 for a song without one */
    fb_data pixels[ART_SIZE * ART_SIZE];
} art;
static bool drawn; /* the menu shows what's in it */

bool zune_home_list(const struct gui_synclist *list)
{
    return ui_theme_zune() && list->data == (void *)&root_menu_;
}

static const struct mp3entry *song_playing(void)
{
    const struct mp3entry *const id3 =
        audio_status() & AUDIO_STATUS_PLAY ? audio_current_track() : NULL;
    return id3 && id3->path[0] && global_settings.album_art != AA_OFF ? id3 : NULL;
}

void zune_home_forget(void)
{
    art.song[0] = '\0';
}

bool zune_home_changed(void)
{
    const struct mp3entry *const id3 = song_playing();
    return ui_theme_zune() && (!drawn || strcmp(art.song, id3 ? id3->path : ""));
}

static void find_cover(void)
{
    const struct mp3entry *const id3 = song_playing();
    if (!id3)
        art.song[0] = '\0';
    if (!id3 || !strcmp(art.song, id3->path))
        return;
    strmemccpy(art.song, id3->path, sizeof(art.song));
    art.width = art.height = 0;
    struct bitmap bm;
    memset(&bm, 0, sizeof(bm));
    bm.width = bm.height = ART_SIZE;
    bm.data = (unsigned char *)art.pixels;
    const int room = sizeof(bm) + sizeof(art.pixels);
    /* taken without a yield, as the buffer moves */
    const struct bitmap *const buffered = playback_current_largest_art();
    struct itunesdb_art found;
    int size = -1;
    if (buffered)
        size = itunesdb_scale_art(buffered, &bm, room);
    else if (itunesdb_find_track_art(id3, id3->path, &found))
        size = itunesdb_load_art(&found, &bm, room);
    if (size >= 0)
    {
        art.width = bm.width;
        art.height = bm.height;
    }
}

const fb_data *zune_home_cover(int *width, int *height)
{
    find_cover();
    *width = art.width;
    *height = art.height;
    return art.song[0] && art.width ? art.pixels : NULL;
}

/* the cover as a square of d pixels at the viewport's right end, its middle
   if it isn't square, fading into the ground, black or white, to the left
   and in its first rows; what is lost to the screen's few levels is
   scattered (a 4x4 order) */
static void draw_cover(const struct viewport *vp)
{
    static const unsigned char order[4][4] = {
        { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 },
    };
    const int d = vp->height - ART_TOP;
    const int side = MIN(art.width, art.height);
    if (d <= 0 || side < 2)
        return;
    const int left = (art.width - side) / 2, top = (art.height - side) / 2;
    const int x0 = vp->x + vp->width - d, y0 = vp->y + ART_TOP;
    const unsigned step = ((unsigned)side << 16) / d;
    const unsigned ground = global_settings.dark_theme ? 0 : 0xffff;
    const unsigned most = ART_KEEP;
    for (int y = 0; y < d; y++)
    {
        const fb_data *const row = art.pixels + left
                                   + (top + (int)((y * step) >> 16)) * art.width;
        const unsigned keep = y < ART_RISE ? most * y / ART_RISE : most;
        const unsigned char *const scatter = order[y & 3];
        fb_data *out = FBADDR(x0, y0 + y);
        /* the share of 256 in 1/256ths, a step a column */
        const unsigned rise = keep * 256 / d;
        unsigned share = 0, from = 0;
        for (int x = 0; x < d; x++, share += rise, from += step)
        {
            const unsigned px = FB_UNPACK_SCALAR_LCD(row[from >> 16]);
            const unsigned a = share >> 8, more = scatter[x & 3] * 16;
            const unsigned rest = 256 - a;
            const unsigned r = ((px >> 11) * a + (ground >> 11) * rest + more) >> 8;
            const unsigned g = (((px >> 5) & 0x3f) * a
                                + ((ground >> 5) & 0x3f) * rest + more) >> 8;
            const unsigned b = ((px & 0x1f) * a + (ground & 0x1f) * rest + more) >> 8;
            *out++ = FB_SCALARPACK((r << 11) | (g << 5) | b);
        }
    }
}

/* what a word leads to: its rows' names, or the song playing; false for
   none, as a list named under it already says it */
static bool hint(int screen, char *buf, size_t size)
{
    static const short music[] = { LANG_ARTISTS, LANG_ALBUMS, LANG_SONGS,
                                   LANG_PLAYLISTS, LANG_GENRES };
    static const short extras[] = { LANG_CLOCK, LANG_PLUGIN_GAMES,
                                    LANG_CALENDAR, LANG_STOPWATCH };
    static const short settings[] = { LANG_APPEARANCE, LANG_PLAYBACK,
                                      LANG_EQUALIZER, LANG_ABOUT };
    static const short search[] = { LANG_SONGS, LANG_ARTISTS, LANG_ALBUMS };
    static const short quickplay[] = { LANG_QUICKPLAY_PINS, LANG_QUICKPLAY_HISTORY,
                                       LANG_QUICKPLAY_NEW };
    const short *names;
    int count;
    switch (screen)
    {
        case GO_TO_WPS:
        {
            const struct mp3entry *const id3 = audio_status() ? audio_current_track()
                                                              : NULL;
            if (!id3 || !id3->title)
                return false;
            snprintf(buf, size, "%s  %s", id3->title, id3->artist ? id3->artist : "");
            return true;
        }
        case GO_TO_SHUFFLE_SONGS:
            strmemccpy(buf, str(LANG_ZUNE_SHUFFLE_HINT), size);
            return true;
        case GO_TO_PHOTOS:
        {
            const int photos = photos_panel_count();
            if (photos > 0)
                snprintf(buf, size, plural_str(photos, LANG_PHOTO_COUNT_ONE,
                         LANG_PHOTO_COUNT_FEW, LANG_PHOTO_COUNT_MANY), photos);
            else
                strmemccpy(buf, str(LANG_NO_PHOTOS), size);
            return true;
        }
        case GO_TO_DBBROWSER:
            names = music;
            count = ARRAYLEN(music);
            break;
        case GO_TO_QUICKPLAY:
            names = quickplay;
            count = ARRAYLEN(quickplay);
            break;
        case GO_TO_EXTRAS:
            names = extras;
            count = ARRAYLEN(extras);
            break;
        case GO_TO_MAINMENU:
            names = settings;
            count = ARRAYLEN(settings);
            break;
        case GO_TO_SEARCH:
            names = search;
            count = ARRAYLEN(search);
            break;
        default:
            return false;
    }
    size_t len = 0;
    buf[0] = '\0';
    for (int i = 0; i < count && len < size; i++)
        len += snprintf(buf + len, size - len, i ? "  %s" : "%s", str(names[i]));
    return true;
}

/* the rows of a font's cell over its capitals */
static int over_capitals(int font)
{
    const struct font *const pf = font_get(font);
    return MAX(pf->ascent - pf->height * 7 / 10, 0);
}

void zune_home_draw(struct gui_synclist *list)
{
    struct screen *const display = &screens[SCREEN_MAIN];
    struct viewport *const parent = list->parent[SCREEN_MAIN];
    static struct viewport vp;
    display->scroll_stop_viewport(parent);
    vp = *parent;
    find_cover();
    drawn = true;
    const int list_font = vp.font;
    int word_font = font_find(FONT_DIR "/Zune-Heading.fnt");
    if (word_font < 0)
        word_font = list_font;
    int hint_font = font_find(ui_font_file(UI_FONT_SUBLINE));
    if (hint_font < 0)
        hint_font = list_font;

    struct viewport *const last = display->set_viewport(&vp);
    display->clear_viewport();
    if (art.song[0] && art.width)
        draw_cover(&vp);

    const unsigned dim = global_settings.dark_theme ? LCD_RGBPACK(0x4a, 0x49, 0x4a)
                                                    : LCD_RGBPACK(0xa5, 0xa2, 0xa5);
    display->set_drawmode(DRMODE_FG);
    int y = WORD_CAP;
    transition_rows_begin();
    for (int i = list->start_item[SCREEN_MAIN]; i < list->nb_items && y < vp.height; i++)
    {
        const bool selected = i == list->selected_item;
        transition_row(vp.y + y - WORD_CAP);
        char buf[160], name[64];
        const char *const word =
            P2STR((const unsigned char *)list->callback_get_item_name(i, list->data,
                                                                      name, sizeof(name)));
        display->setfont(word_font);
        display->set_foreground(selected ? ui_colour(UI_COLOUR_TEXT) : dim);
        display->putsxy(WORD_X, y - over_capitals(word_font), word);
        if (selected && hint(menu_row_screen(list, i), buf, sizeof(buf)))
        {
            char low[sizeof(buf)];
            list_lower_text(low, sizeof(low), buf);
            int width;
            display->setfont(hint_font);
            display->getstringsize(low, &width, NULL);
            if (width > vp.width - 2 * HINT_X)
                skin_fit_with_ellipsis(low, strlen(low), sizeof(low), hint_font,
                                       vp.width - 2 * HINT_X);
            display->set_foreground(ui_colour(UI_COLOUR_ACCENT));
            display->putsxy(HINT_X, y + HINT_CAP - over_capitals(hint_font), low);
            y += HINT_ROOM;
        }
        y += WORD_PITCH;
    }
    display->setfont(list_font);
    display->set_drawmode(DRMODE_SOLID);
    display->set_foreground(global_settings.fg_color);
    display->update_viewport();
    display->set_viewport(last);
}
#endif /* UI_THEME_HAS_ZUNE */
