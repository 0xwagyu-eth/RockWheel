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
#ifndef _FREE_SPACE_H
#define _FREE_SPACE_H

#include <stdbool.h>
#include "config.h"

/* The disk's free space counted again by the iPod itself, from the FAT, after
   each USB session, once at the first boot of a firmware and at one that finds
   the disk changed without RockWheel: a computer may leave FSInfo's count,
   which the mount takes, off (free_space.c). */

#if (CONFIG_PLATFORM & PLATFORM_NATIVE)
/* As USB connects, before the computer has the disk: the next boot counts,
   unless a count after this session says it needn't. */
void free_space_usb_connected(void);
/* As the computer has let the disk go: a count is owed. */
void free_space_usb_ended(void);
/* The disk was found changed without RockWheel (disk_use.c): a count is owed,
   at each boot until it's made, unless one was made since. */
void free_space_disk_changed(void);
/* The count owed, if one is: from the main thread, into the plugins' buffer,
   so with no plugin running, and with the music stopped. go_on, if any, is
   asked before each of its steps, a part of the FAT each, and false stops it
   there, as music starting does: it goes on from there the next time, a USB
   session meanwhile adding the parts the computer wrote. True once none is
   owed. */
bool free_space_recount(bool (*go_on)(void));
#else
/* the simulator's file system is the computer's own */
static inline void free_space_usb_connected(void)
{
}
static inline void free_space_usb_ended(void)
{
}
static inline void free_space_disk_changed(void)
{
}
static inline bool free_space_recount(bool (*go_on)(void))
{
    (void)go_on;
    return true;
}
#endif

#endif
