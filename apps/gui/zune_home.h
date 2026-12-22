/***************************************************************************
 * Zune's main menu: its words as large as a list's heading, the selected one
 * white with a line in the accent of what it leads to, and the cover of the
 * song playing fading in from the right.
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
#ifndef ZUNE_HOME_H
#define ZUNE_HOME_H

#include <stdbool.h>
#include "lcd.h"
#include "list.h"
#include "ui_theme.h"

#ifdef UI_THEME_HAS_ZUNE
/* the list is the main menu, in Zune */
bool zune_home_list(const struct gui_synclist *list);
/* a row's height for the list's reckoning of what fits: four words, the
   line under the selected one, and the top of a fifth's */
#define ZUNE_HOME_ROW 52
void zune_home_draw(struct gui_synclist *list);
/* the cover or the song isn't the one drawn last: draw the menu again */
bool zune_home_changed(void);
/* the cover of the song playing, as the menu has it, its size in *width and
   *height; NULL for none */
const fb_data *zune_home_cover(int *width, int *height);
/* the covers on the disk are others now: looked for anew */
void zune_home_forget(void);
#endif

#endif /* ZUNE_HOME_H */
