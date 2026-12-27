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
#ifndef _NIGHT_MODE_H_
#define _NIGHT_MODE_H_

#include <stdbool.h>
#include <stddef.h>

#include "gui/ui_theme.h"

/* The plain background of the dark theme */
#define THEME_DARK_BG_R UI_CLASSIC_DARK_GROUND_R
#define THEME_DARK_BG_G UI_CLASSIC_DARK_GROUND_G
#define THEME_DARK_BG_B UI_CLASSIC_DARK_GROUND_B

/* At boot, after the settings are read and before they're applied: sets the
   theme's files and what the mode changes for the time it is now. */
void night_mode_boot(void);

/* A file of settings is about to be read while running: its callbacks wait
   as at boot, and night_mode_boot() is called afterwards. */
void night_mode_settings_loading(void);

/* Called from the UI's action loop. Returns true if the screen has to be
   drawn again, as the mode has just changed by its schedule or a change held
   has been made, which happens only in a context that can draw again. */
bool night_mode_poll(int context);
/* Whether the theme isn't held and can change on the screen of that context,
   at its top level. */
bool night_mode_theme_can_change(int context);
/* Held while the Control Center shows over a screen that can't take a change
   of the theme (control_center.c): one made meanwhile, by Dark Theme, Night
   Mode or the schedule, waits for a screen that can (night_mode_poll()). */
void night_mode_hold_theme(bool hold);
/* Counts loads of the theme's files and changes of its colours
   (night_mode_colours_changed()), so that a change of either, as one in the
   Control Center, is seen. */
unsigned int night_mode_theme_serial(void);

void dark_theme_changed(bool dark);
void theme_colour_changed(int colour);
void tinted_background_changed(bool tinted);
void classic_colour_changed(int colour);
void dieter_colour_changed(int colour);
void zune_colour_changed(int colour);
void snazzy_colour_changed(int colour);
void ui_theme_changed(int theme);
/* Loads the theme's files anew with the music stopped, which goes on after;
   also for a change of the setting other than by its row, as by a config
   file. */
void ui_theme_switch(void);
void night_mode_changed(bool on);
void night_action_changed(bool on);
void night_brightness_changed(int value);
#ifdef HAVE_LCD_TINT
/* Night Shift's values, Settings > Display's (night_shift) and Night Mode's
   (night_night_shift): Off, or the strength in percent, 10 to 100 by 10. */
#define NIGHT_SHIFT_OFF  0
#define NIGHT_SHIFT_STEP 10
#define NIGHT_SHIFT_MAX  100
void night_shift_changed(int value);
void night_night_shift_changed(int value);
#endif
void night_schedule_changed(bool on);
const char *night_time_format(char *buffer, size_t buffer_size, int value,
                              const char *unit);

/* Called after a value of the mode has been chosen on its screen. */
void night_settings_chosen(void);

/* The mode's first row: Off, On, or Automatic, which goes by Night Hours,
   the schedule (night_schedule), with night_mode following it. The three are
   two settings, as config files kept them before the row had them. */
enum { NIGHT_CHOICE_OFF, NIGHT_CHOICE_ON, NIGHT_CHOICE_AUTOMATIC };
int night_mode_choice(void);
void night_mode_choose(int choice);
/* The value of the row's list of the three while it's open (display_menu.c),
   and a value's hint there (option_select.c), which only Automatic has. */
extern int night_choice;
const char *night_choice_hint(int choice);
#if CONFIG_RTC
/* Returns the hint under the mode's first row: the hours while it's
   Automatic, as Starts and Ends show them; NULL otherwise. */
const char *night_hours_hint(void);
#endif

/* Returns true, once, if Now Playing has to be set up again for the theme's
   change. */
bool night_mode_theme_changed(void);
/* The theme's colours alone, its tone, have changed: Now Playing sets itself
   up again at ACTION_REDRAW as after a change of theme. */
void night_mode_colours_changed(void);

#endif /* _NIGHT_MODE_H_ */
