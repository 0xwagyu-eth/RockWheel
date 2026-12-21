/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 Sergei Sarkisian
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
#ifndef _PHOTOS_PANEL_H_
#define _PHOTOS_PANEL_H_

#include <stdbool.h>
#include <stdint.h>
#include "rbpaths.h"
#include "lcd.h"
#include "gui/ui_theme.h"

/* The Photos pane, where the main menu has a pane (ui_theme.h): beside the
   main menu's Photos row, and with UI_MENU_PANE beside Photos' own menu too.
   It shows the photos' slideshow (menu_slideshow.h), or the theme's icon and
   the count below. */
#if defined(UI_MENU_PANE) || defined(UI_MAIN_MENU_PANE)
#define HAVE_PHOTOS_PANEL
#endif

/* Returns how many photos Finder has synced, from the database's header. */
int photos_count(void);

/* The same, remembered for what the theme shows: read at Updating Library
   (root_menu.c) while the disk spins, not as the theme first shows it, and
   again once the database changes. */
int photos_panel_count(void);

/* Whether the list of the photos' screens below (HAVE_PHOTOS_SLIDES) is of
   another database than there is now. */
bool photos_panel_stale(void);

/* At Updating Library: makes the list again if it is stale. */
void photos_panel_update(void);

/* At the library check, while the disk spins, once a boot: deletes the files
   earlier builds' collages left, without Updating Library's screen.
   health.log says if all went, or how many are left for the next boot. */
void photos_panel_old_files_remove(void);

/* The slideshow of the main menu's Photos pane (menu_slideshow.h,
   HAVE_PHOTOS_SLIDES) shows each photo's full-screen frame as Finder stores
   it, black bars and all: format 1024, 320x240, or 1013, 220x176, whose rows
   are the screen's columns or rows, little- or big-endian. Updating Library
   lists them in PHOTOS_SLIDES_FILE (photos_panel.c), leaving out a photo whose
   frame its file doesn't hold whole, as after a sync that wrote the database
   but not all the frames; the list is made again when the database's stamp
   or the frames' files' stamp changes. */
#define PHOTOS_SLIDES_FILE ROCKBOX_DIR "/photos_slides.idx"
#if (LCD_WIDTH == 320) && (LCD_HEIGHT == 240)
#define PHOTOS_SLIDE_FORMAT 1024
#else
#define PHOTOS_SLIDE_FORMAT 1013
#define PHOTOS_SLIDE_TURNED
/* Stored rows read at a time into the stage below, each a column of the
   screen when the frames are turned. */
#define PHOTOS_SLIDE_STAGE_ROWS 16
#define PHOTOS_SLIDE_STAGE_BYTES (PHOTOS_SLIDE_STAGE_ROWS * LCD_HEIGHT \
                                  * (int)sizeof(fb_data))
#endif
#define PHOTOS_SLIDE_W LCD_WIDTH
#define PHOTOS_SLIDE_H LCD_HEIGHT

/* The list's identity, new at each check and making of Updating Library's:
   the order through it begins again, and a list found without a photo to
   show is asked again. */
unsigned photos_slides_id(void);

/* The list's making, new only as Updating Library makes it anew: the photos
   read from the one before, which may be gone, aren't shown again
   (menu_slideshow.c). */
unsigned photos_slides_made(void);

enum photos_slide_result {
    PHOTOS_SLIDE_READ,      /* the frame in pixels, upright, the screen's rows */
    PHOTOS_SLIDE_NONE,      /* no list, none in it, or of another database */
    PHOTOS_SLIDE_FAILED,    /* the frame not read, or not whole in its file */
    PHOTOS_SLIDE_GIVEN_UP,  /* go_on() said no */
};
/* On the album cover reader's thread: reads the photo pick() takes of the
   list's count (0 to count - 1) into pixels, PHOTOS_SLIDE_W by PHOTOS_SLIDE_H,
   a turned one through stage, PHOTOS_SLIDE_STAGE_BYTES. go_on() is asked
   between the parts and lets the other threads run. Only the list's file and
   the frame's are read, and nothing of them is kept. */
int photos_slide_read(uint32_t (*pick)(uint32_t count, unsigned id),
                      fb_data *pixels, fb_data *stage, bool (*go_on)(void));

/* Where a photo's frame of PHOTOS_SLIDE_FORMAT is, in
   Thumbs/F<format>_<file>.ithmb: the list's entries (photos_panel.c), and
   those of an album Photos' own menu lists (photos_panel_slides()). */
struct photos_slide {
    uint32_t offset;
    uint32_t file;
};
/* Where the frames are the screen's rows: reads the one at slide into pixels
   as photos_slide_read() reads the one it picks, *slide copied before anything
   is read. */
#ifndef PHOTOS_SLIDE_TURNED
int photos_slide_read_at(const struct photos_slide *slide, fb_data *pixels,
                         bool (*go_on)(void));
#endif

/* Called by the Photos plugin on the UI thread as each row of its menu is
   selected. Key 0 (Photo Library, Slideshow Settings) shows the library's
   photos; key > 0, new for each album, shows list's count frames, read from
   the plugin's memory until the next call, captioned with photos (with no
   frames, the icon and that count). The theme is drawn again unshown only if
   that changes (%?LP, or the caption with the icon), to go on the screen with
   the list drawn next. Key < 0, at the plugin's end and after it
   (plugin_load()), restores the library's caption; the plugin's memory isn't
   read after it returns. */
void photos_panel_slides(int key, const struct photos_slide *list, int count,
                         int photos);
/* Returns the count for the theme's caption: the album's, or the library's. */
int photos_panel_shown_count(void);

#endif /* _PHOTOS_PANEL_H_ */
