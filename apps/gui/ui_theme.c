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
#include <stdbool.h>
#include "lcd.h"
#include "font.h"
#include <string.h>
#include <stdlib.h>
#include "string-extra.h"
#include "settings.h"
#include "settings_list.h"
#include "ui_theme.h"
#include "screen_access.h"
#include "viewport.h"
#include "appevents.h"
#include "statusbar-skinned.h"
#include "night_mode.h"
#include "skin_engine/skin_engine.h"
#include "skin_engine/cover_palette.h"

#ifdef HAVE_LCD_COLOR
#define RGB(r, g, b) LCD_RGBPACK(r, g, b)
#else
#define RGB(r, g, b) UI_RGB(r, g, b) /* a greyscale screen's level */
#endif

/* The explicit badge's grey (UI_COLOUR_BADGE) is one for every light look,
   6.67 to 1 on white, and one for every dark look, nearest Music's badge */
#define BADGE_LIGHT RGB(0x5a, 0x5d, 0x5a)
#define BADGE_DARK  RGB(0x8e, 0x8e, 0x93)

/* The dark selection of Classic (5G) and of the iPod 4G's Classic is the
   light one at 80 %; white on its light end reads 4.4 to 1 */
#define CLASSIC_DARK_SELECTOR_START RGB(0x48, 0x7b, 0xbf)
#define CLASSIC_DARK_SELECTOR_END   RGB(0x21, 0x54, 0xab)

#ifdef UI_THEME_HAS_CLASSIC_5G
/* Classic (5G)'s skins come from themes/Classic-5G, the iPod photo's from
   its 220x176 folder */
#define CLASSIC5G_SKIN     "Classic-5G"
#define CLASSIC5G_BACKDROP BACKDROP_DIR "/Classic5G_bd.bmp"
#ifdef UI_220X176
#define CLASSIC5G_FONT     "19-RockWheel-Sans-Bold"
#else
#define CLASSIC5G_FONT     "24-RockWheel-Sans-Bold"
#endif

/* Classic (5G)'s scrollbar columns are a stock 5G's (1.3), as measured;
   list.c lightens and darkens the thumb's rows in turn (SCROLLBAR_RIPPLE) */
static const struct ui_scrollbar_steps classic5g_scrollbar = {
    .track = {
        { 198, 205, 210 }, { 206, 211, 214 }, { 214, 219, 222 },
        { 214, 223, 231 }, { 222, 227, 231 }, { 223, 232, 239 },
        { 231, 235, 239 }, { 236, 240, 244 }, { 239, 243, 248 },
        { 239, 247, 255 },
    },
    .thumb = {
        {  41,  81, 173 }, {  75, 138, 214 }, { 159, 196, 239 },
        { 148, 189, 238 }, {  93, 158, 231 }, {  99, 166, 243 },
        { 123, 189, 255 }, { 144, 212, 255 }, { 163, 238, 255 },
        {  89, 112, 123 },
    },
};

/* In the dark look each track column is mapped linearly from the light
   track's ends to the dark one's (.scrollbar_track); the thumb stays */
static const struct ui_scrollbar_steps classic5g_scrollbar_dark = {
    .track = {
        { 42, 44, 49 }, { 46, 47, 51 }, { 49, 51, 55 },
        { 49, 53, 60 }, { 53, 55, 60 }, { 53, 57, 64 },
        { 56, 58, 64 }, { 59, 61, 66 }, { 60, 62, 68 },
        { 60, 64, 72 },
    },
    .thumb = {
        {  41,  81, 173 }, {  75, 138, 214 }, { 159, 196, 239 },
        { 148, 189, 238 }, {  93, 158, 231 }, {  99, 166, 243 },
        { 123, 189, 255 }, { 144, 212, 255 }, { 163, 238, 255 },
        {  89, 112, 123 },
    },
};

#define CLASSIC5G_LOOK \
    {                                                                      \
        .skin = CLASSIC5G_SKIN,                                            \
        .backdrop = CLASSIC5G_BACKDROP,                                    \
        .colour = {                                                        \
            [UI_COLOUR_TEXT]            = RGB(0x00, 0x00, 0x00),           \
            [UI_COLOUR_GROUND]          = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_GROUP_TEXT]      = RGB(0x60, 0x66, 0x70),           \
            [UI_COLOUR_GROUP_BAR]       = RGB(0xe6, 0xe8, 0xec),           \
            [UI_COLOUR_VALUE]           = RGB(0x66, 0x66, 0x66),           \
            [UI_COLOUR_VALUE_SELECTED]  = RGB(0xff, 0xff, 0xff),           \
            /* all but black, see initial_opacity */                       \
            [UI_COLOUR_INITIAL_BOX]     = RGB(0x08, 0x08, 0x08),           \
            [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x5a, 0x61, 0x63),           \
            [UI_COLOUR_SEARCH_SECOND]   = RGB(0x66, 0x66, 0x66),           \
            [UI_COLOUR_SEARCH_FIELD]    = RGB(0xe6, 0xe8, 0xec),           \
            [UI_COLOUR_SEARCH_RULE]     = RGB(0xd4, 0xd6, 0xda),           \
            [UI_COLOUR_SEARCH_DIM]      = RGB(0xc8, 0xca, 0xce),           \
            [UI_COLOUR_SELECTOR_START]  = UI_CLASSIC_SELECTOR_START,       \
            [UI_COLOUR_SELECTOR_END]    = UI_CLASSIC_SELECTOR_END,         \
            [UI_COLOUR_SELECTOR_TEXT]   = UI_CLASSIC_SELECTOR_TEXT,        \
            [UI_COLOUR_QUIET]           = RGB(0x66, 0x66, 0x66),           \
            [UI_COLOUR_LEAD]            = RGB(0x66, 0x66, 0x66),           \
            [UI_COLOUR_BITRATE]         = RGB(0x8a, 0x8d, 0x8a),           \
            /* 5G's hint blue: 8 to 1 on white, exact in RGB565 */         \
            [UI_COLOUR_HINT_TEXT]       = RGB(0x18, 0x49, 0xad),           \
            [UI_COLOUR_HINT_BAND]       = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_HINT_RULE]       = RGB(0xc6, 0xcb, 0xce),           \
            [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x5a, 0x61, 0x63),           \
            [UI_COLOUR_INITIAL_TEXT]    = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_COVER_TILE]      = RGB(0xe6, 0xe8, 0xec),           \
            [UI_COLOUR_NOTE_TOP]        = RGB(0x60, 0x66, 0x70),           \
            [UI_COLOUR_NOTE_FOOT]       = RGB(0x60, 0x66, 0x70),           \
            [UI_COLOUR_BADGE]           = BADGE_LIGHT,                     \
        },                                                                 \
        .scrollbar_track = { { 0xc6, 0xcf, 0xd6 }, { 0xef, 0xf7, 0xff } }, \
        /* 12/16 of the box over white gives 1.3's #424542: black would    \
           give #3a3d3a, as the blend rounds each channel down */          \
        .initial_opacity = 12,                                             \
        .scrollbar_steps = &classic5g_scrollbar,                           \
    }

/* Classic (5G)'s dark look takes make_dark_theme.py's colours; its skins are
   made from the light ones by themes/tools/make_classic5g_theme.py */
#define CLASSIC5G_LOOK_DARK \
    {                                                                      \
        .skin = CLASSIC5G_SKIN "-Dark",                                    \
        .backdrop = BACKDROP_DIR "/Classic5G_bd_dark.bmp",                 \
        .colour = {                                                        \
            [UI_COLOUR_TEXT]            = RGB(0xf2, 0xf2, 0xf6),           \
            [UI_COLOUR_GROUND]          = RGB(UI_CLASSIC_DARK_GROUND_R,    \
                                              UI_CLASSIC_DARK_GROUND_G,    \
                                              UI_CLASSIC_DARK_GROUND_B),   \
            [UI_COLOUR_GROUP_TEXT]      = RGB(0xa0, 0xa6, 0xb0),           \
            [UI_COLOUR_GROUP_BAR]       = RGB(0x2c, 0x2e, 0x33),           \
            [UI_COLOUR_VALUE]           = RGB(0xa0, 0xa2, 0xa8),           \
            [UI_COLOUR_VALUE_SELECTED]  = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_INITIAL_BOX]     = RGB(0x5a, 0x5c, 0x64),           \
            [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x5a, 0x61, 0x63),           \
            [UI_COLOUR_SEARCH_SECOND]   = RGB(0xa0, 0xa2, 0xa8),           \
            [UI_COLOUR_SEARCH_FIELD]    = RGB(0x2c, 0x2e, 0x33),           \
            [UI_COLOUR_SEARCH_RULE]     = RGB(0x3a, 0x3c, 0x42),           \
            [UI_COLOUR_SEARCH_DIM]      = RGB(0x4a, 0x4c, 0x52),           \
            [UI_COLOUR_SELECTOR_START]  = CLASSIC_DARK_SELECTOR_START,     \
            [UI_COLOUR_SELECTOR_END]    = CLASSIC_DARK_SELECTOR_END,       \
            [UI_COLOUR_SELECTOR_TEXT]   = UI_CLASSIC_SELECTOR_TEXT,        \
            [UI_COLOUR_QUIET]           = RGB(0xa0, 0xa2, 0xa8),           \
            [UI_COLOUR_LEAD]            = RGB(0xa0, 0xa2, 0xa8),           \
            [UI_COLOUR_BITRATE]         = RGB(0x8e, 0x90, 0x94),           \
            [UI_COLOUR_HINT_TEXT]       = RGB(0x5a, 0x9a, 0xef),           \
            [UI_COLOUR_HINT_BAND]       = RGB(UI_CLASSIC_DARK_GROUND_R,    \
                                              UI_CLASSIC_DARK_GROUND_G,    \
                                              UI_CLASSIC_DARK_GROUND_B),   \
            [UI_COLOUR_HINT_RULE]       = RGB(0x4b, 0x4b, 0x4e),           \
            [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x5a, 0x61, 0x63),           \
            [UI_COLOUR_INITIAL_TEXT]    = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_COVER_TILE]      = RGB(0x2c, 0x2e, 0x33),           \
            [UI_COLOUR_NOTE_TOP]        = RGB(0xa0, 0xa6, 0xb0),           \
            [UI_COLOUR_NOTE_FOOT]       = RGB(0xa0, 0xa6, 0xb0),           \
            [UI_COLOUR_BADGE]           = BADGE_DARK,                      \
        },                                                                 \
        .scrollbar_track = { { 0x2a, 0x2d, 0x33 }, { 0x3c, 0x40, 0x48 } }, \
        .initial_opacity = 13,                                             \
        .scrollbar_steps = &classic5g_scrollbar_dark,                      \
    }
#endif

#ifdef UI_CLASSIC_7G
/* Now Playing's cover as firmware 2.0.5 turns it in its 136 px space at
   (9, 33), measured in the emulator's frames: the right edge is 0.88 of the
   left one's height and its middle is 2.3 px lower. The iPod photo uses
   the same in its 96 px space at (5, 25) */
static const struct ui_cover_angle classic7g_angle = {
    .near = 256, .far = 225, .width = 258,
    .left = 0, .drop = 0,
    .slope = 37,
};

/* Classic's colours are a stock iPod classic's, measured in firmware
   2.0.5's screens */
#define CLASSIC7G_LOOK \
    {                                                                      \
        .skin = UI_CLASSIC_SKIN,                                           \
        .backdrop = UI_CLASSIC_BACKDROP,                                   \
        .colour = {                                                        \
            [UI_COLOUR_TEXT]            = RGB(0x00, 0x00, 0x00),           \
            [UI_COLOUR_GROUND]          = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_GROUP_TEXT]      = RGB(0x60, 0x66, 0x70),           \
            [UI_COLOUR_GROUP_BAR]       = RGB(0xe6, 0xe8, 0xec),           \
            /* stock's grey for second lines and values */                 \
            [UI_COLOUR_VALUE]           = RGB(0x6b, 0x6d, 0x6b),           \
            [UI_COLOUR_VALUE_SELECTED]  = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_INITIAL_BOX]     = RGB(0x00, 0x00, 0x00),           \
            [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x5a, 0x61, 0x63),           \
            [UI_COLOUR_SEARCH_SECOND]   = RGB(0x6b, 0x6d, 0x6b),           \
            [UI_COLOUR_SEARCH_FIELD]    = RGB(0xe6, 0xe8, 0xec),           \
            [UI_COLOUR_SEARCH_RULE]     = RGB(0xd4, 0xd6, 0xda),           \
            [UI_COLOUR_SEARCH_DIM]      = RGB(0xc8, 0xca, 0xce),           \
            /* the gradient between two lines (selection_gradient()) */    \
            [UI_COLOUR_SELECTOR_START]  = UI_CLASSIC_7G_SELECTOR_START,    \
            [UI_COLOUR_SELECTOR_END]    = UI_CLASSIC_7G_SELECTOR_END,      \
            [UI_COLOUR_SELECTOR_TEXT]   = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_SELECTOR_TOP_LINE]  = RGB(0x94, 0xc7, 0xde),        \
            [UI_COLOUR_SELECTOR_FOOT_LINE] = RGB(0x00, 0x41, 0x84),        \
            [UI_COLOUR_QUIET]           = RGB(0x6b, 0x6d, 0x6b),           \
            [UI_COLOUR_LEAD]            = RGB(0x6b, 0x6d, 0x6b),           \
            [UI_COLOUR_BITRATE]         = RGB(0x8a, 0x8d, 0x8a),           \
            /* white on the hints' slate (UI_METRIC_HINT_PANE) */          \
            [UI_COLOUR_HINT_TEXT]       = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_HINT_BAND]       = RGB(0xe6, 0xe8, 0xec),           \
            /* stock's thumb */                                            \
            [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x8c, 0x8e, 0x8c),           \
            [UI_COLOUR_INITIAL_TEXT]    = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_COVER_TILE]      = RGB(0xe6, 0xe8, 0xec),           \
            [UI_COLOUR_NOTE_TOP]        = RGB(0x60, 0x66, 0x70),           \
            [UI_COLOUR_NOTE_FOOT]       = RGB(0x60, 0x66, 0x70),           \
            /* stock's blue */                                             \
            [UI_COLOUR_ACCENT]          = RGB(0x31, 0x86, 0xd6),           \
            [UI_COLOUR_ROW_RULE]        = RGB(0xde, 0xdf, 0xde),           \
            [UI_COLOUR_BADGE]           = BADGE_LIGHT,                     \
        },                                                                 \
        .scrollbar_track = { { 0xc6, 0xcf, 0xd6 }, { 0xef, 0xf7, 0xff } }, \
        .initial_opacity = 11,                                             \
    }

/* Classic's dark look takes make_dark_theme.py's colours; its skins are made
   from the light ones by themes/tools/make_classic7g_theme.py. Its selection
   is stock's at 80 %, its value's blue lighter, as make_dark_theme.py's, the
   rules between rows of two lines its group bar's grey, and the fading thumb
   lightens the dark list as much as the light one's darkens the white one */
#define CLASSIC7G_LOOK_DARK \
    {                                                                      \
        .skin = UI_CLASSIC_SKIN_DARK,                                      \
        .backdrop = UI_CLASSIC_BACKDROP_DARK,                              \
        .colour = {                                                        \
            [UI_COLOUR_TEXT]            = RGB(0xf2, 0xf2, 0xf6),           \
            [UI_COLOUR_GROUND]          = RGB(UI_CLASSIC_DARK_GROUND_R,    \
                                              UI_CLASSIC_DARK_GROUND_G,    \
                                              UI_CLASSIC_DARK_GROUND_B),   \
            [UI_COLOUR_GROUP_TEXT]      = RGB(0xa0, 0xa6, 0xb0),           \
            [UI_COLOUR_GROUP_BAR]       = RGB(0x2c, 0x2e, 0x33),           \
            [UI_COLOUR_VALUE]           = RGB(0xa0, 0xa2, 0xa8),           \
            [UI_COLOUR_VALUE_SELECTED]  = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_INITIAL_BOX]     = RGB(0x5a, 0x5c, 0x64),           \
            [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x5a, 0x61, 0x63),           \
            [UI_COLOUR_SEARCH_SECOND]   = RGB(0xa0, 0xa2, 0xa8),           \
            [UI_COLOUR_SEARCH_FIELD]    = RGB(0x2c, 0x2e, 0x33),           \
            [UI_COLOUR_SEARCH_RULE]     = RGB(0x3a, 0x3c, 0x42),           \
            [UI_COLOUR_SEARCH_DIM]      = RGB(0x4a, 0x4c, 0x52),           \
            /* the light look's selection and its lines at 80 % */         \
            [UI_COLOUR_SELECTOR_START]  = RGB(0x06, 0x85, 0xb9),           \
            [UI_COLOUR_SELECTOR_END]    = RGB(0x00, 0x51, 0xab),           \
            [UI_COLOUR_SELECTOR_TEXT]   = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_SELECTOR_TOP_LINE]  = RGB(0x76, 0x9f, 0xb2),        \
            [UI_COLOUR_SELECTOR_FOOT_LINE] = RGB(0x00, 0x34, 0x6a),        \
            [UI_COLOUR_QUIET]           = RGB(0xa0, 0xa2, 0xa8),           \
            [UI_COLOUR_LEAD]            = RGB(0xa0, 0xa2, 0xa8),           \
            [UI_COLOUR_BITRATE]         = RGB(0x8e, 0x90, 0x94),           \
            [UI_COLOUR_HINT_TEXT]       = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_HINT_BAND]       = RGB(0x2c, 0x2e, 0x33),           \
            [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x8c, 0x8e, 0x8c),           \
            [UI_COLOUR_INITIAL_TEXT]    = RGB(0xff, 0xff, 0xff),           \
            [UI_COLOUR_COVER_TILE]      = RGB(0x2c, 0x2e, 0x33),           \
            [UI_COLOUR_NOTE_TOP]        = RGB(0xa0, 0xa6, 0xb0),           \
            [UI_COLOUR_NOTE_FOOT]       = RGB(0xa0, 0xa6, 0xb0),           \
            [UI_COLOUR_ACCENT]          = RGB(0x5a, 0x9a, 0xef),           \
            [UI_COLOUR_ROW_RULE]        = RGB(0x2c, 0x2e, 0x33),           \
            [UI_COLOUR_BADGE]           = BADGE_DARK,                      \
        },                                                                 \
        .scrollbar_track = { { 0x2a, 0x2d, 0x33 }, { 0x3c, 0x40, 0x48 } }, \
        .initial_opacity = 13,                                             \
    }
#endif /* UI_CLASSIC_7G */

#ifdef UI_THEME_HAS_ZUNE
/* Zune's accent as its tables, its skins and its pictures have it, light and
   dark, the default's: a name for the one chosen, which takes its place
   wherever a colour is asked for (zune_colour()) */
#define ZUNE_ACCENT RGB(0xe7, 0x00, 0x8c)
#endif
#ifdef UI_THEME_HAS_SNAZZY
#include "snazzy_palette.h"
#endif

#ifdef UI_THEME_HAS_NOTHING
#define NOTHING_RED RGB(0xd7, 0x19, 0x21)
#endif

#ifdef UI_THEME_HAS_SLATE
/* Now Playing's cover turned as GlossySlate's: 24 degrees about its middle,
   seen from 420 px, in the skin's space of 118 */
static const struct ui_cover_angle slate_angle = {
    .near = 271, .far = 229, .width = 221,
    .left = -2, .drop = 0,
    .slope = 0,
};
#endif

static const struct ui_theme ui_themes[UI_THEME_COUNT] = {
#ifdef UI_CLASSIC_7G
    /* Classic: a stock iPod classic's look with firmware 2.0.5. Its Colour
       recolours its own blues (accent_own, accent_update()) */
    [UI_THEME_CLASSIC] = {
        .look = {
            CLASSIC7G_LOOK,
            CLASSIC7G_LOOK_DARK,
        },
        .list_font = UI_CLASSIC_FONT,
        .selector_bevel = true,
        .cover_colours = true,
        .own_angled_cover = true,
        .cover_angle = &classic7g_angle,
        .pane_slideshow = true,
        .split_slide = true,
        .accent_own = true,
#ifdef UI_220X176
        /* The iPod photo's title bar has the Video's marks at their own size
           (themes/Classic-7G/220x176). The photo has no tuner
           (config/ipodcolor.h), so it has no UI_METRIC_RADIO_7G */
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_HINT]          = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/14-Inter-Medium.fnt",
            /* the font Now Playing's skin loads too */
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/14-Inter-Bold.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Bold.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]           = 20,
            [UI_METRIC_TEXT_INSET]           = 4,
            [UI_METRIC_INITIAL_HEIGHT]       = 64,
            [UI_METRIC_INITIAL_MARGIN]       = 12,
            [UI_METRIC_STATUS_ROWS]          = 16,
            /* the Video's chevron and value margins at 11/15 */
            [UI_METRIC_CHEVRON_MARGIN]       = 5,
            [UI_METRIC_LEAD_GAP]             = 6,
            [UI_METRIC_VALUE_MARGIN]         = 5,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 17,
            [UI_METRIC_VALUE_GAP]            = 6,
            [UI_METRIC_HINT_X]               = 5,
            [UI_METRIC_HINT_TOP]             = 4,
            [UI_METRIC_HINT_PITCH]           = 16,
            [UI_METRIC_HINT_PANE]            = 1,
            /* 32 px: the name's cell of 17 and, a row under it, the second
               line's 14 */
            [UI_METRIC_NAME_PART_CUT]        = 0,
            [UI_METRIC_SUBLINE_GAP]          = 1,
            [UI_METRIC_NAME_TEXT_DY]         = 0,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 7,
            [UI_METRIC_PANE_LEFT]            = 110,
            [UI_METRIC_PANE_SHADOW]          = 100,
            [UI_METRIC_HEADER_COVER_TOP]     = 4,
            [UI_METRIC_HEADER_COVER_GAP]     = 7,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 5,
            [UI_METRIC_HEADER_NAME_TOP]      = 2,
            [UI_METRIC_HEADER_NAME_LEADING]  = 1,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 1,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 1,
            [UI_METRIC_HEADER_FOOT]          = 2,
            [UI_METRIC_HEADER_COVER_SIZE]    = 44,
            [UI_METRIC_CHEVRON_ALL]          = 0,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 1,
            [UI_METRIC_GROUP_BAR]            = 1,
            [UI_METRIC_SETTINGS_TWO_LINES]   = 0,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            /* stock's fading thumb, the Video's 4 px at 11/15 */
            [UI_METRIC_SCROLLBAR_CAPSULE]    = 3,
            [UI_METRIC_SCROLLBAR_FADE]       = 1,
            [UI_METRIC_ROW_RULE]             = 2,
            [UI_METRIC_SELECTION_LINES]      = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
            [UI_METRIC_NP_SLIDE]             = 2,
            [UI_METRIC_NP_STRIP_TOP]         = 136,
            [UI_METRIC_NP_PAGE_TOP]          = 16,
            [UI_METRIC_ROW_SPREAD]           = 1,
        },
#else
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_HINT]          = FONT_DIR "/18-Inter-SemiBold.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/17-Inter-SemiBold.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/17-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/17-Inter-Bold.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Bold.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]           = 0,
            [UI_METRIC_TEXT_INSET]           = UI_CLASSIC_TEXT_INSET,
            [UI_METRIC_INITIAL_HEIGHT]       = 72,
            [UI_METRIC_INITIAL_MARGIN]       = 16,
            /* the title bar's rows with its line (themes/Classic-7G) */
            [UI_METRIC_STATUS_ROWS]          = 20,
            /* the chevron's 8 columns lie 15 to 8 px from the row's end, as
               stock's */
            [UI_METRIC_CHEVRON_MARGIN]       = 7,
            [UI_METRIC_LEAD_GAP]             = 8,
            [UI_METRIC_VALUE_MARGIN]         = 6,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 21,
            [UI_METRIC_VALUE_GAP]            = 8,
            [UI_METRIC_HINT_X]               = 6,
            [UI_METRIC_HINT_TOP]             = 6,
            [UI_METRIC_HINT_PITCH]           = 21,
            [UI_METRIC_HINT_PANE]            = 1,
            /* 36 px: the name's part, then the second line's cell of 15 */
            [UI_METRIC_NAME_PART_CUT]        = 5,
            [UI_METRIC_SUBLINE_GAP]          = 2,
            [UI_METRIC_NAME_TEXT_DY]         = 2,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 9,
            [UI_METRIC_PANE_LEFT]            = 160,
            [UI_METRIC_PANE_SHADOW]          = 100,
            [UI_METRIC_HEADER_COVER_TOP]     = 6,
            [UI_METRIC_HEADER_COVER_GAP]     = 10,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 6,
            [UI_METRIC_HEADER_NAME_TOP]      = 5,
            [UI_METRIC_HEADER_NAME_LEADING]  = 2,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 1,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 2,
            [UI_METRIC_HEADER_FOOT]          = 6,
            [UI_METRIC_CHEVRON_ALL]          = 0,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 1,
            [UI_METRIC_GROUP_BAR]            = 1,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_SCROLLBAR_CAPSULE]    = 4,
            [UI_METRIC_SCROLLBAR_FADE]       = 1,
            [UI_METRIC_ROW_RULE]             = 2,
            [UI_METRIC_SELECTION_LINES]      = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            /* stock's motion, under its own title bar (classic5g_power.c) */
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
            [UI_METRIC_RADIO_7G]             = 1,
            [UI_METRIC_NP_SLIDE]             = 2,
            [UI_METRIC_NP_STRIP_TOP]         = 199,
            [UI_METRIC_NP_PAGE_TOP]          = 20,
            /* stock's rows: the list's 220 px as nine, the first four 25 */
            [UI_METRIC_ROW_SPREAD]           = 1,
        },
#endif /* UI_220X176 */
        /* Scrollbar's 5G kind takes this thumb on the look's scrollbar_track */
        .scrollbar_thumb = {
            RGB(0x29, 0x51, 0xad), RGB(0x4a, 0x8e, 0xd6),
            RGB(0xa5, 0xc7, 0xef), RGB(0x94, 0xbe, 0xef),
            RGB(0x63, 0xa2, 0xe7), RGB(0x6e, 0xac, 0xf7),
            RGB(0x84, 0xc3, 0xff), RGB(0x9a, 0xdb, 0xff),
            RGB(0xad, 0xf4, 0xff), RGB(0x5a, 0x71, 0x7b),
        },
    },
#else
    /* The iPod 4G's Classic has no skins for its screen */
    [UI_THEME_CLASSIC] = {
        .look = {
            {
                .skin = UI_CLASSIC_SKIN,
                .backdrop = UI_CLASSIC_BACKDROP,
                .colour = {
                    [UI_COLOUR_TEXT]            = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_GROUND]          = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_GROUP_TEXT]      = RGB(0x60, 0x66, 0x70),
                    [UI_COLOUR_GROUP_BAR]       = RGB(0xe6, 0xe8, 0xec),
                    [UI_COLOUR_VALUE]           = RGB(0x66, 0x66, 0x66),
                    [UI_COLOUR_VALUE_SELECTED]  = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_INITIAL_BOX]     = RGB(0x00, 0x00, 0x00),
                    /* the scrollbar's, measured on a stock 5G */
                    [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x5a, 0x61, 0x63),
                    [UI_COLOUR_SEARCH_SECOND]   = RGB(0x66, 0x66, 0x66),
                    [UI_COLOUR_SEARCH_FIELD]    = RGB(0xe6, 0xe8, 0xec),
                    [UI_COLOUR_SEARCH_RULE]     = RGB(0xd4, 0xd6, 0xda),
                    [UI_COLOUR_SEARCH_DIM]      = RGB(0xc8, 0xca, 0xce),
                    [UI_COLOUR_SELECTOR_START]  = UI_CLASSIC_SELECTOR_START,
                    [UI_COLOUR_SELECTOR_END]    = UI_CLASSIC_SELECTOR_END,
                    [UI_COLOUR_SELECTOR_TEXT]   = UI_CLASSIC_SELECTOR_TEXT,
                    [UI_COLOUR_QUIET]           = RGB(0x66, 0x66, 0x66),
                    [UI_COLOUR_LEAD]            = RGB(0x66, 0x66, 0x66),
                    [UI_COLOUR_BITRATE]         = RGB(0x8a, 0x8d, 0x8a),
                    [UI_COLOUR_HINT_TEXT]       = RGB(0x60, 0x66, 0x70),
                    [UI_COLOUR_HINT_BAND]       = RGB(0xe6, 0xe8, 0xec),
                    [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x5a, 0x61, 0x63),
                    [UI_COLOUR_INITIAL_TEXT]    = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_COVER_TILE]      = RGB(0xe6, 0xe8, 0xec),
                    [UI_COLOUR_NOTE_TOP]        = RGB(0x60, 0x66, 0x70),
                    [UI_COLOUR_NOTE_FOOT]       = RGB(0x60, 0x66, 0x70),
                    [UI_COLOUR_BADGE]           = BADGE_LIGHT,
                },
                .scrollbar_track = { { 0xc6, 0xcf, 0xd6 }, { 0xef, 0xf7, 0xff } },
                .initial_opacity = 11,
            },
            {
                .skin = UI_CLASSIC_SKIN_DARK,
                .backdrop = UI_CLASSIC_BACKDROP_DARK,
                .colour = {
                    [UI_COLOUR_TEXT]            = RGB(0xf2, 0xf2, 0xf6),
                    [UI_COLOUR_GROUND]          = RGB(UI_CLASSIC_DARK_GROUND_R,
                                                      UI_CLASSIC_DARK_GROUND_G,
                                                      UI_CLASSIC_DARK_GROUND_B),
                    [UI_COLOUR_GROUP_TEXT]      = RGB(0xa0, 0xa6, 0xb0),
                    [UI_COLOUR_GROUP_BAR]       = RGB(0x2c, 0x2e, 0x33),
                    [UI_COLOUR_VALUE]           = RGB(0xa0, 0xa2, 0xa8),
                    [UI_COLOUR_VALUE_SELECTED]  = RGB(0xff, 0xff, 0xff),
                    /* lighter than the dark list, on whose black a dark box
                       doesn't show */
                    [UI_COLOUR_INITIAL_BOX]     = RGB(0x5a, 0x5c, 0x64),
                    [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x5a, 0x61, 0x63),
                    [UI_COLOUR_SEARCH_SECOND]   = RGB(0xa0, 0xa2, 0xa8),
                    [UI_COLOUR_SEARCH_FIELD]    = RGB(0x2c, 0x2e, 0x33),
                    [UI_COLOUR_SEARCH_RULE]     = RGB(0x3a, 0x3c, 0x42),
                    [UI_COLOUR_SEARCH_DIM]      = RGB(0x4a, 0x4c, 0x52),
                    /* the light look's at 80 % */
                    [UI_COLOUR_SELECTOR_START]  = CLASSIC_DARK_SELECTOR_START,
                    [UI_COLOUR_SELECTOR_END]    = CLASSIC_DARK_SELECTOR_END,
                    [UI_COLOUR_SELECTOR_TEXT]   = UI_CLASSIC_SELECTOR_TEXT,
                    [UI_COLOUR_QUIET]           = RGB(0xa0, 0xa2, 0xa8),
                    [UI_COLOUR_LEAD]            = RGB(0xa0, 0xa2, 0xa8),
                    [UI_COLOUR_BITRATE]         = RGB(0x8e, 0x90, 0x94),
                    [UI_COLOUR_HINT_TEXT]       = RGB(0xa0, 0xa6, 0xb0),
                    [UI_COLOUR_HINT_BAND]       = RGB(0x2c, 0x2e, 0x33),
                    [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x5a, 0x61, 0x63),
                    [UI_COLOUR_INITIAL_TEXT]    = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_COVER_TILE]      = RGB(0x2c, 0x2e, 0x33),
                    [UI_COLOUR_NOTE_TOP]        = RGB(0xa0, 0xa6, 0xb0),
                    [UI_COLOUR_NOTE_FOOT]       = RGB(0xa0, 0xa6, 0xb0),
                    [UI_COLOUR_BADGE]           = BADGE_DARK,
                },
                .scrollbar_track = { { 0x2a, 0x2d, 0x33 }, { 0x3c, 0x40, 0x48 } },
                .initial_opacity = 13,
            },
        },
        .list_font = UI_CLASSIC_FONT,
        .selector_bevel = true,
        .cover_colours = true,
        .pane_slideshow = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_HINT]          = FONT_DIR "/18-Inter-SemiBold.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/17-Inter-SemiBold.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/17-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/17-Inter-Bold.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Bold.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/" UI_CLASSIC_FONT ".fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]           = 0,
            [UI_METRIC_TEXT_INSET]           = UI_CLASSIC_TEXT_INSET,
            [UI_METRIC_INITIAL_HEIGHT]       = 72,
            [UI_METRIC_INITIAL_MARGIN]       = 16,
            [UI_METRIC_CHEVRON_MARGIN]       = 6,
            [UI_METRIC_LEAD_GAP]             = 8,
            [UI_METRIC_VALUE_MARGIN]         = 6,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 21,
            [UI_METRIC_VALUE_GAP]            = 8,
            [UI_METRIC_HINT_X]               = 6,
            [UI_METRIC_HINT_TOP]             = 6,
            [UI_METRIC_HINT_PITCH]           = 21,
            [UI_METRIC_NAME_PART_CUT]        = 5,
            [UI_METRIC_SUBLINE_GAP]          = 3,
            [UI_METRIC_NAME_TEXT_DY]         = 2,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            /* the cover on columns 0 to 35, the text's cell from 45 */
            [UI_METRIC_ROW_COVER_GAP]        = 9,
            /* the pane from the list's end, the list's shadow at stock's
               strength */
            [UI_METRIC_PANE_LEFT]            = 160,
            [UI_METRIC_PANE_SHADOW]          = 100,
            [UI_METRIC_HEADER_COVER_TOP]     = 6,
            [UI_METRIC_HEADER_COVER_GAP]     = 10,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 6,
            [UI_METRIC_HEADER_NAME_TOP]      = 5,
            [UI_METRIC_HEADER_NAME_LEADING]  = 2,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 1,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 2,
            [UI_METRIC_HEADER_FOOT]          = 6,
            [UI_METRIC_CHEVRON_ALL]          = 0,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 1,
            [UI_METRIC_GROUP_BAR]            = 1,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
        .scrollbar_thumb = {
            RGB(0x29, 0x51, 0xad), RGB(0x4a, 0x8e, 0xd6),
            RGB(0xa5, 0xc7, 0xef), RGB(0x94, 0xbe, 0xef),
            RGB(0x63, 0xa2, 0xe7), RGB(0x6e, 0xac, 0xf7),
            RGB(0x84, 0xc3, 0xff), RGB(0x9a, 0xdb, 0xff),
            RGB(0xad, 0xf4, 0xff), RGB(0x5a, 0x71, 0x7b),
        },
    },
#endif /* UI_CLASSIC_7G */
#ifdef UI_THEME_HAS_CLASSIC_5G
    /* Classic (5G): a stock 5G's lists with firmware 1.3, in RockWheel Sans.
       Its selection is UI_CLASSIC_SELECTOR_START/END, its scrollbar a stock
       5G's (classic5g_scrollbar) */
    [UI_THEME_CLASSIC_5G] = {
        .look = {
            CLASSIC5G_LOOK,
            CLASSIC5G_LOOK_DARK,
        },
        .list_font = CLASSIC5G_FONT,
        .selector_bevel = true,
        .cover_colours = true,
        .flat_cover = true,
        .flat_bar = true,
#ifdef UI_220X176
        /* The iPod photo's: RockWheel Sans has no Regular 14 and no smaller
           Bold, nor Inter a Regular this small, so the values and numbers
           take Bold 14 and the second lines the nearest Inter files. The
           title bar has the Video's pictures at their own size
           (themes/Classic-5G/220x176) */
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/" CLASSIC5G_FONT ".fnt",
            [UI_FONT_HINT]          = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/" CLASSIC5G_FONT ".fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/" CLASSIC5G_FONT ".fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/15-Inter-SemiBold.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/14-Inter-Bold.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Bold.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/" CLASSIC5G_FONT ".fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/" CLASSIC5G_FONT ".fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/36-RockWheel-Sans-Letters.fnt",
        },
        .metric = {
            /* rows of 20: a name's ink from x 5, the capitals 5 rows under a
               row's top and 5 over its foot */
            [UI_METRIC_ROW_HEIGHT]           = 20,
            [UI_METRIC_TEXT_INSET]           = 4,
            [UI_METRIC_ROW_TEXT_DY]          = -1,
            /* the Video's box at the photo's ratio */
            [UI_METRIC_INITIAL_HEIGHT]       = 73,
            [UI_METRIC_INITIAL_WIDTH]        = 84,
            [UI_METRIC_INITIAL_MARGIN]       = 12,
            [UI_METRIC_INITIAL_RADIUS]       = 13,
            [UI_METRIC_INITIAL_FLAT]         = 1,
            [UI_METRIC_SCROLLBAR_RIPPLE]     = 1,
            [UI_METRIC_SELECTION_DITHER]     = 1,
            [UI_METRIC_ABOUT_LIST]           = 1,
            [UI_METRIC_CHEVRON_MARGIN]       = 5,
            [UI_METRIC_LEAD_GAP]             = 6,
            [UI_METRIC_VALUE_MARGIN]         = 5,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 17,
            [UI_METRIC_VALUE_GAP]            = 6,
            /* the first baseline 11 rows under the rule, the next 16 apart */
            [UI_METRIC_HINT_X]               = 4,
            [UI_METRIC_HINT_TOP]             = 1,
            [UI_METRIC_HINT_PITCH]           = 16,
            [UI_METRIC_HINT_RULE]            = 2,
            [UI_METRIC_HINT_WIDE]            = 1,
            /* 32 px, the cover as high as the row: the name's part 17 rows
               and the second line's cell of 15 right under it */
            [UI_METRIC_NAME_PART_CUT]        = 2,
            [UI_METRIC_SUBLINE_GAP]          = 0,
            [UI_METRIC_NAME_TEXT_DY]         = 0,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            /* the cover on columns 0 to 31, the text's cell from 39 */
            [UI_METRIC_ROW_COVER_GAP]        = 7,
            [UI_METRIC_NO_PANE]              = 1,
            [UI_METRIC_HEADER_COVER_TOP]     = 4,
            [UI_METRIC_HEADER_COVER_GAP]     = 7,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 5,
            [UI_METRIC_HEADER_NAME_TOP]      = 2,
            [UI_METRIC_HEADER_NAME_LEADING]  = 1,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 1,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 1,
            [UI_METRIC_HEADER_FOOT]          = 2,
            [UI_METRIC_HEADER_COVER_SIZE]    = 44,
            [UI_METRIC_HEADER_ONE_LINE]      = 1,
            [UI_METRIC_VALUES_WITH_NAME]     = 1,
            [UI_METRIC_CHEVRON_ALL]          = 1,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 1,
            [UI_METRIC_GROUP_BAR]            = 1,
            [UI_METRIC_SETTINGS_TWO_LINES]   = 0,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_NP_MARQUEE]           = 1,
            /* the bar's strip from the big stars' top row; without
               UI_METRIC_LYRICS_PITCH the lyrics' lines take their font's height */
            [UI_METRIC_NP_ORDER_5G]          = 1,
            [UI_METRIC_NP_SLIDE]             = 1,
            [UI_METRIC_NP_STRIP_TOP]         = 123,
            [UI_METRIC_NP_PAGE_TOP]          = 16,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
#else
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/" CLASSIC5G_FONT ".fnt",
            [UI_FONT_HINT]          = FONT_DIR "/21-Inter-Regular.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/24-RockWheel-Sans-Regular.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/24-RockWheel-Sans-Regular.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/19-RockWheel-Sans-Bold.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/21-RockWheel-Sans-Bold.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/21-RockWheel-Sans-Bold.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/" CLASSIC5G_FONT ".fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/" CLASSIC5G_FONT ".fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/36-RockWheel-Sans-Letters.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]           = 0,
            /* a name's ink from x 7, as stock's: RockWheel Sans's capitals
               start a column into their cell */
            [UI_METRIC_TEXT_INSET]           = 6,
            [UI_METRIC_ROW_TEXT_DY]          = -1,
            /* 1.3's box: 95 x 82 with corners of 15, at x 112 to 206 and
               y 91 to 172 */
            [UI_METRIC_INITIAL_HEIGHT]       = 82,
            [UI_METRIC_INITIAL_WIDTH]        = 95,
            [UI_METRIC_INITIAL_MARGIN]       = 16,
            [UI_METRIC_INITIAL_RADIUS]       = 15,
            [UI_METRIC_INITIAL_FLAT]         = 1,
            [UI_METRIC_SCROLLBAR_RIPPLE]     = 1,
            [UI_METRIC_SELECTION_DITHER]     = 1,
            [UI_METRIC_ABOUT_LIST]           = 1,
            [UI_METRIC_POWER_5G]             = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
            [UI_METRIC_BRIGHTNESS_5G]        = 1,
            [UI_METRIC_LYRICS_PITCH]         = 20,
            [UI_METRIC_NP_ORDER_5G]          = 1,
            [UI_METRIC_NP_MARQUEE]           = 1,
            [UI_METRIC_NP_SLIDE]             = 1,
            [UI_METRIC_NP_STRIP_TOP]         = 173,
            [UI_METRIC_NP_PAGE_TOP]          = 24,
            [UI_METRIC_CHEVRON_MARGIN]       = 5,
            [UI_METRIC_LEAD_GAP]             = 8,
            [UI_METRIC_VALUE_MARGIN]         = 5,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 17,
            [UI_METRIC_VALUE_GAP]            = 8,
            /* the first baseline 16 rows under the rule, the next 20 apart */
            [UI_METRIC_HINT_X]               = 6,
            [UI_METRIC_HINT_TOP]             = 1,
            [UI_METRIC_HINT_PITCH]           = 20,
            [UI_METRIC_HINT_RULE]            = 2,
            [UI_METRIC_HINT_WIDE]            = 1,
            /* 36 px as a stock 5G's page: the baselines 15 and 31 rows under
               the row's top. The second line's cell overlaps the name's part
               from row 17; only an accent over a capital reaches row 19, and
               a scrolling name redraws the second line (part_sublines) */
            [UI_METRIC_NAME_PART_CUT]        = 4,
            [UI_METRIC_SUBLINE_GAP]          = -3,
            [UI_METRIC_NAME_TEXT_DY]         = -1,
            [UI_METRIC_SUBLINE_TOP_DY]       = -3,
            /* the cover on columns 0 to 35, the text's cell from 45 */
            [UI_METRIC_ROW_COVER_GAP]        = 9,
            [UI_METRIC_NO_PANE]              = 1,
            /* three rows: the cover 6 px under their top, the texts' ink from
               x 75, their baselines 22, 42 and 60 px under it, cut at x 305
               beside the scrollbar (album_header.c) or x 316 without one */
            [UI_METRIC_HEADER_COVER_TOP]     = 6,
            [UI_METRIC_HEADER_COVER_GAP]     = 8,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 2,
            [UI_METRIC_HEADER_NAME_TOP]      = 4,
            [UI_METRIC_HEADER_NAME_LEADING]  = 2,
            [UI_METRIC_HEADER_ARTIST_GAP]    = -1,
            [UI_METRIC_HEADER_COUNTS_GAP]    = -3,
            [UI_METRIC_HEADER_FOOT]          = 6,
            [UI_METRIC_HEADER_ONE_LINE]      = 1,
            [UI_METRIC_VALUES_WITH_NAME]     = 1,
            [UI_METRIC_CHEVRON_ALL]          = 1,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 1,
            [UI_METRIC_GROUP_BAR]            = 1,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
        },
#endif /* UI_220X176 */
        .scrollbar_thumb = {
            RGB( 41,  81, 173), RGB( 75, 138, 214), RGB(159, 196, 239),
            RGB(148, 189, 238), RGB( 93, 158, 231), RGB( 99, 166, 243),
            RGB(123, 189, 255), RGB(144, 212, 255), RGB(163, 238, 255),
            RGB( 89, 112, 123),
        },
    },
#endif /* UI_THEME_HAS_CLASSIC_5G */
    /* Modern: its mockup's colours as the screen shows them, in Neo's rows of
       30 px and fonts. Small grey text is Medium in #525152 (dark #B4B6BD),
       as Regular in lighter greys reads as disabled on the LCD */
    [UI_THEME_MODERN] = {
        .look = {
            {
                .skin = "Modern",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]            = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_GROUND]          = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_GROUP_TEXT]      = RGB(0x52, 0x51, 0x52),
                    [UI_COLOUR_GROUP_BAR]       = RGB(0xef, 0xf3, 0xf7),
                    [UI_COLOUR_VALUE]           = RGB(0x52, 0x51, 0x52),
                    [UI_COLOUR_VALUE_SELECTED]  = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_INITIAL_BOX]     = RGB(0xe5, 0xe5, 0xea),
                    [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SEARCH_SECOND]   = RGB(0x52, 0x51, 0x52),
                    [UI_COLOUR_SEARCH_FIELD]    = RGB(0xef, 0xef, 0xf4),
                    [UI_COLOUR_SEARCH_RULE]     = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_SEARCH_DIM]      = RGB(0xb4, 0xb6, 0xbd),
                    /* the accent; white on it reads 4.7 to 1 */
                    [UI_COLOUR_SELECTOR_START]  = RGB(0xde, 0x24, 0x4a),
                    [UI_COLOUR_SELECTOR_END]    = RGB(0xde, 0x24, 0x4a),
                    [UI_COLOUR_SELECTOR_TEXT]   = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_QUIET]           = RGB(0x75, 0x75, 0x7a),
                    [UI_COLOUR_LEAD]            = RGB(0x52, 0x51, 0x52),
                    [UI_COLOUR_BITRATE]         = RGB(0x52, 0x51, 0x52),
                    [UI_COLOUR_HINT_TEXT]       = RGB(0x52, 0x51, 0x52),
                    [UI_COLOUR_HINT_BAND]       = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x75, 0x75, 0x7a),
                    [UI_COLOUR_INITIAL_TEXT]    = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_COVER_TILE]      = RGB(0xef, 0xf3, 0xf7),
                    [UI_COLOUR_NOTE_TOP]        = RGB(0x75, 0x75, 0x7a),
                    [UI_COLOUR_NOTE_FOOT]       = RGB(0x75, 0x75, 0x7a),
                    /* a tone darker than the skins' pink: 4.7 to 1 on the
                       ground */
                    [UI_COLOUR_ACCENT]          = RGB(0xde, 0x24, 0x4a),
                    [UI_COLOUR_ROW_RULE]        = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_SWITCH_ON]       = RGB(0x34, 0xc7, 0x59),
                    [UI_COLOUR_SWITCH_OFF]      = RGB(0xd5, 0xd6, 0xd5),
                    [UI_COLOUR_SCROLLBAR_LINE]  = RGB(0xd6, 0xda, 0xde),
                    /* 4.6 to 1 on the ground as the screen shows it */
                    [UI_COLOUR_LYRICS_DIM]      = RGB(0x73, 0x75, 0x7b),
                    /* 1.36 to 1 on the pane */
                    [UI_COLOUR_RING_TRACK]      = RGB(0xce, 0xd2, 0xd6),
                    [UI_COLOUR_GROUP_RULE]      = RGB(0xd6, 0xda, 0xde),
                    /* as Music's on the Mac */
                    [UI_COLOUR_SETTINGS_SELECTOR] = RGB(0xef, 0xef, 0xf0),
                    [UI_COLOUR_BADGE]           = BADGE_LIGHT,
                },
                .scrollbar_track = { { 0xff, 0xff, 0xff }, { 0xff, 0xff, 0xff } },
                .initial_opacity = 16,
            },
            {
                .skin = "Modern-Dark",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]            = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_GROUND]          = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_GROUP_TEXT]      = RGB(0xb4, 0xb6, 0xbd),
                    [UI_COLOUR_GROUP_BAR]       = RGB(0x18, 0x1c, 0x20),
                    [UI_COLOUR_VALUE]           = RGB(0xb4, 0xb6, 0xbd),
                    [UI_COLOUR_VALUE_SELECTED]  = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_INITIAL_BOX]     = RGB(0x29, 0x2c, 0x31),
                    [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SEARCH_SECOND]   = RGB(0xb4, 0xb6, 0xbd),
                    [UI_COLOUR_SEARCH_FIELD]    = RGB(0x18, 0x1c, 0x20),
                    [UI_COLOUR_SEARCH_RULE]     = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_SEARCH_DIM]      = RGB(0x4a, 0x48, 0x4a),
                    /* the light look's accent: this one's has white at only
                       3.6 to 1 */
                    [UI_COLOUR_SELECTOR_START]  = RGB(0xde, 0x24, 0x4a),
                    [UI_COLOUR_SELECTOR_END]    = RGB(0xde, 0x24, 0x4a),
                    [UI_COLOUR_SELECTOR_TEXT]   = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_QUIET]           = RGB(0x8e, 0x8e, 0x93),
                    [UI_COLOUR_LEAD]            = RGB(0xb4, 0xb6, 0xbd),
                    [UI_COLOUR_BITRATE]         = RGB(0xb4, 0xb6, 0xbd),
                    [UI_COLOUR_HINT_TEXT]       = RGB(0xb4, 0xb6, 0xbd),
                    [UI_COLOUR_HINT_BAND]       = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x8e, 0x8e, 0x93),
                    [UI_COLOUR_INITIAL_TEXT]    = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_COVER_TILE]      = RGB(0x18, 0x1c, 0x20),
                    [UI_COLOUR_NOTE_TOP]        = RGB(0x8e, 0x8e, 0x93),
                    [UI_COLOUR_NOTE_FOOT]       = RGB(0x8e, 0x8e, 0x93),
                    [UI_COLOUR_ACCENT]          = RGB(0xff, 0x37, 0x5f),
                    [UI_COLOUR_ROW_RULE]        = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_SWITCH_ON]       = RGB(0x34, 0xc7, 0x59),
                    /* visible on Settings' grey selection too, as iOS's */
                    [UI_COLOUR_SWITCH_OFF]      = RGB(0x48, 0x48, 0x4a),
                    [UI_COLOUR_SCROLLBAR_LINE]  = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_LYRICS_DIM]      = RGB(0x7f, 0x7f, 0x7f),
                    /* 1.5 to 1 on the pane, which is the ground's black */
                    [UI_COLOUR_RING_TRACK]      = RGB(0x29, 0x2c, 0x31),
                    [UI_COLOUR_GROUP_RULE]      = RGB(0x29, 0x2c, 0x31),
                    [UI_COLOUR_SETTINGS_SELECTOR] = RGB(0x2c, 0x2c, 0x2e),
                    [UI_COLOUR_BADGE]           = BADGE_DARK,
                },
                .scrollbar_track = { { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00 } },
                .initial_opacity = 16,
            },
        },
#ifdef UI_220X176
        /* The iPod photo's: 15 px type in rows of 20 and rows of two lines
           of 32, so that whole rows fill the list's 160 px. The glyphs are
           the Video's at their own sizes */
        .list_font = "15-Inter-SemiBold",
        .selector_bevel = false,
        .cover_colours = false,
        .pane_slideshow = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/15-Inter-SemiBold.fnt",
            /* fonts with every alphabet, as each of these can be translated */
            [UI_FONT_HINT]          = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/14-Inter-Medium.fnt",
            /* the font Now Playing's skin loads too */
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Medium.fnt",
            /* the font the skins load too */
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
            [UI_FONT_HEADER_NAME]   = FONT_DIR "/15-Inter-SemiBold.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]           = 20,
            /* a row's cover starts at the list's edge and its text 5 px after
               it */
            [UI_METRIC_TEXT_INSET]           = 7,
            [UI_METRIC_INITIAL_HEIGHT]       = 64,
            [UI_METRIC_INITIAL_MARGIN]       = 12,
            [UI_METRIC_STATUS_ROWS]          = 16,
            [UI_METRIC_PANEL_HEAD_PLAIN]     = 1,
            /* the chevron on columns 210 to 213 (UI_METRIC_CHEVRON_INSET) */
            [UI_METRIC_CHEVRON_MARGIN]       = 9,
            [UI_METRIC_LEAD_GAP]             = 6,
            /* the Video's 12 and 24 at 11/15, as the margins are */
            [UI_METRIC_VALUE_MARGIN]         = 9,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 18,
            [UI_METRIC_VALUE_GAP]            = 9,
            [UI_METRIC_HINT_X]               = 7,
            [UI_METRIC_HINT_TOP]             = 7,
            [UI_METRIC_HINT_PITCH]           = 15,
            /* 32 px: the name's part 16 with its cell of 15 at its top; the
               second line's 14 two rows under it */
            [UI_METRIC_NAME_PART_CUT]        = -1,
            [UI_METRIC_SUBLINE_GAP]          = 2,
            [UI_METRIC_NAME_TEXT_DY]         = -1,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 5,
            /* the cover 44 px in the middle of three rows, as the Video's 60
               in its 90 */
            [UI_METRIC_HEADER_COVER_TOP]     = 4,
            [UI_METRIC_HEADER_COVER_GAP]     = 9,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 9,
            [UI_METRIC_HEADER_NAME_TOP]      = 4,
            [UI_METRIC_HEADER_NAME_LEADING]  = 1,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 1,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 1,
            [UI_METRIC_HEADER_FOOT]          = 4,
            [UI_METRIC_HEADER_COVER_RADIUS]  = 2,
            [UI_METRIC_HEADER_COVER_SIZE]    = 44,
            [UI_METRIC_SELECTION_RADIUS]     = 0,
            [UI_METRIC_CHEVRON_ALL]          = 1,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 0,
            [UI_METRIC_PANE_LEFT]            = 110,
            [UI_METRIC_ROW_RIGHT]            = 9,
            [UI_METRIC_ROW_RIGHT_GAP]        = 12,
            [UI_METRIC_GROUP_BAR]            = 3,
            [UI_METRIC_LEAD_COLUMN]          = 18,
            [UI_METRIC_SUBLINE_INK]          = 1,
            [UI_METRIC_HINT_RULE]            = 1,
            [UI_METRIC_ROW_TEXT_DY]          = -1,
            [UI_METRIC_COVER_RADIUS]         = 0,
            [UI_METRIC_ROW_COVER_RADIUS]     = 0,
            [UI_METRIC_ROW_RULE]             = 0,
            /* the line on column 217 */
            [UI_METRIC_SCROLLBAR_LINE]       = 2,
            /* iOS 13's switch, 22 x 13 here (menu.c) */
            [UI_METRIC_SWITCHES]             = 1,
            [UI_METRIC_SETTINGS_TWO_LINES]   = 0, /* as the Video's */
            [UI_METRIC_ACCENT_MARKS]         = 1,
            [UI_METRIC_MENU_MARKS]           = 1,
            [UI_METRIC_SEARCH_RADIUS]        = 6,
            [UI_METRIC_LYRICS_DIM]           = 1,
            [UI_METRIC_SELECTION_INK]        = 1,
            [UI_METRIC_SETTINGS_SELECTION]   = 1,
            [UI_METRIC_PLAYING_SUBLINE]      = 1,
            [UI_METRIC_ROW_COVER_INSET]      = 3,
            [UI_METRIC_RING_TRACK]           = 1,
            [UI_METRIC_HEADER_CENTRED]       = 1,
            [UI_METRIC_CHEVRON_INSET]        = 6,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
#else
        .list_font = "19-Inter-SemiBold",
        .selector_bevel = false,
        .cover_colours = false,
        .pane_slideshow = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/19-Inter-SemiBold.fnt",
            /* 13 px hints and 14 px values: at 11 px both are hard to read on
               the LCD */
            [UI_FONT_HINT]          = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/17-Inter-Medium.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/18-Inter-SemiBold.fnt",
            /* the font the skins load too */
            [UI_FONT_GROUP]         = FONT_DIR "/18-Inter-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
            [UI_FONT_HEADER_NAME]   = FONT_DIR "/18-Inter-SemiBold.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]           = 30,
            /* a row's cover starts at the list's edge and its text 6 px after
               it */
            [UI_METRIC_TEXT_INSET]           = 8,
            [UI_METRIC_INITIAL_HEIGHT]       = 72,
            [UI_METRIC_INITIAL_MARGIN]       = 16,
            [UI_METRIC_STATUS_ROWS]          = 30,
            [UI_METRIC_PANEL_HEAD_PLAIN]     = 1,
            /* the chevron on columns 308 to 311 (UI_METRIC_CHEVRON_INSET) */
            [UI_METRIC_CHEVRON_MARGIN]       = 12,
            [UI_METRIC_LEAD_GAP]             = 8,
            /* a value ends at 308, or at 296 before a chevron */
            [UI_METRIC_VALUE_MARGIN]         = 12,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 24,
            [UI_METRIC_VALUE_GAP]            = 12,
            [UI_METRIC_HINT_X]               = 8,
            [UI_METRIC_HINT_TOP]             = 10,
            [UI_METRIC_HINT_PITCH]           = 18,
            /* 35 px: the name's part is its whole cell of 19, the second
               line's 15 a row under it. Six fill the list's 210 px */
            [UI_METRIC_NAME_PART_CUT]        = 0,
            [UI_METRIC_SUBLINE_GAP]          = 1,
            [UI_METRIC_NAME_TEXT_DY]         = 0,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 6,
            /* the cover 60 px with 5 over and under it: two rows of two
               lines, or with HEADER_CENTRED the middle of three rows of one */
            [UI_METRIC_HEADER_COVER_TOP]     = 5,
            [UI_METRIC_HEADER_COVER_GAP]     = 12,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 12,
            [UI_METRIC_HEADER_NAME_TOP]      = 6,
            [UI_METRIC_HEADER_NAME_LEADING]  = 2,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 2,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 2,
            [UI_METRIC_HEADER_FOOT]          = 5,
            [UI_METRIC_HEADER_COVER_RADIUS]  = 3,
            [UI_METRIC_SELECTION_RADIUS]     = 0,
            [UI_METRIC_CHEVRON_ALL]          = 1,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 0,
            [UI_METRIC_PANE_LEFT]            = 160,
            [UI_METRIC_ROW_RIGHT]            = 12,
            [UI_METRIC_ROW_RIGHT_GAP]        = 16,
            [UI_METRIC_GROUP_BAR]            = 3,
            [UI_METRIC_LEAD_COLUMN]          = 24,
            [UI_METRIC_SUBLINE_INK]          = 1,
            [UI_METRIC_HINT_RULE]            = 1,
            [UI_METRIC_ROW_TEXT_DY]          = -1,
            [UI_METRIC_COVER_RADIUS]         = 0,
            [UI_METRIC_ROW_COVER_RADIUS]     = 0,
            [UI_METRIC_ROW_RULE]             = 0,
            /* the line on column 317 */
            [UI_METRIC_SCROLLBAR_LINE]       = 2,
            [UI_METRIC_SWITCHES]             = 1,
            [UI_METRIC_ACCENT_MARKS]         = 1,
            [UI_METRIC_MENU_MARKS]           = 1,
            [UI_METRIC_SEARCH_RADIUS]        = 8,
            [UI_METRIC_LYRICS_DIM]           = 1,
            [UI_METRIC_SELECTION_INK]        = 1,
            [UI_METRIC_SETTINGS_SELECTION]   = 1,
            [UI_METRIC_PLAYING_SUBLINE]      = 1,
            [UI_METRIC_ROW_COVER_INSET]      = 4,
            [UI_METRIC_RING_TRACK]           = 1,
            [UI_METRIC_HEADER_CENTRED]       = 1,
            [UI_METRIC_CHEVRON_INSET]        = 8,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
#endif /* UI_220X176 */
        .scrollbar_thumb = {
            RGB(0x75, 0x75, 0x7a), RGB(0x75, 0x75, 0x7a), RGB(0x75, 0x75, 0x7a),
            RGB(0x75, 0x75, 0x7a), RGB(0x75, 0x75, 0x7a), RGB(0x75, 0x75, 0x7a),
            RGB(0x75, 0x75, 0x7a), RGB(0x75, 0x75, 0x7a), RGB(0x75, 0x75, 0x7a),
            RGB(0x75, 0x75, 0x7a),
        },
    },
    /* Neo: the colours its mockup's specification gives, as the screen shows
       them, in rows of 30 px with a flat selection */
    [UI_THEME_NEO] = {
        /* The surfaces' colours here only name a surface, which the user's
           tone colours (tone_surfaces); texts, glyphs and plaques are as
           given */
        .look = {
            {
                .skin = "Neo",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]            = RGB(0x29, 0x24, 0x21),
                    [UI_COLOUR_GROUND]          = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_GROUP_TEXT]      = RGB(0x52, 0x51, 0x4a),
                    [UI_COLOUR_GROUP_BAR]       = RGB(0xde, 0xdb, 0xd6),
                    /* the band's own tone, so that no line shows on it */
                    [UI_COLOUR_GROUP_RULE]      = RGB(0xde, 0xdb, 0xd6),
                    /* the ink where no tone applies; tone_make() tints it or,
                       without Tinted Background, makes it a neutral grey */
                    [UI_COLOUR_GROUP_NAME]      = RGB(0x29, 0x24, 0x21),
                    [UI_COLOUR_VALUE]           = RGB(0x52, 0x51, 0x4a),
                    /* Small text is denser than the second lines' grey
                       (#56524D, #B8B1A8 on the screen). On the selected row
                       it takes the row's ink, so the row can be as deep as
                       its tone asks */
                    [UI_COLOUR_VALUE_SELECTED]  = RGB(0x29, 0x24, 0x21),
                    [UI_COLOUR_INITIAL_BOX]     = RGB(0xc6, 0xcf, 0xde),
                    [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_SEARCH_SECOND]   = RGB(0x52, 0x51, 0x4a),
                    [UI_COLOUR_SEARCH_FIELD]    = RGB(0xde, 0xdb, 0xd6),
                    [UI_COLOUR_SEARCH_RULE]     = RGB(0xe7, 0xdf, 0xd6),
                    [UI_COLOUR_SEARCH_DIM]      = RGB(0xa5, 0x9e, 0x94),
                    /* also Search's chosen letter and Quick Scroll's box */
                    [UI_COLOUR_SELECTOR_START]  = RGB(0xc6, 0xcf, 0xde),
                    [UI_COLOUR_SELECTOR_END]    = RGB(0xc6, 0xcf, 0xde),
                    [UI_COLOUR_SELECTOR_TEXT]   = RGB(0x29, 0x24, 0x21),
                    [UI_COLOUR_QUIET]           = RGB(0xa5, 0x9e, 0x94),
                    [UI_COLOUR_LEAD]            = RGB(0x52, 0x51, 0x4a),
                    [UI_COLOUR_BITRATE]         = RGB(0x52, 0x51, 0x4a),
                    /* A star not set is an outline in the user's colour at
                       this grey's lightness, 55 % (48 % dark); the stars'
                       picture marks the outline in this grey */
                    [UI_COLOUR_RATING_UNSET]    = RGB(0x8c, 0x8e, 0x8c),
                    /* the ground's light tone on it reads 12.9 to 1, 9.1 to 1
                       in the dark look */
                    [UI_COLOUR_SPLASH_FILL]     = RGB(0x29, 0x24, 0x21),
                    [UI_COLOUR_SPLASH_TEXT]     = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_HINT_TEXT]       = RGB(0x52, 0x51, 0x4a),
                    [UI_COLOUR_HINT_BAND]       = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0xa5, 0x9e, 0x94),
                    [UI_COLOUR_INITIAL_TEXT]    = RGB(0x29, 0x24, 0x21),
                    [UI_COLOUR_COVER_TILE]      = RGB(0xe7, 0xdf, 0xd6),
                    [UI_COLOUR_NOTE_TOP]        = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_NOTE_FOOT]       = RGB(0xa5, 0x9e, 0x94),
                    /* Now Playing's artist: a step from the dense grey, which
                       Cover Colours' text roles take as they take that grey
                       (make_neo_theme.py's ACCENT) */
                    [UI_COLOUR_ACCENT]          = RGB(0x52, 0x55, 0x4a),
                    /* never the user's colour: tone_make() keeps it */
                    [UI_COLOUR_BADGE]           = BADGE_LIGHT,
                },
                .scrollbar_track = { { 0xef, 0xeb, 0xe7 }, { 0xef, 0xeb, 0xe7 } },
                .initial_opacity = 16,
            },
            {
                .skin = "Neo-Dark",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]            = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_GROUND]          = RGB(0x21, 0x1c, 0x18),
                    [UI_COLOUR_GROUP_TEXT]      = RGB(0xb5, 0xb2, 0xa5),
                    [UI_COLOUR_GROUP_BAR]       = RGB(0x31, 0x2c, 0x29),
                    [UI_COLOUR_GROUP_RULE]      = RGB(0x31, 0x2c, 0x29),
                    [UI_COLOUR_GROUP_NAME]      = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_VALUE]           = RGB(0xb5, 0xb2, 0xa5),
                    [UI_COLOUR_VALUE_SELECTED]  = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_INITIAL_BOX]     = RGB(0x31, 0x34, 0x39),
                    [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x21, 0x1c, 0x18),
                    [UI_COLOUR_SEARCH_SECOND]   = RGB(0xb5, 0xb2, 0xa5),
                    [UI_COLOUR_SEARCH_FIELD]    = RGB(0x31, 0x2c, 0x29),
                    [UI_COLOUR_SEARCH_RULE]     = RGB(0x31, 0x30, 0x29),
                    [UI_COLOUR_SEARCH_DIM]      = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_SELECTOR_START]  = RGB(0x31, 0x34, 0x39),
                    [UI_COLOUR_SELECTOR_END]    = RGB(0x31, 0x34, 0x39),
                    [UI_COLOUR_SELECTOR_TEXT]   = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_QUIET]           = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_LEAD]            = RGB(0xb5, 0xb2, 0xa5),
                    [UI_COLOUR_BITRATE]         = RGB(0xb5, 0xb2, 0xa5),
                    [UI_COLOUR_RATING_UNSET]    = RGB(0x7b, 0x79, 0x7b),
                    [UI_COLOUR_SPLASH_FILL]     = RGB(0x42, 0x3c, 0x39),
                    [UI_COLOUR_SPLASH_TEXT]     = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_HINT_TEXT]       = RGB(0xb5, 0xb2, 0xa5),
                    [UI_COLOUR_HINT_BAND]       = RGB(0x21, 0x1c, 0x18),
                    [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_INITIAL_TEXT]    = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_COVER_TILE]      = RGB(0x31, 0x30, 0x29),
                    [UI_COLOUR_NOTE_TOP]        = RGB(0xa5, 0x9e, 0x94),
                    [UI_COLOUR_NOTE_FOOT]       = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_ACCENT]          = RGB(0xb5, 0xb6, 0xa5),
                    [UI_COLOUR_BADGE]           = BADGE_DARK,
                },
                .scrollbar_track = { { 0x21, 0x1c, 0x18 }, { 0x21, 0x1c, 0x18 } },
                .initial_opacity = 16,
            },
        },
#ifdef UI_220X176
        /* The iPod photo's: 15 px type in rows of 20 and rows of two lines
           of 32 with covers of LINE_COVER_SIZE, so that whole rows fill the
           list's 160 px. The glyphs are the Video's at their own sizes */
        .list_font = "15-Inter-SemiBold",
        .selector_bevel = false,
        .cover_colours = false,
        .pane_slideshow = true,
        .cover_tone = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/15-Inter-SemiBold.fnt",
            /* fonts with every alphabet, as each of these can be translated */
            [UI_FONT_HINT]          = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Medium.fnt",
            /* the font the skins load too */
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]           = 20,
            [UI_METRIC_TEXT_INSET]           = 6,
            [UI_METRIC_INITIAL_HEIGHT]       = 64,
            [UI_METRIC_INITIAL_MARGIN]       = 6,
            [UI_METRIC_SPLASH_RADIUS]        = 7,
            [UI_METRIC_SPLASH_PAD_X]         = 10,
            [UI_METRIC_SPLASH_PAD_Y]         = 5,
            [UI_METRIC_STATUS_ROWS]          = 16,
            [UI_METRIC_PANEL_HEAD_PLAIN]     = 1,
            [UI_METRIC_CHEVRON_MARGIN]       = 6,
            [UI_METRIC_LEAD_GAP]             = 6,
            /* a value ends at 209, or at 202 before a chevron */
            [UI_METRIC_VALUE_MARGIN]         = 11,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 18,
            [UI_METRIC_VALUE_GAP]            = 7,
            [UI_METRIC_HINT_X]               = 6,
            [UI_METRIC_HINT_TOP]             = 4,
            [UI_METRIC_HINT_PITCH]           = 15,
            /* 32 px: the name's part 16 with its cell of 15 at its top, so
               that a 16 px Unifont letter stays whole; the second line's 14
               two rows under it. No letter of any alphabet in the fonts
               reaches into the other line's cell */
            [UI_METRIC_NAME_PART_CUT]        = -1,
            [UI_METRIC_SUBLINE_GAP]          = 2,
            [UI_METRIC_NAME_TEXT_DY]         = -1,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 7,
            /* two rows of one line, so that five songs show under it: the
               cover 38 px with 3 over and under it */
            [UI_METRIC_HEADER_COVER_TOP]     = 3,
            [UI_METRIC_HEADER_COVER_GAP]     = 8,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 6,
            [UI_METRIC_HEADER_NAME_TOP]      = 1,
            [UI_METRIC_HEADER_NAME_LEADING]  = 0,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 0,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 0,
            [UI_METRIC_HEADER_FOOT]          = 3,
            [UI_METRIC_HEADER_COVER_RADIUS]  = 4,
            [UI_METRIC_HEADER_COVER_SIZE]    = 38,
            [UI_METRIC_HEADER_CENTRED]       = 1,
            [UI_METRIC_SELECTION_RADIUS]     = 5,
            /* The selection is 2 px from the screen's edges, the names and
               chevrons 4 px inside it. The rows lose a pixel while the 2 px
               capsule shows, so a column stays between them
               (UI_METRIC_SCROLLBAR_GAP, list.c) */
            [UI_METRIC_SELECTION_INSET_X]    = 2,
            [UI_METRIC_SELECTION_INSET_Y]    = 1,
            /* a row without a cover: its text 2 px inside the selection */
            [UI_METRIC_ROW_COVER_INSET]      = 4,
            [UI_METRIC_CHEVRON_ALL]          = 1,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 0,
            [UI_METRIC_PANE_LEFT]            = 110,
            [UI_METRIC_ROW_RIGHT]            = 12,
            [UI_METRIC_ROW_RIGHT_GAP]        = 7,
            [UI_METRIC_SCROLLBAR_CAPSULE]    = 2,
            [UI_METRIC_SCROLLBAR_GAP]        = 1,
            [UI_METRIC_SELECTION_INK]        = 1,
            [UI_METRIC_GROUP_BAR]            = 2,
            [UI_METRIC_LEAD_COLUMN]          = 18,
            [UI_METRIC_SUBLINE_INK]          = 1,
            [UI_METRIC_HINT_RULE]            = 1,
            [UI_METRIC_ROW_TEXT_DY]          = -1,
            [UI_METRIC_COVER_RADIUS]         = 0,
            [UI_METRIC_ROW_COVER_RADIUS]     = 0,
            /* On and Off in words, as the Video's Neo */
            [UI_METRIC_SWITCHES]             = 0,
            [UI_METRIC_SETTINGS_TWO_LINES]   = 0, /* as the Video's */
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
#else
        .list_font = "19-Inter-SemiBold",
        .selector_bevel = false,
        .cover_colours = false,
        .cover_tone = true,
        .pane_slideshow = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/19-Inter-SemiBold.fnt",
            /* 13 px hints and 14 px values: at 12 and 13 px they are small on
               the LCD */
            [UI_FONT_HINT]          = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/18-Inter-SemiBold.fnt",
            /* 14 px (the skins' font, loaded already): at 11 px low in its
               row a section's name does not read as one on the LCD */
            [UI_FONT_GROUP]         = FONT_DIR "/18-Inter-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]           = 30,
            /* The selection is 4 px from the screen's edges, the chevrons 4 px
               inside its end. The rows lose a pixel while the capsule shows,
               so two columns stay between them (UI_METRIC_SCROLLBAR_GAP,
               list.c) */
            [UI_METRIC_TEXT_INSET]           = 10,
            [UI_METRIC_INITIAL_HEIGHT]       = 72,
            [UI_METRIC_INITIAL_MARGIN]       = 12,
            [UI_METRIC_SPLASH_RADIUS]        = 9,
            [UI_METRIC_SPLASH_PAD_X]         = 14,
            [UI_METRIC_SPLASH_PAD_Y]         = 7,
            [UI_METRIC_STATUS_ROWS]          = 29,
            [UI_METRIC_PANEL_HEAD_PLAIN]     = 1,
            [UI_METRIC_CHEVRON_MARGIN]       = 8,
            [UI_METRIC_LEAD_GAP]             = 8,
            /* a value ends at 306, or at 296 before a chevron */
            [UI_METRIC_VALUE_MARGIN]         = 14,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 24,
            [UI_METRIC_VALUE_GAP]            = 10,
            [UI_METRIC_HINT_X]               = 10,
            [UI_METRIC_HINT_TOP]             = 6,
            [UI_METRIC_HINT_PITCH]           = 18,
            /* 35 px: the name's part is its whole cell of 19, so no g or y is
               cut; the second line's 15 a row under it. Six fill the 210 px */
            [UI_METRIC_NAME_PART_CUT]        = 0,
            [UI_METRIC_SUBLINE_GAP]          = 1,
            [UI_METRIC_NAME_TEXT_DY]         = 0,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            /* the cover on columns 0 to 35, the text's cell from 46 */
            [UI_METRIC_ROW_COVER_GAP]        = 10,
            /* two rows of one line, so that five songs show under it: the
               cover 52 px with 4 over and under it. A name of two lines
               makes it three rows, the cover in their middle */
            [UI_METRIC_HEADER_COVER_TOP]     = 4,
            [UI_METRIC_HEADER_COVER_GAP]     = 12,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 10,
            [UI_METRIC_HEADER_NAME_TOP]      = 3,
            [UI_METRIC_HEADER_NAME_LEADING]  = 0,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 2,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 0,
            [UI_METRIC_HEADER_FOOT]          = 4,
            [UI_METRIC_HEADER_COVER_RADIUS]  = 5,
            [UI_METRIC_HEADER_COVER_SIZE]    = 52,
            [UI_METRIC_HEADER_CENTRED]       = 1,
            [UI_METRIC_SELECTION_RADIUS]     = 7,
            [UI_METRIC_SELECTION_INSET_X]    = 4,
            [UI_METRIC_SELECTION_INSET_Y]    = 2,
            /* a row without a cover: its text 2 px inside the selection */
            [UI_METRIC_ROW_COVER_INSET]      = 6,
            [UI_METRIC_CHEVRON_ALL]          = 1,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 0,
            [UI_METRIC_PANE_LEFT]            = 160,
            [UI_METRIC_ROW_RIGHT]            = 14,
            [UI_METRIC_ROW_RIGHT_GAP]        = 10,
            [UI_METRIC_SCROLLBAR_CAPSULE]    = 3,
            [UI_METRIC_SCROLLBAR_GAP]        = 2,
            [UI_METRIC_SELECTION_INK]        = 1,
            [UI_METRIC_GROUP_BAR]            = 2,
            [UI_METRIC_LEAD_COLUMN]          = 24,
            [UI_METRIC_SUBLINE_INK]          = 1,
            [UI_METRIC_HINT_RULE]            = 1,
            [UI_METRIC_ROW_TEXT_DY]          = -1,
            [UI_METRIC_COVER_RADIUS]         = 0,
            [UI_METRIC_ROW_COVER_RADIUS]     = 0,
            /* On and Off in words: a switch in the selected row's own colour
               reads the same either way */
            [UI_METRIC_SWITCHES]             = 0,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
#endif /* UI_220X176 */
        .scrollbar_thumb = {
            RGB(0xa5, 0x9e, 0x94), RGB(0xa5, 0x9e, 0x94), RGB(0xa5, 0x9e, 0x94),
            RGB(0xa5, 0x9e, 0x94), RGB(0xa5, 0x9e, 0x94), RGB(0xa5, 0x9e, 0x94),
            RGB(0xa5, 0x9e, 0x94), RGB(0xa5, 0x9e, 0x94), RGB(0xa5, 0x9e, 0x94),
            RGB(0xa5, 0x9e, 0x94),
        },
    },
    /* Dieter: warm greys lit from the top on the skins' shared backdrop, the
       colours of themes/tools/make_dieter_theme.py's LOOKS */
    [UI_THEME_DIETER] = {
        .look = {
            {
                .skin = "Dieter",
                .backdrop = BACKDROP_DIR "/Dieter.bmp",
                .colour = {
                    [UI_COLOUR_TEXT]            = RGB(0x21, 0x1c, 0x18),
                    [UI_COLOUR_GROUND]          = RGB(0xf7, 0xf3, 0xef),
                    [UI_COLOUR_GROUP_TEXT]      = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_GROUP_BAR]       = RGB(0xe7, 0xe3, 0xde),
                    [UI_COLOUR_GROUP_RULE]      = RGB(0xce, 0xcb, 0xc6),
                    [UI_COLOUR_VALUE]           = RGB(0x6b, 0x69, 0x63),
                    /* only the selected name takes the signal colour */
                    [UI_COLOUR_VALUE_SELECTED]  = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_INITIAL_BOX]     = RGB(0xde, 0xdf, 0xde),
                    [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0xf7, 0xf3, 0xef),
                    [UI_COLOUR_SEARCH_SECOND]   = RGB(0x6b, 0x69, 0x63),
                    /* Search's field: its floor, top wall and lit lip */
                    [UI_COLOUR_SEARCH_FIELD]    = RGB(0xef, 0xeb, 0xe7),
                    [UI_COLOUR_SEARCH_RULE]     = RGB(0xce, 0xc7, 0xc6),
                    [UI_COLOUR_SEARCH_DIM]      = RGB(0xad, 0xa6, 0x9c),
                    [UI_COLOUR_SEARCH_LIP]      = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SELECTOR_START]  = RGB(0xd6, 0xd3, 0xce),
                    [UI_COLOUR_SELECTOR_END]    = RGB(0xd6, 0xd3, 0xce),
                    [UI_COLOUR_SELECTOR_TEXT]   = RGB(0x21, 0x1c, 0x18),
                    [UI_COLOUR_QUIET]           = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_LEAD]            = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_BITRATE]         = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_SPLASH_FILL]     = RGB(0x21, 0x1c, 0x18),
                    [UI_COLOUR_SPLASH_TEXT]     = RGB(0xf7, 0xf3, 0xef),
                    [UI_COLOUR_HINT_TEXT]       = RGB(0x6b, 0x69, 0x63),
                    /* the backdrop's ground */
                    [UI_COLOUR_HINT_BAND]       = RGB(0xf7, 0xf3, 0xef),
                    [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x6b, 0x69, 0x63),
                    /* Quick Scroll's letter engraved in its key: its floor a
                       little darker than the face (E2DFDA), its top and left
                       walls' shade, its lower right's lit lip */
                    [UI_COLOUR_INITIAL_TEXT]    = RGB(0x9e, 0x9c, 0x99),
                    [UI_COLOUR_INITIAL_SHADE]   = RGB(0x66, 0x64, 0x62),
                    [UI_COLOUR_INITIAL_LIP]     = RGB(0xff, 0xff, 0xff),
                    /* a missing cover's tile: the pane's floor and its
                       grille's holes */
                    [UI_COLOUR_COVER_TILE]      = RGB(0xe7, 0xe3, 0xde),
                    [UI_COLOUR_NOTE_TOP]        = RGB(0xa5, 0x9e, 0x94),
                    [UI_COLOUR_NOTE_FOOT]       = RGB(0xa5, 0x9e, 0x94),
                    /* the speaker, the marks and an episode's ring are ink */
                    [UI_COLOUR_ACCENT]          = RGB(0x21, 0x1c, 0x18),
                    [UI_COLOUR_SCROLLBAR_LINE]  = RGB(0xce, 0xcb, 0xc6),
                    [UI_COLOUR_LYRICS_DIM]      = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_RING_TRACK]      = RGB(0xd6, 0xcf, 0xce),
                    [UI_COLOUR_RING_TICK]       = RGB(0x6b, 0x69, 0x63),
                    [UI_COLOUR_RING_TICK_MINOR] = RGB(0xa5, 0xa2, 0x9c),
                    [UI_COLOUR_BADGE]           = BADGE_LIGHT,
                },
#ifdef UI_220X176
                /* no lit top row; a row's cover takes its first 32 columns,
                   the whole row high */
                .bevel = { 0, 0, 14 },
#else
                .bevel = { 35, 0, 14 },
#endif
                .scrollbar_track = { { 0xf7, 0xf3, 0xef }, { 0xf7, 0xf3, 0xef } },
                .initial_opacity = 16,
            },
            {
                .skin = "Dieter-Dark",
                .backdrop = BACKDROP_DIR "/Dieter-Dark.bmp",
                .colour = {
                    [UI_COLOUR_TEXT]            = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_GROUND]          = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_GROUP_TEXT]      = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_GROUP_BAR]       = RGB(0x26, 0x26, 0x26),
                    [UI_COLOUR_GROUP_RULE]      = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_VALUE]           = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_VALUE_SELECTED]  = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_INITIAL_BOX]     = RGB(0x6b, 0x69, 0x6b),
                    [UI_COLOUR_SCROLLBAR_EDGE]  = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_SEARCH_SECOND]   = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_SEARCH_FIELD]    = RGB(0x10, 0x10, 0x10),
                    [UI_COLOUR_SEARCH_RULE]     = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SEARCH_DIM]      = RGB(0x6b, 0x69, 0x6b),
                    [UI_COLOUR_SEARCH_LIP]      = RGB(0x31, 0x30, 0x31),
                    [UI_COLOUR_SELECTOR_START]  = RGB(0x31, 0x30, 0x31),
                    [UI_COLOUR_SELECTOR_END]    = RGB(0x31, 0x30, 0x31),
                    [UI_COLOUR_SELECTOR_TEXT]   = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_QUIET]           = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_LEAD]            = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_BITRATE]         = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_SPLASH_FILL]     = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_SPLASH_TEXT]     = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_HINT_TEXT]       = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_HINT_BAND]       = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_SCROLLBAR_THUMB] = RGB(0x9c, 0x9a, 0x9c),
                    /* engraved the same in the dark key's face (6A6A6A) */
                    [UI_COLOUR_INITIAL_TEXT]    = RGB(0x42, 0x42, 0x42),
                    [UI_COLOUR_INITIAL_SHADE]   = RGB(0x20, 0x20, 0x20),
                    [UI_COLOUR_INITIAL_LIP]     = RGB(0x97, 0x97, 0x97),
                    [UI_COLOUR_COVER_TILE]      = RGB(0x29, 0x28, 0x29),
                    [UI_COLOUR_NOTE_TOP]        = RGB(0x08, 0x08, 0x08),
                    [UI_COLOUR_NOTE_FOOT]       = RGB(0x08, 0x08, 0x08),
                    [UI_COLOUR_ACCENT]          = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_SCROLLBAR_LINE]  = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_LYRICS_DIM]      = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_RING_TRACK]      = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_RING_TICK]       = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_RING_TICK_MINOR] = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_BADGE]           = BADGE_DARK,
                },
#ifdef UI_220X176
                .bevel = { 0, 0, 30 },
#else
                .bevel = { 12, 0, 30 },
#endif
                .scrollbar_track = { { 0x18, 0x18, 0x18 }, { 0x18, 0x18, 0x18 } },
                .initial_opacity = 16,
            },
        },
#ifdef UI_220X176
        /* The iPod photo's: rows of 20 in 15 px type and rows of two lines of
           32 with covers of LINE_COVER_SIZE at the edge */
        .list_font = "15-Inter-SemiBold",
        .selector_bevel = true,
        .cover_colours = false,
        .pane_slideshow = true,
        .flat_cover = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/15-Inter-SemiBold.fnt",
            [UI_FONT_HINT]          = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Medium.fnt",
            /* the font the skins load too */
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
        },
        .metric = {
            /* rows of 20 and of 32 from y 16: 8 or 5 of them fill the list */
            [UI_METRIC_ROW_HEIGHT]           = 20,
            [UI_METRIC_TEXT_INSET]           = 4,
            [UI_METRIC_INITIAL_HEIGHT]       = 56,
            [UI_METRIC_INITIAL_MARGIN]       = 12,
            [UI_METRIC_SPLASH_RADIUS]        = 4,
            [UI_METRIC_SPLASH_PAD_X]         = 10,
            [UI_METRIC_SPLASH_PAD_Y]         = 5,
            [UI_METRIC_STATUS_ROWS]          = 17,
            [UI_METRIC_PANEL_HEAD_PLAIN]     = 1,
            [UI_METRIC_CHEVRON_MARGIN]       = 8,
            [UI_METRIC_LEAD_GAP]             = 6,
            [UI_METRIC_VALUE_MARGIN]         = 14,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 18,
            [UI_METRIC_VALUE_GAP]            = 7,
            [UI_METRIC_HINT_X]               = 4, /* the rows' text's */
            [UI_METRIC_HINT_TOP]             = 5,
            [UI_METRIC_HINT_PITCH]           = 15,
            /* 32 px: the name's part 16, the second line's 14 two rows under
               it */
            [UI_METRIC_NAME_PART_CUT]        = -1,
            [UI_METRIC_SUBLINE_GAP]          = 2,
            [UI_METRIC_NAME_TEXT_DY]         = -1,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 9,
            /* two rows of one line: the cover 38 px with 3 over and under it */
            [UI_METRIC_HEADER_COVER_TOP]     = 3,
            [UI_METRIC_HEADER_COVER_GAP]     = 8,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 14,
            [UI_METRIC_HEADER_NAME_TOP]      = 1,
            [UI_METRIC_HEADER_NAME_LEADING]  = 0,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 0,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 0,
            [UI_METRIC_HEADER_FOOT]          = 3,
            [UI_METRIC_HEADER_COVER_SIZE]    = 38,
            [UI_METRIC_HEADER_CENTRED]       = 1,
            [UI_METRIC_SELECTION_RADIUS]     = 0,
            [UI_METRIC_ROW_COVER_INSET]      = 4,
            [UI_METRIC_CHEVRON_ALL]          = 0,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 1,
            [UI_METRIC_PANE_LEFT]            = 110,
            [UI_METRIC_GROUP_BAR]            = 0,
            [UI_METRIC_GROUP_HAIRLINE]       = 2,
            [UI_METRIC_LEAD_COLUMN]          = 20,
            [UI_METRIC_HINT_RULE]            = 1,
            [UI_METRIC_ROW_TEXT_DY]          = 0,
            [UI_METRIC_SCROLLBAR_LINE]       = 2,
            [UI_METRIC_SCROLLBAR_THUMB_W]    = 3,
            [UI_METRIC_ACCENT_MARKS]         = 1,
            [UI_METRIC_LYRICS_DIM]           = 1,
            [UI_METRIC_RING_TRACK]           = 1,
            [UI_METRIC_SELECTION_SIGNAL]     = 1,
            [UI_METRIC_SETTINGS_TWO_LINES]   = 0, /* one line, as the Video's */
            [UI_METRIC_PANE_SHADE]           = 35,
            [UI_METRIC_RING_TICKS]           = 1,
            [UI_METRIC_SEARCH_KEYS]          = 1,
            [UI_METRIC_COVER_GLASS]          = 1,
            [UI_METRIC_SWITCHES]             = 2,
            [UI_METRIC_SPLASH_HIGHLIGHT]     = 25,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
#else
        .list_font = "19-Inter-SemiBold",
        .selector_bevel = true,
        .cover_colours = false,
        .flat_cover = true,
        .pane_slideshow = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/19-Inter-SemiBold.fnt",
            [UI_FONT_HINT]          = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/18-Inter-SemiBold.fnt",
            /* the status line's font, which the skins load */
            [UI_FONT_GROUP]         = FONT_DIR "/15-Inter-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
        },
        .metric = {
            /* rows of 27 and of 36 from y 24: 8 or 6 of them fill the list */
            [UI_METRIC_ROW_HEIGHT]           = 27,
            /* the iPod photo's inset; the clock's margin of 16 is the status
               bar's */
            [UI_METRIC_TEXT_INSET]           = 4,
            [UI_METRIC_INITIAL_HEIGHT]       = 72,
            [UI_METRIC_INITIAL_MARGIN]       = 16,
            [UI_METRIC_SPLASH_RADIUS]        = 4,
            [UI_METRIC_SPLASH_PAD_X]         = 14,
            [UI_METRIC_SPLASH_PAD_Y]         = 7,
            [UI_METRIC_STATUS_ROWS]          = 24,
            [UI_METRIC_PANEL_HEAD_PLAIN]     = 1,
            [UI_METRIC_CHEVRON_MARGIN]       = 14,
            [UI_METRIC_LEAD_GAP]             = 8,
            /* a value ends at the margin, or 8 px before the chevron */
            [UI_METRIC_VALUE_MARGIN]         = 16,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 27,
            [UI_METRIC_VALUE_GAP]            = 10,
            [UI_METRIC_HINT_X]               = 4, /* the rows' text's */
            [UI_METRIC_HINT_TOP]             = 6,
            [UI_METRIC_HINT_PITCH]           = 18,
            /* 36 px: the name's cell of 19, the second line's 15 two rows
               under it */
            [UI_METRIC_NAME_PART_CUT]        = 0,
            [UI_METRIC_SUBLINE_GAP]          = 2,
            [UI_METRIC_NAME_TEXT_DY]         = 0,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 10,
            /* two rows of one line: the cover 52 px with 4 over and under it,
               the texts 12 px after it */
            [UI_METRIC_HEADER_COVER_TOP]     = 4,
            [UI_METRIC_HEADER_COVER_GAP]     = 12,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 16,
            [UI_METRIC_HEADER_NAME_TOP]      = 3,
            [UI_METRIC_HEADER_NAME_LEADING]  = 0,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 0,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 0,
            [UI_METRIC_HEADER_FOOT]          = 4,
            [UI_METRIC_HEADER_COVER_SIZE]    = 52,
            [UI_METRIC_HEADER_CENTRED]       = 1,
            [UI_METRIC_SELECTION_RADIUS]     = 0,
            [UI_METRIC_ROW_COVER_INSET]      = 4,
            [UI_METRIC_CHEVRON_ALL]          = 0,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 1,
            [UI_METRIC_PANE_LEFT]            = 160,
            [UI_METRIC_GROUP_BAR]            = 0,
            [UI_METRIC_GROUP_HAIRLINE]       = 4,
            [UI_METRIC_LEAD_COLUMN]          = 26,
            [UI_METRIC_HINT_RULE]            = 1,
            [UI_METRIC_ROW_TEXT_DY]          = 0,
            /* a 1 px line on column 317 with a 3 px thumb */
            [UI_METRIC_SCROLLBAR_LINE]       = 2,
            [UI_METRIC_SCROLLBAR_THUMB_W]    = 3,
            [UI_METRIC_ACCENT_MARKS]         = 1,
            [UI_METRIC_LYRICS_DIM]           = 1,
            [UI_METRIC_RING_TRACK]           = 1,
            [UI_METRIC_SELECTION_SIGNAL]     = 1,
            /* the wall's shadow over Music's slideshow, which fills the pane,
               as the backdrop draws it over the pane's floor */
            [UI_METRIC_PANE_SHADE]           = 35,
            [UI_METRIC_RING_TICKS]           = 1,
            [UI_METRIC_SEARCH_KEYS]          = 1,
            [UI_METRIC_COVER_GLASS]          = 1,
            [UI_METRIC_SWITCHES]             = 2,
            [UI_METRIC_SPLASH_HIGHLIGHT]     = 25,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
#endif /* UI_220X176 */
        .scrollbar_thumb = {
            RGB(0x6b, 0x69, 0x63), RGB(0x6b, 0x69, 0x63), RGB(0x6b, 0x69, 0x63),
            RGB(0x6b, 0x69, 0x63), RGB(0x6b, 0x69, 0x63), RGB(0x6b, 0x69, 0x63),
            RGB(0x6b, 0x69, 0x63), RGB(0x6b, 0x69, 0x63), RGB(0x6b, 0x69, 0x63),
            RGB(0x6b, 0x69, 0x63),
        },
    },
#ifdef UI_THEME_HAS_ZUNE
    [UI_THEME_ZUNE] = {
        .look = {
            /* the accent's names are 4.4 to 1 or more on either ground */
            {
                .skin = "Zune",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]              = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_GROUND]            = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_GROUP_TEXT]        = RGB(0x73, 0x71, 0x73),
                    [UI_COLOUR_GROUP_BAR]         = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_VALUE]             = RGB(0x7b, 0x79, 0x7b),
                    [UI_COLOUR_VALUE_SELECTED]    = ZUNE_ACCENT,
                    [UI_COLOUR_INITIAL_BOX]       = RGB(0xe7, 0xe7, 0xe7),
                    [UI_COLOUR_SCROLLBAR_EDGE]    = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SEARCH_SECOND]     = RGB(0x73, 0x71, 0x73),
                    [UI_COLOUR_SEARCH_FIELD]      = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_SEARCH_RULE]       = RGB(0xde, 0xdf, 0xde),
                    [UI_COLOUR_SEARCH_DIM]        = RGB(0xad, 0xaa, 0xad),
                    [UI_COLOUR_SELECTOR_START]    = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SELECTOR_END]      = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SELECTOR_TEXT]     = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_QUIET]             = RGB(0x73, 0x71, 0x73),
                    [UI_COLOUR_LEAD]              = RGB(0x7b, 0x79, 0x7b),
                    [UI_COLOUR_BITRATE]           = RGB(0x73, 0x71, 0x73),
                    [UI_COLOUR_HINT_TEXT]         = RGB(0x73, 0x71, 0x73),
                    [UI_COLOUR_HINT_BAND]         = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SCROLLBAR_THUMB]   = RGB(0x84, 0x82, 0x84),
                    [UI_COLOUR_INITIAL_TEXT]      = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_COVER_TILE]        = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_NOTE_TOP]          = RGB(0xad, 0xaa, 0xad),
                    [UI_COLOUR_NOTE_FOOT]         = RGB(0xad, 0xaa, 0xad),
                    [UI_COLOUR_ACCENT]            = ZUNE_ACCENT,
                    [UI_COLOUR_ROW_RULE]          = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_SWITCH_ON]         = ZUNE_ACCENT,
                    [UI_COLOUR_SWITCH_OFF]        = RGB(0xce, 0xcb, 0xce),
                    [UI_COLOUR_SCROLLBAR_LINE]    = RGB(0x9c, 0x9a, 0x9c),
                    [UI_COLOUR_LYRICS_DIM]        = RGB(0x84, 0x82, 0x84),
                    [UI_COLOUR_RING_TRACK]        = RGB(0xde, 0xdb, 0xde),
                    [UI_COLOUR_GROUP_RULE]        = RGB(0xde, 0xdf, 0xde),
                    [UI_COLOUR_SETTINGS_SELECTOR] = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_BADGE]             = RGB(0x73, 0x71, 0x73),
                },
                .scrollbar_track = { { 0xff, 0xff, 0xff }, { 0xff, 0xff, 0xff } },
                .initial_opacity = 16,
            },
            /* the player's own: black */
            {
                .skin = "Zune-Dark",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]              = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_GROUND]            = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_GROUP_TEXT]        = RGB(0x84, 0x82, 0x84),
                    [UI_COLOUR_GROUP_BAR]         = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_VALUE]             = RGB(0x6b, 0x69, 0x6b),
                    [UI_COLOUR_VALUE_SELECTED]    = ZUNE_ACCENT,
                    [UI_COLOUR_INITIAL_BOX]       = RGB(0x29, 0x28, 0x29),
                    [UI_COLOUR_SCROLLBAR_EDGE]    = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SEARCH_SECOND]     = RGB(0x84, 0x82, 0x84),
                    [UI_COLOUR_SEARCH_FIELD]      = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_SEARCH_RULE]       = RGB(0x29, 0x28, 0x29),
                    [UI_COLOUR_SEARCH_DIM]        = RGB(0x4a, 0x49, 0x4a),
                    [UI_COLOUR_SELECTOR_START]    = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SELECTOR_END]      = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SELECTOR_TEXT]     = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_QUIET]             = RGB(0x84, 0x82, 0x84),
                    [UI_COLOUR_LEAD]              = RGB(0x6b, 0x69, 0x6b),
                    [UI_COLOUR_BITRATE]           = RGB(0x84, 0x82, 0x84),
                    [UI_COLOUR_HINT_TEXT]         = RGB(0x84, 0x82, 0x84),
                    [UI_COLOUR_HINT_BAND]         = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SCROLLBAR_THUMB]   = RGB(0x84, 0x82, 0x84),
                    [UI_COLOUR_INITIAL_TEXT]      = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_COVER_TILE]        = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_NOTE_TOP]          = RGB(0x4a, 0x49, 0x4a),
                    [UI_COLOUR_NOTE_FOOT]         = RGB(0x4a, 0x49, 0x4a),
                    [UI_COLOUR_ACCENT]            = ZUNE_ACCENT,
                    [UI_COLOUR_ROW_RULE]          = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_SWITCH_ON]         = ZUNE_ACCENT,
                    [UI_COLOUR_SWITCH_OFF]        = RGB(0x42, 0x41, 0x42),
                    [UI_COLOUR_SCROLLBAR_LINE]    = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_LYRICS_DIM]        = RGB(0x6b, 0x69, 0x6b),
                    [UI_COLOUR_RING_TRACK]        = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_GROUP_RULE]        = RGB(0x29, 0x28, 0x29),
                    [UI_COLOUR_SETTINGS_SELECTOR] = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_BADGE]             = RGB(0x84, 0x82, 0x84),
                },
                .scrollbar_track = { { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00 } },
                .initial_opacity = 16,
            },
        },
        .list_font = "Zune-List",
        .selector_bevel = false,
        .cover_colours = false,
        .flat_cover = true,
        .flat_bar = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/Zune-List.fnt",
            [UI_FONT_HINT]          = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
            [UI_FONT_HEADER_NAME]   = FONT_DIR "/Zune-List.fnt",
        },
        .metric = {
            /* six rows under the heading, and the top of a seventh's ground */
            [UI_METRIC_ROW_HEIGHT]           = 29,
            [UI_METRIC_TEXT_INSET]           = 14,
            [UI_METRIC_INITIAL_HEIGHT]       = 72,
            [UI_METRIC_INITIAL_MARGIN]       = 16,
            [UI_METRIC_STATUS_ROWS]          = 20,
            [UI_METRIC_PANEL_HEAD_PLAIN]     = 1,
            [UI_METRIC_CHEVRON_MARGIN]       = 12,
            [UI_METRIC_LEAD_GAP]             = 8,
            [UI_METRIC_VALUE_MARGIN]         = 14,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 14,
            [UI_METRIC_VALUE_GAP]            = 12,
            [UI_METRIC_HINT_X]               = 14,
            [UI_METRIC_HINT_TOP]             = 5,
            [UI_METRIC_HINT_PITCH]           = 17,
            /* 42 px: the name's cell of 24, the second line's of 14 */
            [UI_METRIC_NAME_PART_CUT]        = 0,
            [UI_METRIC_SUBLINE_GAP]          = 4,
            [UI_METRIC_NAME_TEXT_DY]         = 0,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 10,
            /* from a cover's place (list.c COVER_EDGE_X): at 14 */
            [UI_METRIC_ROW_COVER_INSET]      = 4,
            [UI_METRIC_HEADER_COVER_TOP]     = 5,
            [UI_METRIC_HEADER_COVER_GAP]     = 12,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 12,
            [UI_METRIC_HEADER_NAME_TOP]      = 4,
            [UI_METRIC_HEADER_NAME_LEADING]  = 0,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 3,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 2,
            [UI_METRIC_HEADER_FOOT]          = 5,
            [UI_METRIC_HEADER_CENTRED]       = 1,
            [UI_METRIC_SELECTION_EDGE]       = 4,
            /* the accent for the equalizer's, About's and Cover Flow's; a
               list's selected name is the text's (list.c) */
            [UI_METRIC_SELECTION_SIGNAL]     = 1,
            [UI_METRIC_ROW_RIGHT]            = 12,
            [UI_METRIC_ROW_RIGHT_GAP]        = 16,
            [UI_METRIC_GROUP_BAR]            = 3,
            [UI_METRIC_LEAD_COLUMN]          = 24,
            [UI_METRIC_SUBLINE_INK]          = 1,
            [UI_METRIC_SCROLLBAR_LINE]       = 1,
            [UI_METRIC_ACCENT_MARKS]         = 1,
            [UI_METRIC_LYRICS_DIM]           = 1,
            [UI_METRIC_PLAYING_SUBLINE]      = 1,
            [UI_METRIC_RING_TRACK]           = 1,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_NO_PANE]              = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
        .scrollbar_thumb = {
            RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a),
            RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a),
            RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a),
            RGB(0x5a, 0x59, 0x5a),
        },
    },
#endif
#ifdef UI_THEME_HAS_SNOW_LEOPARD
    /* Mac OS X 10.6 and its iTunes: the grey title bar with a window's three
       buttons, the source list's selection between its two lines, iTunes'
       lists on stripes, its scrollbar Aqua's, blue or in Classic's Colour,
       which this theme takes on its own blues (accent_own); the main menu a
       source list beside the pane. Its dark look is the graphite of the
       time's darker applications, as 10.6 had none of its own */
    [UI_THEME_SNOW_LEOPARD] = {
        .look = {
            {
                .skin = "Snow-Leopard",
                .backdrop = BACKDROP_DIR "/SnowLeopard_bd.bmp",
                .colour = {
                    [UI_COLOUR_TEXT]                 = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_GROUND]               = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_GROUP_TEXT]           = RGB(0x60, 0x68, 0x7a),
                    [UI_COLOUR_GROUP_BAR]            = RGB(0xd6, 0xdd, 0xe5),
                    [UI_COLOUR_VALUE]                = RGB(0x6b, 0x6f, 0x78),
                    [UI_COLOUR_VALUE_SELECTED]       = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_INITIAL_BOX]          = RGB(0x20, 0x20, 0x20),
                    [UI_COLOUR_SCROLLBAR_EDGE]       = RGB(0x8c, 0x8e, 0x8c),
                    [UI_COLOUR_SEARCH_SECOND]        = RGB(0x6b, 0x6f, 0x78),
                    [UI_COLOUR_SEARCH_FIELD]         = RGB(0xe6, 0xea, 0xf0),
                    [UI_COLOUR_SEARCH_RULE]          = RGB(0xc6, 0xcc, 0xd6),
                    [UI_COLOUR_SEARCH_DIM]           = RGB(0xb8, 0xbe, 0xc8),
                    [UI_COLOUR_SELECTOR_START]       = RGB(0x5c, 0x93, 0xd5),
                    [UI_COLOUR_SELECTOR_END]         = RGB(0x15, 0x53, 0xaa),
                    [UI_COLOUR_SELECTOR_TEXT]        = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SELECTOR_TOP_LINE]    = RGB(0x45, 0x80, 0xc8),
                    [UI_COLOUR_SELECTOR_FOOT_LINE]   = RGB(0x0f, 0x44, 0x91),
                    [UI_COLOUR_QUIET]                = RGB(0x6b, 0x6f, 0x78),
                    [UI_COLOUR_LEAD]                 = RGB(0x6b, 0x6f, 0x78),
                    [UI_COLOUR_BITRATE]              = RGB(0x8c, 0x8e, 0x94),
                    [UI_COLOUR_HINT_TEXT]            = RGB(0x39, 0x40, 0x4a),
                    [UI_COLOUR_HINT_BAND]            = RGB(0xd6, 0xdd, 0xe5),
                    [UI_COLOUR_HINT_RULE]            = RGB(0xa5, 0xad, 0xb8),
                    [UI_COLOUR_SCROLLBAR_THUMB]      = RGB(0x5c, 0x93, 0xd5),
                    [UI_COLOUR_INITIAL_TEXT]         = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_COVER_TILE]           = RGB(0xd6, 0xdd, 0xe5),
                    [UI_COLOUR_NOTE_TOP]             = RGB(0x60, 0x68, 0x7a),
                    [UI_COLOUR_NOTE_FOOT]            = RGB(0x60, 0x68, 0x7a),
                    [UI_COLOUR_ACCENT]               = RGB(0x2a, 0x6f, 0xd0),
                    [UI_COLOUR_ROW_RULE]             = RGB(0xd6, 0xdb, 0xe2),
                    [UI_COLOUR_ROW_STRIPE]           = RGB(0xed, 0xf3, 0xfe),
                    [UI_COLOUR_SWITCH_ON]            = RGB(0x2a, 0x6f, 0xd0),
                    [UI_COLOUR_SWITCH_OFF]           = RGB(0xb8, 0xbe, 0xc8),
                    [UI_COLOUR_RING_TRACK]           = RGB(0xd6, 0xdd, 0xe5),
                    [UI_COLOUR_GROUP_RULE]           = RGB(0xa5, 0xad, 0xb8),
                    [UI_COLOUR_LYRICS_DIM]           = RGB(0x8c, 0x8e, 0x94),
                    [UI_COLOUR_SETTINGS_SELECTOR]    = RGB(0x15, 0x53, 0xaa),
                    [UI_COLOUR_BADGE]                = RGB(0x6b, 0x6f, 0x78),
                },
                .scrollbar_track = { { 0xd0, 0xd2, 0xd6 }, { 0xf7, 0xf7, 0xf7 } },
                .initial_opacity = 11,
            },
            {
                .skin = "Snow-Leopard-Dark",
                .backdrop = BACKDROP_DIR "/SnowLeopard_bd_dark.bmp",
                .colour = {
                    [UI_COLOUR_TEXT]                 = RGB(0xed, 0xed, 0xef),
                    [UI_COLOUR_GROUND]               = RGB(0x29, 0x28, 0x29),
                    [UI_COLOUR_GROUP_TEXT]           = RGB(0xa5, 0xa8, 0xae),
                    [UI_COLOUR_GROUP_BAR]            = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_VALUE]                = RGB(0x9a, 0x9d, 0xa3),
                    [UI_COLOUR_VALUE_SELECTED]       = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_INITIAL_BOX]          = RGB(0x5a, 0x5c, 0x64),
                    [UI_COLOUR_SCROLLBAR_EDGE]       = RGB(0x5a, 0x5c, 0x60),
                    [UI_COLOUR_SEARCH_SECOND]        = RGB(0x9a, 0x9d, 0xa3),
                    [UI_COLOUR_SEARCH_FIELD]         = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_SEARCH_RULE]          = RGB(0x47, 0x49, 0x4d),
                    [UI_COLOUR_SEARCH_DIM]           = RGB(0x55, 0x57, 0x5c),
                    [UI_COLOUR_SELECTOR_START]       = RGB(0x4a, 0x7f, 0xc0),
                    [UI_COLOUR_SELECTOR_END]         = RGB(0x12, 0x47, 0x92),
                    [UI_COLOUR_SELECTOR_TEXT]        = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SELECTOR_TOP_LINE]    = RGB(0x5b, 0x8c, 0xc9),
                    [UI_COLOUR_SELECTOR_FOOT_LINE]   = RGB(0x0b, 0x33, 0x70),
                    [UI_COLOUR_QUIET]                = RGB(0x9a, 0x9d, 0xa3),
                    [UI_COLOUR_LEAD]                 = RGB(0x9a, 0x9d, 0xa3),
                    [UI_COLOUR_BITRATE]              = RGB(0x8c, 0x8e, 0x94),
                    [UI_COLOUR_HINT_TEXT]            = RGB(0xc6, 0xc9, 0xce),
                    [UI_COLOUR_HINT_BAND]            = RGB(0x31, 0x30, 0x31),
                    [UI_COLOUR_HINT_RULE]            = RGB(0x10, 0x10, 0x10),
                    [UI_COLOUR_SCROLLBAR_THUMB]      = RGB(0x4a, 0x7f, 0xc0),
                    [UI_COLOUR_INITIAL_TEXT]         = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_COVER_TILE]           = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_NOTE_TOP]             = RGB(0x9a, 0x9d, 0xa3),
                    [UI_COLOUR_NOTE_FOOT]            = RGB(0x9a, 0x9d, 0xa3),
                    [UI_COLOUR_ACCENT]               = RGB(0x6e, 0xa4, 0xea),
                    [UI_COLOUR_ROW_RULE]             = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_ROW_STRIPE]           = RGB(0x31, 0x30, 0x31),
                    [UI_COLOUR_SWITCH_ON]            = RGB(0x4a, 0x7f, 0xc0),
                    [UI_COLOUR_SWITCH_OFF]           = RGB(0x55, 0x57, 0x5c),
                    [UI_COLOUR_RING_TRACK]           = RGB(0x47, 0x49, 0x4d),
                    [UI_COLOUR_GROUP_RULE]           = RGB(0x10, 0x10, 0x10),
                    [UI_COLOUR_LYRICS_DIM]           = RGB(0x8c, 0x8e, 0x94),
                    [UI_COLOUR_SETTINGS_SELECTOR]    = RGB(0x12, 0x47, 0x92),
                    [UI_COLOUR_BADGE]                = RGB(0x9a, 0x9d, 0xa3),
                },
                .scrollbar_track = { { 0x1c, 0x1c, 0x1e }, { 0x3a, 0x3b, 0x3e } },
                .initial_opacity = 13,
            },
        },
        .list_font = "19-Inter-SemiBold",
        .selector_bevel = true,
        .cover_colours = false,
        .flat_cover = true,
        .flat_bar = true,
        .pane_slideshow = true,
        .split_slide = true,
        .accent_own = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/19-Inter-SemiBold.fnt",
            [UI_FONT_HINT]          = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/17-Inter-Bold.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Bold.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/19-Inter-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/53-Inter-Letters.fnt",
        },
        .metric = {
            /* ten rows under the title bar */
            [UI_METRIC_ROW_HEIGHT]           = 22,
            [UI_METRIC_TEXT_INSET]           = 8,
            [UI_METRIC_INITIAL_HEIGHT]       = 72,
            [UI_METRIC_INITIAL_MARGIN]       = 16,
            [UI_METRIC_STATUS_ROWS]          = 20,
            [UI_METRIC_CHEVRON_MARGIN]       = 7,
            [UI_METRIC_LEAD_GAP]             = 8,
            [UI_METRIC_VALUE_MARGIN]         = 8,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 21,
            [UI_METRIC_VALUE_GAP]            = 8,
            [UI_METRIC_HINT_X]               = 8,
            [UI_METRIC_HINT_TOP]             = 6,
            [UI_METRIC_HINT_PITCH]           = 18,
            [UI_METRIC_HINT_RULE]            = 2,
            /* a row of two lines 36 px, six under the bar */
            [UI_METRIC_NAME_PART_CUT]        = 0,
            [UI_METRIC_SUBLINE_GAP]          = 2,
            [UI_METRIC_NAME_TEXT_DY]         = 1,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 9,
            [UI_METRIC_PANE_LEFT]            = 160,
            [UI_METRIC_PANE_SHADOW]          = 60,
            [UI_METRIC_HEADER_COVER_TOP]     = 6,
            [UI_METRIC_HEADER_COVER_GAP]     = 10,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 6,
            [UI_METRIC_HEADER_NAME_TOP]      = 5,
            [UI_METRIC_HEADER_NAME_LEADING]  = 2,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 1,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 2,
            [UI_METRIC_HEADER_FOOT]          = 6,
            [UI_METRIC_CHEVRON_ON_PLAY]      = 1,
            [UI_METRIC_GROUP_BAR]            = 1,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_SELECTION_LINES]      = 1,
            [UI_METRIC_LYRICS_DIM]           = 1,
            [UI_METRIC_RING_TRACK]           = 1,
            [UI_METRIC_PANE_PLAIN_COVER]     = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
            [UI_METRIC_RADIO_7G]             = 1,
            [UI_METRIC_ROW_STRIPE]           = 1,
        },
        /* Aqua's thumb: glass, lit along its left and glowing at its right */
        .scrollbar_thumb = {
            RGB(0x2f, 0x5f, 0xae), RGB(0x6d, 0xa3, 0xe2),
            RGB(0xb5, 0xd4, 0xf5), RGB(0x9c, 0xc4, 0xf0),
            RGB(0x5d, 0x9b, 0xe3), RGB(0x4f, 0x92, 0xe0),
            RGB(0x68, 0xaa, 0xee), RGB(0x8c, 0xc8, 0xfa),
            RGB(0x9f, 0xd8, 0xfc), RGB(0x46, 0x74, 0xb4),
        },
    },
#endif
#ifdef UI_THEME_HAS_NOTHING
    /* after nhphuc09's Nothing theme: its dot-matrix letters, its greys and
       its one red, light and dark; texts under names in Inter */
    [UI_THEME_NOTHING] = {
        .look = {
            {
                .skin = "Nothing",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]              = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_GROUND]            = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_GROUP_TEXT]        = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_GROUP_BAR]         = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_VALUE]             = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_VALUE_SELECTED]    = NOTHING_RED,
                    [UI_COLOUR_INITIAL_BOX]       = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SCROLLBAR_EDGE]    = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_SEARCH_SECOND]     = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_SEARCH_FIELD]      = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SEARCH_RULE]       = RGB(0xde, 0xdf, 0xde),
                    [UI_COLOUR_SEARCH_DIM]        = RGB(0xad, 0xae, 0xad),
                    [UI_COLOUR_SELECTOR_START]    = RGB(0xde, 0xdf, 0xde),
                    [UI_COLOUR_SELECTOR_END]      = RGB(0xde, 0xdf, 0xde),
                    [UI_COLOUR_SELECTOR_TEXT]     = NOTHING_RED,
                    [UI_COLOUR_QUIET]             = RGB(0x6b, 0x69, 0x6b),
                    [UI_COLOUR_LEAD]              = RGB(0x6b, 0x69, 0x6b),
                    [UI_COLOUR_BITRATE]           = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_HINT_TEXT]         = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_HINT_BAND]         = RGB(0xef, 0xef, 0xef),
                    [UI_COLOUR_SCROLLBAR_THUMB]   = RGB(0x6b, 0x69, 0x6b),
                    [UI_COLOUR_INITIAL_TEXT]      = NOTHING_RED,
                    [UI_COLOUR_COVER_TILE]        = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_NOTE_TOP]          = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_NOTE_FOOT]         = RGB(0x5a, 0x59, 0x5a),
                    [UI_COLOUR_ACCENT]            = NOTHING_RED,
                    [UI_COLOUR_ROW_RULE]          = RGB(0xde, 0xdf, 0xde),
                    [UI_COLOUR_SWITCH_ON]         = NOTHING_RED,
                    [UI_COLOUR_SWITCH_OFF]        = RGB(0xc6, 0xc7, 0xc6),
                    [UI_COLOUR_SCROLLBAR_LINE]    = RGB(0xd6, 0xd7, 0xd6),
                    [UI_COLOUR_LYRICS_DIM]        = RGB(0x7b, 0x79, 0x7b),
                    [UI_COLOUR_RING_TRACK]        = RGB(0xd6, 0xd7, 0xd6),
                    [UI_COLOUR_GROUP_RULE]        = RGB(0xd6, 0xd7, 0xd6),
                    [UI_COLOUR_SETTINGS_SELECTOR] = RGB(0xde, 0xdf, 0xde),
                    [UI_COLOUR_BADGE]             = RGB(0x6b, 0x69, 0x6b),
                },
                .scrollbar_track = { { 0xf2, 0xf2, 0xf2 }, { 0xf2, 0xf2, 0xf2 } },
                .initial_opacity = 16,
            },
            {
                .skin = "Nothing-Dark",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]              = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_GROUND]            = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_GROUP_TEXT]        = RGB(0xad, 0xae, 0xad),
                    [UI_COLOUR_GROUP_BAR]         = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_VALUE]             = RGB(0xad, 0xae, 0xad),
                    [UI_COLOUR_VALUE_SELECTED]    = NOTHING_RED,
                    [UI_COLOUR_INITIAL_BOX]       = RGB(0x21, 0x20, 0x21),
                    [UI_COLOUR_SCROLLBAR_EDGE]    = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SEARCH_SECOND]     = RGB(0xad, 0xae, 0xad),
                    [UI_COLOUR_SEARCH_FIELD]      = RGB(0x21, 0x20, 0x21),
                    [UI_COLOUR_SEARCH_RULE]       = RGB(0x21, 0x20, 0x21),
                    [UI_COLOUR_SEARCH_DIM]        = RGB(0x4a, 0x49, 0x4a),
                    [UI_COLOUR_SELECTOR_START]    = RGB(0x21, 0x20, 0x21),
                    [UI_COLOUR_SELECTOR_END]      = RGB(0x21, 0x20, 0x21),
                    [UI_COLOUR_SELECTOR_TEXT]     = NOTHING_RED,
                    [UI_COLOUR_QUIET]             = RGB(0x8c, 0x8e, 0x8c),
                    [UI_COLOUR_LEAD]              = RGB(0x8c, 0x8e, 0x8c),
                    [UI_COLOUR_BITRATE]           = RGB(0xad, 0xae, 0xad),
                    [UI_COLOUR_HINT_TEXT]         = RGB(0xad, 0xae, 0xad),
                    [UI_COLOUR_HINT_BAND]         = RGB(0x00, 0x00, 0x00),
                    [UI_COLOUR_SCROLLBAR_THUMB]   = RGB(0x8c, 0x8e, 0x8c),
                    [UI_COLOUR_INITIAL_TEXT]      = NOTHING_RED,
                    [UI_COLOUR_COVER_TILE]        = RGB(0x18, 0x18, 0x18),
                    [UI_COLOUR_NOTE_TOP]          = RGB(0xad, 0xae, 0xad),
                    [UI_COLOUR_NOTE_FOOT]         = RGB(0xad, 0xae, 0xad),
                    [UI_COLOUR_ACCENT]            = NOTHING_RED,
                    [UI_COLOUR_ROW_RULE]          = RGB(0x21, 0x20, 0x21),
                    [UI_COLOUR_SWITCH_ON]         = NOTHING_RED,
                    [UI_COLOUR_SWITCH_OFF]        = RGB(0x4a, 0x49, 0x4a),
                    [UI_COLOUR_SCROLLBAR_LINE]    = RGB(0x39, 0x38, 0x39),
                    [UI_COLOUR_LYRICS_DIM]        = RGB(0x7b, 0x79, 0x7b),
                    [UI_COLOUR_RING_TRACK]        = RGB(0x29, 0x28, 0x29),
                    [UI_COLOUR_GROUP_RULE]        = RGB(0x29, 0x28, 0x29),
                    [UI_COLOUR_SETTINGS_SELECTOR] = RGB(0x21, 0x20, 0x21),
                    [UI_COLOUR_BADGE]             = RGB(0x8c, 0x8e, 0x8c),
                },
                .scrollbar_track = { { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00 } },
                .initial_opacity = 16,
            },
        },
        .list_font = "24-Dot57",
        .selector_bevel = false,
        .cover_colours = false,
        .flat_cover = true,
        .flat_bar = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/24-Dot57.fnt",
            [UI_FONT_HINT]          = FONT_DIR "/17-Inter-Medium-13.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/15-Inter-Medium.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/17-Inter-Medium.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/14-Inter-Medium.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/17-Inter-Medium.fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/14-Inter-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/36-Dot57.fnt",
            [UI_FONT_HEADER_NAME]   = FONT_DIR "/24-Dot57-Bold.fnt",
        },
        .metric = {
            /* eight rows under the heading, five over the main menu's card */
            [UI_METRIC_ROW_HEIGHT]           = 24,
            [UI_METRIC_TEXT_INSET]           = 12,
            [UI_METRIC_INITIAL_HEIGHT]       = 64,
            [UI_METRIC_INITIAL_MARGIN]       = 16,
            /* the skin's low form of its heading, over Cover Flow (%LB) */
            [UI_METRIC_STATUS_ROWS]          = 24,
            [UI_METRIC_PANEL_HEAD_PLAIN]     = 1,
            [UI_METRIC_CHEVRON_MARGIN]       = 14,
            [UI_METRIC_LEAD_GAP]             = 8,
            [UI_METRIC_VALUE_MARGIN]         = 14,
            [UI_METRIC_VALUE_MARGIN_CHEVRON] = 26,
            [UI_METRIC_VALUE_GAP]            = 12,
            [UI_METRIC_HINT_X]               = 12,
            [UI_METRIC_HINT_TOP]             = 6,
            [UI_METRIC_HINT_PITCH]           = 17,
            /* 38 px, five in the list: the name's cell of 24 less the rows
               over its accents, the second line's of 15 */
            [UI_METRIC_NAME_PART_CUT]        = 2,
            [UI_METRIC_SUBLINE_GAP]          = 1,
            [UI_METRIC_NAME_TEXT_DY]         = -1,
            [UI_METRIC_SUBLINE_TOP_DY]       = 0,
            [UI_METRIC_ROW_COVER_GAP]        = 8,
            /* from a cover's place (list.c COVER_EDGE_X): at 12 */
            [UI_METRIC_ROW_COVER_INSET]      = 2,
            [UI_METRIC_HEADER_COVER_TOP]     = 6,
            [UI_METRIC_HEADER_COVER_GAP]     = 12,
            [UI_METRIC_HEADER_TEXT_MARGIN]   = 12,
            [UI_METRIC_HEADER_NAME_TOP]      = 2,
            [UI_METRIC_HEADER_NAME_LEADING]  = 0,
            [UI_METRIC_HEADER_ARTIST_GAP]    = 1,
            [UI_METRIC_HEADER_COUNTS_GAP]    = 2,
            [UI_METRIC_HEADER_FOOT]          = 6,
            [UI_METRIC_HEADER_CENTRED]       = 1,
            /* the card's corners, the selected row in line with it */
            [UI_METRIC_SELECTION_RADIUS]     = 6,
            [UI_METRIC_SELECTION_INSET_X]    = 6,
            /* the selected name, the equalizer, About and Cover Flow in the red */
            [UI_METRIC_SELECTION_SIGNAL]     = 1,
            [UI_METRIC_SEARCH_RADIUS]        = 6,
            [UI_METRIC_ROW_RIGHT]            = 14,
            [UI_METRIC_ROW_RIGHT_GAP]        = 16,
            [UI_METRIC_GROUP_BAR]            = 3,
            [UI_METRIC_LEAD_COLUMN]          = 24,
            [UI_METRIC_SUBLINE_INK]          = 1,
            [UI_METRIC_SCROLLBAR_LINE]       = 2,
            [UI_METRIC_SWITCHES]             = 1,
            [UI_METRIC_ACCENT_MARKS]         = 1,
            [UI_METRIC_LYRICS_DIM]           = 1,
            [UI_METRIC_PLAYING_SUBLINE]      = 1,
            [UI_METRIC_RING_TRACK]           = 1,
            [UI_METRIC_EXPLICIT_BADGE]       = 1,
            [UI_METRIC_NO_PANE]              = 1,
            [UI_METRIC_COVERFLOW_STOCK]      = 1,
        },
        .scrollbar_thumb = {
            RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a),
            RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a),
            RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a), RGB(0x5a, 0x59, 0x5a),
            RGB(0x5a, 0x59, 0x5a),
        },
    },
#endif
#ifdef UI_THEME_HAS_SLATE
    /* Glossy Slate, H0NG-MUSH1's: its colours, metrics and fonts as its
       DESIGN.md and its .cfg have them. Rows of 24 px under a title bar of
       22, chevrons on every row that leads on, a value in blue; a row of two
       lines 52 px with a cover as high */
    [UI_THEME_SLATE] = {
        .look = {
            {
                .skin = "GlossySlate",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]              = RGB(0x0d, 0x0f, 0x13),
                    [UI_COLOUR_GROUND]            = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_GROUP_TEXT]        = RGB(0x5b, 0x63, 0x71),
                    [UI_COLOUR_GROUP_BAR]         = RGB(0xe6, 0xe9, 0xee),
                    [UI_COLOUR_GROUP_RULE]        = RGB(0xd4, 0xd8, 0xde),
                    [UI_COLOUR_VALUE]             = RGB(0x5b, 0x63, 0x71),
                    [UI_COLOUR_VALUE_SELECTED]    = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_INITIAL_BOX]       = RGB(0x14, 0x18, 0x1e),
                    [UI_COLOUR_SCROLLBAR_EDGE]    = RGB(0x5a, 0x61, 0x63),
                    [UI_COLOUR_SEARCH_SECOND]     = RGB(0x5b, 0x63, 0x71),
                    [UI_COLOUR_SEARCH_FIELD]      = RGB(0xe6, 0xe9, 0xee),
                    [UI_COLOUR_SEARCH_RULE]       = RGB(0xd2, 0xd6, 0xdd),
                    [UI_COLOUR_SEARCH_DIM]        = RGB(0xc4, 0xc9, 0xd1),
                    [UI_COLOUR_SELECTOR_START]    = RGB(0x58, 0x96, 0xe6),
                    [UI_COLOUR_SELECTOR_END]      = RGB(0x1a, 0x55, 0xbe),
                    [UI_COLOUR_SELECTOR_TEXT]     = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SELECTOR_TOP_LINE] = RGB(0x35, 0x77, 0xd9),
                    [UI_COLOUR_SELECTOR_FOOT_LINE] = RGB(0x21, 0x60, 0xcb),
                    [UI_COLOUR_QUIET]             = RGB(0x1d, 0x28, 0x47),
                    [UI_COLOUR_LEAD]              = RGB(0x5b, 0x63, 0x71),
                    [UI_COLOUR_BITRATE]           = RGB(0x5b, 0x63, 0x71),
                    [UI_COLOUR_HINT_TEXT]         = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_HINT_BAND]         = RGB(0xe6, 0xe9, 0xee),
                    [UI_COLOUR_HINT_RULE]         = RGB(0xc6, 0xcb, 0xd2),
                    [UI_COLOUR_SCROLLBAR_THUMB]   = RGB(0x8c, 0x8e, 0x8c),
                    [UI_COLOUR_INITIAL_TEXT]      = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_COVER_TILE]        = RGB(0xee, 0xf1, 0xf5),
                    [UI_COLOUR_NOTE_TOP]          = RGB(0xb4, 0xbd, 0xc9),
                    [UI_COLOUR_NOTE_FOOT]         = RGB(0xb4, 0xbd, 0xc9),
                    [UI_COLOUR_ACCENT]            = RGB(0x56, 0x77, 0xb0),
                    [UI_COLOUR_ROW_RULE]          = RGB(0xe3, 0xe6, 0xeb),
                    [UI_COLOUR_SWITCH_ON]         = RGB(0x35, 0x77, 0xd9),
                    [UI_COLOUR_SWITCH_OFF]        = RGB(0xb4, 0xbd, 0xc9),
                    [UI_COLOUR_SCROLLBAR_LINE]    = RGB(0xb4, 0xbd, 0xc9),
                    [UI_COLOUR_LYRICS_DIM]        = RGB(0x8a, 0x93, 0xa1),
                    [UI_COLOUR_RING_TRACK]        = RGB(0xd4, 0xd8, 0xde),
                    [UI_COLOUR_BADGE]             = BADGE_LIGHT,
                },
                .scrollbar_track = { { 0xc6, 0xcf, 0xd6 }, { 0xef, 0xf7, 0xff } },
                .initial_opacity = 12,
            },
            {
                .skin = "GlossySlate-Dark",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]              = RGB(0xe8, 0xec, 0xf2),
                    [UI_COLOUR_GROUND]            = RGB(0x12, 0x14, 0x18),
                    [UI_COLOUR_GROUP_TEXT]        = RGB(0xa5, 0xad, 0xba),
                    [UI_COLOUR_GROUP_BAR]         = RGB(0x26, 0x2a, 0x31),
                    [UI_COLOUR_GROUP_RULE]        = RGB(0x30, 0x35, 0x3d),
                    [UI_COLOUR_VALUE]             = RGB(0x8f, 0x98, 0xa7),
                    [UI_COLOUR_VALUE_SELECTED]    = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_INITIAL_BOX]       = RGB(0x4a, 0x52, 0x60),
                    [UI_COLOUR_SCROLLBAR_EDGE]    = RGB(0x5a, 0x61, 0x63),
                    [UI_COLOUR_SEARCH_SECOND]     = RGB(0x8f, 0x98, 0xa7),
                    [UI_COLOUR_SEARCH_FIELD]      = RGB(0x26, 0x2a, 0x31),
                    [UI_COLOUR_SEARCH_RULE]       = RGB(0x36, 0x3b, 0x44),
                    [UI_COLOUR_SEARCH_DIM]        = RGB(0x47, 0x4e, 0x59),
                    [UI_COLOUR_SELECTOR_START]    = RGB(0x58, 0x96, 0xe6),
                    [UI_COLOUR_SELECTOR_END]      = RGB(0x1a, 0x55, 0xbe),
                    [UI_COLOUR_SELECTOR_TEXT]     = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_SELECTOR_TOP_LINE] = RGB(0x35, 0x77, 0xd9),
                    [UI_COLOUR_SELECTOR_FOOT_LINE] = RGB(0x21, 0x60, 0xcb),
                    [UI_COLOUR_QUIET]             = RGB(0x8a, 0x97, 0xae),
                    [UI_COLOUR_LEAD]              = RGB(0x8f, 0x98, 0xa7),
                    [UI_COLOUR_BITRATE]           = RGB(0x8f, 0x98, 0xa7),
                    [UI_COLOUR_HINT_TEXT]         = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_HINT_BAND]         = RGB(0x26, 0x2a, 0x31),
                    [UI_COLOUR_HINT_RULE]         = RGB(0x36, 0x3b, 0x44),
                    [UI_COLOUR_SCROLLBAR_THUMB]   = RGB(0x8c, 0x8e, 0x8c),
                    [UI_COLOUR_INITIAL_TEXT]      = RGB(0xff, 0xff, 0xff),
                    [UI_COLOUR_COVER_TILE]        = RGB(0x26, 0x2a, 0x31),
                    [UI_COLOUR_NOTE_TOP]          = RGB(0x5b, 0x63, 0x71),
                    [UI_COLOUR_NOTE_FOOT]         = RGB(0x5b, 0x63, 0x71),
                    [UI_COLOUR_ACCENT]            = RGB(0x7e, 0xa4, 0xe6),
                    [UI_COLOUR_ROW_RULE]          = RGB(0x26, 0x2a, 0x31),
                    [UI_COLOUR_SWITCH_ON]         = RGB(0x35, 0x77, 0xd9),
                    [UI_COLOUR_SWITCH_OFF]        = RGB(0x47, 0x4e, 0x59),
                    [UI_COLOUR_SCROLLBAR_LINE]    = RGB(0x47, 0x4e, 0x59),
                    [UI_COLOUR_LYRICS_DIM]        = RGB(0x6d, 0x76, 0x86),
                    [UI_COLOUR_RING_TRACK]        = RGB(0x36, 0x3b, 0x44),
                    [UI_COLOUR_BADGE]             = BADGE_DARK,
                },
                .scrollbar_track = { { 0x2a, 0x2d, 0x33 }, { 0x3c, 0x40, 0x48 } },
                .initial_opacity = 13,
            },
        },
        .list_font = "24-GlossySlate-Bold14",
        .selector_bevel = true,
        .cover_colours = false,
        .own_angled_cover = true,
        .cover_angle = &slate_angle,
        .split_slide = true,
        .font = {
            [UI_FONT_LIST]            = FONT_DIR "/24-GlossySlate-Bold14.fnt",
            [UI_FONT_HINT]            = FONT_DIR "/16-GlossySlate-Bold13.fnt",
            [UI_FONT_LEAD]            = FONT_DIR "/16-GlossySlate-Bold13.fnt",
            [UI_FONT_VALUE]           = FONT_DIR "/16-GlossySlate-Regular13.fnt",
            [UI_FONT_SUBLINE]         = FONT_DIR "/16-GlossySlate-Bold13.fnt",
            [UI_FONT_HEADER_ARTIST]   = FONT_DIR "/16-GlossySlate-Bold13.fnt",
            [UI_FONT_HEADER_COUNTS]   = FONT_DIR "/14-GlossySlate-Bold11.fnt",
            [UI_FONT_MENU_VALUE]      = FONT_DIR "/16-GlossySlate-Bold13.fnt",
            [UI_FONT_GROUP]           = FONT_DIR "/24-GlossySlate-Bold14.fnt",
            [UI_FONT_INITIAL]         = FONT_DIR "/53-Inter-Letters.fnt",
            [UI_FONT_HEADER_NAME]     = FONT_DIR "/20-GlossySlate-Bold17.fnt",
        },
        .metric = {
            [UI_METRIC_ROW_HEIGHT]             = 24,
            [UI_METRIC_TEXT_INSET]             = 8,
            [UI_METRIC_INITIAL_HEIGHT]         = 72,
            [UI_METRIC_INITIAL_MARGIN]         = 16,
            [UI_METRIC_STATUS_ROWS]            = 22,
            [UI_METRIC_CHEVRON_MARGIN]         = 9,
            [UI_METRIC_LEAD_GAP]               = 8,
            [UI_METRIC_VALUE_MARGIN]           = 12,
            [UI_METRIC_VALUE_MARGIN_CHEVRON]   = 23,
            [UI_METRIC_VALUE_GAP]              = 8,
            [UI_METRIC_HINT_X]                 = 8,
            [UI_METRIC_HINT_TOP]               = 6,
            [UI_METRIC_HINT_PITCH]             = 18,
            [UI_METRIC_HINT_PANE]              = 1,
            [UI_METRIC_NAME_PART_CUT]          = -6,
            [UI_METRIC_SUBLINE_GAP]            = 6,
            [UI_METRIC_NAME_TEXT_DY]           = -1,
            [UI_METRIC_SUBLINE_TOP_DY]         = 0,
            [UI_METRIC_ROW_COVER_GAP]          = 8,
            [UI_METRIC_PANE_LEFT]              = 160,
            [UI_METRIC_HEADER_COVER_TOP]       = 6,
            [UI_METRIC_HEADER_COVER_GAP]       = 10,
            [UI_METRIC_HEADER_TEXT_MARGIN]     = 8,
            [UI_METRIC_HEADER_NAME_TOP]        = 5,
            [UI_METRIC_HEADER_NAME_LEADING]    = 0,
            [UI_METRIC_HEADER_ARTIST_GAP]      = 2,
            [UI_METRIC_HEADER_COUNTS_GAP]      = 3,
            [UI_METRIC_HEADER_FOOT]            = 6,
            [UI_METRIC_CHEVRON_ALL]            = 1,
            [UI_METRIC_CHEVRON_ON_PLAY]        = 1,
            [UI_METRIC_GROUP_BAR]              = 1,
            [UI_METRIC_EXPLICIT_BADGE]         = 1,
            [UI_METRIC_SCROLLBAR_CAPSULE]      = 5,
            [UI_METRIC_SCROLLBAR_FADE]         = 1,
            [UI_METRIC_ROW_RULE]               = 0,
            [UI_METRIC_PANE_PLAIN_COVER]       = 1,
            [UI_METRIC_COVERFLOW_STOCK]        = 1,
            [UI_METRIC_RADIO_7G]               = 1,
            [UI_METRIC_NP_SLIDE]               = 2,
            [UI_METRIC_NP_STRIP_TOP]           = 190,
            [UI_METRIC_NP_PAGE_TOP]            = 22,
            [UI_METRIC_SELECTION_GLOSS]        = 1,
            [UI_METRIC_ROW_COVER_SIZE]         = 52,
            [UI_METRIC_SETTINGS_PANE]          = 1,
        },
        /* Scrollbar 5G's */
        .scrollbar_thumb = {
            RGB(0x29, 0x51, 0xad), RGB(0x4a, 0x8e, 0xd6),
            RGB(0xa5, 0xc7, 0xef), RGB(0x94, 0xbe, 0xef),
            RGB(0x63, 0xa2, 0xe7), RGB(0x6e, 0xac, 0xf7),
            RGB(0x84, 0xc3, 0xff), RGB(0x9a, 0xdb, 0xff),
            RGB(0xad, 0xf4, 0xff), RGB(0x5a, 0x71, 0x7b),
        },
    },
#endif
#ifdef UI_THEME_HAS_SNAZZY
    [UI_THEME_SNAZZY] = {
        .look = {
            {
                .skin = "SNAZZY",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]              = SNAZZY_LIGHT_INK,
                    [UI_COLOUR_GROUND]            = SNAZZY_LIGHT_GROUND,
                    [UI_COLOUR_GROUP_TEXT]        = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_GROUP_BAR]         = SNAZZY_LIGHT_GROUND,
                    [UI_COLOUR_VALUE]             = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_VALUE_SELECTED]    = SNAZZY_LIGHT_GROUND,
                    [UI_COLOUR_INITIAL_BOX]       = SNAZZY_LIGHT_INK,
                    [UI_COLOUR_SCROLLBAR_EDGE]    = SNAZZY_LIGHT_GROUND,
                    [UI_COLOUR_SEARCH_SECOND]     = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_SEARCH_FIELD]      = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_SEARCH_RULE]       = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_SEARCH_DIM]        = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_SELECTOR_START]    = SNAZZY_LIGHT_INK,
                    [UI_COLOUR_SELECTOR_END]      = SNAZZY_LIGHT_INK,
                    [UI_COLOUR_SELECTOR_TEXT]     = SNAZZY_LIGHT_GROUND,
                    [UI_COLOUR_QUIET]             = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_LEAD]              = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_BITRATE]           = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_HINT_TEXT]         = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_HINT_BAND]         = SNAZZY_LIGHT_GROUND,
                    [UI_COLOUR_SCROLLBAR_THUMB]   = SNAZZY_LIGHT_INK,
                    [UI_COLOUR_INITIAL_TEXT]      = SNAZZY_LIGHT_GROUND,
                    [UI_COLOUR_COVER_TILE]        = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_NOTE_TOP]          = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_NOTE_FOOT]         = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_ACCENT]            = SNAZZY_LIGHT_INK,
                    [UI_COLOUR_ROW_RULE]          = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_SWITCH_ON]         = SNAZZY_LIGHT_INK,
                    [UI_COLOUR_SWITCH_OFF]        = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_SCROLLBAR_LINE]    = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_LYRICS_DIM]        = SNAZZY_LIGHT_DIM,
                    [UI_COLOUR_RING_TRACK]        = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_GROUP_RULE]        = SNAZZY_LIGHT_FAINT,
                    [UI_COLOUR_SETTINGS_SELECTOR] = SNAZZY_LIGHT_INK,
                    [UI_COLOUR_BADGE]             = SNAZZY_LIGHT_DIM,
                },
                .scrollbar_track = { { 0xf7, 0xf7, 0xff }, { 0xf7, 0xf7, 0xff } },
                .initial_opacity = 16,
            },
            {
                .skin = "SNAZZY-Dark",
                .backdrop = "-",
                .colour = {
                    [UI_COLOUR_TEXT]              = SNAZZY_DARK_INK,
                    [UI_COLOUR_GROUND]            = SNAZZY_DARK_GROUND,
                    [UI_COLOUR_GROUP_TEXT]        = SNAZZY_DARK_DIM,
                    [UI_COLOUR_GROUP_BAR]         = SNAZZY_DARK_GROUND,
                    [UI_COLOUR_VALUE]             = SNAZZY_DARK_DIM,
                    [UI_COLOUR_VALUE_SELECTED]    = SNAZZY_DARK_GROUND,
                    [UI_COLOUR_INITIAL_BOX]       = SNAZZY_DARK_INK,
                    [UI_COLOUR_SCROLLBAR_EDGE]    = SNAZZY_DARK_GROUND,
                    [UI_COLOUR_SEARCH_SECOND]     = SNAZZY_DARK_DIM,
                    [UI_COLOUR_SEARCH_FIELD]      = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_SEARCH_RULE]       = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_SEARCH_DIM]        = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_SELECTOR_START]    = SNAZZY_DARK_INK,
                    [UI_COLOUR_SELECTOR_END]      = SNAZZY_DARK_INK,
                    [UI_COLOUR_SELECTOR_TEXT]     = SNAZZY_DARK_GROUND,
                    [UI_COLOUR_QUIET]             = SNAZZY_DARK_DIM,
                    [UI_COLOUR_LEAD]              = SNAZZY_DARK_DIM,
                    [UI_COLOUR_BITRATE]           = SNAZZY_DARK_DIM,
                    [UI_COLOUR_HINT_TEXT]         = SNAZZY_DARK_DIM,
                    [UI_COLOUR_HINT_BAND]         = SNAZZY_DARK_GROUND,
                    [UI_COLOUR_SCROLLBAR_THUMB]   = SNAZZY_DARK_INK,
                    [UI_COLOUR_INITIAL_TEXT]      = SNAZZY_DARK_GROUND,
                    [UI_COLOUR_COVER_TILE]        = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_NOTE_TOP]          = SNAZZY_DARK_DIM,
                    [UI_COLOUR_NOTE_FOOT]         = SNAZZY_DARK_DIM,
                    [UI_COLOUR_ACCENT]            = SNAZZY_DARK_INK,
                    [UI_COLOUR_ROW_RULE]          = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_SWITCH_ON]         = SNAZZY_DARK_INK,
                    [UI_COLOUR_SWITCH_OFF]        = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_SCROLLBAR_LINE]    = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_LYRICS_DIM]        = SNAZZY_DARK_DIM,
                    [UI_COLOUR_RING_TRACK]        = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_GROUP_RULE]        = SNAZZY_DARK_FAINT,
                    [UI_COLOUR_SETTINGS_SELECTOR] = SNAZZY_DARK_INK,
                    [UI_COLOUR_BADGE]             = SNAZZY_DARK_DIM,
                },
                .scrollbar_track = { { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00 } },
                .initial_opacity = 16,
            },
        },
        .list_font = "22-KodeMono-SemiBold",
        .selector_bevel = false,
        .cover_colours = false,
        .flat_cover = true,
        .flat_bar = true,
        .font = {
            [UI_FONT_LIST]          = FONT_DIR "/22-KodeMono-SemiBold.fnt",
            [UI_FONT_HINT]          = FONT_DIR "/15-KodeMono-SemiBold.fnt",
            [UI_FONT_LEAD]          = FONT_DIR "/15-KodeMono-SemiBold.fnt",
            [UI_FONT_VALUE]         = FONT_DIR "/15-KodeMono-SemiBold.fnt",
            [UI_FONT_SUBLINE]       = FONT_DIR "/15-KodeMono-SemiBold.fnt",
            [UI_FONT_HEADER_ARTIST] = FONT_DIR "/15-KodeMono-SemiBold.fnt",
            [UI_FONT_HEADER_COUNTS] = FONT_DIR "/15-KodeMono-SemiBold.fnt",
            [UI_FONT_MENU_VALUE]    = FONT_DIR "/15-KodeMono-SemiBold.fnt",
            [UI_FONT_GROUP]         = FONT_DIR "/15-KodeMono-SemiBold.fnt",
            [UI_FONT_INITIAL]       = FONT_DIR "/72-KodeMono-Bold.fnt",
            [UI_FONT_HEADER_NAME]   = FONT_DIR "/22-KodeMono-SemiBold.fnt",
        },
        .metric = {
            /* five rows between the lines */
            [UI_METRIC_ROW_HEIGHT]             = 26,
            [UI_METRIC_TEXT_INSET]             = 4,
            [UI_METRIC_INITIAL_HEIGHT]         = 80,
            [UI_METRIC_INITIAL_MARGIN]         = 16,
            [UI_METRIC_INITIAL_RADIUS]         = 1,
            [UI_METRIC_INITIAL_FLAT]           = 1,
            [UI_METRIC_STATUS_ROWS]            = 20,
            [UI_METRIC_PANEL_HEAD_PLAIN]       = 1,
            [UI_METRIC_CHEVRON_MARGIN]         = 6,
            [UI_METRIC_LEAD_GAP]               = 8,
            [UI_METRIC_VALUE_MARGIN]           = 6,
            [UI_METRIC_VALUE_MARGIN_CHEVRON]   = 20,
            [UI_METRIC_VALUE_GAP]              = 12,
            [UI_METRIC_HINT_X]                 = 4,
            [UI_METRIC_HINT_TOP]               = 5,
            [UI_METRIC_HINT_PITCH]             = 16,
            [UI_METRIC_NAME_PART_CUT]          = 0,
            [UI_METRIC_SUBLINE_GAP]            = 2,
            [UI_METRIC_NAME_TEXT_DY]           = 0,
            [UI_METRIC_SUBLINE_TOP_DY]         = 0,
            [UI_METRIC_ROW_COVER_GAP]          = 10,
            [UI_METRIC_ROW_COVER_INSET]        = 4,
            [UI_METRIC_HEADER_COVER_TOP]       = 5,
            [UI_METRIC_HEADER_COVER_GAP]       = 12,
            [UI_METRIC_HEADER_TEXT_MARGIN]     = 12,
            [UI_METRIC_HEADER_NAME_TOP]        = 4,
            [UI_METRIC_HEADER_NAME_LEADING]    = 0,
            [UI_METRIC_HEADER_ARTIST_GAP]      = 3,
            [UI_METRIC_HEADER_COUNTS_GAP]      = 2,
            [UI_METRIC_HEADER_FOOT]            = 5,
            [UI_METRIC_HEADER_CENTRED]         = 1,
            [UI_METRIC_SELECTION_INK]          = 1,
            [UI_METRIC_ROW_RIGHT]              = 6,
            [UI_METRIC_ROW_RIGHT_GAP]          = 16,
            [UI_METRIC_GROUP_BAR]              = 3,
            [UI_METRIC_LEAD_COLUMN]            = 24,
            [UI_METRIC_SUBLINE_INK]            = 1,
            [UI_METRIC_SCROLLBAR_LINE]         = 2,
            [UI_METRIC_SCROLLBAR_THUMB_W]      = 3,
            [UI_METRIC_ACCENT_MARKS]           = 1,
            [UI_METRIC_SPLASH_RADIUS]          = 0,
            [UI_METRIC_LYRICS_DIM]             = 1,
            [UI_METRIC_PLAYING_SUBLINE]        = 1,
            [UI_METRIC_RING_TRACK]             = 1,
            [UI_METRIC_EXPLICIT_BADGE]         = 1,
            [UI_METRIC_NO_PANE]                = 1,
            [UI_METRIC_COVERFLOW_STOCK]        = 1,
        },
        .scrollbar_thumb = {
            SNAZZY_DARK_INK, SNAZZY_DARK_INK, SNAZZY_DARK_INK, SNAZZY_DARK_INK, SNAZZY_DARK_INK,
            SNAZZY_DARK_INK, SNAZZY_DARK_INK, SNAZZY_DARK_INK, SNAZZY_DARK_INK, SNAZZY_DARK_INK,
        },
    },
#endif
};

const struct ui_theme *ui_theme_current(void)
{
    const int theme = global_settings.ui_theme;
    return &ui_themes[theme >= 0 && theme < UI_THEME_COUNT ? theme : UI_THEME_CLASSIC];
}

bool ui_theme_slate(void)
{
#ifdef UI_THEME_HAS_SLATE
    return global_settings.ui_theme == UI_THEME_SLATE;
#else
    return false;
#endif
}

bool ui_theme_classic7g(void)
{
    return global_settings.ui_theme == UI_THEME_CLASSIC || ui_theme_slate();
}

bool ui_theme_classic_family(void)
{
    return ui_theme_classic7g()
#ifdef UI_THEME_HAS_CLASSIC_5G
           || global_settings.ui_theme == UI_THEME_CLASSIC_5G
#endif
           || ui_theme_snow_leopard()
           ;
}

bool ui_theme_classic_colour(void)
{
    return global_settings.ui_theme == UI_THEME_CLASSIC
#ifdef UI_THEME_HAS_CLASSIC_5G
           || global_settings.ui_theme == UI_THEME_CLASSIC_5G
#endif
           || ui_theme_snow_leopard()
           ;
}

int ui_theme_status_rows(void)
{
    const int rows = ui_metric(UI_METRIC_STATUS_ROWS);
    return rows > 0 ? rows : UI_CLASSIC_STATUS_ROWS;
}

const struct ui_theme_look *ui_theme_look(bool dark)
{
#ifndef HAVE_LCD_COLOR
    dark = UI_DARK_THEME;
#endif
    return &ui_theme_current()->look[dark];
}

bool ui_theme_dark(void)
{
#ifdef HAVE_LCD_COLOR
    return RGB_UNPACK_GREEN(ui_theme_look(global_settings.dark_theme)
                                ->colour[UI_COLOUR_GROUND]) < 128;
#else
    return UI_DARK_THEME;
#endif
}

/* the screen's section, whose colours Multicolor's are */
static int tone_section = UI_SECTION_SYSTEM;

#if defined(HAVE_LCD_COLOR) && LCD_DEPTH >= 16
#define HAVE_ACCENT
/* Classic's colour puts a macOS accent colour in place of its blue: on the
   selection, on what takes the settings' colours (the speaker, the marks,
   Search's key, Cover Flow's selection), on the scrollbar and on the skins'
   %xA pictures. The status line, the panes and the cover tiles stay.
   A colour of the blue family (hue 185 to 235 degrees, over 6 % saturation)
   takes the accent's hue, its saturation scaled by the accent's; its value
   is scaled too from 50 % saturation, less down to 12 %, not at all below,
   so that a pale tint keeps its lightness. The selection's ends come from
   #6BA6DE and #186DBD (accent_base), not the selection's own blue
   (UI_CLASSIC_SELECTOR_START/END, #5A9AEF to #2969D6), so that each colour
   keeps its own; Blue is the theme's own. #186DBD is macOS's Blue at 87 %
   of its saturation and 74 % of its value, and each colour's end is it at
   the same. A colour's value is lowered until white on the selection's
   middle reads 2.7 to 1. Yellow is a warm gold (42 degrees, 80 %
   saturation), as macOS's selection under white */
struct ui_accent {
    short hue;     /* in tenths of a degree */
    short s, v;    /* saturation and value, out of ACCENT_ONE */
};
#define ACCENT_ONE 10000
static const struct ui_accent accent_set[UI_ACCENT_COUNT] = {
    [UI_ACCENT_PURPLE]   = { 2928, 7857,  8784 }, /* #CB30E0 */
    [UI_ACCENT_PINK]     = { 3318, 6802,  9686 }, /* #F74F9E */
    /* Not a macOS colour: a vivid pink whose saturation past ACCENT_ONE raises
       the blue's to the full. White reads 4.8 to 1 on its selection's middle
       #CE317B, 3.4 on its light end */
    [UI_ACCENT_HOT_PINK] = { 3298, 11140, 9900 },
    [UI_ACCENT_RED]      = { 3588, 7804, 10000 }, /* #FF383C */
    [UI_ACCENT_ORANGE]   = {  282, 8431, 10000 }, /* #FF8D28 */
    [UI_ACCENT_YELLOW]   = {  420, 8000,  9000 }, /* #FFCC00 */
    [UI_ACCENT_GREEN]    = { 1351, 7387,  7804 }, /* #34C759 */
    [UI_ACCENT_GRAPHITE] = { 2400,  340,  5765 }, /* #8E8E93 */
};
/* Multicolor's, one a section as Neo's: Music #FA2D48, Podcasts #732DDE,
   Books #FF9500; the system's is Classic's blue */
static const struct ui_accent accent_sections[UI_SECTION_SYSTEM] = {
    [UI_SECTION_MUSIC]      = { 3521,  8200,  9804 },
    [UI_SECTION_PODCASTS]   = { 2637,  7973,  8706 },
    [UI_SECTION_AUDIOBOOKS] = {  351, 10000, 10000 },
};
/* the blue a colour's selection ends are made from */
static const unsigned accent_base[2] = {
    RGB(0x6b, 0xa6, 0xde), RGB(0x18, 0x6d, 0xbd),
};
/* The Colour of a theme with accent_own recolours its own blues in either
   look (accent_own_roles, %xA): each takes the colour's hue and scaled
   saturation as above, but its light is its own times the colour's
   lightness in Classic (5G) (accent_own_share()). So the selection keeps a
   stock classic's light top over its deep foot. A value on the light ground
   is no lighter than ACCENT_VALUE_READS hundredths of contrast, as large
   text: in Bold 24, stock's blue reads 3.8 */
static const unsigned char accent_own_roles[] = {
    UI_COLOUR_SELECTOR_START, UI_COLOUR_SELECTOR_END,
    UI_COLOUR_SELECTOR_TOP_LINE, UI_COLOUR_SELECTOR_FOOT_LINE,
    UI_COLOUR_ACCENT,
};
#define ACCENT_OWN_ROLES   ARRAYLEN(accent_own_roles)
#define ACCENT_OWN_VALUE   4    /* accent_own_roles[] index of UI_COLOUR_ACCENT */
#define ACCENT_VALUE_READS 300
static int accent_choice = UI_ACCENT_DEFAULT;
/* Set once ui_theme_to_settings() has taken the theme's colours: at boot the
   setting's value comes first and is only kept */
static bool accent_taken;
/* Classic's colour in a theme that takes it (ui_theme_classic_colour()), NULL
   for its own blue or another theme; below it, what is made of it by look.
   accent_own_light is the share of light, of 1 << 16 (accent_own_share()) */
static const struct ui_accent *accent;
static bool accent_own_now;
static uint32_t accent_own_light;
static unsigned accent_selector[2];
static unsigned accent_own[2][ACCENT_OWN_ROLES];
static unsigned accent_thumb[UI_SCROLLBAR_THUMB_STEPS];
static unsigned char accent_track[2][2][3];
static struct ui_scrollbar_steps accent_steps[2];
/* The pictures' colours seen last and what they became, by a hash of the
   colour, half for the status line's. A colour no other becomes marks a free
   slot: black's maps to white */
#define ACCENT_SEEN 64
static struct { unsigned from, to; } accent_seen[2 * ACCENT_SEEN];

static const struct ui_accent *accent_of(int colour, int section)
{
    if (colour == UI_ACCENT_MULTICOLOR)
        return section >= 0 && section < UI_SECTION_SYSTEM ? &accent_sections[section]
                                                           : NULL;
    return colour > UI_ACCENT_BLUE && colour < UI_ACCENT_COUNT ? &accent_set[colour] : NULL;
}

/* Recolours rgb (8 bits a part) in accent a. any_hue takes any blue-family
   hue (the scrollbar's thumb goes to cyan); keep_pale leaves colours of 12 %
   saturation or less. Returns false for a colour it leaves */
static bool accent_rgb(const struct ui_accent *a, int rgb[3], bool any_hue,
                       bool keep_pale)
{
    const int r = rgb[0], g = rgb[1], b = rgb[2];
    const int hi = MAX(r, MAX(g, b)), lo = MIN(r, MIN(g, b)), d = hi - lo;
    /* over 6 % saturation; blue the highest, and a hue of
       240 + 60 (r - g) / d degrees from 185 to 235 */
    if (d * 50 <= hi * 3)
        return false;
    if (!any_hue && (b != hi || 12 * (g - r) < d || 12 * (g - r) > 11 * d))
        return false;
    const int s = d * ACCENT_ONE / hi;
    if (keep_pale && s <= 1200)
        return false;
    const int f = MIN(MAX((s - 1200) * ACCENT_ONE / 3800, 0), ACCENT_ONE);
    const int s2 = MIN(s * a->s / ACCENT_ONE, ACCENT_ONE);
    /* in hundredths of a level */
    const int v2 = MIN(hi * (ACCENT_ONE + (a->v - ACCENT_ONE) * f / ACCENT_ONE) / 100,
                       25500);
    const int part = a->hue % 600;
    const int p = v2 * (ACCENT_ONE - s2) / ACCENT_ONE;
    const int q = v2 * (ACCENT_ONE - s2 * part / 600) / ACCENT_ONE;
    const int t = v2 * (ACCENT_ONE - s2 * (600 - part) / 600) / ACCENT_ONE;
    int out[3];
    switch (a->hue / 600)
    {
        case 0:  out[0] = v2; out[1] = t;  out[2] = p;  break;
        case 1:  out[0] = q;  out[1] = v2; out[2] = p;  break;
        case 2:  out[0] = p;  out[1] = v2; out[2] = t;  break;
        case 3:  out[0] = p;  out[1] = q;  out[2] = v2; break;
        case 4:  out[0] = t;  out[1] = p;  out[2] = v2; break;
        default: out[0] = v2; out[1] = p;  out[2] = q;  break;
    }
    for (int i = 0; i < 3; i++)
        rgb[i] = (out[i] + 50) / 100;
    return true;
}

static unsigned accent_colour(const struct ui_accent *a, unsigned colour,
                              bool any_hue, bool keep_pale)
{
    int rgb[3] = { RGB_UNPACK_RED(colour), RGB_UNPACK_GREEN(colour),
                   RGB_UNPACK_BLUE(colour) };
    accent_rgb(a, rgb, any_hue, keep_pale);
    return LCD_RGBPACK(rgb[0], rgb[1], rgb[2]);
}

static uint32_t caret_light(const int rgb[3]);

static void accent_unpack(unsigned colour, int rgb[3])
{
    rgb[0] = RGB_UNPACK_RED(colour);
    rgb[1] = RGB_UNPACK_GREEN(colour);
    rgb[2] = RGB_UNPACK_BLUE(colour);
}

/* a colour's light, of 1 << 24 (caret_light()) */
static uint32_t accent_light(unsigned colour)
{
    int rgb[3];
    accent_unpack(colour, rgb);
    return caret_light(rgb);
}

static uint32_t accent_mid_light(unsigned a, unsigned b)
{
    int x[3], y[3];
    accent_unpack(a, x);
    accent_unpack(b, y);
    for (int k = 0; k < 3; k++)
        x[k] = (x[k] + y[k]) / 2;
    return caret_light(x);
}

/* colour's hue and saturation at the brightest value whose light is at most
   light: its parts scaled in 256ths, none past 255 */
static unsigned accent_at_light(unsigned colour, uint32_t light)
{
    int rgb[3], c[3];
    accent_unpack(colour, rgb);
    const int hi = MAX(rgb[0], MAX(rgb[1], rgb[2]));
    if (hi == 0)
        return colour;
    int lo = 0, top = 255 * 256 / hi;
    while (lo < top)
    {
        const int m = (lo + top + 1) / 2;
        for (int k = 0; k < 3; k++)
            c[k] = MIN((rgb[k] * m + 128) / 256, 255);
        if (caret_light(c) <= light)
            lo = m;
        else
            top = m - 1;
    }
    for (int k = 0; k < 3; k++)
        c[k] = MIN((rgb[k] * lo + 128) / 256, 255);
    return LCD_RGBPACK(c[0], c[1], c[2]);
}

/* a colour's lightness in Classic (5G), of 1 << 16: the light of the middle
   of Classic (5G)'s selection in it over that of accent_base's middle */
static uint32_t accent_own_share(const struct ui_accent *a)
{
    const uint32_t base = accent_mid_light(accent_base[0], accent_base[1]);
    const uint32_t made = accent_mid_light(accent_colour(a, accent_base[0], false, false),
                                           accent_colour(a, accent_base[1], false, false));
    return base ? (uint32_t)(((uint64_t)made << 16) / base) : 1 << 16;
}

/* one of a theme's own blues in colour a with the share of light share;
   keep_pale as accent_rgb()'s. A colour outside the blue family stays */
static unsigned accent_own_colour(const struct ui_accent *a, uint32_t share,
                                  unsigned colour, bool keep_pale)
{
    int rgb[3];
    accent_unpack(colour, rgb);
    if (!accent_rgb(a, rgb, false, keep_pale))
        return colour;
    return accent_at_light(LCD_RGBPACK(rgb[0], rgb[1], rgb[2]),
                           ((uint64_t)accent_light(colour) * share) >> 16);
}

/* Makes a theme's own blues (accent_own_roles) in colour a, by look, or its
   own with NULL. Returns the colour's share of light, 0 for none */
static uint32_t accent_own_make(const struct ui_accent *a, const struct ui_theme *theme,
                                unsigned own[2][ACCENT_OWN_ROLES])
{
    const uint32_t share = a ? accent_own_share(a) : 0;
    for (int dark = 0; dark < 2; dark++)
        for (unsigned i = 0; i < ACCENT_OWN_ROLES; i++)
        {
            const unsigned colour = theme->look[dark].colour[accent_own_roles[i]];
            own[dark][i] = a ? accent_own_colour(a, share, colour, false) : colour;
        }
    if (!a)
        return 0;
    /* the value on the light ground, at most as light as reads
       ACCENT_VALUE_READS */
    const uint64_t flare = 838861;
    const uint64_t ground = accent_light(theme->look[0].colour[UI_COLOUR_GROUND]) + flare;
    const uint64_t most = ground * 100 / ACCENT_VALUE_READS;
    if (most > flare && accent_light(own[0][ACCENT_OWN_VALUE]) > most - flare)
        own[0][ACCENT_OWN_VALUE] = accent_at_light(own[0][ACCENT_OWN_VALUE], most - flare);
    return share;
}

/* Makes Classic's Colour, as the theme, the setting and the section give it,
   and what derives from it: Classic (5G)'s selection from accent_base and
   the accent_own blues. Returns true if the colour or the theme changed */
static bool accent_update(void)
{
    static const struct ui_theme *made_for;
    const struct ui_accent *const was = accent;
    const struct ui_theme *const theme = ui_theme_current();
    accent = ui_theme_classic_colour()
             ? accent_of(accent_choice, tone_section) : NULL;
    if (accent == was && theme == made_for)
        return false;
    made_for = theme;
    accent_own_now = theme->accent_own;
    if (accent_own_now)
        accent_own_light = accent_own_make(accent, theme, accent_own);
    /* A theme with accent_own reads its own; the light look's is kept here for
       Search's caret */
    for (int i = 0; i < 2; i++)
        accent_selector[i] = accent_own_now ? accent_own[0][i]
            : accent ? accent_colour(accent, accent_base[i], false, false)
            : theme->look[0].colour[UI_COLOUR_SELECTOR_START + i];
    for (int i = 0; i < UI_SCROLLBAR_THUMB_STEPS; i++)
        accent_thumb[i] = accent ? accent_colour(accent, theme->scrollbar_thumb[i],
                                                 true, false)
                                 : theme->scrollbar_thumb[i];
    for (int dark = 0; dark < 2; dark++)
        for (int i = 0; i < 2; i++)
        {
            int rgb[3];
            for (int k = 0; k < 3; k++)
                rgb[k] = theme->look[dark].scrollbar_track[i][k];
            if (accent)
                accent_rgb(accent, rgb, false, false);
            for (int k = 0; k < 3; k++)
                accent_track[dark][i][k] = rgb[k];
        }
    /* A look's measured columns: each thumb column as above; the track takes
       one colour between its ends, as its measured greys, some bluer, would
       turn to stripes */
    for (int dark = 0; dark < 2; dark++)
    {
        const struct ui_scrollbar_steps *const steps =
            theme->look[dark].scrollbar_steps;
        if (!steps || !accent)
            continue;
        for (int i = 0; i < UI_SCROLLBAR_THUMB_STEPS; i++)
        {
            int rgb[3];
            for (int k = 0; k < 3; k++)
                rgb[k] = steps->thumb[i][k];
            accent_rgb(accent, rgb, true, false);
            for (int k = 0; k < 3; k++)
            {
                const int from = accent_track[dark][0][k];
                const int to = accent_track[dark][1][k];
                accent_steps[dark].thumb[i][k] = rgb[k];
                accent_steps[dark].track[i][k] =
                    from + (to - from) * i / (UI_SCROLLBAR_THUMB_STEPS - 1);
            }
        }
    }
    for (unsigned i = 0; i < ARRAYLEN(accent_seen); i++)
    {
        accent_seen[i].from = LCD_BLACK;
        accent_seen[i].to = LCD_WHITE;
    }
    return true;
}

/* Puts the selection's colours in the settings, which the lists read, and
   asks for the whole status line for its play glyph. Without a colour it
   takes the shown look's (ui_colour()): the dark selection is calmer */
static void accent_to_settings(void)
{
    global_settings.lss_color = ui_colour(UI_COLOUR_SELECTOR_START);
    global_settings.lse_color = ui_colour(UI_COLOUR_SELECTOR_END);
    skin_request_full_update(CUSTOM_STATUSBAR);
}
#endif /* HAVE_ACCENT */

#if defined(HAVE_ALBUMART) && defined(HAVE_LCD_COLOR) && LCD_DEPTH >= 16
#define HAVE_COVER_TONE
/* A tone: a hue in degrees and, by look (light, dark), the surfaces'
   saturation and the lightness added to them, out of 1000. The saturation is
   the colour's where a bright one's is TONE_BRIGHT; the depth scales them
   all (tone_saturation()) */
struct ui_tone {
    short hue;
    short saturation[2];
    short shift[2];
};

#define TONE_BRIGHT_LIGHT 500
#define TONE_BRIGHT_DARK  450
/* A bright colour's saturation by look. The grounds stay light (dark in the
   dark look) and pale on the LCD; the selected row, small text and marks
   carry the colour (tone_make()) */
static const short tone_depth[2] = { 500, 450 };

/* the user's colours, in the order of enum ui_tone_colour */
static const struct ui_tone tone_set[UI_TONE_COUNT] = {
    [UI_TONE_RED]       = {   0, { 500, 450 }, {   0,   0 } },
    [UI_TONE_YELLOW]    = {  55, { 500, 450 }, {   0,   0 } },
    [UI_TONE_GREEN]     = { 140, { 500, 450 }, {   0,   0 } },
    [UI_TONE_TEAL]      = { 178, { 500, 450 }, {   0,   0 } },
    [UI_TONE_BLUE]      = { 212, { 500, 450 }, {   0,   0 } },
    [UI_TONE_PURPLE]    = { 275, { 500, 450 }, {   0,   0 } },
    [UI_TONE_PINK]      = { 325, { 500, 450 }, {   0,   0 } },
    [UI_TONE_ORANGE]    = {  22, { 600, 620 }, { -10,   5 } },
    [UI_TONE_DESERT]    = {  34, { 240, 300 }, { -30, -25 } },
    [UI_TONE_OLIVE]     = {  80, { 240, 260 }, { -30, -25 } },
    [UI_TONE_GLACIER]   = { 205, { 200, 200 }, { -10,  20 } },
    [UI_TONE_DEEP_BLUE] = { 232, { 300, 550 }, { -30,  10 } },
    [UI_TONE_BURGUNDY]  = { 345, { 260, 520 }, { -30, -10 } },
};
/* Multicolor's, one a section as Mac apps have them: Music's red-pink,
   Podcasts' purple (#732DDE as the screen shows it), Books' orange; the
   system's blue */
static const struct ui_tone tone_sections[UI_SECTION_COUNT] = {
    [UI_SECTION_MUSIC]      = { 352, { 500, 450 }, { 0, 0 } },
    [UI_SECTION_PODCASTS]   = { 263, { 500, 450 }, { 0, 0 } },
    [UI_SECTION_AUDIOBOOKS] = {  35, { 500, 450 }, { 0, 0 } },
    [UI_SECTION_SYSTEM]     = { 211, { 500, 450 }, { 0, 0 } },
};

/* A surface's lightness in a tone, out of 1000, by look. A surface is known
   by the colour the look's table or a skin gives it: the ground; the main
   menu's pane; hairlines and a list's tile; Now Playing's tile, a field, a
   group's bar; the selected row; a bar's track */
static const struct {
    unsigned plain[2];
    short lightness[2];
} tone_surfaces[] = {
    { { RGB(0xef, 0xeb, 0xe7), RGB(0x21, 0x1c, 0x18) }, { 900, 135 } },
    { { RGB(0xe7, 0xe3, 0xde), RGB(0x31, 0x2c, 0x29) }, { 860, 190 } },
    { { RGB(0xe7, 0xdf, 0xd6), RGB(0x31, 0x30, 0x29) }, { 845, 195 } },
    { { RGB(0xde, 0xdb, 0xd6), RGB(0x31, 0x2c, 0x29) }, { 830, 190 } },
    { { RGB(0xc6, 0xcf, 0xde), RGB(0x31, 0x34, 0x39) }, { 760, 235 } },
    { { RGB(0xd6, 0xd3, 0xce), RGB(0x42, 0x3c, 0x39) }, { 780, 260 } },
};
#define TONE_GROUND    0
#define TONE_PANE      1
#define TONE_SELECTION 4
#define TONE_TRACK     5
#define TONE_SURFACES  ARRAYLEN(tone_surfaces)
/* Without Tinted Background the surfaces take a Mac's greys: a white ground,
   light grey panes, bars and fields, or neutral dark greys a step apart in
   the dark look. Small text and a section's name are a neutral grey, at
   least 4.5 to 1 on a group's band. Each grey is the nearest the 16-bit
   screen has without a cast */
static const unsigned tone_neutral[2][TONE_SURFACES] = {
    { RGB(0xff, 0xff, 0xff), RGB(0xef, 0xef, 0xf7), RGB(0xe6, 0xe7, 0xef),
      RGB(0xe6, 0xe7, 0xef), 0, RGB(0xce, 0xce, 0xd6) },
    { RGB(0x19, 0x18, 0x19), RGB(0x29, 0x28, 0x29), RGB(0x3a, 0x39, 0x3a),
      RGB(0x3a, 0x39, 0x3a), 0, RGB(0x4a, 0x49, 0x4a) },
};
static const unsigned tone_neutral_small[2] = {
    RGB(0x5a, 0x5d, 0x63), RGB(0xa5, 0xa6, 0xa5),
};
/* A section's name on its band is the tone's hue at twice the colour's
   saturation, whatever the depth, from this lightness (light, dark) on until
   it reads on the band: a grey would not show whose colour the screen is in */
static const short tone_name_lightness[2] = { 300, 750 };
/* The selected row carries white text: the user's colour at twice its own
   saturation, at most this, from this lightness (light, dark) down until
   white reads on it */
#define TONE_ROW_SATURATION 700
static const short tone_row_lightness[2] = { 520, 460 };
/* Small text is a tint of the user's colour, from this lightness on until it
   reads on the deepest surface under it */
static const short tone_small_lightness[2] = { 360, 720 };

/* a tone made for a look: its table of colour roles and each surface's
   colour (tone_surfaces) */
struct tone_made {
    const struct ui_tone *in;
    unsigned colour[UI_COLOUR_COUNT];
    unsigned surface[TONE_SURFACES];
};
/* The user's tones, made as the theme, look or settings are taken: one, or
   Multicolor's one a section, so that a section change makes nothing; and
   Now Playing's, a cover's tone or its Fill */
static struct tone_made tone_user[UI_SECTION_COUNT];
static struct tone_made tone_np;
/* the theme's tone, NULL in a theme without one, and its table for the look
   it was made for */
static const struct ui_tone *tone;
static const struct tone_made *tone_now;
/* the user's colour and Tinted Background as last taken */
static int tone_choice = UI_TONE_DEFAULT;
static bool tone_tinted;
/* each colour's mark beside its name, light and dark; Multicolor's are its
   sections' selected rows */
static const unsigned tone_swatch[UI_TONE_COUNT][2] = {
    [UI_TONE_RED]       = { RGB(0xd6, 0x38, 0x39), RGB(0xd6, 0x51, 0x52) },
    [UI_TONE_YELLOW]    = { RGB(0xe7, 0xd3, 0x29), RGB(0xe7, 0xd7, 0x42) },
    [UI_TONE_GREEN]     = { RGB(0x39, 0xae, 0x63), RGB(0x42, 0xc3, 0x6b) },
    [UI_TONE_TEAL]      = { RGB(0x31, 0xa6, 0xa5), RGB(0x31, 0xbe, 0xbd) },
    [UI_TONE_BLUE]      = { RGB(0x42, 0x8a, 0xd6), RGB(0x5a, 0x96, 0xde) },
    [UI_TONE_PURPLE]    = { RGB(0x9c, 0x59, 0xce), RGB(0xad, 0x71, 0xd6) },
    [UI_TONE_PINK]      = { RGB(0xde, 0x61, 0xad), RGB(0xe7, 0x79, 0xb5) },
    [UI_TONE_ORANGE]    = { RGB(0xef, 0x69, 0x18), RGB(0xef, 0x7d, 0x39) },
    [UI_TONE_DESERT]    = { RGB(0xb5, 0x9a, 0x73), RGB(0xc6, 0xa6, 0x84) },
    [UI_TONE_OLIVE]     = { RGB(0x6b, 0x82, 0x42), RGB(0x7b, 0x96, 0x4a) },
    [UI_TONE_GLACIER]   = { RGB(0x9c, 0xb6, 0xce), RGB(0xad, 0xc7, 0xd6) },
    [UI_TONE_DEEP_BLUE] = { RGB(0x21, 0x2c, 0x84), RGB(0x21, 0x34, 0x9c) },
    [UI_TONE_BURGUNDY]  = { RGB(0x73, 0x20, 0x31), RGB(0x8c, 0x28, 0x42) },
};
/* Now Playing's tone under Cover Colours' Whole Screen: the cover's hue at
   the bright colours' saturation and lightness, the surfaces tinted whatever
   Tinted Background says */
static struct ui_tone tone_cover = { 0, { 500, 450 }, { 0, 0 } };
/* the tone under Fill: its colours, not a hue (its numbers are not read) */
static const struct ui_tone tone_filled;
static struct ui_theme_fill tone_fill;

static const unsigned char tone_roles[] = {
    UI_COLOUR_GROUND, UI_COLOUR_GROUP_BAR, UI_COLOUR_GROUP_RULE,
    UI_COLOUR_INITIAL_BOX,
    UI_COLOUR_SCROLLBAR_EDGE, UI_COLOUR_SEARCH_FIELD, UI_COLOUR_SEARCH_RULE,
    UI_COLOUR_SELECTOR_START, UI_COLOUR_SELECTOR_END, UI_COLOUR_HINT_BAND,
    UI_COLOUR_COVER_TILE, UI_COLOUR_HINT_RULE,
};
/* the marks that take the hue, at their own lightness */
static const unsigned char tone_marks[] = {
    UI_COLOUR_NOTE_TOP, UI_COLOUR_NOTE_FOOT,
};

/* which surface a colour is; a colour no row has maps to the nearest */
static int tone_surface_of(unsigned colour, bool dark)
{
    int best = 0, least = 3 * 256;
    for (unsigned i = 0; i < ARRAYLEN(tone_surfaces); i++)
    {
        const unsigned plain = tone_surfaces[i].plain[dark];
        const int red = RGB_UNPACK_RED(colour) - RGB_UNPACK_RED(plain),
                  green = RGB_UNPACK_GREEN(colour) - RGB_UNPACK_GREEN(plain),
                  blue = RGB_UNPACK_BLUE(colour) - RGB_UNPACK_BLUE(plain);
        const int away = abs(red) + abs(green) + abs(blue);
        if (away < least)
        {
            least = away;
            best = i;
        }
    }
    return best;
}

static int tone_saturation(const struct ui_tone *in, bool dark)
{
    const int s = in->saturation[dark] * tone_depth[dark]
                  / (dark ? TONE_BRIGHT_DARK : TONE_BRIGHT_LIGHT);
    return MIN(s, 1000);
}

/* a surface's colour in a tone (an entry of tone_surfaces); neutral keeps
   all but the selected row in the greys */
static unsigned tone_of(const struct ui_tone *in, int surface, bool neutral,
                        bool dark)
{
    if (in == &tone_filled)
        return surface == TONE_GROUND || surface == TONE_PANE ? tone_fill.ground
                                                              : tone_fill.track;
    if (surface == TONE_SELECTION)
        return cover_palette_under_white(in->hue,
                                         MIN(in->saturation[dark] * 2, TONE_ROW_SATURATION),
                                         tone_row_lightness[dark]);
    if (neutral)
        return tone_neutral[dark][surface];
    const int saturation = tone_saturation(in, dark);
    const unsigned *const plain = ui_theme_look(dark)->colour;
    int lightness = tone_surfaces[surface].lightness[dark] + in->shift[dark];

    if (surface == TONE_GROUND)
    {
        /* at least half its step from the pane, which the grey may hold
           nearer than the table */
        const int step = (tone_surfaces[TONE_GROUND].lightness[dark]
                          - tone_surfaces[TONE_PANE].lightness[dark]) / 2;
        int pane;
        cover_palette_surface(in->hue, saturation,
                              tone_surfaces[TONE_PANE].lightness[dark]
                              + in->shift[dark], dark, plain[UI_COLOUR_VALUE],
                              &pane);
        lightness = dark ? MIN(lightness, pane + step) : MAX(lightness, pane + step);
    }
    /* the palest thing read on it: the small text's grey, which its tint is
       no paler than */
    return cover_palette_surface(in->hue, saturation, lightness, dark,
                                 plain[UI_COLOUR_VALUE], NULL);
}

static void tone_make(struct tone_made *made, const struct ui_tone *in,
                      bool neutral, bool dark)
{
    const struct ui_theme_look *const look = ui_theme_look(dark);
    unsigned *const colour = made->colour;
    made->in = in;
    for (unsigned i = 0; i < TONE_SURFACES; i++)
        made->surface[i] = tone_of(in, i, neutral, dark);
    memcpy(colour, look->colour, sizeof(made->colour));
    for (unsigned i = 0; i < ARRAYLEN(tone_roles); i++)
        colour[tone_roles[i]] =
            made->surface[tone_surface_of(look->colour[tone_roles[i]], dark)];
    if (in == &tone_filled)
    {
        colour[UI_COLOUR_NOTE_TOP] = tone_fill.note_top;
        colour[UI_COLOUR_NOTE_FOOT] = tone_fill.note_foot;
        colour[UI_COLOUR_RATING_UNSET] = tone_fill.outline;
        return;
    }
    for (unsigned i = 0; i < ARRAYLEN(tone_marks); i++)
        colour[tone_marks[i]] = cover_palette_toned(look->colour[tone_marks[i]],
                                                    in->hue, tone_saturation(in, dark));
    /* a star not set: a 1 px outline, which has to show on the ground */
    colour[UI_COLOUR_RATING_UNSET] =
        cover_palette_outline(look->colour[UI_COLOUR_RATING_UNSET], in->hue,
                              tone_saturation(in, dark), dark,
                              colour[UI_COLOUR_GROUND]);
    colour[UI_COLOUR_GROUP_NAME] = neutral ? tone_neutral_small[dark]
        : cover_palette_text_tint(in->hue, MIN(in->saturation[dark] * 2, 1000),
                                  tone_name_lightness[dark], dark,
                                  colour[UI_COLOUR_GROUP_BAR]);
    {
        /* white on the selected row and on Quick Scroll's box, which takes
           the row's colour */
        static const unsigned char on_row[] = {
            UI_COLOUR_VALUE_SELECTED, UI_COLOUR_SELECTOR_TEXT, UI_COLOUR_INITIAL_TEXT,
        };
        static const unsigned char small[] = {
            UI_COLOUR_GROUP_TEXT, UI_COLOUR_VALUE, UI_COLOUR_SEARCH_SECOND,
            UI_COLOUR_LEAD, UI_COLOUR_BITRATE, UI_COLOUR_HINT_TEXT,
            /* the marks before a name, the speaker, Now Playing's artist;
               the accent stays in the colour on a neutral grey */
            UI_COLOUR_ACCENT,
        };
        static const unsigned char quiet[] = {
            UI_COLOUR_QUIET, UI_COLOUR_SEARCH_DIM, UI_COLOUR_SCROLLBAR_THUMB,
        };
        const unsigned tint =
            cover_palette_text_tint(in->hue, MIN(in->saturation[dark] * 2, 1000),
                                    tone_small_lightness[dark], dark,
                                    made->surface[TONE_TRACK]);
        for (unsigned i = 0; i < ARRAYLEN(on_row); i++)
            colour[on_row[i]] = LCD_WHITE;
        for (unsigned i = 0; i < ARRAYLEN(small); i++)
            colour[small[i]] = neutral && small[i] != UI_COLOUR_ACCENT
                               ? tone_neutral_small[dark] : tint;
        /* A chevron off the selection, a song's number and the scrollbar's
           thumb take the selected row's colour, which shows on the ground in
           any hue; a letter no name follows is a near grey, 2 to 1 */
        for (unsigned i = 0; i < ARRAYLEN(quiet); i++)
            colour[quiet[i]] = quiet[i] == UI_COLOUR_SEARCH_DIM
                ? cover_palette_outline(look->colour[quiet[i]], in->hue,
                                        neutral ? 0 : 120, dark,
                                        colour[UI_COLOUR_GROUND])
                : colour[UI_COLOUR_SELECTOR_START];
    }
}

/* makes the user's tones for a look: the colour chosen, or Multicolor's one
   a section */
static void tone_make_user(bool dark)
{
    if (tone_choice == UI_TONE_MULTICOLOR)
        for (int i = 0; i < UI_SECTION_COUNT; i++)
            tone_make(&tone_user[i], &tone_sections[i], !tone_tinted, dark);
    else
        tone_make(&tone_user[0], &tone_set[tone_choice], !tone_tinted, dark);
}

/* the user's tone of the screen's section */
static const struct tone_made *tone_user_now(void)
{
    return &tone_user[tone_choice == UI_TONE_MULTICOLOR ? tone_section : 0];
}
#endif

/* Dieter's signal colours, light and dark: orange, red, yellow (a mustard on
   the light ground, where a brighter one reads 2.2 to 1) and green */
static const unsigned signal_set[UI_SIGNAL_COUNT][2] = {
    [UI_SIGNAL_ORANGE] = { RGB(0xe7, 0x59, 0x21), RGB(0xef, 0x69, 0x29) },
    [UI_SIGNAL_RED]    = { RGB(0xd6, 0x28, 0x21), RGB(0xef, 0x45, 0x39) },
    [UI_SIGNAL_YELLOW] = { RGB(0xad, 0x82, 0x08), RGB(0xf7, 0xc3, 0x31) },
    [UI_SIGNAL_GREEN]  = { RGB(0x29, 0x9a, 0x42), RGB(0x4a, 0xc3, 0x63) },
};

static unsigned signal_of(int colour, bool dark)
{
    if (colour < 0 || colour >= UI_SIGNAL_COUNT)
        colour = UI_SIGNAL_DEFAULT;
    return signal_set[colour][dark ? 1 : 0];
}

bool ui_theme_snow_leopard(void)
{
#ifdef UI_THEME_HAS_SNOW_LEOPARD
    return global_settings.ui_theme == UI_THEME_SNOW_LEOPARD;
#else
    return false;
#endif
}

bool ui_theme_nothing(void)
{
#ifdef UI_THEME_HAS_NOTHING
    return global_settings.ui_theme == UI_THEME_NOTHING;
#else
    return false;
#endif
}

bool ui_theme_like_modern(void)
{
    return ui_theme_zune() || ui_theme_nothing();
}

bool ui_theme_zune(void)
{
#ifdef UI_THEME_HAS_ZUNE
    return global_settings.ui_theme == UI_THEME_ZUNE;
#else
    return false;
#endif
}

#ifdef UI_THEME_HAS_ZUNE
/* light and dark: on white the bright ones a tone deeper, so that they read
   (4.4 to 1 at the least) */
static const unsigned zune_accents[UI_ZUNE_COUNT][2] = {
    [UI_ZUNE_MAGENTA] = { ZUNE_ACCENT, ZUNE_ACCENT },
    [UI_ZUNE_ORANGE]  = { RGB(0xc6, 0x51, 0x00), RGB(0xff, 0x82, 0x00) },
    [UI_ZUNE_BLUE]    = { RGB(0x00, 0x79, 0xc6), RGB(0x18, 0xa2, 0xe7) },
    [UI_ZUNE_LIME]    = { RGB(0x5a, 0x82, 0x00), RGB(0x8c, 0xc3, 0x29) },
    [UI_ZUNE_PURPLE]  = { RGB(0xa5, 0x00, 0xff), RGB(0xa5, 0x00, 0xff) },
    [UI_ZUNE_RED]     = { RGB(0xe7, 0x14, 0x00), RGB(0xe7, 0x14, 0x00) },
};

unsigned ui_theme_zune_swatch(int colour, int quarter)
{
    (void)quarter;
    if (colour < 0 || colour >= UI_ZUNE_COUNT)
        colour = UI_ZUNE_DEFAULT;
    return zune_accents[colour][global_settings.dark_theme ? 1 : 0];
}

void ui_theme_zune_changed(void)
{
    if (!ui_theme_zune())
        return;
    skin_request_full_update(CUSTOM_STATUSBAR);
    skin_request_full_update(WPS);
    sb_skin_force_next_update();
    viewportmanager_theme_changed(THEME_STATUSBAR);
}
#endif

bool ui_theme_snazzy(void)
{
#ifdef UI_THEME_HAS_SNAZZY
    return global_settings.ui_theme == UI_THEME_SNAZZY;
#else
    return false;
#endif
}

bool ui_theme_over_modern(void)
{
    return ui_theme_like_modern() || ui_theme_snazzy();
}

#ifdef UI_THEME_HAS_SNAZZY
static int snazzy_pair(void)
{
    const int pair = global_settings.snazzy_colour;
    return pair >= 0 && pair < UI_SNAZZY_COUNT ? pair : UI_SNAZZY_DEFAULT;
}

/* the chosen pair's tone in the place of the default's */
static unsigned snazzy_colour_in(unsigned colour, bool dark)
{
    const unsigned *const plain = snazzy_tones[UI_SNAZZY_DEFAULT][dark ? 1 : 0];
    for (int i = 0; i < SNAZZY_TONES; i++)
        if (colour == plain[i])
            return snazzy_tones[snazzy_pair()][dark ? 1 : 0][i];
    return colour;
}

unsigned ui_theme_snazzy_swatch(int colour, int quarter)
{
    if (colour < 0 || colour >= UI_SNAZZY_COUNT)
        colour = UI_SNAZZY_DEFAULT;
    /* the ink, and the quiet tone for the swatch's lower half */
    return snazzy_tones[colour][global_settings.dark_theme ? 1 : 0][quarter >= 2 ? 1 : 0];
}
#endif

/* a colour of the theme's, its accent the one chosen, or in SNAZZY its pair's */
static unsigned zune_colour(unsigned colour)
{
#ifdef UI_THEME_HAS_SNAZZY
    if (ui_theme_snazzy())
        return snazzy_colour_in(colour, global_settings.dark_theme);
#endif
#ifdef UI_THEME_HAS_ZUNE
    if (colour == ZUNE_ACCENT && ui_theme_zune())
        return ui_theme_zune_swatch(global_settings.zune_colour, 0);
#endif
    return colour;
}

unsigned ui_theme_signal(void)
{
    if (ui_theme_over_modern())
        return ui_colour(UI_COLOUR_ACCENT);
    return signal_of(global_settings.dieter_colour, ui_theme_dark());
}

unsigned ui_theme_signal_swatch(int colour, int quarter)
{
    (void)quarter;
    return signal_of(colour, ui_theme_dark());
}

#ifdef HAVE_CPU_OVERCLOCK
unsigned ui_theme_warning(bool dark)
{
    return signal_of(UI_SIGNAL_RED, dark);
}

unsigned ui_theme_warning_pane(void)
{
    return RGB(0xff, 0x80, 0x70);
}
#endif

void ui_theme_signal_changed(void)
{
    if (global_settings.ui_theme != UI_THEME_DIETER)
        return;
    /* The whole status line and the lists' viewports are drawn anew: the
       skins choose their needles by the colour */
    skin_request_full_update(CUSTOM_STATUSBAR);
    skin_request_full_update(WPS);
    sb_skin_force_next_update();
    viewportmanager_theme_changed(THEME_STATUSBAR);
}

unsigned ui_colour(enum ui_colour role)
{
    if (role == UI_COLOUR_SIGNAL)
        return ui_theme_signal();
#ifdef HAVE_COVER_TONE
    if (tone)
        return tone_now->colour[role];
#endif
#ifdef HAVE_ACCENT
    if (accent && accent_own_now)
    {
        for (unsigned i = 0; i < ACCENT_OWN_ROLES; i++)
            if (role == accent_own_roles[i])
                return accent_own[global_settings.dark_theme ? 1 : 0][i];
    }
    else if (accent && (role == UI_COLOUR_SELECTOR_START || role == UI_COLOUR_SELECTOR_END))
        return accent_selector[role - UI_COLOUR_SELECTOR_START];
#endif
    return zune_colour(ui_theme_look(global_settings.dark_theme)->colour[role]);
}

const unsigned *ui_theme_scrollbar_thumb(void)
{
#ifdef HAVE_ACCENT
    if (accent)
        return accent_thumb;
#endif
    return ui_theme_current()->scrollbar_thumb;
}

const unsigned char (*ui_theme_scrollbar_track(void))[3]
{
#ifdef HAVE_ACCENT
    if (accent)
        return accent_track[global_settings.dark_theme ? 1 : 0];
#endif
    return ui_theme_look(global_settings.dark_theme)->scrollbar_track;
}

const struct ui_scrollbar_steps *ui_theme_scrollbar_steps(void)
{
    const int dark = global_settings.dark_theme ? 1 : 0;
    const struct ui_scrollbar_steps *const steps =
        ui_theme_look(dark)->scrollbar_steps;
#ifdef HAVE_ACCENT
    if (accent && steps)
        return &accent_steps[dark];
#endif
    return steps;
}

bool ui_theme_scrollbar_kinds(void)
{
    return ui_theme_current()->metric[UI_METRIC_SCROLLBAR_FADE];
}

bool ui_theme_slideshow(void)
{
    return ui_theme_current()->pane_slideshow;
}

bool ui_theme_split_slide(void)
{
    return ui_theme_current()->split_slide;
}

bool ui_theme_angled_cover(void)
{
    const struct ui_theme *theme = ui_theme_current();
    if (theme->flat_cover)
        return false;
    return theme->own_angled_cover ? global_settings.angled_cover_7g
                                   : global_settings.angled_cover;
}

void ui_theme_set_accent(int colour)
{
#ifdef HAVE_ACCENT
    if (colour < 0 || colour >= UI_ACCENT_COUNT)
        colour = UI_ACCENT_DEFAULT;
    accent_choice = colour;
    if (!accent_taken || !ui_theme_classic_colour() || !accent_update())
        return;
    accent_to_settings();
    /* the whole status line and the lists' viewports anew, as for Neo's
       colour */
    sb_skin_force_next_update();
    viewportmanager_theme_changed(THEME_STATUSBAR);
    night_mode_colours_changed();
#else
    (void)colour;
#endif
}

unsigned ui_theme_accent_swatch(int colour, int quarter)
{
#ifdef HAVE_ACCENT
    /* Multicolor's sections round its mark, as Neo's: Music, Books, the
       system, Podcasts */
    static const signed char round[4] = {
        UI_SECTION_MUSIC, UI_SECTION_AUDIOBOOKS, UI_SECTION_SYSTEM,
        UI_SECTION_PODCASTS,
    };
    const struct ui_accent *const a = accent_of(colour, round[quarter & 3]);
    const int dark = global_settings.dark_theme ? 1 : 0;
    /* Classic's own selection in the colour, in the look shown */
    const struct ui_theme *const theme = ui_theme_current();
    if (theme->accent_own)
    {
        const unsigned *const own = theme->look[dark].colour;
        unsigned ends[2] = { own[UI_COLOUR_SELECTOR_START], own[UI_COLOUR_SELECTOR_END] };
        int start[3], end[3];
        if (a)
        {
            const uint32_t share = accent_own_share(a);
            for (int i = 0; i < 2; i++)
                ends[i] = accent_own_colour(a, share, ends[i], false);
        }
        accent_unpack(ends[0], start);
        accent_unpack(ends[1], end);
        return LCD_RGBPACK((start[0] + end[0]) / 2, (start[1] + end[1]) / 2,
                           (start[2] + end[2]) / 2);
    }
    /* Blue's, the theme's own selection and Multicolor's system quarter, in
       the look shown: the dark selection is calmer */
    const unsigned *const plain = a ? accent_base
        : &theme->look[dark].colour[UI_COLOUR_SELECTOR_START];
    int mid[3];
    for (int k = 0; k < 3; k++)
        mid[k] = 0;
    for (int i = 0; i < 2; i++)
    {
        int rgb[3] = { RGB_UNPACK_RED(plain[i]), RGB_UNPACK_GREEN(plain[i]),
                       RGB_UNPACK_BLUE(plain[i]) };
        if (a)
            accent_rgb(a, rgb, false, false);
        for (int k = 0; k < 3; k++)
            mid[k] += rgb[k];
    }
    return LCD_RGBPACK(mid[0] / 2, mid[1] / 2, mid[2] / 2);
#else
    (void)colour;
    (void)quarter;
    return 0;
#endif
}

bool ui_theme_accent_shown(void)
{
#ifdef UI_THEME_HAS_ZUNE
    if (ui_theme_zune())
        return global_settings.zune_colour != UI_ZUNE_DEFAULT;
#endif
#ifdef UI_THEME_HAS_SNAZZY
    if (ui_theme_snazzy())
        return snazzy_pair() != UI_SNAZZY_DEFAULT;
#endif
#ifdef HAVE_ACCENT
    return accent != NULL;
#else
    return false;
#endif
}

unsigned ui_theme_settings_value(void)
{
#ifdef HAVE_LCD_COLOR
#ifdef UI_THEME_HAS_CLASSIC_5G
    /* black text, as a stock 5G's */
    if (global_settings.ui_theme == UI_THEME_CLASSIC_5G)
        return ui_colour(UI_COLOUR_TEXT);
#endif
    /* quiet; the selected row's alone in the accent */
    if (ui_theme_like_modern())
        return ui_colour(UI_COLOUR_VALUE);
    if (ui_metric(UI_METRIC_SELECTION_SIGNAL))
        return ui_colour(UI_COLOUR_SIGNAL);
    return ui_colour(UI_COLOUR_ACCENT);
#else
    return ui_colour(UI_COLOUR_VALUE);
#endif
}

#ifdef HAVE_LCD_COLOR
/* a part's light, out of 65536: cover_palette.c's fit of the sRGB curve */
static uint32_t caret_linear(int part)
{
    const uint32_t x = part * 257;
    const uint32_t x2 = (x * x) >> 16, x3 = (x2 * x) >> 16;
    return ((821 * x) >> 16) + ((44706 * x2) >> 16) + ((20009 * x3) >> 16);
}

/* a colour's light, out of 1 << 24, its terms to 1/256 so that a step of
   any part changes it */
static uint32_t caret_light(const int rgb[3])
{
    return ((13933 * caret_linear(rgb[0])) >> 8)
         + ((46871 * caret_linear(rgb[1])) >> 8)
         + ((4732 * caret_linear(rgb[2])) >> 8);
}

static uint32_t caret_light_of(unsigned colour)
{
    const int rgb[3] = { RGB_UNPACK_RED(colour), RGB_UNPACK_GREEN(colour),
                         RGB_UNPACK_BLUE(colour) };
    return caret_light(rgb);
}
#endif

/* steps of each leg of the caret's way, so that a part moves a level at
   most a step */
#define CARET_STEPS 256

/* The caret's tone runs from the selection's darker end to the light look's
   lighter end, then toward white, and is the first that reads on the field
   as #5A9AEF reads on Classic's dark search field #2C2E33 (4.7 to 1). A
   straight mix of one hue with another of it or with white keeps the hue.
   Colours are the screen's 16 bits; the tone is made again only when the
   ends or the field change */
unsigned ui_theme_dark_caret(unsigned field)
{
#ifdef HAVE_LCD_COLOR
    /* 0.05 of the light's 1 << 24, which a contrast adds to both sides */
    const uint32_t flare = 838861;
    static unsigned made_dark, made_top, made_field, made;
    static bool have_made;
    const unsigned dark = global_settings.lse_color;
    unsigned top = ui_theme_look(false)->colour[UI_COLOUR_SELECTOR_START];
#ifdef HAVE_COVER_TONE
    if (tone)
        top = ui_colour(UI_COLOUR_SELECTOR_START);
#endif
#ifdef HAVE_ACCENT
    if (accent)
        top = accent_selector[0];
#endif
    if (have_made && dark == made_dark && top == made_top && field == made_field)
        return made;
    /* A tone reads so where (its light + flare) * (the reference field's +
       flare) >= (#5A9AEF's + flare) * (the field's + flare) */
    const uint64_t ground = caret_light_of(
        ui_themes[UI_THEME_CLASSIC].look[1].colour[UI_COLOUR_SEARCH_FIELD]) + flare;
    const uint64_t needed = (uint64_t)(caret_light_of(UI_CLASSIC_SELECTOR_START) + flare)
                            * (caret_light_of(field) + flare);
    const int ends[3][3] = {
        { RGB_UNPACK_RED(dark), RGB_UNPACK_GREEN(dark), RGB_UNPACK_BLUE(dark) },
        { RGB_UNPACK_RED(top), RGB_UNPACK_GREEN(top), RGB_UNPACK_BLUE(top) },
        { 255, 255, 255 },
    };
    made = LCD_WHITE;
    for (int i = 0; i <= 2 * CARET_STEPS; i++)
    {
        const int leg = i > CARET_STEPS, j = leg ? i - CARET_STEPS : i;
        int rgb[3];
        for (int k = 0; k < 3; k++)
            rgb[k] = (ends[leg][k] * (CARET_STEPS - j) + ends[leg + 1][k] * j
                      + CARET_STEPS / 2) / CARET_STEPS;
        if ((caret_light(rgb) + flare) * ground >= needed)
        {
            made = LCD_RGBPACK(rgb[0], rgb[1], rgb[2]);
            break;
        }
    }
    made_dark = dark;
    made_top = top;
    made_field = field;
    have_made = true;
    return made;
#else
    (void)field;
    return 0;
#endif
}

unsigned ui_theme_accent(unsigned colour, bool status)
{
#ifdef HAVE_ACCENT
    if (!accent)
        return zune_colour(colour);
    const unsigned hash = (colour ^ (colour >> 6) ^ (colour >> 11)) % ACCENT_SEEN
                          + (status ? ACCENT_SEEN : 0);
    if (accent_seen[hash].from != colour
        || (colour == LCD_BLACK && accent_seen[hash].to != LCD_BLACK))
    {
        accent_seen[hash].from = colour;
        accent_seen[hash].to = accent_own_now
            ? accent_own_colour(accent, accent_own_light, colour, status)
            : accent_colour(accent, colour, false, status);
    }
    return accent_seen[hash].to;
#else
    (void)status;
    return colour;
#endif
}

unsigned ui_theme_surface(unsigned colour)
{
#ifdef HAVE_COVER_TONE
    if (tone)
        return tone_now->surface[tone_surface_of(colour, global_settings.dark_theme)];
#endif
    return ui_theme_snazzy() ? zune_colour(colour) : colour;
}

unsigned ui_theme_status_surface(unsigned colour)
{
#ifdef HAVE_COVER_TONE
    /* under Fill a shade of the ground, its hairline the track's colour */
    if (tone == &tone_filled)
        return ui_theme_surface(colour) == tone_fill.ground ? tone_fill.status
                                                            : tone_fill.track;
#endif
    return ui_theme_surface(colour);
}

#ifdef HAVE_LCD_COLOR
/* A greyscale screen's skins take its own ground (skin_parser.c) */
unsigned ui_theme_plain_ground(void)
{
    return ui_theme_current()->cover_tone || ui_theme_snazzy()
           ? ui_theme_look(global_settings.dark_theme)->colour[UI_COLOUR_GROUND]
           : (unsigned)global_settings.bg_color;
}
#endif

#ifdef HAVE_COVER_TONE
/* puts the ground and the selected row, which the lists read, in the
   settings */
static void tone_to_settings(void)
{
    struct user_settings *const s = &global_settings;
    s->bg_color = ui_colour(UI_COLOUR_GROUND);
    s->lss_color = ui_colour(UI_COLOUR_SELECTOR_START);
    s->lse_color = ui_colour(UI_COLOUR_SELECTOR_END);
    /* white in a tone, on a row in the user's colour */
    s->lst_color = ui_colour(UI_COLOUR_SELECTOR_TEXT);
}

/* makes a tone's table current, and the main screen's and skins' grounds */
static void tone_use(const struct tone_made *made)
{
    tone = made->in;
    tone_now = made;
    tone_to_settings();
    screens[SCREEN_MAIN].set_background(global_settings.bg_color);
    skin_surfaces_changed();
}
#endif

unsigned ui_theme_skin_text(unsigned colour)
{
    /* A skin's text in the theme's colour, such as Pitch's mark in Now
       Playing, takes Classic's Colour or Dieter's signal colour */
#ifdef HAVE_ACCENT
    if (accent)
        colour = ui_theme_accent(colour, false);
#endif
    colour = zune_colour(colour);
    if (global_settings.ui_theme == UI_THEME_DIETER
        && colour == signal_of(UI_SIGNAL_DEFAULT, global_settings.dark_theme))
        return ui_theme_signal();
#ifdef HAVE_COVER_TONE
    if (tone && tone != &tone_filled)
    {
        const unsigned *const plain =
            ui_theme_look(global_settings.dark_theme)->colour;
        /* the disk's ring and a bar's fill (draw_progressbar()), in the
           skins' second grey, take the selected row's colour */
        if (colour == plain[UI_COLOUR_NOTE_TOP])
            return tone_now->colour[UI_COLOUR_SELECTOR_START];
        /* small text, in the skins' dense grey, takes the lists' tint */
        if (colour == plain[UI_COLOUR_VALUE])
            return tone_now->colour[UI_COLOUR_VALUE];
        /* Now Playing's artist takes the accent, the colour's on a neutral
           ground too */
        if (colour == plain[UI_COLOUR_ACCENT])
            return tone_now->colour[UI_COLOUR_ACCENT];
    }
#endif
    return colour;
}

unsigned ui_theme_sign_paint(void)
{
#ifdef HAVE_COVER_TONE
    /* Fill's tone has no selected row: its surfaces are the cover's colours
       and the note's is the one that reads on them */
    if (tone == &tone_filled)
        return tone_now->colour[UI_COLOUR_NOTE_TOP];
#endif
    return ui_colour(UI_COLOUR_SELECTOR_START);
}

unsigned ui_theme_colour_swatch(int colour, int quarter)
{
#ifdef HAVE_COVER_TONE
    const bool dark = global_settings.dark_theme;
    if (colour < 0 || colour >= UI_TONE_COUNT)
        colour = UI_TONE_DEFAULT;
    if (colour == UI_TONE_MULTICOLOR)
    {
        /* its sections round its mark as on a colour wheel: Music's red,
           Books' orange, the system's blue, Podcasts' purple */
        static const unsigned char round[4] = {
            UI_SECTION_MUSIC, UI_SECTION_AUDIOBOOKS, UI_SECTION_SYSTEM,
            UI_SECTION_PODCASTS,
        };
        const struct ui_tone *const in = &tone_sections[round[quarter & 3]];
        return cover_palette_under_white(in->hue,
                                         MIN(in->saturation[dark] * 2, TONE_ROW_SATURATION),
                                         tone_row_lightness[dark]);
    }
    return tone_swatch[colour][dark];
#else
    (void)colour;
    (void)quarter;
    return 0;
#endif
}

void ui_theme_set_colour(int colour, bool tinted)
{
#ifdef HAVE_COVER_TONE
    if (colour < 0 || colour >= UI_TONE_COUNT)
        colour = UI_TONE_DEFAULT;
    const bool same = colour == tone_choice && tinted == tone_tinted;
    tone_choice = colour;
    tone_tinted = tinted;
    if (!tone || same)
        return;
    tone_make_user(global_settings.dark_theme);
    /* a cover's tone ends as Now Playing is left, for the user's made here */
    if (tone == &tone_cover || tone == &tone_filled)
        return;
    tone_use(tone_user_now());
    /* The status line and pane are drawn whole, the lists' viewports anew.
       The status-bar skin is asked for all of itself: at the first level the
       theme's toggle clears round the list and asks only for what changed */
    skin_request_full_update(CUSTOM_STATUSBAR);
    sb_skin_force_next_update();
    viewportmanager_theme_changed(THEME_STATUSBAR);
    night_mode_colours_changed();
#else
    (void)colour;
    (void)tinted;
#endif
}

bool ui_theme_set_section(int section, bool status_line)
{
    if (section < 0 || section >= UI_SECTION_COUNT)
        return false;
    tone_section = section;
#ifdef HAVE_ACCENT
    if (ui_theme_classic_colour())
    {
        if (accent_choice != UI_ACCENT_MULTICOLOR || !accent_update())
            return false;
        accent_to_settings();
        send_event(GUI_EVENT_THEME_CHANGED, NULL);
        return true;
    }
#endif
#ifdef HAVE_COVER_TONE
    if (!ui_theme_multicolor() || tone == &tone_cover || tone == &tone_filled
        || tone_now == &tone_user[section])
        return false;
    const struct tone_made *const was = tone_now;
    tone_use(&tone_user[section]);
    skin_request_full_update(CUSTOM_STATUSBAR);
    /* Tinted grounds redraw the status line's own too, round the lists, which
       a list drawn anew doesn't clear. Neutral grounds are the same in every
       section, and the selected row's colour is drawn with the rows */
    bool grounds = false;
    for (unsigned i = 0; i < TONE_SURFACES; i++)
        grounds |= i != TONE_SELECTION && was->surface[i] != tone_now->surface[i];
    if (status_line && grounds)
        viewportmanager_theme_changed(THEME_STATUSBAR);
    else
        send_event(GUI_EVENT_THEME_CHANGED, NULL);
    return true;
#else
    (void)status_line;
    return false;
#endif
}

bool ui_theme_multicolor(void)
{
#ifdef HAVE_ACCENT
    if (ui_theme_classic_colour())
        return accent_choice == UI_ACCENT_MULTICOLOR;
#endif
#ifdef HAVE_COVER_TONE
    return tone && tone_choice == UI_TONE_MULTICOLOR;
#else
    return false;
#endif
}

bool ui_theme_cover_tone(int hue)
{
#ifdef HAVE_COVER_TONE
    if (!tone)
        return false;
    if (hue < 0)
    {
        if (tone != &tone_cover && tone != &tone_filled)
            return false;
        tone_use(tone_user_now());
        /* the lists' status line has the same glyphs in the same places and
           would not draw them again on the new ground */
        skin_request_full_update(CUSTOM_STATUSBAR);
        return true;
    }
    if (tone == &tone_cover && tone_cover.hue == hue)
        return false;
    unsigned old[UI_COLOUR_COUNT];
    const bool was_cover = tone == &tone_cover;
    memcpy(old, tone_now->colour, sizeof(old));
    tone_cover.hue = hue;
    tone_make(&tone_np, &tone_cover, false, global_settings.dark_theme);
    tone_use(&tone_np);
    /* two hues can become the same 16-bit colours */
    return !was_cover || memcmp(old, tone_np.colour, sizeof(old));
#else
    (void)hue;
    return false;
#endif
}

bool ui_theme_cover_fill(const struct ui_theme_fill *fill)
{
#ifdef HAVE_COVER_TONE
    if (!tone)
        return false;
    if (tone == &tone_filled && !memcmp(fill, &tone_fill, sizeof(tone_fill)))
        return false;
    tone_fill = *fill;
    tone_make(&tone_np, &tone_filled, false, global_settings.dark_theme);
    tone_use(&tone_np);
    return true;
#else
    (void)fill;
    return false;
#endif
}

int ui_metric(enum ui_metric metric)
{
    if (metric == UI_METRIC_INITIAL_OPACITY)
        return ui_theme_look(global_settings.dark_theme)->initial_opacity;
    /* Scrollbar's 5G kind in a theme whose thumb fades takes its table's
       bar, as Classic (5G)'s */
    if ((metric == UI_METRIC_SCROLLBAR_CAPSULE
         || metric == UI_METRIC_SCROLLBAR_FADE)
        && global_settings.scrollbar_look == SCROLLBAR_LOOK_5G
        && ui_theme_scrollbar_kinds())
        return 0;
    return ui_theme_current()->metric[metric];
}

const char *ui_font_file(enum ui_font role)
{
    return ui_theme_current()->font[role];
}

int ui_theme_cover_colours(int mode)
{
    const struct ui_theme *const theme = ui_theme_current();
    return theme->cover_colours || theme->cover_tone ? mode : 0;
}

bool ui_theme_owns(const void *variable)
{
#ifdef HAVE_LCD_COLOR
    const struct user_settings *const s = &global_settings;
    return variable == s->wps_file || variable == s->sbs_file
#if CONFIG_TUNER
        || variable == s->fms_file
#endif
        || variable == s->font_file || variable == s->backdrop_file
        || variable == &s->fg_color || variable == &s->bg_color
        || variable == &s->lss_color || variable == &s->lse_color
        || variable == &s->lst_color || variable == &s->list_selector_bevel
        || variable == &s->list_text_padding
        || (ui_theme_snazzy()
            && (variable == s->icon_file || variable == s->viewers_icon_file
                || variable == &s->show_icons));
#else
    /* a greyscale screen has none (ui_theme_to_settings()) */
    (void)variable;
    return false;
#endif
}

#ifdef UI_THEME_HAS_SNAZZY
/* the pair's, which the lists read from the settings */
static void snazzy_to_settings(bool dark)
{
    struct user_settings *const s = &global_settings;
    const unsigned *const colour = ui_theme_look(dark)->colour;
    s->fg_color = snazzy_colour_in(colour[UI_COLOUR_TEXT], dark);
    s->bg_color = snazzy_colour_in(colour[UI_COLOUR_GROUND], dark);
    s->lss_color = snazzy_colour_in(colour[UI_COLOUR_SELECTOR_START], dark);
    s->lse_color = snazzy_colour_in(colour[UI_COLOUR_SELECTOR_END], dark);
    s->lst_color = snazzy_colour_in(colour[UI_COLOUR_SELECTOR_TEXT], dark);
}

/* its icons before the lists' rows, which no other theme shows: as it goes,
   the settings are the defaults again */
static void snazzy_icons(bool on)
{
    struct user_settings *const s = &global_settings;
    if (on)
    {
        strmemccpy(s->icon_file, "SNAZZY", sizeof(s->icon_file));
        strmemccpy(s->viewers_icon_file, "SNAZZY_viewer", sizeof(s->viewers_icon_file));
        s->show_icons = true;
    }
    else if (!strcmp(s->icon_file, "SNAZZY"))
    {
        void *const own[] = { s->icon_file, s->viewers_icon_file, &s->show_icons };
        for (unsigned i = 0; i < ARRAYLEN(own); i++)
        {
            const struct settings_list *const setting = find_setting(own[i]);
            if (setting)
                reset_setting(setting, setting->setting);
        }
    }
}

void ui_theme_snazzy_changed(void)
{
    if (!ui_theme_snazzy())
        return;
    snazzy_to_settings(global_settings.dark_theme);
    screens[SCREEN_MAIN].set_foreground(global_settings.fg_color);
    screens[SCREEN_MAIN].set_background(global_settings.bg_color);
    skin_surfaces_changed();
    skin_request_full_update(CUSTOM_STATUSBAR);
    skin_request_full_update(WPS);
    sb_skin_force_next_update();
    viewportmanager_theme_changed(THEME_STATUSBAR);
}
#endif

void ui_theme_to_settings(bool dark)
{
#ifdef HAVE_LCD_COLOR
    struct user_settings *const s = &global_settings;
    const struct ui_theme *const theme = ui_theme_current();
    const struct ui_theme_look *const look = &theme->look[dark];

    strmemccpy(s->wps_file, look->skin, sizeof(s->wps_file));
    strmemccpy(s->sbs_file, look->skin, sizeof(s->sbs_file));
#if CONFIG_TUNER
    /* the radio with Apple's Radio Remote, on either screen */
    strmemccpy(s->fms_file, look->skin, sizeof(s->fms_file));
#endif
    strmemccpy(s->backdrop_file, look->backdrop, sizeof(s->backdrop_file));
    strmemccpy(s->font_file, theme->list_font, sizeof(s->font_file));
    s->fg_color = look->colour[UI_COLOUR_TEXT];
    s->bg_color = look->colour[UI_COLOUR_GROUND];
    s->lss_color = look->colour[UI_COLOUR_SELECTOR_START];
    s->lse_color = look->colour[UI_COLOUR_SELECTOR_END];
    s->lst_color = look->colour[UI_COLOUR_SELECTOR_TEXT];
#ifdef UI_THEME_HAS_SNAZZY
    if (ui_theme_snazzy())
        snazzy_to_settings(dark);
    snazzy_icons(ui_theme_snazzy());
#endif
    s->list_selector_bevel = theme->selector_bevel;
    s->list_text_padding = theme->metric[UI_METRIC_TEXT_INSET];
#ifdef HAVE_ACCENT
    /* Classic takes its user's colour unless it is its own; Classic's own
       blues take it by look */
    accent_taken = true;
    accent_update();
    if (accent)
    {
        s->lss_color = accent_own_now ? accent_own[dark][0] : accent_selector[0];
        s->lse_color = accent_own_now ? accent_own[dark][1] : accent_selector[1];
    }
#endif
#ifdef HAVE_COVER_TONE
    /* A theme with a tone always has one: it is made here for this look,
       before the skins are read, so that they come up in it */
    tone = NULL;
    tone_now = NULL;
    if (theme->cover_tone)
    {
        tone_make_user(dark);
        tone_now = tone_user_now();
        tone = tone_now->in;
        s->bg_color = tone_now->colour[UI_COLOUR_GROUND];
        s->lss_color = tone_now->colour[UI_COLOUR_SELECTOR_START];
        s->lse_color = tone_now->colour[UI_COLOUR_SELECTOR_END];
        s->lst_color = tone_now->colour[UI_COLOUR_SELECTOR_TEXT];
    }
#endif
#else
    /* The themes' skins, fonts and backdrops are drawn for a colour screen;
       a greyscale one keeps Rockbox's own, which Theme Settings choose */
    (void)dark;
#endif
}

bool ui_theme_status_own(void)
{
    const struct user_settings *const s = &global_settings;
    const struct ui_theme *const theme = ui_theme_current();
    for (int dark = 0; dark < 2; dark++)
    {
        const struct ui_theme_look *const look = &theme->look[dark];
        if (!strcmp(s->sbs_file, look->skin)
            && !strcmp(s->backdrop_file, look->backdrop))
            return true;
    }
    return false;
}

bool ui_theme_in_settings(void)
{
    const struct user_settings *const s = &global_settings;
    const struct ui_theme *const theme = ui_theme_current();
    for (int dark = 0; dark < 2; dark++)
    {
        const char *const skin = theme->look[dark].skin;
        if (!strcmp(s->wps_file, skin) && !strcmp(s->sbs_file, skin))
            return !strcmp(s->font_file, theme->list_font);
    }
    return false;
}
