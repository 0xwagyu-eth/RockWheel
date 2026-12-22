/***************************************************************************
 * Zune's Quickplay (zune_quickplay.h).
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
#include "zune_quickplay.h"

#ifdef HAVE_QUICKPLAY
#include <stdio.h>
#include <string.h>
#include "string-extra.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "action.h"
#include "audio.h"
#include "font.h"
#include "lang.h"
#include "language.h"
#include "lcd.h"
#include "list.h"
#include "misc.h"
#include "plugin.h"
#include "rbpaths.h"
#include "screens.h"
#include "settings.h"
#include "splash.h"
#include "tagcache.h"
#include "tagtree.h"
#include "transition.h"
#include "viewport.h"
#include "album_header.h"
#include "album_years.h"
#include "itunesdb.h"
#include "library_playlists.h"
#include "menu.h"
#include "root_menu.h"
#include "gui/skin_engine/skin_display.h"
#include "gui/statusbar-skinned.h"
#include "gui/wps.h"

#define PINS_FILE ROCKBOX_DIR "/quickplay.txt"
#define PINS_NEW  PINS_FILE ".new"

/* as many in a row of the page */
#define MOST 12

enum { ROW_PINS, ROW_HISTORY, ROW_NEW, ROWS };

/* The pins as the file has them, a line each: "album", the album's name and
   its album artist, or "playlist" and its path, a tab between them */
static struct pin {
    bool playlist;
    char name[MAX_PATH];                /* or the playlist's path */
    char artist[TAGCACHE_BUFSZ / 2];    /* "" for none */
} pins[MOST];
static int pin_count;
static bool pins_read;

static void pins_load(void)
{
    if (pins_read)
        return;
    pins_read = true;
    pin_count = 0;
    const int fd = open(PINS_FILE, O_RDONLY);
    if (fd < 0)
        return;
    static char line[MAX_PATH + TAGCACHE_BUFSZ];
    while (pin_count < MOST && read_line(fd, line, sizeof(line)) > 0)
    {
        char *name = strchr(line, '\t');
        if (!name)
            continue;
        *name++ = '\0';
        struct pin *const p = &pins[pin_count];
        p->playlist = !strcmp(line, "playlist");
        if (!p->playlist && strcmp(line, "album"))
            continue;
        char *artist = strchr(name, '\t');
        if (artist)
            *artist++ = '\0';
        strmemccpy(p->name, name, sizeof(p->name));
        strmemccpy(p->artist, artist ? artist : "", sizeof(p->artist));
        if (p->name[0])
            pin_count++;
    }
    close(fd);
}

/* written beside it, and in its place once it's whole */
static bool pins_save(void)
{
    const int fd = open(PINS_NEW, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return false;
    bool ok = true;
    for (int i = 0; i < pin_count && ok; i++)
    {
        const struct pin *const p = &pins[i];
        ok = (p->playlist ? fdprintf(fd, "playlist\t%s\n", p->name)
                          : fdprintf(fd, "album\t%s\t%s\n", p->name, p->artist)) > 0;
    }
    ok = close(fd) >= 0 && ok;
    if (ok)
        ok = rename(PINS_NEW, PINS_FILE) >= 0;
    if (!ok)
        remove(PINS_NEW);
    return ok;
}

/* the one album Music lists of a name's merged compilations */
static int listed(int no)
{
    const int first = no >= 0 ? album_years_compilation_first(no) : -1;
    return first >= 0 ? first : no;
}

/* a tab or a line's end in a name would part it in the file */
static void one_line(char *s)
{
    for (; *s; s++)
        if (*s == '\t' || *s == '\n' || *s == '\r')
            *s = ' ';
}

static bool pin_make(struct pin *p, int album, const char *path)
{
    memset(p, 0, sizeof(*p));
    p->playlist = album < 0;
    if (p->playlist)
        return path && strmemccpy(p->name, path, sizeof(p->name));
    if (!tagcache_tag_string(tag_album, album_years_album(album), p->name,
                             sizeof(p->name)))
        return false;
    if (!tagcache_tag_string(tag_albumartist, album_years_artist(album),
                             p->artist, sizeof(p->artist)))
        p->artist[0] = '\0';
    one_line(p->name);
    one_line(p->artist);
    return true;
}

static int pin_find(const struct pin *p)
{
    pins_load();
    for (int i = 0; i < pin_count; i++)
        if (pins[i].playlist == p->playlist && !strcmp(pins[i].name, p->name)
            && !strcmp(pins[i].artist, p->artist))
            return i;
    return -1;
}

static struct pin asked;    /* too large for the stack */

bool quickplay_pinned(int album, const char *path)
{
    return pin_make(&asked, listed(album), path) && pin_find(&asked) >= 0;
}

void quickplay_pin_toggle(int album, const char *path)
{
    if (!pin_make(&asked, listed(album), path))
        return;
    const int at = pin_find(&asked);
    if (at < 0 && pin_count == MOST)
    {
        splash(HZ * 2, ID2P(LANG_QUICKPLAY_FULL));
        return;
    }
    if (at >= 0)
        memmove(&pins[at], &pins[at + 1], (--pin_count - at) * sizeof(pins[0]));
    else
        pins[pin_count++] = asked;
    if (!pins_save())
    {
        /* as the file is still */
        pins_read = false;
        splash(HZ * 2, ID2P(LANG_FAILED));
        return;
    }
    splash(HZ, at >= 0 ? ID2P(LANG_QUICKPLAY_UNPINNED) : ID2P(LANG_QUICKPLAY_PINNED));
}

bool quickplay_shown(void)
{
    return ui_theme_zune() && tagcache_is_usable() && tagtree_ready();
}

/* The page's tiles: an album by its number, or a pin's playlist with those
   of its first albums. The numbers are of one table of years: made again as
   it is */
static struct tile {
    int album;                  /* -1 for a playlist */
    int pin;                    /* the playlist's place among the pins */
    int cover[LP_COLLAGE];
    int covers;                 /* 1, or 4 for a collage, 0 for none */
} tiles[ROWS][MOST];
static int counts[ROWS];
static unsigned tiles_of;       /* album_years_generation() */

static void tile_add(int row, int album, int pin)
{
    if (counts[row] >= MOST)
        return;
    struct tile *const t = &tiles[row][counts[row]++];
    t->album = album;
    t->pin = pin;
    t->cover[0] = album;
    t->covers = album >= 0;
}

static void pins_tiles(void)
{
    pins_load();
    int found[MOST];
    memset(found, -1, sizeof(found));
    char name[MAX_PATH], artist[TAGCACHE_BUFSZ / 2];
    bool albums = false;
    for (int i = 0; i < pin_count; i++)
        albums |= !pins[i].playlist;
    /* their numbers, in one pass over the table, from memory */
    for (int no = 0; albums && no < album_years_count(); no++)
    {
        if (!tagcache_tag_string(tag_album, album_years_album(no), name, sizeof(name)))
            continue;
        one_line(name);
        for (int i = 0; i < pin_count; i++)
        {
            if (pins[i].playlist || found[i] >= 0 || strcmp(pins[i].name, name))
                continue;
            if (!tagcache_tag_string(tag_albumartist, album_years_artist(no),
                                     artist, sizeof(artist)))
                artist[0] = '\0';
            one_line(artist);
            if (!strcmp(pins[i].artist, artist))
                found[i] = listed(no);
        }
    }
    for (int i = 0; i < pin_count; i++)
    {
        /* one not in the library now is kept, but has no tile */
        if (!pins[i].playlist)
        {
            if (found[i] >= 0)
                tile_add(ROW_PINS, found[i], i);
            continue;
        }
        if (!file_exists(pins[i].name))
            continue;
        tile_add(ROW_PINS, -1, i);
        struct tile *const t = &tiles[ROW_PINS][counts[ROW_PINS] - 1];
        struct lp_row_shown shown;
        if (lp_rows_find(itunesdb_path_hash(pins[i].name), &shown) && !shown.folder)
        {
            for (int k = 0; k < shown.albums && k < LP_COLLAGE; k++)
                t->cover[k] = shown.album[k];
            t->covers = shown.albums >= LP_COLLAGE ? LP_COLLAGE : MIN(shown.albums, 1);
        }
    }
}

/* the albums of the songs played last, the latest first */
struct played {
    int count;
    struct { long when; int album; } a[MOST];
};

static void played_add(struct played *p, long when, int album)
{
    int i;
    for (i = 0; i < p->count && p->a[i].album != album; i++);
    if (i < p->count)
    {
        if (p->a[i].when >= when)
            return;
    }
    else if (p->count < MOST)
        p->count++;
    else
        i = MOST - 1;
    for (; i > 0 && p->a[i - 1].when < when; i--)
        p->a[i] = p->a[i - 1];
    p->a[i].when = when;
    p->a[i].album = album;
}

static void played_song(int idx, const int32_t *tag_seek, void *data)
{
    struct played *const p = data;
    const long when = tag_seek[tag_lastplayed];
    if (when <= 0 || (p->count == MOST && when <= p->a[MOST - 1].when)
        || tagcache_track_kind(idx) != 0)
        return;
    const int album = listed(tagtree_song_album(idx));
    if (album >= 0)
        played_add(p, when, album);
}

static void tiles_make(void)
{
    memset(counts, 0, sizeof(counts));
    tiles_of = album_years_generation();
    if (!album_years_ready())
        return;
    pins_tiles();

    struct played played = { .count = 0 };
    tagcache_for_each_track(played_song, &played);
    /* the song playing is noted as played only once it ends */
    const struct mp3entry *const id3 = audio_status() ? audio_current_track() : NULL;
    const long now = id3 && id3->path[0] ? tagcache_find_entry(id3->path) : -1;
    if (now >= 0 && tagcache_track_kind(now) == 0)
    {
        const int album = listed(tagtree_song_album(now));
        if (album >= 0)
            played_add(&played, 0x7fffffff, album);
    }
    for (int i = 0; i < played.count; i++)
        tile_add(ROW_HISTORY, played.a[i].album, -1);

    for (int i = 0; i < album_years_recent_count() && counts[ROW_NEW] < MOST; i++)
    {
        const int album = listed(album_years_recent(i));
        bool had = album < 0;
        for (int k = 0; k < counts[ROW_NEW]; k++)
            had |= tiles[ROW_NEW][k].album == album;
        if (!had)
            tile_add(ROW_NEW, album, -1);
    }
}

/* the page */
#define LEFT        10
#define TOP         62      /* the first row's name, under the heading */
#define ROW_PITCH   58
#define NAME_ROOM   17      /* from a row's name to its tiles */
#define SIDE        38
#define TILE_PITCH  52
#define ACROSS      6       /* tiles across, the last one whole */
#define RING        2       /* round the tile chosen, a pixel between */

/* The covers, in the plugins' buffer: read again after another took it */
enum { UNREAD, READ, NONE };
static struct {
    fb_data *pixels;            /* of ROWS * MOST tiles */
    unsigned gen;
    uint8_t state[ROWS][MOST][LP_COLLAGE];
    uint8_t tries;              /* for a cover not known yet */
} art;

static int sel_row, sel_at;
static int from[ROWS];          /* the first tile shown */

static fb_data *tile_pixels(int row, int i)
{
    return art.pixels + (row * MOST + i) * SIDE * SIDE;
}

static void art_take(void)
{
    size_t size;
    char *const buf = plugin_get_buffer(&size);
    memset(art.state, UNREAD, sizeof(art.state));
    art.tries = 0;
    art.pixels = buf && size >= ROWS * MOST * SIDE * SIDE * sizeof(fb_data) + 16
                 ? (fb_data *)ALIGN_UP((uintptr_t)buf, 16) : NULL;
    art.gen = plugin_buffer_gen();
}

static bool art_ours(void)
{
    return art.pixels && art.gen == plugin_buffer_gen();
}

/* One cover more, those on the screen first: its row, -1 for none left */
static int art_read_one(void)
{
    if (!art_ours())
        art_take();
    if (!art.pixels)
        return -1;
    for (int pass = 0; pass < 2; pass++)
        for (int row = 0; row < ROWS; row++)
            for (int i = 0; i < counts[row]; i++)
            {
                const bool seen = i >= from[row] && i < from[row] + ACROSS;
                const struct tile *const t = &tiles[row][i];
                if (seen != (pass == 0))
                    continue;
                for (int k = 0; k < t->covers; k++)
                {
                    uint8_t *const state = &art.state[row][i][k];
                    if (*state != UNREAD)
                        continue;
                    const int side = t->covers > 1 ? SIDE / 2 : SIDE;
                    struct itunesdb_art a;
                    const int32_t song = album_header_cover_song(t->cover[k]);
                    const int found = song < 0 ? 0 : album_header_find_art(song, &a);
                    /* the database busy: a little later, not for ever */
                    if (found < 0 && ++art.tries < 100)
                        return -1;
                    struct bitmap bm;
                    memset(&bm, 0, sizeof(bm));
                    bm.width = bm.height = side;
                    bm.data = (unsigned char *)(tile_pixels(row, i) + k * side * side);
                    const int bytes = side * side * sizeof(fb_data);
                    *state = found > 0
                             && itunesdb_load_small_art_filled(&a, &bm,
                                                               sizeof(bm) + bytes) >= 0
                             && bm.width == side && bm.height == side ? READ : NONE;
                    return row;
                }
            }
    return -1;
}

static int font_of(int which)
{
    const int font = font_find(ui_font_file(which));
    return font < 0 ? FONT_UI : font;
}

/* the text in its room, cut with an ellipsis: its width */
static int text_draw(int x, int y, int room, unsigned colour, const char *text)
{
    char buf[MAX_PATH];
    int width;
    strmemccpy(buf, text, sizeof(buf));
    lcd_getstringsize((const unsigned char *)buf, &width, NULL);
    if (width > room)
    {
        skin_fit_with_ellipsis(buf, strlen(buf), sizeof(buf),
                               font_of(UI_FONT_SUBLINE), room);
        width = room;
    }
    lcd_set_foreground(colour);
    lcd_putsxy(x, y, (const unsigned char *)buf);
    return width;
}

/* a tile's name, and its artist or that it's a playlist */
static void tile_name(const struct tile *t, char *buf, size_t size)
{
    char name[MAX_PATH], artist[TAGCACHE_BUFSZ / 2] = "";
    if (t->album < 0)
    {
        const char *const file = strrchr(pins[t->pin].name, '/');
        strip_extension(name, sizeof(name), file ? file + 1 : pins[t->pin].name);
        strmemccpy(artist, str(LANG_PLAYLIST), sizeof(artist));
    }
    else
    {
        if (!tagcache_tag_string(tag_album, album_years_album(t->album), name,
                                 sizeof(name)))
            name[0] = '\0';
        if (album_years_compilation_shared(t->album))
            strmemccpy(artist, str(LANG_VARIOUS_ARTISTS), sizeof(artist));
        else if (!tagcache_tag_string(tag_albumartist, album_years_artist(t->album),
                                      artist, sizeof(artist)))
            artist[0] = '\0';
    }
    snprintf(buf, size, artist[0] ? "%s  \xc2\xb7  %s" : "%s", name, artist);
}

static void tile_draw(int row, int i, int x, int y)
{
    const struct tile *const t = &tiles[row][i];
    lcd_set_foreground(ui_colour(UI_COLOUR_COVER_TILE));
    lcd_fillrect(x, y, SIDE, SIDE);
    const int side = t->covers > 1 ? SIDE / 2 : SIDE;
    for (int k = 0; k < t->covers && art_ours(); k++)
        if (art.state[row][i][k] == READ)
            lcd_bitmap(tile_pixels(row, i) + k * side * side,
                       x + (k & 1) * side, y + (k >> 1) * side, side, side);
    if (row == sel_row && i == sel_at)
    {
        lcd_set_foreground(ui_colour(UI_COLOUR_ACCENT));
        for (int r = 2; r < 2 + RING; r++)
            lcd_drawrect(x - r, y - r, SIDE + 2 * r, SIDE + 2 * r);
    }
}

static void page_draw(struct viewport *ui)
{
    static const short names[ROWS] = {
        LANG_QUICKPLAY_PINS, LANG_QUICKPLAY_HISTORY, LANG_QUICKPLAY_NEW,
    };
    static struct viewport whole;
    screens[SCREEN_MAIN].set_viewport(ui);
    lcd_clear_viewport();
    memset(&whole, 0, sizeof(whole));
    viewport_set_fullscreen(&whole, SCREEN_MAIN);
    whole.font = font_of(UI_FONT_SUBLINE);
    screens[SCREEN_MAIN].set_viewport(&whole);
    lcd_set_background(ui_colour(UI_COLOUR_GROUND));
    transition_rows_begin();
    for (int row = 0; row < ROWS; row++)
    {
        const int y = TOP + row * ROW_PITCH;
        const bool chosen = row == sel_row && counts[row];
        char buf[2 * MAX_PATH];
        transition_row(y);
        lcd_set_drawmode(DRMODE_FG);
        list_lower_text(buf, sizeof(buf), str(names[row]));
        int x = LEFT + text_draw(LEFT, y, LCD_WIDTH / 3,
                                 ui_colour(chosen ? UI_COLOUR_ACCENT : UI_COLOUR_VALUE),
                                 buf) + 8;
        if (chosen)
        {
            tile_name(&tiles[row][sel_at], buf, sizeof(buf));
            text_draw(x, y, LCD_WIDTH - LEFT - x, ui_colour(UI_COLOUR_TEXT), buf);
        }
        if (!counts[row] && row == ROW_PINS)
            text_draw(LEFT, y + NAME_ROOM + SIDE / 2 - 6, LCD_WIDTH - 2 * LEFT,
                      ui_colour(UI_COLOUR_QUIET), str(LANG_QUICKPLAY_NO_PINS));
        lcd_set_drawmode(DRMODE_SOLID);
        for (int i = from[row]; i < counts[row]
                                && i - from[row] <= ACROSS; i++)
            tile_draw(row, i, LEFT + (i - from[row]) * TILE_PITCH, y + NAME_ROOM);
    }
    screens[SCREEN_MAIN].set_viewport(ui);
}

/* a tile chosen that there is, and shown: its row's end, or the nearest row
   with any */
static void choose_valid(void)
{
    for (int i = 0; i < ROWS && !counts[sel_row]; i++)
        sel_row = (sel_row + 1) % ROWS;
    sel_at = MAX(0, MIN(sel_at, counts[sel_row] - 1));
    for (int row = 0; row < ROWS; row++)
        from[row] = MAX(0, MIN(from[row], counts[row] - ACROSS));
    if (sel_at < from[sel_row])
        from[sel_row] = sel_at;
    else if (sel_at >= from[sel_row] + ACROSS)
        from[sel_row] = sel_at - ACROSS + 1;
}

/* the next tile, or the one before, on through the rows; false at an end */
static bool move(int way)
{
    if (sel_at + way >= 0 && sel_at + way < counts[sel_row])
        sel_at += way;
    else
    {
        int row = sel_row + way;
        while (row >= 0 && row < ROWS && !counts[row])
            row += way;
        if (row < 0 || row >= ROWS)
            return false;
        sel_row = row;
        sel_at = way > 0 ? 0 : counts[row] - 1;
    }
    choose_valid();
    return true;
}

static bool tile_play(const struct tile *t)
{
    if (t->album < 0)
        return lp_play_file(pins[t->pin].name);
    char name[MAX_PATH];
    return tagcache_tag_string(tag_album, album_years_album(t->album), name,
                               sizeof(name))
           && root_menu_play_found(tag_album, name, global_settings.album_artists
                                   ? album_years_artist(t->album) : -1);
}

int quickplay_screen(void)
{
    if (!quickplay_shown())
        return GO_TO_PREVIOUS;
    const bool was_wide = menu_wide();
    if (!was_wide)
        menu_set_wide(true);
    push_current_activity(ACTIVITY_DATABASEBROWSER);
    if (!transition_pending())
        transition_begin(TRANSITION_FORWARD);
    struct viewport vp;
    viewportmanager_theme_enable(SCREEN_MAIN, true, &vp);
    struct viewport *const last = screens[SCREEN_MAIN].set_viewport(&vp);
    /* its covers read here, not by the reader's thread, as Smart Mixes' */
    album_header_reader_wait();
    album_header_reader_hold();
    tiles_make();
    art_take();
    choose_valid();
    int ret = GO_TO_PREVIOUS;
    bool redraw = true, stay = true;
    while (stay)
    {
        if (tiles_of != album_years_generation())
        {
            tiles_make();
            art_take();
            choose_valid();
            redraw = true;
        }
        if (redraw)
        {
            char title[64];
            list_lower_text(title, sizeof(title), str(LANG_QUICKPLAY));
            sb_set_persistent_title(title, Icon_NOICON, SCREEN_MAIN);
            viewportmanager_redraw_unshown();
            page_draw(&vp);
            lcd_update();
        }
        /* a cover at a time between the buttons, once the page has slid in */
        redraw = !transition_pending() && art_read_one() >= 0;
        const int action = get_action(CONTEXT_TREE | ALLOW_SOFTLOCK,
                                      redraw ? 0 : HZ / 2);
        const bool remote = get_action_statuscode(NULL) & ACTION_REMOTE;
        if (remote && gui_list_skip_track(action))
            continue;
        const struct tile *const t = counts[sel_row] ? &tiles[sel_row][sel_at] : NULL;
        switch (action)
        {
            case ACTION_STD_NEXT:
            case ACTION_STD_NEXTREPEAT:
                redraw |= move(1);
                break;
            case ACTION_STD_PREV:
            case ACTION_STD_PREVREPEAT:
                redraw |= move(-1);
                break;
            case ACTION_LIST_PLAYPAUSE:
                if (remote)
                {
                    if (audio_status() & AUDIO_STATUS_PLAY)
                        wps_do_playpause(false);
                    break;
                }
                /* fall through */
            case ACTION_STD_OK:
                if (!t)
                    break;
                transition_begin(TRANSITION_FORWARD);
                if (tile_play(t))
                {
                    ret = GO_TO_WPS;
                    stay = false;
                }
                else
                    transition_cancel();
                redraw = true;
                break;
            case ACTION_STD_CONTEXT:
                if (!t)
                    break;
                quickplay_pin_toggle(t->album, t->album < 0 ? pins[t->pin].name : NULL);
                {
                    /* the one held stays chosen, unless its own tile went */
                    const int row = sel_row;
                    tiles_make();
                    art_take();
                    sel_row = row;
                }
                choose_valid();
                redraw = true;
                break;
            case ACTION_STD_CANCEL:
                transition_begin(TRANSITION_BACK);
                stay = false;
                break;
            case ACTION_TREE_WPS:
                if (audio_status())
                {
                    ret = GO_TO_WPS;
                    stay = false;
                }
                break;
            case ACTION_TREE_STOP:
                if (now_playing_available())
                {
                    ret = GO_TO_WPS;
                    stay = false;
                }
                break;
            case ACTION_STD_MENU:
                ret = GO_TO_ROOT;
                stay = false;
                break;
            case ACTION_REDRAW:
                redraw = true;
                break;
            default:
                if (default_event_handler(action) == SYS_USB_CONNECTED)
                {
                    /* the Mac may have changed the file */
                    pins_read = false;
                    ret = GO_TO_ROOT;
                    stay = false;
                }
                break;
        }
    }
    album_header_reader_release();
    screens[SCREEN_MAIN].set_viewport(last);
    viewportmanager_theme_undo(SCREEN_MAIN, false);
    pop_current_activity_without_refresh();
    if (!was_wide)
        menu_set_wide(false);
    return ret;
}
#endif /* HAVE_QUICKPLAY */
