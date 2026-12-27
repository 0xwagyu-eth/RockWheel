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
#ifndef _UI_THEME_H_
#define _UI_THEME_H_

#include <stdbool.h>
#include "config.h"

/* The look the skins don't hold: colours, list metrics and font files by
   role, one entry a theme, each with a light and a dark set. Values are read
   when used, with the theme (global_settings.ui_theme) and Dark Theme. */

#if (LCD_WIDTH == 220) && (LCD_HEIGHT == 176)
/* The iPod photo's screen: each theme has fonts and metrics of its own here
   (ui_theme.c), and skins (themes/<theme>/220x176) */
#define UI_220X176
/* Only the main menu has a pane; every other list takes the screen's width
   and opens from the main menu with the doors (transition.c doors_edge()).
   global_settings.menu_pane turns the pane and the slideshow's memory off
   (menu_theme_wide()) */
#define UI_MAIN_MENU_PANE
#elif defined(HAVE_LCD_COLOR)
/* Every theme's main menu and Music's have a pane beside the list but
   Classic (5G)'s (UI_METRIC_NO_PANE): the song's cover (menu_cover.c) or the
   photos' slideshow (menu_slideshow.c) */
#define UI_MENU_PANE
/* Classic (5G)'s USB and charging screens and Cover Flow's title bar, drawn
   by the core at the Video's places (classic5g_power.c); the iPod photo uses
   Classic's (UI_METRIC_POWER_5G 0) */
#define UI_CLASSIC_5G_POWER
/* Classic (5G)'s Settings > Brightness at the Video's places
   (brightness_strip.c); the iPod photo's is laid out as Volume Limit
   (UI_METRIC_BRIGHTNESS_5G 0) */
#define UI_CLASSIC_5G_BRIGHTNESS
#endif
/* A greyscale screen (the iPod 4G's) has none of the above and Rockbox's own
   looks. buildzip.pl packs the themes' skins and fonts, Large Lyrics' font
   among them (lyrics.c LARGE_FONT), for these screens alone; the iPod 4G has
   no Large Lyrics row (display_menu.c) */
#if (LCD_DEPTH >= 16) && (((LCD_WIDTH == 320) && (LCD_HEIGHT == 240)) \
                          || ((LCD_WIDTH == 220) && (LCD_HEIGHT == 176)))
#define UI_THEME_FONTS
#endif
/* Classic (5G), a stock 5G's look with firmware 1.3 in RockWheel Sans
   (themes/tools/make_classic5g_theme.py), on either screen */
#define UI_THEME_HAS_CLASSIC_5G
#ifdef HAVE_LCD_COLOR
/* Classic: a stock iPod classic's look with firmware 2.0.5 in Inter
   (themes/tools/make_classic7g_theme.py). Its code and files keep the name
   Classic (7G) (classic7g_*, themes/Classic-7G); a config.cfg's "classic 7g"
   reads Classic (settings.c cfg_was[]). The iPod 4G's Classic, without
   skins, keeps its own entry in ui_theme.c's table */
#define UI_CLASSIC_7G
#endif

/* Zune: a Zune's look, big light lower case words with one accent, on white
   or, with Dark Theme, on black as the player's own
   (themes/tools/make_zune_theme.py). For the 320x240 colour screens alone;
   its main menu is drawn by gui/zune_home.c */
#if defined(HAVE_LCD_COLOR) && (LCD_DEPTH == 16) \
    && (LCD_WIDTH == 320) && (LCD_HEIGHT == 240)
#define UI_THEME_HAS_ZUNE
/* Snow Leopard: a look after Mac OS X 10.6 and its iTunes, on the same
   screens (themes/tools/make_snow_leopard_theme.py) */
#define UI_THEME_HAS_SNOW_LEOPARD
/* Nothing: dot-matrix words on black or pale grey and one red, after nhphuc09's
   theme for Rockbox (themes/Nothing/README.md), on the same screens; its main
   menu has the song playing on a card at its foot */
#define UI_THEME_HAS_NOTHING
/* Glossy Slate: H0NG-MUSH1's Rockbox theme of that name, with its fonts and
   its pictures (themes/tools/make_slate_theme.py), for the same screens. A
   grey title bar, glossy blue on the selected row, a slate pane beside the
   main menu, and one beside Settings with the row's sign on a dark tile
   (gui/setting_tiles.c). Where a screen has a layout of Classic's it has
   that one (ui_theme_classic7g()) */
#define UI_THEME_HAS_SLATE
/* SNAZZY: Phil Graves's theme for Rockbox, two colours, an ink and a ground,
   which its user chooses as a pair here (themes/Snazzy/README.md). For the
   same screens */
#define UI_THEME_HAS_SNAZZY
#endif

/* in the order of the Theme row's values: global_settings.ui_theme, which
   plugins read, holds their numbers, config.cfg their names */
enum {
    UI_THEME_CLASSIC,
#ifdef UI_THEME_HAS_CLASSIC_5G
    UI_THEME_CLASSIC_5G,
#endif
    UI_THEME_MODERN,
    UI_THEME_NEO,
    UI_THEME_DIETER,
#ifdef UI_THEME_HAS_ZUNE
    UI_THEME_ZUNE,
#endif
#ifdef UI_THEME_HAS_SNOW_LEOPARD
    UI_THEME_SNOW_LEOPARD,
#endif
#ifdef UI_THEME_HAS_NOTHING
    UI_THEME_NOTHING,
#endif
#ifdef UI_THEME_HAS_SLATE
    UI_THEME_SLATE,
#endif
#ifdef UI_THEME_HAS_SNAZZY
    UI_THEME_SNAZZY,
#endif
    UI_THEME_COUNT
};

/* Classic's, where a constant is needed: the settings' defaults. Its skins
   and backdrops have the same names on either screen */
#define UI_CLASSIC_SKIN          "Classic-7G"
#define UI_CLASSIC_SKIN_DARK     UI_CLASSIC_SKIN "-Dark"
#ifdef UI_220X176
#define UI_CLASSIC_FONT          "17-Inter-Bold"
#else
#define UI_CLASSIC_FONT          "24-Inter-Bold"
#endif
#define UI_CLASSIC_BACKDROP      BACKDROP_DIR "/Classic7G_bd.bmp"
#define UI_CLASSIC_BACKDROP_DARK BACKDROP_DIR "/Classic7G_bd_dark.bmp"
/* a colour of the screen's; on a greyscale screen the level nearest the
   colour's lightness */
#ifdef HAVE_LCD_COLOR
#define UI_RGB(r, g, b) LCD_RGBPACK(r, g, b)
#elif LCD_DEPTH > 1
#define UI_RGB(r, g, b) LCD_BRIGHTNESS(((r) * 77 + (g) * 150 + (b) * 29) >> 8)
#else
#define UI_RGB(r, g, b) 0
#endif
#ifdef HAVE_LCD_COLOR
#define UI_CLASSIC_TEXT          LCD_RGBPACK(0x00, 0x00, 0x00)
#define UI_CLASSIC_GROUND        LCD_RGBPACK(0xff, 0xff, 0xff)
/* Classic's light selected row, a stock iPod classic's, between its two
   lines (ui_theme.c CLASSIC7G_LOOK) */
#define UI_CLASSIC_7G_SELECTOR_START LCD_RGBPACK(0x08, 0xa6, 0xe7)
#define UI_CLASSIC_7G_SELECTOR_END   LCD_RGBPACK(0x00, 0x65, 0xd6)
/* Classic (5G)'s selected row, a stock 5G's gradient from the row under its
   top line (the dark end, line.c selection_gradient()) to its foot. Its start
   is also the light ui_theme_dark_caret() measures against */
#define UI_CLASSIC_SELECTOR_START LCD_RGBPACK(0x5a, 0x9a, 0xef)
#define UI_CLASSIC_SELECTOR_END  LCD_RGBPACK(0x29, 0x69, 0xd6)
#define UI_CLASSIC_SELECTOR_TEXT LCD_RGBPACK(0xff, 0xff, 0xff)
#else
/* a greyscale screen's own: black on white, the selected row inverted, as the
   lists draw it there (viewport.c FG_FALLBACK, list.c STYLE_INVERT) */
#define UI_CLASSIC_TEXT          LCD_DEFAULT_FG
#define UI_CLASSIC_GROUND        LCD_DEFAULT_BG
#define UI_CLASSIC_SELECTOR_START LCD_DEFAULT_FG
#define UI_CLASSIC_SELECTOR_END  LCD_DEFAULT_FG
#define UI_CLASSIC_SELECTOR_TEXT LCD_DEFAULT_BG
#endif
/* the list's text, ground and selected row as the theme put them in the
   settings (ui_theme_to_settings()); a greyscale screen has its own, above */
#ifdef HAVE_LCD_COLOR
#define UI_SETTINGS_TEXT           global_settings.fg_color
#define UI_SETTINGS_GROUND         global_settings.bg_color
#define UI_SETTINGS_SELECTOR_START global_settings.lss_color
#define UI_SETTINGS_SELECTOR_END   global_settings.lse_color
#define UI_SETTINGS_SELECTOR_TEXT  global_settings.lst_color
#else
#define UI_SETTINGS_TEXT           UI_CLASSIC_TEXT
#define UI_SETTINGS_GROUND         UI_CLASSIC_GROUND
#define UI_SETTINGS_SELECTOR_START UI_CLASSIC_SELECTOR_START
#define UI_SETTINGS_SELECTOR_END   UI_CLASSIC_SELECTOR_END
#define UI_SETTINGS_SELECTOR_TEXT  UI_CLASSIC_SELECTOR_TEXT
#endif
/* Dark Theme as the screen shows it: never on a greyscale screen, which keeps
   black on white (ui_theme_to_settings()) whatever the setting or Night Mode
   says */
#ifdef HAVE_LCD_COLOR
#define UI_DARK_THEME global_settings.dark_theme
#else
#define UI_DARK_THEME false
#endif
#define UI_CLASSIC_TEXT_INSET    5
/* the dark ground, as in themes/tools/make_dark_theme.py */
#define UI_CLASSIC_DARK_GROUND_R 18
#define UI_CLASSIC_DARK_GROUND_G 18
#define UI_CLASSIC_DARK_GROUND_B 20
/* the status line's rows with the hairline under it, as Now Playing's
   backdrop has them: 24 on the Video, a stock 5G's
   (themes/tools/make_classic_header.py); 16 on the iPod photo, its skins'
   (themes/tools/make_classic_220x176.py) */
#ifdef UI_220X176
#define UI_CLASSIC_STATUS_ROWS   16
#else
#define UI_CLASSIC_STATUS_ROWS   24
#endif
/* The hairline over and under a group's or section's bar on the status
   line's ground (list_group_ground()), by look: lighter than the status
   line's own, so that the bar parts from a white row */
#define UI_CLASSIC_BAR_LINE      LCD_RGBPACK(180, 188, 196)
#define UI_CLASSIC_BAR_LINE_DARK LCD_RGBPACK(64, 68, 74)

enum ui_colour {
    UI_COLOUR_TEXT,
    UI_COLOUR_GROUND,
    UI_COLOUR_GROUP_TEXT,     /* a group's name and the hints */
    UI_COLOUR_GROUP_BAR,      /* a group's bar, the hint band, a cover's place */
    UI_COLOUR_GROUP_RULE,     /* the hairlines of a group's band, with UI_METRIC_GROUP_BAR 2 */
    UI_COLOUR_VALUE,          /* a value, a year or a number before a name */
    UI_COLOUR_VALUE_SELECTED,
    UI_COLOUR_INITIAL_BOX,    /* Quick Scroll's */
    UI_COLOUR_SCROLLBAR_EDGE,
    UI_COLOUR_SEARCH_SECOND,  /* Search's grey text */
    UI_COLOUR_SEARCH_FIELD,
    UI_COLOUR_SEARCH_RULE,
    UI_COLOUR_SEARCH_DIM,     /* a letter no name continues with */
    UI_COLOUR_SELECTOR_START, /* the selected row's start; end = start for a flat one */
    UI_COLOUR_SELECTOR_END,
    UI_COLOUR_SELECTOR_TEXT,
    UI_COLOUR_QUIET,          /* a chevron off the selection, a song's number */
    UI_COLOUR_LEAD,           /* a year or a number before a name */
    UI_COLOUR_BITRATE,        /* Now Playing's bitrate after the format's name */
    UI_COLOUR_RATING_UNSET,   /* Now Playing's unset star, in a theme with a tone */
    UI_COLOUR_SPLASH_FILL,    /* a message's plaque and its text, with UI_METRIC_SPLASH_RADIUS */
    UI_COLOUR_SPLASH_TEXT,
    UI_COLOUR_HINT_TEXT,
    UI_COLOUR_HINT_BAND,
    UI_COLOUR_SCROLLBAR_THUMB, /* of a capsule */
    UI_COLOUR_INITIAL_TEXT,   /* Quick Scroll's letter */
    UI_COLOUR_COVER_TILE,     /* a cover's place without a cover, under its note */
    UI_COLOUR_NOTE_TOP,       /* that note, from its top row to its foot */
    UI_COLOUR_NOTE_FOOT,
    UI_COLOUR_ACCENT,         /* a mark before a name, the speaker, Search's caret */
    UI_COLOUR_ROW_RULE,       /* the hairline under a row */
    UI_COLOUR_SWITCH_ON,
    UI_COLOUR_SWITCH_OFF,
    UI_COLOUR_SCROLLBAR_LINE, /* the track of a scrollbar that is a line */
    UI_COLOUR_LYRICS_DIM,     /* lyrics' lines not sung now, with UI_METRIC_LYRICS_DIM */
    UI_COLOUR_RING_TRACK,     /* the disk's ring's part not used, with UI_METRIC_RING_TRACK */
    UI_COLOUR_GROUP_NAME,     /* a group's name on its band, with UI_METRIC_GROUP_BAR 2 */
    UI_COLOUR_SETTINGS_SELECTOR, /* Settings' selected row, with UI_METRIC_SETTINGS_SELECTION */
    /* the signal colour of a theme with UI_METRIC_SELECTION_SIGNAL, the
       user's enum ui_signal_colour (ui_theme_signal()) */
    UI_COLOUR_SIGNAL,
    /* Quick Scroll's letter cut into a key (a skin picture labelled qskey):
       its top and left walls' shade and lower right's lit lip; its floor is
       UI_COLOUR_INITIAL_TEXT */
    UI_COLOUR_INITIAL_SHADE,
    UI_COLOUR_INITIAL_LIP,
    /* Search's recessed slot with UI_METRIC_SEARCH_KEYS: its lit lip, under
       the top wall UI_COLOUR_SEARCH_RULE, on the floor UI_COLOUR_SEARCH_FIELD */
    UI_COLOUR_SEARCH_LIP,
    /* the ticks round the disk's ring, with UI_METRIC_RING_TICKS */
    UI_COLOUR_RING_TICK,
    UI_COLOUR_RING_TICK_MINOR,
    /* the explicit badge after a song's name with UI_METRIC_EXPLICIT_BADGE;
       on the selected row the selection's text colour */
    UI_COLOUR_BADGE,
    /* the rule over the hints across their band, with UI_METRIC_HINT_RULE 2 */
    UI_COLOUR_HINT_RULE,
    /* a gradient selection's top row and its last, with
       UI_METRIC_SELECTION_LINES (line.c selection_gradient()) */
    UI_COLOUR_SELECTOR_TOP_LINE,
    UI_COLOUR_SELECTOR_FOOT_LINE,
    /* every other row's ground, with UI_METRIC_ROW_STRIPE */
    UI_COLOUR_ROW_STRIPE,
    UI_COLOUR_COUNT
};

enum ui_metric {
    UI_METRIC_ROW_HEIGHT,     /* 0: the list font's cell */
    UI_METRIC_TEXT_INSET,
    UI_METRIC_INITIAL_OPACITY, /* Quick Scroll's box, in 16ths; by look */
    UI_METRIC_INITIAL_HEIGHT,
    UI_METRIC_INITIAL_MARGIN,
    /* a message (splash): 0 for the ground's colour in a frame, else a plaque
       in its own two colours, corners of this radius, padded by the next two */
    UI_METRIC_SPLASH_RADIUS,
    UI_METRIC_SPLASH_PAD_X,
    UI_METRIC_SPLASH_PAD_Y,
    /* Now Playing's status line with its hairline, in rows: Fill shades it in
       a theme with a tone, and a %Cr cover's room starts under it */
    UI_METRIC_STATUS_ROWS,
    /* Cover Flow's tracks: their album and artist on the panel's own ground
       over a hairline, apart from the selection's colours */
    UI_METRIC_PANEL_HEAD_PLAIN,
    UI_METRIC_CHEVRON_MARGIN,
    UI_METRIC_LEAD_GAP,
    UI_METRIC_VALUE_MARGIN,
    UI_METRIC_VALUE_MARGIN_CHEVRON,
    UI_METRIC_VALUE_GAP,
    /* Unread: a setting's value always shows whole (menu.c). Kept so that the
       metrics after it keep their numbers, which plugins use */
    UI_METRIC_VALUE_CUT,
    UI_METRIC_HINT_X,
    UI_METRIC_HINT_TOP,
    UI_METRIC_HINT_PITCH,
    /* a row of two lines */
    UI_METRIC_NAME_PART_CUT,
    UI_METRIC_SUBLINE_GAP,
    UI_METRIC_NAME_TEXT_DY,
    UI_METRIC_SUBLINE_TOP_DY,
    UI_METRIC_ROW_COVER_GAP,
    /* an album's header */
    UI_METRIC_HEADER_COVER_TOP,
    UI_METRIC_HEADER_COVER_GAP,
    UI_METRIC_HEADER_TEXT_MARGIN,
    UI_METRIC_HEADER_NAME_TOP,
    UI_METRIC_HEADER_NAME_LEADING,
    UI_METRIC_HEADER_ARTIST_GAP,
    UI_METRIC_HEADER_COUNTS_GAP,
    UI_METRIC_HEADER_FOOT,
    UI_METRIC_HEADER_COVER_RADIUS,
    UI_METRIC_HEADER_COVER_SIZE, /* its cover's side, 0 for 60 */
    UI_METRIC_HEADER_CENTRED, /* an album's header in the middle of its rows' height, not at their top */
    /* the selected row: 0 for a bar of the row's width, else a rounded
       rectangle of this radius inset from the row's sides (and top and foot) */
    UI_METRIC_SELECTION_RADIUS,
    UI_METRIC_SELECTION_INSET_X,
    UI_METRIC_SELECTION_INSET_Y,
    UI_METRIC_CHEVRON_ALL,    /* on every row that leads on, not the selected one alone */
    UI_METRIC_CHEVRON_ON_PLAY, /* on the main menu's row that plays, as a stock iPod's Now Playing */
    UI_METRIC_PANE_LEFT,      /* the main menu's pane's first column; 0: where the list beside it ends */
    /* a row's right end: 0 for the default layout, else its distance from
       the screen's edge, where a value or the speaker ends; ROW_RIGHT_GAP
       the gaps before a chevron and between them (line.c row_right()) */
    UI_METRIC_ROW_RIGHT,
    UI_METRIC_ROW_RIGHT_GAP,
    UI_METRIC_SCROLLBAR_CAPSULE, /* 0 the theme's scrollbar, else a capsule this wide in the gutter */
    /* a group's name: 0 small and low in its row; 1 on a bar of the status
       line's ground (list_group_ground()); 2 a row-high band with hairlines,
       the name in the group's font; 3 no bar, in the group's font and accent */
    UI_METRIC_GROUP_BAR,
    UI_METRIC_LEAD_COLUMN,    /* the least width of the numbers' column before names, 0 none */
    UI_METRIC_SUBLINE_INK,    /* a second line starts where its name's ink does, not its cell */
    /* a 1 px line over the hints: 1 as wide as their text
       (UI_COLOUR_SEARCH_RULE), 2 across their band (UI_COLOUR_HINT_RULE) */
    UI_METRIC_HINT_RULE,
    UI_METRIC_ROW_TEXT_DY,    /* a name's shift from the middle of a row of one line */
    UI_METRIC_COVER_RADIUS,   /* Now Playing's covers' corners, 0 for square */
    UI_METRIC_ROW_COVER_RADIUS, /* a row's cover's or tile's corners, 0 for square */
    /* 1 a hairline under each row not selected, from its name's start; 2 under
       rows of two lines alone, as a stock iPod classic's */
    UI_METRIC_ROW_RULE,
    UI_METRIC_SCROLLBAR_LINE, /* a 1 px line on a track, this far from the list's end */
    UI_METRIC_SWITCHES,       /* On and Off at the row's end: 1 Modern's switch,
                                 2 Dieter's key with its lamp (line_draw_switch()) */
    UI_METRIC_ACCENT_MARKS,   /* the speaker and the marks before names in the accent */
    UI_METRIC_MENU_MARKS,     /* Music's rows each with its mark */
    UI_METRIC_SEARCH_RADIUS,  /* Search's field rounded where the selection is square */
    UI_METRIC_LYRICS_DIM,     /* lyrics' other lines in the theme's grey, not half way to the ground */
    /* the selected row one colour, all on it in the selection's text colour
       (marks, speaker, the scrollbar's thumb beside it, a switch's ring) */
    UI_METRIC_SELECTION_INK,
    UI_METRIC_PLAYING_SUBLINE, /* the playing song's second line in the accent */
    /* a list with covers: its covers' and coverless rows' inset from the
       list's edge; 0 for the text's inset */
    UI_METRIC_ROW_COVER_INSET,
    UI_METRIC_RING_TRACK,     /* the disk's ring's track in the theme's colour, not the ground's */
    /* with UI_METRIC_ROW_RIGHT: the chevron's right edge this far from the
       row's end, and the value as much nearer; 0 for CHEVRON_MARGIN */
    UI_METRIC_CHEVRON_INSET,
    /* Settings' selected row (LIST_SELECTION_SETTINGS) in
       UI_COLOUR_SETTINGS_SELECTOR, its name in the accent, the rest unselected */
    UI_METRIC_SETTINGS_SELECTION,
    /* with UI_METRIC_SCROLLBAR_CAPSULE: the least columns between the
       selection's end and the shown capsule (list.c); 0 for the inset's */
    UI_METRIC_SCROLLBAR_GAP,
    /* Unread: no theme has the selection dot. Kept so that the metrics after
       it keep their numbers, which plugins use */
    UI_METRIC_SELECTION_DOT,
    /* with GROUP_BAR 0: a UI_COLOUR_GROUP_RULE hairline on a group's last row,
       its name this many rows over it */
    UI_METRIC_GROUP_HAIRLINE,
    /* with UI_METRIC_SCROLLBAR_LINE, its thumb's width, 0 for a pixel */
    UI_METRIC_SCROLLBAR_THUMB_W,
    /* the pane as a recess: its left wall's shadow over the cover, its first
       column this many percent to black, its second half that; 0 none */
    UI_METRIC_PANE_SHADE,
    /* the disk's ring (%nR) in a printed scale of 60 ticks (dieter_glyphs.h),
       its viewport as large as they are */
    UI_METRIC_RING_TICKS,
    /* Search's field a recessed slot, its letters on round keys
       (dieter_glyphs.h, music_search.c) */
    UI_METRIC_SEARCH_KEYS,
    /* a message plaque's top row this many percent to white, 0 none */
    UI_METRIC_SPLASH_HIGHLIGHT,
    /* Now Playing's and the pane's covers behind glass (cover_glass()) */
    UI_METRIC_COVER_GLASS,
    /* the selected name, and a value beside it, in UI_COLOUR_SIGNAL on its
       band; its subline in its own tone */
    UI_METRIC_SELECTION_SIGNAL,
    /* Settings' rows two lines tall, a value under the name and a switch
       centred at the right margin (menu.c); no theme sets it to 1 */
    UI_METRIC_SETTINGS_TWO_LINES,
    /* the list's shadow over the main menu's pane, as a stock iPod classic's
       (menu_cover.c): percent of stock's strength; 0 none */
    UI_METRIC_PANE_SHADOW,
    /* 1: an explicit song's name gets the explicit badge (line.c) with
       Explicit Badge on, where its font's capitals are tall enough */
    UI_METRIC_EXPLICIT_BADGE,
    /* 1: no pane beside the menus, every list across the screen
       (menu_theme_wide()), and none of the pane cover's memory taken */
    UI_METRIC_NO_PANE,
    /* 1: an album's name in its header (album_header.c) in one line cut with
       "…", the header always three rows, as a stock 5G's */
    UI_METRIC_HEADER_ONE_LINE,
    /* 1: a one-line row's value and lead move with its name by
       UI_METRIC_ROW_TEXT_DY (line.c); 0 only the name moves */
    UI_METRIC_VALUES_WITH_NAME,
    /* 1: the hint band across the whole width, the scrollbar ending with the
       rows; 0 beside the scrollbar (list.c) */
    UI_METRIC_HINT_WIDE,
    /* 1: a stock 5G's thumb, its rows lighter and darker in turn over 11
       rows, at least 3 px long; 0 at least as long as the track is wide */
    UI_METRIC_SCROLLBAR_RIPPLE,
    /* Quick Scroll's box (line.c) at least this wide, its letter centred by
       its ink, as 1.3's; 0 at least as wide as high, centred by advance */
    UI_METRIC_INITIAL_WIDTH,
    UI_METRIC_INITIAL_RADIUS, /* its corners' radius, 1 to 15; 0 for 11 */
    UI_METRIC_INITIAL_FLAT,   /* 1: its rows one tone, no lit top or dark foot */
    /* 1: a gradient selection dithered by a 4x4 ordered dither by screen
       position (line.c), as a stock 5G's; 0 each row one colour */
    UI_METRIC_SELECTION_DITHER,
    /* 1: About as a stock 5G's list (about_screen.c); 0 its cards */
    UI_METRIC_ABOUT_LIST,
    /* 1: the USB and charging screens as a stock 5G's (classic5g_power.c);
       0 the theme's own (usb_screen.c, classic_power.c) */
    UI_METRIC_POWER_5G,
    /* 1: Cover Flow opens from a list beside the pane with the doors
       (transition_open(), doors_edge()); 0 without them */
    UI_METRIC_COVERFLOW_STOCK,
    /* 1: Settings > Brightness as a stock 5G's (brightness_strip.c,
       classic5g_brightness_art.h); 0 laid out as Volume Limit */
    UI_METRIC_BRIGHTNESS_5G,
    /* the lyrics' line pitch: the larger of this and their font's height
       (lyrics.c); 0 the font's height */
    UI_METRIC_LYRICS_PITCH,
    /* 1: Select in Now Playing cycles the views in a stock 5G's order (wps.c
       next_display_mode()); 0 RockWheel's */
    UI_METRIC_NP_ORDER_5G,
    /* 1: a gradient selection between two lines, as a stock iPod classic's
       (line.c selection_gradient()); 0 as Classic (5G)'s */
    UI_METRIC_SELECTION_LINES,
    /* 1: the pane shows the skin's cover alone, taking neither the crisp
       cover's memory nor Moving Cover's frames (menu_cover.c); no Moving Cover row */
    UI_METRIC_PANE_PLAIN_COVER,
    /* 1: a stock iPod classic's capsule thumb that fades (list.c): shown as a
       list opens or moves, it stays 0.42 s and fades in 0.45 s, at least 38 px;
       the Scrollbar row then has kinds (scrollbar_look) */
    UI_METRIC_SCROLLBAR_FADE,
    /* 1: the radio's screen as a stock iPod classic's (radio_skin.c) */
    UI_METRIC_RADIO_7G,
    /* 1: the skin's %s lines scroll as a stock 5G's title with 1.3: 27 px gap,
       4 px every 141 ms, 5 s still (skin_render.c np_marquee) */
    UI_METRIC_NP_MARQUEE,
    /* 1: the hint band as a stock iPod classic's Settings pane
       (classic7g_hint_art.h, list.c list_draw_hint()); 0 a plain band */
    UI_METRIC_HINT_PANE,
    /* Now Playing's views slide as a stock iPod's (wps.c view_slide(),
       transition.c transition_begin_view()): 1 a 5G's with 1.3, in 300 ms
       slow at both ends; 2 a classic's with 2.0.5, in 270 ms slowing to its
       end; 0 at once. The bar's views slide from UI_METRIC_NP_STRIP_TOP, the
       large cover's and lyrics' from UI_METRIC_NP_PAGE_TOP */
    UI_METRIC_NP_SLIDE,
    UI_METRIC_NP_STRIP_TOP,
    UI_METRIC_NP_PAGE_TOP,
    /* 1: a list's rows reach its foot, as a classic's with 2.0.5: the spare
       pixels go one each to the first rows (gui/bitmap/list.c); 0 equal rows */
    UI_METRIC_ROW_SPREAD,
    /* Zune's lists: the selected row has no band but a bar of the accent, as
       wide as this, at the screen's edge; its name in the selection's text
       colour and the other rows' in UI_COLOUR_QUIET, menus' rows in lower
       case (gui_synclist.lower_case), and no chevrons. 0 for a band */
    UI_METRIC_SELECTION_EDGE,
    /* 1: in a list across the screen every other row not selected on
       UI_COLOUR_ROW_STRIPE, down to the list's foot past its last row, as
       iTunes' lists: Snow Leopard's. 0 for one ground */
    UI_METRIC_ROW_STRIPE,
    /* 1: a gradient selection glossy, as Glossy Slate's (line.c
       selection_gloss()): from the start's colour to SELECTOR_TOP_LINE's
       45 % down, at once SELECTOR_FOOT_LINE's a tenth further, and on to the
       end's; its first row lit and its last a darker line */
    UI_METRIC_SELECTION_GLOSS,
    /* the side covers have in their rows, taken from LINE_COVER_SIZE's as
       they are drawn, and the least height of a row of two lines; 0 for
       LINE_COVER_SIZE (line_cover_size()) */
    UI_METRIC_ROW_COVER_SIZE,
    /* 1: Settings' lists beside the pane, which has the selected row's name,
       sign and value (gui/setting_tiles.h); 0 across the screen */
    UI_METRIC_SETTINGS_PANE,
    UI_METRIC_COUNT
};

enum ui_font {
    UI_FONT_LIST,
    UI_FONT_HINT,
    UI_FONT_LEAD,
    UI_FONT_VALUE,
    UI_FONT_SUBLINE,
    UI_FONT_HEADER_ARTIST,
    UI_FONT_HEADER_COUNTS,
    UI_FONT_MENU_VALUE,   /* a setting's value at its row's right */
    UI_FONT_GROUP,        /* a group's name */
    UI_FONT_INITIAL,
    /* a theme's own, NULL for the list's; the theme's skin loads these files */
    UI_FONT_HEADER_NAME,  /* an album's name over its songs */
    UI_FONT_COUNT
};

#define UI_SCROLLBAR_THUMB_STEPS 10

/* The colours of a theme with a tone. Multicolor, first as in macOS, is a
   colour a section (enum ui_section) */
enum ui_tone_colour {
    UI_TONE_MULTICOLOR,
    UI_TONE_RED, UI_TONE_YELLOW, UI_TONE_GREEN, UI_TONE_TEAL, UI_TONE_BLUE,
    UI_TONE_PURPLE, UI_TONE_PINK, UI_TONE_ORANGE, UI_TONE_DESERT,
    UI_TONE_OLIVE, UI_TONE_GLACIER, UI_TONE_DEEP_BLUE, UI_TONE_BURGUNDY,
    UI_TONE_COUNT
};
#define UI_TONE_DEFAULT UI_TONE_MULTICOLOR

/* Classic's colours, macOS's accent colours. Read and written by name, so a
   colour's number may move */
enum ui_accent_colour {
    UI_ACCENT_MULTICOLOR,
    UI_ACCENT_BLUE, UI_ACCENT_PURPLE, UI_ACCENT_PINK, UI_ACCENT_HOT_PINK,
    UI_ACCENT_RED, UI_ACCENT_ORANGE, UI_ACCENT_YELLOW, UI_ACCENT_GREEN,
    UI_ACCENT_GRAPHITE,
    UI_ACCENT_COUNT
};
#define UI_ACCENT_DEFAULT UI_ACCENT_BLUE

/* Dieter's signal colours, each with a light and a dark value (ui_theme.c) */
enum ui_signal_colour {
    UI_SIGNAL_ORANGE, UI_SIGNAL_RED, UI_SIGNAL_YELLOW, UI_SIGNAL_GREEN,
    UI_SIGNAL_COUNT
};
#define UI_SIGNAL_DEFAULT UI_SIGNAL_ORANGE

/* Zune's accents, as its user chooses among them */
enum ui_zune_colour {
    UI_ZUNE_MAGENTA, UI_ZUNE_ORANGE, UI_ZUNE_BLUE, UI_ZUNE_LIME,
    UI_ZUNE_PURPLE, UI_ZUNE_RED,
    UI_ZUNE_COUNT
};
#define UI_ZUNE_DEFAULT UI_ZUNE_MAGENTA

/* SNAZZY's pairs of colours (snazzy_palette.h), as its user chooses among them */
enum ui_snazzy_colour {
    UI_SNAZZY_GRAPHITE, UI_SNAZZY_PINK, UI_SNAZZY_GREEN, UI_SNAZZY_BLUE,
    UI_SNAZZY_ORANGE, UI_SNAZZY_PURPLE,
    UI_SNAZZY_COUNT
};
#define UI_SNAZZY_DEFAULT UI_SNAZZY_GRAPHITE

/* What the shown screen belongs to, as an app on a Mac; Multicolor gives each
   its own colour. The first three are the database's kinds of track
   (tagcache.h); the main menu, Settings, Extras and the rest are the
   system's */
enum ui_section {
    UI_SECTION_MUSIC, UI_SECTION_PODCASTS, UI_SECTION_AUDIOBOOKS,
    UI_SECTION_SYSTEM,
    UI_SECTION_COUNT
};

/* a scrollbar's measured colours, a column each, inner to outer, in 8-bit
   parts: its track's and its thumb's (Classic (5G)'s, a stock 5G's) */
struct ui_scrollbar_steps {
    unsigned char track[UI_SCROLLBAR_THUMB_STEPS][3];
    unsigned char thumb[UI_SCROLLBAR_THUMB_STEPS][3];
};

struct ui_theme_look {
    const char *skin;      /* the base name of its .wps, .sbs and .fms */
    const char *backdrop;
    unsigned colour[UI_COLOUR_COUNT];
    /* with selector_bevel: the selected row's top row this many percent to
       white and its last two rows to black, the last but one first; 0 leaves
       a row. All 0 for Classic's, a stock iPod's (line.c selection_gradient()) */
    signed char bevel[3];
    /* the scrollbar's track, inner then outer, in 8-bit parts: the columns
       between come from these, not from the screen's colours */
    unsigned char scrollbar_track[2][3];
    short initial_opacity;
    /* measured columns, which the scrollbar takes instead of scrollbar_track
       and scrollbar_thumb; NULL for none */
    const struct ui_scrollbar_steps *scrollbar_steps;
};

/* Now Playing's cover turned with Angled Cover (skin_display.c draw_cover()):
   of 256, the left edge's height to the space's, the right edge's to the
   left one's, and the turned width to the left edge's height; in pixels, the
   left edge out of the space towards the screen's edge and its middle below
   the space's; in 16ths of a pixel, the right edge's middle below the left's */
struct ui_cover_angle {
    short near, far, width;
    short left, drop;
    short slope;
};

struct ui_theme {
    struct ui_theme_look look[2]; /* light, dark */
    const char *list_font; /* the name the "font" setting has for font[UI_FONT_LIST] */
    bool selector_bevel;
    bool cover_colours;    /* Now Playing takes Cover Colours */
    /* The user's colour tints the flat surfaces on every screen: the ground,
       selected row, fields, tiles (a missing cover's note at its own
       lightness), hairlines, a bar's track; texts and glyphs stay. Without
       Tinted Background only the selected row */
    bool cover_tone;
    bool flat_cover;       /* Now Playing's cover is never turned; no Angled Cover row */
    /* Now Playing's progress bar has no reflection: its whole picture is its
       body, and the cover's colours give it none */
    bool flat_bar;
    /* Angled Cover is a setting of its own, angled_cover_7g, on by default as
       a stock iPod classic turns the cover */
    bool own_angled_cover;
    /* how its cover is turned; NULL for skin_display.c's default */
    const struct ui_cover_angle *cover_angle;
    /* its Music pane is the slideshow (menu_slideshow.h), the memory of two
       pictures taken with the theme */
    bool pane_slideshow;
    /* a slide between a list beside the pane and one of the whole width splits
       there, as a stock iPod classic's (transition.c) */
    bool split_slide;
    /* Classic's Colour recolours the theme's own blues by look, not Classic
       (5G)'s selection (ui_theme.c accent_update()) */
    bool accent_own;
    const char *font[UI_FONT_COUNT]; /* files, with their folder */
    short metric[UI_METRIC_COUNT];
    unsigned scrollbar_thumb[UI_SCROLLBAR_THUMB_STEPS]; /* across it */
};

const struct ui_theme *ui_theme_current(void);
/* The theme is a stock iPod's look, Classic or Classic (5G). These share what
   the table lacks: All Songs' sections, the equalizer's layout, and the
   About, volume limit, brightness and power screens. Snow Leopard, whose
   lists are laid out as Classic's, takes them too */
bool ui_theme_classic_family(void);
/* the theme takes Classic's Colour: Classic (5G), and Classic on its own
   blues (accent_own) */
bool ui_theme_classic_colour(void);
/* The status line's rows with its hairline, as the theme's backdrop has
   them, for a group bar's ground in the Classic family and for Cover Colours'
   status bar (cover_palette.c): UI_METRIC_STATUS_ROWS, else
   UI_CLASSIC_STATUS_ROWS */
int ui_theme_status_rows(void);
/* of the current theme; dark picks its look */
const struct ui_theme_look *ui_theme_look(bool dark);
/* Whether the shown look is dark, its ground dark: with Dark Theme on or in
   Night Mode's hours. Which of the theme's looks shows goes by Dark Theme
   (ui_theme_look()) */
bool ui_theme_dark(void);
unsigned ui_colour(enum ui_colour role);
int ui_metric(enum ui_metric metric);
const char *ui_font_file(enum ui_font role);
/* Cover Colours as the theme takes mode: Off in a theme that takes nothing
   from the cover */
int ui_theme_cover_colours(int mode);
/* A skin's text or mark colour as it is now. In a theme with a tone the
   skins' dense grey (UI_COLOUR_VALUE), second grey (UI_COLOUR_NOTE_TOP) and
   UI_COLOUR_ACCENT name the tone's colours; Classic's blue takes Classic's
   Colour and Dieter's orange its signal colour; else as given. A skin text
   that is to stay grey uses a grey of its own (make_neo_theme.py's CLOCK) */
unsigned ui_theme_skin_text(unsigned colour);
/* Neo's large signs' paint (glass.c) and the storage ring's arc: the selected
   row's colour in the screen's tone; under Now Playing's Fill the note's */
unsigned ui_theme_sign_paint(void);
/* a surface's colour (ground, fill, hairline) now: in the theme's tone if it
   has one, else as given */
unsigned ui_theme_surface(unsigned colour);
/* the same for a surface of Now Playing's status line, a shade of the ground
   under Cover Colours' Fill */
unsigned ui_theme_status_surface(unsigned colour);
/* the ground as the look's table has it, for a skin being read */
unsigned ui_theme_plain_ground(void);
/* Takes the user's colour (enum ui_tone_colour) and Tinted Background, at
   boot and on Select. In a theme with a tone the tables are made (one a
   section for Multicolor), the skins' viewports set, and the screen is to be
   drawn again whole; nothing is loaded */
void ui_theme_set_colour(int colour, bool tinted);
/* that colour's mark beside its name in their list, by look and quarter (0
   the top left, then clockwise): Multicolor's sections' colours or its own */
unsigned ui_theme_colour_swatch(int colour, int quarter);
/* Sets the section of the screen about to be drawn (enum ui_section): the
   main menu's screens, the lists as they open a level, Cover Flow, Now
   Playing by its track. Under Multicolor its colours, made beforehand, take
   over; true if they changed, and then the status line is to be drawn whole
   and the lists' viewports anew. With status_line the ground round the lists
   is cleared in the new tint. A cover's tone in Now Playing stays until it
   goes (ui_theme_cover_tone()) */
bool ui_theme_set_section(int section, bool status_line);
/* the section changes the colours: Multicolor, in a theme with a tone or in
   Classic */
bool ui_theme_multicolor(void);
/* Takes Classic's colour (enum ui_accent_colour) at boot and on Select. In a
   theme that takes it the selection and the rest (ui_theme_accent()) change,
   and the screen is to be drawn again whole; nothing is loaded */
void ui_theme_set_accent(int colour);
/* that colour's mark beside its name, by quarter as ui_theme_colour_swatch():
   its selection's middle, in Classic its own selection's in the look shown */
unsigned ui_theme_accent_swatch(int colour, int quarter);
/* whether the theme is in a Classic colour other than its own blue: its
   skins' %xA pictures are drawn in it (ui_theme_accent()) */
bool ui_theme_accent_shown(void);
/* A setting's value beside its name (menu_value_colour()): Classic's
   UI_COLOUR_ACCENT in its Colour, Classic (5G)'s black, Dieter's signal
   colour, Modern's and Neo's UI_COLOUR_ACCENT; the iPod 4G's Classic its
   UI_COLOUR_VALUE */
unsigned ui_theme_settings_value(void);
/* Search's caret on its field (music_search.c draw_field()) in a dark look of
   the Classic family or Neo, where the selection's darker end hardly shows:
   a lighter tone of the selection, as legible as #5A9AEF on Classic's dark
   search field */
unsigned ui_theme_dark_caret(unsigned field);
/* Dieter's signal colour now, for the shown look (ui_theme_dark()): what
   UI_COLOUR_SIGNAL is */
unsigned ui_theme_signal(void);
/* that colour's mark beside its name (quarter as ui_theme_colour_swatch(),
   all four the same) */
unsigned ui_theme_signal_swatch(int colour, int quarter);
/* the setting changed: the screen is to be drawn again whole, the skins
   choosing their pictures by it */
void ui_theme_signal_changed(void);
/* the theme is Snow Leopard: false on a screen that hasn't it */
bool ui_theme_snow_leopard(void);
/* the theme is Nothing: false on a screen that hasn't it */
bool ui_theme_nothing(void);
/* the theme is Zune or Nothing: its glyphs, its messages and its USB and
   charging screens are Modern's in its own colours, and its lists are lower
   on the screen, under a taller heading */
bool ui_theme_like_modern(void);
/* the theme is Zune: false on a screen that hasn't it (UI_THEME_HAS_ZUNE) */
bool ui_theme_zune(void);
/* the theme is Glossy Slate: false on a screen that hasn't it */
bool ui_theme_slate(void);
/* Classic or Glossy Slate, which has Classic's screens where GlossySlate has
   none of its own: Volume Limit, Brightness, the radio, Cover Flow */
bool ui_theme_classic7g(void);
/* one of Zune's accents beside its name in the list of them */
unsigned ui_theme_zune_swatch(int colour, int quarter);
/* its accent changed: the screen is to be drawn again whole */
void ui_theme_zune_changed(void);
/* the theme is SNAZZY: false on a screen that hasn't it (UI_THEME_HAS_SNAZZY) */
bool ui_theme_snazzy(void);
/* the ink of one of SNAZZY's pairs beside its name in the list of them */
unsigned ui_theme_snazzy_swatch(int colour, int quarter);
/* its pair changed: the settings' colours and the skins' grounds are set, and
   the screen is to be drawn again whole */
void ui_theme_snazzy_changed(void);
/* Those (ui_theme_like_modern()) or SNAZZY: marks, notes and the USB screen are
   Modern's in the theme's own colours. SNAZZY has no tall heading over its
   lists, so it isn't one of them where the layout is asked for */
bool ui_theme_over_modern(void);
#ifdef HAVE_CPU_OVERCLOCK
/* Settings > Overclock's red for its name, hint and warning: Dieter's signal
   red, in every theme, for the look's ground (ui_theme_dark()) */
unsigned ui_theme_warning(bool dark);
/* and its hint's on Classic's slate pane of hints, in both looks: a light
   coral, as the dark ground's red reads about 2 to 1 there */
unsigned ui_theme_warning_pane(void);
#endif
/* A colour of a %xA picture in Classic's colour (in Classic as its own blues
   take it), or as it is if not of the blue family; with status, a pale tint
   of the status line's own stays too */
unsigned ui_theme_accent(unsigned colour, bool status);
/* the scrollbar's thumb across it, and its track inner then outer in 8-bit
   parts, as the theme and its colour have them now */
const unsigned *ui_theme_scrollbar_thumb(void);
const unsigned char (*ui_theme_scrollbar_track(void))[3];
/* or the look's measured columns (scrollbar_steps) in its colour now, which
   come first; NULL for a look without */
const struct ui_scrollbar_steps *ui_theme_scrollbar_steps(void);
/* whether the theme's thumb fades (UI_METRIC_SCROLLBAR_FADE in its table,
   whatever Scrollbar says): its Scrollbar row has kinds */
bool ui_theme_scrollbar_kinds(void);
/* whether Now Playing's cover is turned: by the theme's own Angled Cover
   where it has one (own_angled_cover), never where its cover is flat */
bool ui_theme_angled_cover(void);
/* whether the theme's Music pane is the slideshow (pane_slideshow) */
bool ui_theme_slideshow(void);
/* whether its slides split at the pane's edge (split_slide) */
bool ui_theme_split_slide(void);
/* Sets Now Playing's tone in a theme with one: the playing cover's hue on the
   whole screen; a negative hue returns to the user's colour. True if the
   colours changed: the table is made and the skins' viewports set, and the
   caller draws the screen again whole */
bool ui_theme_cover_tone(int hue);
/* Now Playing under Cover Colours' Fill in a theme with a tone: the colours
   Classic makes of the cover, as the screen has them: the ground, the status
   line's, a bar's track (hairlines and a missing cover's tile take it too),
   that tile's note top and foot, and a small unset star's outline */
struct ui_theme_fill {
    unsigned ground, status, track, note_top, note_foot, outline;
};
/* ui_theme_cover_tone() for them */
bool ui_theme_cover_fill(const struct ui_theme_fill *fill);
/* Whether a setting's variable is the theme's to set, from the table: it is
   not written to config.cfg in a theme other than Classic, so that a firmware
   without that theme reads Classic's */
bool ui_theme_owns(const void *variable);
/* puts the theme's names, font and colours in the settings, for Dark Theme or
   not */
void ui_theme_to_settings(bool dark);
/* whether the skins and list font the settings name are the theme's, in
   either look */
bool ui_theme_in_settings(void);
/* whether the status line is the theme's own: one of its looks' status skin
   and backdrop, not one picked in the file browser */
bool ui_theme_status_own(void);

#endif /* _UI_THEME_H_ */
