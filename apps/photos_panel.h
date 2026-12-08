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

/* The collages below, only where the main menu has its pane (ui_theme.h;
   Classic (5G)'s has none). The albums' ones only on the Video, where Photos'
   own menu has the pane too; the iPod photo's is of the screen's whole width */
#if defined(UI_MENU_PANE) || defined(UI_MAIN_MENU_PANE)
#define HAVE_PHOTOS_PANEL
#endif
#ifdef UI_MENU_PANE
#define HAVE_PHOTOS_ALBUM_PANELS
#endif

/* What shows beside Photos' own menu, and beside the main menu's Photos row where the
   theme has no slideshow (menu_slideshow.h): a collage of the photos, which the Photos
   plugin makes when it's given this as its parameter. The theme names the file, and
   has an icon for when it isn't there. */
#define PHOTOS_PANEL_FILE ROCKBOX_DIR "/photos_panel.bmp"
#define PHOTOS_PANEL_MAKE "--panel"
#ifdef UI_MAIN_MENU_PANE
/* the iPod photo's pane of 110 px: four rows of three, its count under them */
#define PHOTOS_PANEL_W 110
#define PHOTOS_PANEL_H 132
#else
#define PHOTOS_PANEL_W 160
#define PHOTOS_PANEL_H 176
#endif

/* The albums' collages, which Photos' own menu shows beside an album's row: all in one
   file, made with the collage above, or alone, given this, when the photos are the same
   and the albums may not be. A header of PHOTOS_PANELS_HEADER bytes, zeros after its
   words: PHOTOS_PANELS_MAGIC, a hash of the albums as the plugin read them (their names,
   their photos in order and where their thumbnails are), their number. Then a collage
   for each, in the plugin's order, the Photo Library's first: PHOTOS_PANEL_W by
   PHOTOS_PANEL_H pixels as the screen holds them. The plugin shows them only while the
   hash is that of the database it has just read. */
#define PHOTOS_PANELS_FILE   ROCKBOX_DIR "/photos_panels.dat"
#define PHOTOS_PANELS_MAKE   "--albums"
#define PHOTOS_PANELS_MAGIC  0x33505752 /* "RWP3" */
#define PHOTOS_PANELS_HEADER 512

/* How many photos Finder has synced, from the header of the database */
int photos_count(void);

/* The same, remembered, for what the theme shows: read at Updating Library
   (root_menu.c), while the disk spins, and not as the theme first shows it */
int photos_panel_count(void);

/* Whether the database has changed since the collage was made, or since the
   list of the photos' screens below was (HAVE_PHOTOS_SLIDES) */
bool photos_panel_stale(void);

/* Makes them anew, or removes them if there are no photos. True if the main menu's was
   made or removed: the skins have to be loaded again to show that. making, if given,
   is called before the collages are made of other photos than they were: for the
   screen to say so. A database written again with the same photos, as by every
   sync, calls nothing: the main menu's collage stays, and the albums' are made
   again, unsaid, only if the albums are others. The list of the photos' screens
   is made again alone if it alone is stale. */
bool photos_panel_update(void (*making)(void));

/* The main menu's Photos pane, where the theme has the slideshow
   (menu_slideshow.h, HAVE_PHOTOS_SLIDES): each photo's full-screen frame as
   Finder stores it, black bars and all, the iPod Video's and the classic's
   320x240 (1024), the iPod photo's 220x176 (1013), whose rows are its
   columns or the screen's, little- or big-endian. Listed at Updating Library
   in PHOTOS_SLIDES_FILE, in the order of the database's list of images, by
   the stamp of the database it was made of; on the iPod photo with the way
   its frames lie, told then by the first photos as plugins/photos.c tells it
   (photos_panel.c), else the description's, a quarter anticlockwise. */
#define PHOTOS_SLIDES_FILE ROCKBOX_DIR "/photos_slides.idx"
#if (LCD_WIDTH == 320) && (LCD_HEIGHT == 240)
#define PHOTOS_SLIDE_FORMAT 1024
#else
#define PHOTOS_SLIDE_FORMAT 1013
#define PHOTOS_SLIDE_TURNED
/* stored rows read at a time into the stage below, each a column of the
   screen when the frames are turned */
#define PHOTOS_SLIDE_STAGE_ROWS 16
#define PHOTOS_SLIDE_STAGE_BYTES (PHOTOS_SLIDE_STAGE_ROWS * LCD_HEIGHT \
                                  * (int)sizeof(fb_data))
#endif
#define PHOTOS_SLIDE_W LCD_WIDTH
#define PHOTOS_SLIDE_H LCD_HEIGHT

/* the list's identity, other each time Updating Library finds it current or
   makes it: the order through it begins again and a list found without a
   photo to show is asked again */
unsigned photos_slides_id(void);

enum photos_slide_result {
    PHOTOS_SLIDE_READ,      /* the frame in pixels, upright, the screen's rows */
    PHOTOS_SLIDE_NONE,      /* no list, none in it, or of another database */
    PHOTOS_SLIDE_FAILED,    /* the frame not read, or not whole in its file */
    PHOTOS_SLIDE_GIVEN_UP,  /* go_on() said no */
};
/* On the album cover reader's thread: the photo pick() takes of the list's
   count (0 to count - 1) into pixels, PHOTOS_SLIDE_W by PHOTOS_SLIDE_H; the
   iPod photo's through stage, PHOTOS_SLIDE_STAGE_BYTES. go_on() is asked
   between the parts it's read in, and lets the other threads run. Read from
   the list's file and the frame's alone, nothing of them kept. */
int photos_slide_read(uint32_t (*pick)(uint32_t count, unsigned id),
                      fb_data *pixels, fb_data *stage, bool (*go_on)(void));

/* For Photos' menu: the collage in the theme takes these pixels, PHOTOS_PANEL_W by
   PHOTOS_PANEL_H, and its caption this count of photos; the theme is drawn again, not
   yet put on the screen. No pixels with a count of 0, an empty album, for which the
   theme shows what it does without photos. With a count under 0 the caption is the
   library's again, as the plugin leaves it, the pixels the library's collage. False if
   the theme has no such picture. */
bool photos_panel_show(const fb_data *pixels, int count);
/* the count for the theme: that one, or the library's */
int photos_panel_shown_count(void);
/* nothing shown by the plugin any more */
void photos_panel_show_end(void);
/* Whether a collage may be read now: from flash, or from a disk that spins and goes on
   for a while. One asleep isn't woken for it. */
bool photos_panel_disk_free(void);

#endif /* _PHOTOS_PANEL_H_ */
