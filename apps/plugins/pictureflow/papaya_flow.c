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

/* Part of pictureflow.c, which includes it: Cover Flow in Papaya. The albums
   in a row of rounded tiles that widen as they come to the middle (Tiles), in
   the same of a poster (Poster), or as discs on an arc (Dial), all of the
   screen in the colours of the album in the middle, one's going over to the
   next's as the wheel turns. Select glides its cover to an album page, its
   songs beside it. The index, the slides, the wheel and its easing, and the
   states are Cover Flow's; this draws them. Drawn on the CPU, a slide's
   pixels copied, not scaled, but for Dial's and the cover on its way. */

#define PP_ONE      65536
#define PP_OPEN_US  280000  /* the way to an album's page */

/* on, as the theme is Papaya; its style, enum ui_papaya_style */
static bool pp_on;
static int pp_style;
static int pp_title_font = FONT_UI, pp_poster_font = FONT_UI;

/* where the row is, in albums of PP_ONE: from where it was as the wheel last
   turned to center_index, by the stock motion's easing (stock_ease) */
static int pp_pos, pp_from;
static unsigned long pp_t0;
/* the way from the row to the page, of PP_ONE, by time and eased */
static int pp_open, pp_opened;
/* the colours of this frame */
static unsigned pp_c[UI_PAPAYA_COLOURS];

struct pp_box { int x, y, w, h, r; };

static int pp_lerp(int a, int b, int t)
{
    return a + (int)(((int64_t)(b - a) * t + PP_ONE / 2) >> 16);
}

static bool slide_cached(int slide_index);

/* The colours of an album, by its slide, the last few kept; those of the
   theme as it is while the slide isn't in, or without a cover */
static const unsigned *pp_colours(int album)
{
    static struct { int album; unsigned colour[UI_PAPAYA_COLOURS]; } kept[16];
    static unsigned theme[UI_PAPAYA_COLOURS];
    static int kept_style = -1, next;
    static bool kept_light;
    if (kept_style != pp_style || kept_light != pf_light)
    {
        kept_style = pp_style;
        kept_light = pf_light;
        for (unsigned i = 0; i < ARRAYLEN(kept); i++)
            kept[i].album = -1;
        rb->ui_theme_papaya_colours(COVER_COLOUR_UNKNOWN, theme);
    }
    album = fbound(0, album, number_of_slides - 1);
    for (unsigned i = 0; i < ARRAYLEN(kept); i++)
        if (kept[i].album == album)
            return kept[i].colour;
    const struct dim *const slide = slide_cached(album) ? surface(album) : NULL;
    if (!slide || slide == get_slide(empty_slide_hid))
        return theme;
    const int at = next;
    next = (next + 1) % ARRAYLEN(kept);
    kept[at].album = album;
    rb->ui_theme_papaya_colours(
        rb->cover_palette_colour((const fb_data *)(slide + 1), slide->height,
                                 slide->width), kept[at].colour);
    return kept[at].colour;
}

/* before a frame: where the row and the way to the page are, the colours */
static void pp_move(void)
{
    if (pf_state != pf_scrolling)
        pp_pos = pp_from = center_index * PP_ONE;
    else if (!stock_entering)
    {
        if (pp_t0 != stock_t0)
        {
            /* turned: from where it is, a long way's last few albums */
            pp_t0 = stock_t0;
            pp_from = fbound((center_index - 6) * PP_ONE, pp_pos,
                             (center_index + 6) * PP_ONE);
        }
        pp_pos = pp_lerp(pp_from, center_index * PP_ONE, stock_ease);
    }
    if (pf_state == pf_show_tracks)
        pp_open = PP_ONE;
    else if (pf_state == pf_idle || pf_state == pf_scrolling)
        pp_open = 0;
    /* 3 t^2 - 2 t^3 */
    const int t = pp_open >> 6;
    pp_opened = (t * t >> 10) * (3 * 1024 - 2 * t) >> 4;

    const unsigned *const a = pp_colours(pp_pos >> 16);
    const unsigned *const b = pp_colours((pp_pos >> 16) + 1);
    const int share = (pp_pos & 0xffff) >> 10;
    for (int i = 0; i < UI_PAPAYA_COLOURS; i++)
        pp_c[i] = papaya_mix(a[i], b[i], share);
    pf_back = pp_c[UI_PAPAYA_GROUND];
}

/* a frame's part of the way to the page, or back: true at its end */
static bool pp_step(bool in)
{
    const int part = (int64_t)anim_part * ANIM_FRAME_US / ANIM_ONE * PP_ONE / PP_OPEN_US;
    pp_open = fbound(0, pp_open + (in ? part : -part), PP_ONE);
    return pp_open == (in ? PP_ONE : 0);
}

/* the frame as what papaya_shapes.h draws in */
static struct papaya_canvas pp_canvas(void)
{
    const struct papaya_canvas c = { buffer, LCD_WIDTH, 0, 0, LCD_WIDTH, LCD_HEIGHT };
    return c;
}

/* an album's place, d albums of PP_ONE from the middle */
static struct pp_box pp_place(int d)
{
    /* { x, w } from two before the middle to three after it, 8 between them */
    static const short tiles[6][2] = {
        { -40, 44 }, { 12, 44 }, { 64, 128 }, { 200, 108 }, { 316, 44 }, { 368, 44 },
    };
    static const short poster[6][2] = {
        { -52, 56 }, { 12, 56 }, { 76, 168 }, { 252, 56 }, { 316, 56 }, { 380, 56 },
    };
    /* { middle, its row, the disc's diameter } */
    static const short dial[6][3] = {
        { -36, 170, 48 }, { 42, 124, 72 }, { 160, 100, 128 }, { 278, 124, 72 },
        { 356, 170, 48 }, { 420, 200, 40 },
    };
    d = fbound(-2 * PP_ONE, d, 3 * PP_ONE - 1) + 2 * PP_ONE;
    const int i = MIN(d >> 16, 4), t = d - i * PP_ONE;
    struct pp_box b;
    if (pp_style == UI_PAPAYA_DIAL)
    {
        b.w = b.h = pp_lerp(dial[i][2], dial[i + 1][2], t);
        b.x = pp_lerp(dial[i][0], dial[i + 1][0], t) - b.w / 2;
        b.y = pp_lerp(dial[i][1], dial[i + 1][1], t) - b.h / 2;
        b.r = b.w / 2;
        return b;
    }
    const bool tall = pp_style == UI_PAPAYA_TILES;
    const short (*const at)[2] = tall ? tiles : poster;
    /* the sides each on their own way, the 8 between two kept */
    b.x = pp_lerp(at[i][0], at[i + 1][0], t);
    b.w = pp_lerp(at[i][0] + at[i][1], at[i + 1][0] + at[i + 1][1], t) - b.x;
    b.y = 38;
    b.h = tall ? 128 : 104;
    b.r = tall ? 22 : 30;
    return b;
}

#define PP_EXPAND(p) (((p) | ((uint32_t)(p) << 16)) & 0x07e0f81f)
static inline uint32_t pp_blend(uint32_t a, uint32_t b, unsigned f)
{
    return (a + (((b - a) * f) >> 5)) & 0x07e0f81f;
}

/* A slide in a box, its middle, as large as its shorter side is side pixels,
   the corners rounded over what is there. Slides are column after column */
static void pp_picture(const struct dim *bmp, const struct pp_box *b, int side)
{
    const struct papaya_canvas c = pp_canvas();
    const int r = MIN(b->r, MIN(b->w, b->h) / 2);
    if (!bmp || bmp->width < 2 || bmp->height < 2)
    {
        papaya_fill(&c, b->x, b->y, b->w, b->h, r, pp_c[UI_PAPAYA_CARD]);
        return;
    }
    const pix_t *const pixels = (const pix_t *)(bmp + 1);
    const int bw = bmp->width, bh = bmp->height;
    const int scale = MIN(bw, bh) * PP_ONE / side;
    const bool same = scale == PP_ONE;
    /* the middle of the first pixel */
    const int left = (bw - 1) * PP_ONE / 2 - (b->w - 1) * (scale / 2);
    const int top = (bh - 1) * PP_ONE / 2 - (b->h - 1) * (scale / 2);
    const uint16_t *const insets = r > 0 ? papaya_insets(r) : NULL;
    const int y0 = MAX(0, -b->y), y1 = MIN(b->h, LCD_HEIGHT - b->y);

    for (int i = MAX(0, -b->x); i < b->w && b->x + i < LCD_WIDTH; i++)
    {
        const int sx = fbound(0, left + i * scale, (bw - 1) * PP_ONE - 1);
        const pix_t *const col = pixels + (sx >> 16) * bh;
        const unsigned fx = same ? 0 : (sx & 0xffff) >> 11;
        const int edge = MIN(i, b->w - 1 - i);
        const uint16_t *const t = edge < r ? insets + edge * 4 : NULL;
        const int part = t ? t[3] / 16 : 0;             /* rows not in it */
        const int whole = t ? (t[0] + 15) / 16 : 0;     /* and in part */
        const int from = MAX(y0, part), to = MIN(y1, b->h - part);
        pix_t *dst = buffer + (b->y + from) * LCD_WIDTH + b->x + i;
        int sy = top + from * scale;
        for (int j = from; j < to; j++, dst += LCD_WIDTH, sy += scale)
        {
            pix_t p;
            const int s = fbound(0, sy, (bh - 1) * PP_ONE - 1);
            const pix_t *const at = col + (s >> 16);
            if (same)
                p = *at;
            else
            {
                const unsigned fy = (s & 0xffff) >> 11;
                const uint32_t m = pp_blend(
                    pp_blend(PP_EXPAND(at[0]), PP_EXPAND(at[1]), fy),
                    pp_blend(PP_EXPAND(at[bh]), PP_EXPAND(at[bh + 1]), fy), fx);
                p = m | (m >> 16);
            }
            const int in = MIN(j, b->h - 1 - j);
            *dst = in >= whole ? p : papaya_mix(*dst, p, papaya_inside(t, in));
        }
    }
}

/* the cover on an album's page */
static struct pp_box pp_page_cover(void)
{
    const struct pp_box b = { 12, 38, 100, 100,
                              pp_style == UI_PAPAYA_DIAL ? 50 : 17 };
    return b;
}

/* the covers of a frame, into the buffer */
static void pp_render(void)
{
    pp_move();
    const uint32_t ground = pp_c[UI_PAPAYA_GROUND] * 0x10001u;
    uint32_t *line = (uint32_t *)buffer;
    for (int i = LCD_WIDTH * LCD_HEIGHT / 2; i > 0; i -= 4, line += 4)
        line[0] = line[1] = line[2] = line[3] = ground;

    const int middle = pp_pos >> 16;
    for (int a = middle - 2; a <= middle + 3 && pp_opened < PP_ONE; a++)
    {
        const int d = a * PP_ONE - pp_pos;
        if (a < 0 || a >= number_of_slides || a == center_index || d <= -2 * PP_ONE)
            continue;
        struct pp_box b = pp_place(d);
        /* off to their sides as the page comes */
        b.x += (a < center_index ? -1 : 1) * (pp_opened * 5 >> 10);
        if (b.x < LCD_WIDTH && b.x + b.w > 0)
            pp_picture(surface(a), &b, pp_style == UI_PAPAYA_DIAL ? b.w
                       : pp_style == UI_PAPAYA_POSTER ? 168 : DISPLAY_WIDTH);
    }
    const int d = center_index * PP_ONE - pp_pos;
    if (d <= -2 * PP_ONE || d >= 3 * PP_ONE)
        return;
    struct pp_box b = pp_place(d);
    int side = pp_style == UI_PAPAYA_DIAL ? b.w
             : pp_style == UI_PAPAYA_POSTER ? 168 : DISPLAY_WIDTH;
    if (pp_opened)
    {
        const struct pp_box p = pp_page_cover();
        b.x = pp_lerp(b.x, p.x, pp_opened);
        b.y = pp_lerp(b.y, p.y, pp_opened);
        b.w = pp_lerp(b.w, p.w, pp_opened);
        b.h = pp_lerp(b.h, p.h, pp_opened);
        b.r = pp_lerp(b.r, p.r, pp_opened);
        side = pp_lerp(side, p.w, pp_opened);
    }
    pp_picture(surface(center_index), &b, side);
}

/* a line of text in a place, cut at its sides, moved by the line that
   scrolls there, if one is named */
static void pp_line(int x, int y, int w, int font, unsigned colour, const char *str,
                    int scrolls)
{
    const int height = rb->font_get(font)->height; /* unsigned there */
    if (y < 0 || y >= LCD_HEIGHT || x >= LCD_WIDTH || x + w <= 0)
        return;
    struct viewport *const last = rb->lcd_set_viewport(NULL);
    rb->lcd_set_viewport(last);
    struct viewport vp = *last;
    vp.x = MAX(x, 0);
    vp.y = y;
    vp.width = MIN(x + w, LCD_WIDTH) - vp.x;
    vp.height = MIN(height, LCD_HEIGHT - y);
    vp.font = font;
    rb->lcd_set_viewport(&vp);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_set_foreground(colour);
    rb->lcd_putsxy(x - vp.x + (scrolls >= 0 ? get_scroll_line_offset(scrolls) : 0),
                   0, str);
    rb->lcd_set_viewport(last);
}

/* and one cut with an ellipsis; its width */
static int pp_fitted(int x, int y, int w, int font, unsigned colour, const char *str,
                     bool centred)
{
    char buf[MAX_PATH];
    rb->lcd_setfont(font);
    str = fit_text(str, font, w, buf, sizeof(buf));
    const int width = rb->lcd_getstringsize(str, NULL, NULL);
    rb->lcd_setfont(FONT_UI);
    pp_line(centred ? x + (w - width) / 2 : x, y, width + 1, font, colour, str, -1);
    return width;
}

/* the album in the middle under the row, moved down by off */
static void pp_album_info(int off)
{
    char count[24];
    const char *const name = get_album_name(center_index);
    const char *const artist = get_album_artist_shown(center_index);
    rb->snprintf(count, sizeof(count), "%d/%d", center_index + 1, number_of_slides);
    rb->lcd_setfont(panel_small_font);
    const int count_w = rb->lcd_getstringsize(count, NULL, NULL);
    const struct papaya_canvas c = pp_canvas();
    const int font = pp_style == UI_PAPAYA_TILES ? FONT_UI
                   : pp_style == UI_PAPAYA_POSTER ? pp_poster_font : pp_title_font;
    const int x = pp_style == UI_PAPAYA_TILES ? 26 : 14;
    const int w = pp_style == UI_PAPAYA_TILES ? 296 - 14 - count_w - 40 : 292;

    /* the name, which scrolls if it's too long */
    static int shown_album = -1, shown_style = -1;
    rb->lcd_setfont(font);
    if (shown_album != center_index || shown_style != pp_style)
    {
        set_scroll_line_in(name, PF_SCROLL_ALBUM, w, pp_style == UI_PAPAYA_DIAL);
        set_scroll_line_in("", PF_SCROLL_ARTIST, w, false);
        shown_album = center_index;
        shown_style = pp_style;
    }
    rb->lcd_setfont(FONT_UI);

    switch (pp_style)
    {
        case UI_PAPAYA_TILES:
        {
            const int y = 176 + off, pill = count_w + 24;
            papaya_fill(&c, 12, y, 296, 52, 20, pp_c[UI_PAPAYA_CARD]);
            papaya_fill(&c, 308 - 11 - pill, y + 11, pill, 30, 15, pp_c[UI_PAPAYA_PILL]);
            pp_line(308 - 11 - pill + 12, y + 17, count_w, panel_small_font,
                    pp_c[UI_PAPAYA_ON_PILL], count, -1);
            pp_line(x, y + 5, w, font, pp_c[UI_PAPAYA_TEXT], name, PF_SCROLL_ALBUM);
            pp_fitted(x, y + 28, w, panel_small_font, pp_c[UI_PAPAYA_SMALL], artist, false);
            break;
        }
        case UI_PAPAYA_POSTER:
        {
            pp_line(x, 146 + off, w, font, pp_c[UI_PAPAYA_TEXT], name, PF_SCROLL_ALBUM);
            /* the number, large and pale, in the corner */
            rb->lcd_setfont(pp_poster_font);
            const int large_w = rb->lcd_getstringsize(count, NULL, NULL);
            rb->lcd_setfont(FONT_UI);
            pp_line(306 - large_w, 190 + off, large_w, pp_poster_font,
                    papaya_mix(pp_c[UI_PAPAYA_GROUND], pp_c[UI_PAPAYA_TEXT], 18), count, -1);
            pp_fitted(x, 190 + off, w - large_w - 10, FONT_UI, pp_c[UI_PAPAYA_ACCENT],
                      artist, false);
            break;
        }
        default:
        {
            pp_line(x, 169 + off, w, font, pp_c[UI_PAPAYA_TEXT], name, PF_SCROLL_ALBUM);
            pp_fitted(x, 199 + off, w, panel_small_font, pp_c[UI_PAPAYA_ACCENT], artist,
                      true);
            /* how far along, as the wheel turns */
            const int track = 96, thumb = MAX(track / number_of_slides, 14);
            const int at = number_of_slides > 1
                ? (int)((int64_t)(track - thumb) * pp_pos / ((number_of_slides - 1) * (int64_t)PP_ONE))
                : 0;
            papaya_fill(&c, (LCD_WIDTH - track) / 2, 226 + off, track, 5, 2,
                        pp_c[UI_PAPAYA_TRACK]);
            papaya_fill(&c, (LCD_WIDTH - track) / 2 + fbound(0, at, track - thumb),
                        226 + off, thumb, 5, 2, pp_c[UI_PAPAYA_PILL]);
            break;
        }
    }
}

/* A name in two lines at the most, broken at a space; the row under it */
static int pp_wrapped(int x, int y, int w, int pitch, unsigned colour, const char *name)
{
    char first[MAX_PATH];
    rb->lcd_setfont(FONT_UI);
    size_t cut = 0;
    if (rb->lcd_getstringsize(name, NULL, NULL) > w)
        for (size_t i = 1; name[i] && i < sizeof(first) - 1; i++)
        {
            if (name[i] != ' ')
                continue;
            rb->memcpy(first, name, i);
            first[i] = '\0';
            if (rb->lcd_getstringsize(first, NULL, NULL) > w)
                break;
            cut = i;
        }
    if (cut)
    {
        rb->memcpy(first, name, cut);
        first[cut] = '\0';
        pp_fitted(x, y, w, FONT_UI, colour, first, false);
        name += cut + 1;
        y += pitch;
    }
    pp_fitted(x, y, w, FONT_UI, colour, name, false);
    return y + pitch;
}

/* an album's page but for its cover: its names under that, its songs in cards
   beside it, off to the right */
#define PP_ROWS      5
#define PP_ROW_PITCH 40
#define PP_ROW_H     37
static void pp_page(int off, bool loading)
{
    const struct papaya_canvas c = pp_canvas();
    const int album = center_index;
    char line[48];
    int y = pp_wrapped(12 - off, 143, 104, 21, pp_c[UI_PAPAYA_TEXT],
                       get_album_name(album));
    pp_fitted(12 - off, y + 3, 104, panel_small_font, pp_c[UI_PAPAYA_ACCENT],
              get_album_artist_shown(album), false);
    y += 3 + 18;
    if (loading || pf_tracks.cur_idx != album)
    {
        if (loading)
            pp_fitted(124, 126, 184, FONT_UI, pp_c[UI_PAPAYA_SMALL], rb->str(LANG_WAIT),
                      true);
        return;
    }
    /* "2019 · 5 songs" */
    const int year = album_shown_year(album);
    const int len = year > 0 ? rb->snprintf(line, sizeof(line), "%d · ", year) : 0;
    rb->snprintf(line + len, sizeof(line) - len,
                 rb->plural_str(pf_tracks.count, LANG_ALBUM_SONGS_ONE,
                                LANG_ALBUM_SONGS_FEW, LANG_ALBUM_SONGS_MANY),
                 pf_tracks.count);
    pp_fitted(12 - off, y, 104, panel_small_font, pp_c[UI_PAPAYA_SMALL], line, false);

    for (int i = 0; i < pf_tracks.list_visible; i++)
    {
        const int track = pf_tracks.list_start + i;
        if (track >= pf_tracks.count)
            break;
        const bool selected = track == pf_tracks.sel;
        const int x = 124 + off, top = 38 + i * PP_ROW_PITCH;
        papaya_fill(&c, x, top, 184, PP_ROW_H, 14,
                    pp_c[selected ? UI_PAPAYA_PILL : UI_PAPAYA_CARD]);
        const int text_y = top + (PP_ROW_H - (int)rb->font_get(FONT_UI)->height) / 2;
        if (!selected)
        {
            pp_fitted(x + 13, text_y, 158, FONT_UI, pp_c[UI_PAPAYA_TEXT],
                      get_track_name(track), false);
            continue;
        }
        /* its length, and its name scrolling if it's too long */
        int room = 158;
        const int secs = pf_tracks.index[track].length;
        if (secs > 0)
        {
            if (secs >= 3600)
                rb->snprintf(line, sizeof(line), "%d:%02d:%02d", secs / 3600,
                             secs / 60 % 60, secs % 60);
            else
                rb->snprintf(line, sizeof(line), "%d:%02d", secs / 60, secs % 60);
            rb->lcd_setfont(panel_small_font);
            const int width = rb->lcd_getstringsize(line, NULL, NULL);
            rb->lcd_setfont(FONT_UI);
            pp_line(x + 184 - 13 - width, top + (PP_ROW_H - (int)rb->font_get(panel_small_font)->height) / 2,
                    width, panel_small_font, pp_c[UI_PAPAYA_ON_PILL], line, -1);
            room -= width + 8;
        }
        if (pf_tracks.sel != pf_tracks.last_sel)
        {
            set_scroll_line_in(get_track_name(track), PF_SCROLL_TRACK, room, false);
            pf_tracks.last_sel = pf_tracks.sel;
        }
        pp_line(x + 13, text_y, room, FONT_UI, pp_c[UI_PAPAYA_ON_PILL],
                get_track_name(track), PF_SCROLL_TRACK);
    }
    /* where the list is */
    if (pf_tracks.count > pf_tracks.list_visible)
    {
        const int track = PP_ROWS * PP_ROW_PITCH - 3;
        const int thumb = MAX(track * pf_tracks.list_visible / pf_tracks.count, 16);
        papaya_fill(&c, 313 + off, 38 + (track - thumb) * pf_tracks.list_start
                                / (pf_tracks.count - pf_tracks.list_visible),
                    3, thumb, 1, pp_c[UI_PAPAYA_PILL]);
    }
}

/* the lines and cards over the covers of a frame */
static void pp_text(bool loading)
{
    /* the names of the row go down as the page comes, its own come in */
    if (pp_opened < PP_ONE * 3 / 4)
        pp_album_info(pp_opened * 5 >> 11);
    if (pp_opened > 0)
        pp_page((PP_ONE - pp_opened) * 13 >> 12, loading);
    rb->lcd_set_drawmode(DRMODE_SOLID);
}

/* The theme's title bar, drawn by the core in the theme's colours: kept as how
   much of the text's colour each pixel has, of 64 */
static void pp_bar_kept(void)
{
    const int ground = (rb->global_settings->bg_color >> 5) & 63;
    const int ink = (rb->ui_colour(UI_COLOUR_TEXT) >> 5) & 63;
    const int range = ink == ground ? 1 : ink - ground;
    for (int i = 0; i < skin_bar_rows * LCD_WIDTH; i++)
        skin_bar[i] = fbound(0, (((skin_bar[i] >> 5) & 63) - ground) * 64 / range, 64);
}

static void pp_bar(int rows)
{
    const unsigned ground = pp_c[UI_PAPAYA_GROUND], ink = pp_c[UI_PAPAYA_TEXT];
    for (int i = 0; i < rows * LCD_WIDTH; i++)
        buffer[i] = skin_bar[i] ? papaya_mix(ground, ink, skin_bar[i]) : ground;
}

/* a song of the page chosen, on to Now Playing: the cover glides there */
static void pp_leave_for_wps(void)
{
    if (!pp_on)
        return;
    const struct pp_box b = pp_page_cover();
    const short from[5] = { b.x, b.y, b.w, b.h, b.r };
    rb->transition_begin_glide(from);
}

/* as Cover Flow opens and ends */
static void pp_init(void)
{
    pp_on = rb->global_settings->ui_theme == UI_THEME_PAPAYA;
    pp_style = rb->global_settings->papaya_style;
    pp_open = pp_opened = 0;
    if (pp_on)
        panel.rows = PP_ROWS;
}

static void pp_fonts(bool load)
{
    if (!pp_on)
        return;
    if (load)
    {
        const int glyphs = rb->global_settings->glyphs_to_cache;
        int id = rb->font_load_ex(FONT_DIR "/Papaya-Title.fnt", 0, glyphs);
        pp_title_font = id >= 0 ? id : FONT_UI;
        id = pp_style == UI_PAPAYA_POSTER
             ? rb->font_load_ex(FONT_DIR "/Papaya-Poster.fnt", 0, glyphs) : -1;
        pp_poster_font = id >= 0 ? id : pp_title_font;
        return;
    }
    if (pp_poster_font != pp_title_font)
        rb->font_unload(pp_poster_font);
    if (pp_title_font != FONT_UI)
        rb->font_unload(pp_title_font);
    pp_title_font = pp_poster_font = FONT_UI;
}
