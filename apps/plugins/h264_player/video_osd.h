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
#ifndef VIDEO_OSD_H
#define VIDEO_OSD_H

#include "plugin.h"

/* What the video player shows beside the picture, in the theme's look: the
   bar over the picture's foot, the menu and the screen while a video loads. */

#define VIDEO_OSD_ROWS  34      /* the bar's, at the screen's foot; even */

enum video_osd_choice
{
    VIDEO_OSD_RESUME = 0,
    VIDEO_OSD_RESTART,
    VIDEO_OSD_QUIT,
    VIDEO_OSD_USB,
};

/* For the video at path, whose name is shown: loads the theme's font. */
void video_osd_open(const char *path);
void video_osd_close(void);

/* The theme's screen with the video's name, till video_osd_blank() or
   video_osd_close(). Messages may be shown over it. */
void video_osd_loading(void);
/* A black screen, for the picture to come. */
void video_osd_blank(void);

/* The menu over the video. */
enum video_osd_choice video_osd_menu(void);

/* The bar has the volume from now on, or again the time. */
void video_osd_show_volume(bool on);
/* The bar's rows, of LCD_WIDTH pixels each. They are drawn again only when
   something in them changed. */
const fb_data *video_osd_bar(bool paused, uint32_t position_ms,
                             uint32_t duration_ms);

#endif /* VIDEO_OSD_H */
