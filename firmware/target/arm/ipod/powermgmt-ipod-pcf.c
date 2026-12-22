/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Heikki Hannikainen, Uwe Freese
 * Revisions copyright (C) 2005 by Gerald Van Baren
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
#include "adc.h"
#include "powermgmt.h"
#include "pcf5060x.h"
#include "pcf50605.h"
#include "audiohw.h"
#ifdef HAVE_ACCESSORY_SUPPLY_SLEEP
#include "cpu.h"
#include "system.h"
#include "i2c-pp.h"
#endif

unsigned short battery_level_disksafe =
#if   defined(IPOD_NANO)
    3330;
#elif defined(IPOD_VIDEO)
    3500;
#elif defined(IPOD_COLOR)
    3300;
#elif defined(IPOD_3G)
    3700;
#else
    /* FIXME: calibrate value for other iPods */
    3300;
#endif

unsigned short battery_level_shutoff =
#if   defined(IPOD_NANO)
    3230;
#elif defined(IPOD_VIDEO)
    3300;
#elif defined(IPOD_COLOR)
    3300;
#elif defined(IPOD_3G)
    3500;
#else
    /* FIXME: calibrate value for other iPods */
    3000;
#endif

/* voltages (millivolt) of 0%, 10%, ... 100% when charging disabled */
unsigned short percent_to_volt_discharge[11] =
{
#if   defined(IPOD_NANO)
    /* measured values */
    3230, 3620, 3700, 3730, 3750, 3780, 3830, 3890, 3950, 4030, 4160
#elif defined(IPOD_VIDEO)
    /* iPod Video 30GB Li-Ion 400mAh */
    3600, 3720, 3750, 3780, 3810, 3840, 3880, 3950, 4020, 4100, 4180
#elif defined(IPOD_COLOR)
    /* iPod Photo 30GB, see FS#9072 */
    3450, 3660, 3700, 3730, 3750, 3770, 3820, 3870, 3920, 4040, 4170
#elif defined(IPOD_3G)
    /* iPod 3G 40GB, first approach based upon measurements */
    3720, 3740, 3760, 3780, 3830, 3870, 3910, 3970, 4020, 4060, 4090
#else
    /* FIXME: calibrate value for other iPods */
    /* Table is "provisional" from IPOD_COLOR */
    3450, 3660, 3700, 3730, 3750, 3770, 3820, 3870, 3920, 4040, 4170
#endif
};

#if CONFIG_CHARGING
/* voltages (millivolt) of 0%, 10%, ... 100% when charging enabled */
unsigned short percent_to_volt_charge[11] =
{
#if   defined(IPOD_NANO)
    /* measured values */
    3230, 3620, 3700, 3730, 3750, 3780, 3830, 3890, 3950, 4030, 4160
#elif defined(IPOD_VIDEO)
    /* iPOD Video 30GB Li-Ion 400mAh */
    3600, 3720, 3750, 3780, 3810, 3840, 3880, 3950, 4020, 4100, 4180
#elif defined(IPOD_COLOR)
    /* iPod Photo 30GB, see FS#9072 */
    3450, 3660, 3700, 3730, 3750, 3770, 3820, 3870, 3920, 4040, 4170
#elif defined(IPOD_3G)
    /* iPod 3G 40GB, first approach based upon measurements */
    3720, 3740, 3760, 3780, 3830, 3870, 3910, 3970, 4020, 4060, 4090
#else
    /* FIXME: calibrate value for other iPods */
    /* Table is "provisional" from IPOD_COLOR */
    3450, 3660, 3700, 3730, 3750, 3770, 3820, 3870, 3920, 4040, 4170
#endif
};
#endif /* CONFIG_CHARGING */

#define BATTERY_SCALE_FACTOR 6000
/* full-scale ADC readout (2^10) in millivolt */

/* Returns battery voltage from ADC [millivolts] */
int _battery_voltage(void)
{
    return (adc_read(ADC_UNREG_POWER) * BATTERY_SCALE_FACTOR) >> 10;
}

#ifdef HAVE_ACCESSORY_SUPPLY_SLEEP
/* D2REGC1, the dock connector's 3.3 V: the voltage's code in bits 0-4, the
   mode in bits 5-7 (7 on, 2 ECO, 0 off), as Apple's 5.5G 1.3 writes it */
#define SUPPLY_ON  0xf8
#define SUPPLY_ECO 0x58
#define SUPPLY_OFF 0x18
/* SER0's Rx and Tx on the dock (uart-pp.c): GPO32 bits, whose bits in
   0x7000008C make them inputs */
#define DOCK_SERIAL_PADS 0x0c
#define GPO32_INPUT_EN (*(volatile unsigned long *)(0x7000008C))

static struct
{
    bool enabled;                       /* the setting */
    enum accessory_supply_state state;
    int written;                        /* D2REGC1's value, -1 for none */
    bool pads_low;
} supply = { true, ACCESSORY_SUPPLY_AWAKE, -1, false };

/* Low, as Apple's 5.5G leaves them for its standby: an unpowered
   accessory's lines are then not fed from the iPod's. Else the UART's. */
static void dock_serial_pads(bool low)
{
    const int level = disable_irq_save();
    GPO32_INPUT_EN &= ~DOCK_SERIAL_PADS;
    if (low)
    {
        GPO32_VAL &= ~DOCK_SERIAL_PADS;
        GPO32_ENABLE |= DOCK_SERIAL_PADS;
    }
    else
        GPO32_ENABLE &= ~DOCK_SERIAL_PADS;
    restore_irq(level);
}

/* With the PMU's I2C bus locked, which its write locks again: the
   setting's, the power thread's, USB's and the power-off's threads change
   the state, and the last change's value stays in the register. */
static void supply_apply(void)
{
    const bool off = supply.state == ACCESSORY_SUPPLY_POWEROFF;
    const int value = (off || !supply.enabled) ? SUPPLY_OFF
                      : supply.state == ACCESSORY_SUPPLY_ASLEEP ? SUPPLY_ECO
                      : SUPPLY_ON;
    if (value != supply.written)
    {
        pcf50605_write(PCF5060X_D2REGC1, value);
        supply.written = value;
    }
    if (off != supply.pads_low)
    {
        dock_serial_pads(off);
        supply.pads_low = off;
    }
}

void accessory_supply_set(bool enable)
{
    i2c_lock();
    supply.enabled = enable;
    supply_apply();
    i2c_unlock();
}

void accessory_supply_set_state(enum accessory_supply_state state)
{
    i2c_lock();
    supply.state = state;
    supply_apply();
    i2c_unlock();
}

int accessory_supply_written(void)
{
    return supply.written;
}
#elif defined(HAVE_ACCESSORY_SUPPLY)
void accessory_supply_set(bool enable)
{
    /* Set accessory power supply to 3.3V, otherwise switch it off. */
    unsigned char value = enable ? 0xf8 : 0x18;
    
    /* Write to register. */
    pcf50605_write(PCF5060X_D2REGC1, value);
}
#endif

#ifdef HAVE_LINEOUT_POWEROFF
void lineout_set(bool enable)
{
    /* Call audio hardware driver implementation */
    audiohw_enable_lineout(enable);
}
#endif
