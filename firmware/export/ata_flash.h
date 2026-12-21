/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Alan Korr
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
#ifndef __ATA_FLASH_H__
#define __ATA_FLASH_H__

/* Whether a drive's IDENTIFY words say it is flash (ata_identify_isssd(),
   ata.h) or a disk, and whether how soon it read after power-on makes it
   flash (ata.c). Free of the firmware's headers, so that tests/ata builds it
   on a computer. The swapped rotation rate, the CF signature, word 83's
   validity and the model rules follow RepriseOS's storage.c.

   The words:
   - 217, nominal rotation rate: 0x0001 solid state, 0x0401-0xfffe a speed.
     FC1307A CF->SD adapters leave it 0; some CF adapters give 0x0100
     (0x0001 byte-swapped), a reserved value.
   - 168, form factor: 0x06 and over are flash only (mSATA, M.2...).
   - 169 bit 0: TRIM.
   - 163, CF advanced timing modes: 0 on microdrives, more on all else
     (iFlash too), often without the CFA bit.
   - 83 bit 2, the CFA feature set, valid only with bits 15:14 = 01.
     Microdrives have it too, but set 160 bit 15 (CF+ power level 1), which
     flash CF doesn't, though newer cards and CF->SD adapters may.
   - 0 = 0x848a or 0x844a, the CF signature: microdrives give it too, so it
     is taken with 160 as 83's bit is.
   - the model: an iFlash says so. Apple fitted Toshiba (MK...) and Samsung
     (HS...) disks; Hitachi (HTC..., HTS...) made 1.8" ones too. Any other
     model, where flash can't be told by its power-on time
     (unknown_model_is_flash), is an adapter, unless it gives a speed or is
     a microdrive by 160. */

/* 1 if the drive's words say it is flash (firmware/drivers/ata_flash.c) */
int ata_identify_says_flash(const unsigned short *id,
                            int unknown_model_is_flash);

/* 1 if they say it is a disk: a speed in 217, a microdrive by 160, or a
   disk's model, MK, HS, HTC or HTS and a digit at the start of a word of it.
   A make alone isn't one: Toshiba and Samsung make flash too. Words that say
   flash come first (ata_disk_isssd()). */
int ata_identify_says_disk(const unsigned short *id);

/* How soon a drive read after its power came on, the fastest kept, in ms:
   flash under ATA_FLASH_POWER_ON_MS, unless its words say a disk. The
   power-on waits (ata_power_on()'s HZ/4, the Video's ide_power_enable() tick)
   time a drive that answers at once at 260 ms on the 4G and photo, 280 on the
   Video; a time under ATA_POWER_ON_LEAST_MS, a few ticks over these, is a
   drive whose power was still on, and isn't kept. */
#define ATA_FLASH_POWER_ON_MS 1000
#define ATA_POWER_ON_LEAST_MS 380

/* 1 if a drive of these words whose time is ms, 0 for none, is flash by it */
int ata_power_on_says_flash(const unsigned short *id, unsigned int ms);
/* the time to keep, given one of ms, a read's or drive.txt's at boot: ms if
   a power-on can give it and it is faster than fastest, the one kept before
   (0 for none), else fastest; at most 0xffff */
unsigned int ata_power_on_fastest(unsigned int fastest, int ms);

#endif /* __ATA_FLASH_H__ */
