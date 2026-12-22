/***************************************************************************
 * Zune's Quickplay: a page beside the main menu with the covers of what is
 * pinned to it, what was played last and what was added last, each a Select
 * away from playing.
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
#ifndef ZUNE_QUICKPLAY_H
#define ZUNE_QUICKPLAY_H

#include <stdbool.h>
#include "gui/ui_theme.h"

#if defined(UI_THEME_HAS_ZUNE) && defined(HAVE_TAGCACHE)
#define HAVE_QUICKPLAY
/* the main menu has it: in Zune, with the library ready */
bool quickplay_shown(void);
/* the screen, as the root loop's: GO_TO_WPS as something plays,
   GO_TO_PREVIOUS back, GO_TO_ROOT for the main menu or USB */
int quickplay_screen(void);

/* What is pinned, kept in /.rockbox/quickplay.txt by the names of an album
   and its album artist, or a playlist's path, so that it lasts through an
   update of the library. An album by its number in the table of years
   (album_years.h), or a playlist by path with album -1 */
bool quickplay_pinned(int album, const char *path);
/* pinned if it isn't, else no longer, with a message that says so */
void quickplay_pin_toggle(int album, const char *path);
#endif

#endif /* ZUNE_QUICKPLAY_H */
