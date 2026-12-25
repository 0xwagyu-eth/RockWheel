/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2025 by Sho Tanimoto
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
#pragma once
#include <stdbool.h>
#include <stdint.h>

bool iap_audio_init(void);
bool iap_audio_deinit(void);
bool iap_audio_enable(void);
bool iap_audio_disable(void);
bool iap_audio_set_sampr(uint32_t sampr);

/* The same stream for a host that isn't an accessory (usb_audio_out.c), from
 * the USB thread, never while iAP has it: init to deinit is a configuration's
 * time, open to close the stream's, when the music goes to it, not to the
 * headphones. The host chooses the rate, 48000, 44100 or 32000, and the music
 * is resampled to it; false for another. */
bool plain_audio_init(int ep, uint32_t sampr);
void plain_audio_deinit(void);
bool plain_audio_open(void);
bool plain_audio_close(void);
bool plain_audio_set_sampr(uint32_t sampr);
