/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 Nick Andrade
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

/* An accessory's numbers against what they number. Each is the wire's 32
 * bits, whatever the accessory put there, compared unsigned: as an int, half
 * of them are below zero. Apart from platform.c so that the host tests build
 * them (tests/iap). */
#ifndef IAP_INDEX_H
#define IAP_INDEX_H

#include <stdbool.h>
#include <stdint.h>

/* the index is that of one of the queue's amount songs */
static inline bool iap_index_in_queue(uint32_t index, int amount) {
    return amount > 0 && index < (uint32_t)amount;
}

/* where a queue just made of inserted songs starts for the song asked: at
 * that song if the queue has it, else at its first */
static inline int iap_new_queue_start(uint32_t start, int inserted) {
    return iap_index_in_queue(start, inserted) ? (int)start : 0;
}

#endif
