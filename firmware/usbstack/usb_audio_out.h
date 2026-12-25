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
#ifndef USB_AUDIO_OUT_H
#define USB_AUDIO_OUT_H

#include "usb_class_driver.h"

/* Settings > Connections > USB Audio Out: the iPod as an ordinary USB audio
 * input of two channels, as a line-in adapter is, for a speaker or computer
 * that takes one and knows nothing of iPods. It is all the host is shown, in
 * configuration 1: no disk, no iAP. The music goes to the host while it has
 * the stream open, at the rate it sets (iap/audio.h), else to the headphones.
 *
 * At full speed (usb_drv_full_speed_only()): the packets, one a millisecond,
 * would go out at high speed only to a host that asks in an even microframe
 * (usb-designware.c), and need a small part of full speed. */
extern struct usb_class_driver usb_cdrv_audio_out;

/* Its IDs, not the iPod's, for which computers look for a disk: Linux's audio
 * gadget's, a device of the same kind */
#define USB_AUDIO_OUT_VENDOR_ID  0x1d6b
#define USB_AUDIO_OUT_PRODUCT_ID 0x0101
#define USB_AUDIO_OUT_BCD_DEVICE 0x0100

#endif
