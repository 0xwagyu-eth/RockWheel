/***************************************************************************
 * Glossy Slate's USB screen, after H0NG-MUSH1's GlossySlate:
 * its ground's bands, its dark bar, its disc and its places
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
#ifndef _SLATE_USB_H_
#define _SLATE_USB_H_

#include "config.h"
#include <stdbool.h>
#include "gui/ui_theme.h"

#ifdef UI_THEME_HAS_SLATE
/* the bar's and the bold line's font, the heading's and the last line's, for
   their letters to be read before the computer has the disk */
int slate_usb_bar_font(void);
int slate_usb_head_font(void);
int slate_usb_foot_font(void);
/* the whole screen, not put on the LCD; text and foot may be NULL */
void slate_usb_draw(const char *name, bool ejected, const char *head,
                    const char *text, const char *foot);
#endif

#endif /* _SLATE_USB_H_ */
