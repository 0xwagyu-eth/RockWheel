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

/* Whether a drive's IDENTIFY words say it is flash, for ata_identify_isssd()
   (ata.h). This header and firmware/drivers/ata_flash.c use none of the
   firmware's, so that tests/ata builds them on a computer; the function is
   out of line, as ata.h's callers are many. The swapped rotation rate, the
   CF signature, word 83's validity and the model rules follow RepriseOS's
   storage.c, taken as facts.

   What the words say:
   - 217, the nominal rotation rate: 0x0001 is solid state, 0x0401-0xfffe a
     speed. A recent word, which the FC1307A CF->SD adapters, for one, leave
     at 0; some CF adapters give 0x0001 byte-swapped, 0x0100, a value the
     standard reserves.
   - 168, the form factor: 0x06 and over are flash only (mSATA, M.2...).
   - 169 bit 0: TRIM.
   - 163, CF advanced timing modes: microdrives give 0, all else (iFlash
     too) more, often without the CFA bit below.
   - 83 bit 2, the CFA feature set, meant only with bits 15:14 = 01.
     Microdrives have it too, and are disks: they set 160 bit 15, CF+ power
     level 1, which flash CF doesn't, though newer cards and the CF->SD
     adapters may.
   - 0 = 0x848a or 0x844a, the CompactFlash signature: microdrives give it
     too, so it is taken with 160 as 83's bit is.
   - the model: an iFlash says so. Apple fitted these iPods with Toshiba
     (MK...) and Samsung (HS...) disks; Hitachi (HTC..., HTS...) made 1.8"
     ones too. Any other model, on an iPod that can't tell flash by how soon
     it reads after power-on (unknown_model_is_flash), is an adapter, unless
     it gives a speed or is a microdrive by 160. */

/* 1 if the drive's words say it is flash (firmware/drivers/ata_flash.c) */
int ata_identify_says_flash(const unsigned short *id,
                            int unknown_model_is_flash);

#endif /* __ATA_FLASH_H__ */
