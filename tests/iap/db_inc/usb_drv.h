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
#ifndef TESTS_IAP_DB_USB_DRV_H
#define TESTS_IAP_DB_USB_DRV_H

#include <stddef.h>

/* in place of firmware/export/usb_drv.h, for the calls the tests play:
   platform.c's one (test_iap_db) and audio.c's (test_iap_audio) */
int usb_drv_send_nonblocking(int endpoint, void *ptr, int length);

typedef void (*usb_drv_batch_get_more)(const void **ptr, size_t *len);
#define USB_BATCH_SLOTS 6
int usb_drv_batch_init(int ep, usb_drv_batch_get_more get_more);
int usb_drv_batch_deinit(void);
int usb_drv_batch_start(void);
int usb_drv_batch_stop(void);

#endif
