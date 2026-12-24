/***************************************************************************
*             __________               __   ___.
*   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
*   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
*   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
*   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
*                     \/            \/     \/    \/            \/
*
* Copyright (C) 2014 Michael Sparmann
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
#include <inttypes.h>

#include "config.h"
#include "usb.h"
#include "usb_drv.h"
#ifdef HAVE_USBSTACK
#include "usb_core.h"
#endif

#include "s5l87xx.h"
#include "clocking-s5l8702.h"
#include "usb-designware.h"
#ifdef USB_DW_PHY_STEPS
#include "bounded_wait.h"
#endif
#if defined(IPOD_6G) && !defined(BOOTLOADER)
#include "pmu-target.h"
#define USB_SUPPLY_RAISED
#endif
#ifdef USB_LOOKS_FOR_ADAPTER
#include "adc.h"
#endif


const struct usb_dw_config usb_dw_config =
{
    .phytype = DWC_PHYTYPE_UTMI_16,

    /* Available FIFO memory: 0x820 words */
    .rx_fifosz   = 0x360,
    .nptx_fifosz = 0x40,   /* 1 dedicated FIFO for IN0 */
    .ptx_fifosz  = 0x180,  /* 3 dedicated FIFOs for IN1,IN3,IN5 */

#ifdef USB_DW_ARCH_SLAVE
    .disable_double_buffering = false,
#else
    .ahb_burst_len = HBSTLEN_INCR8,
#ifdef IPOD_6G
    .ahb_threshold = 0,    /* whole packets, as in Apple's firmware */
#else
    .ahb_threshold = 8,
#endif
#endif
};

#ifdef USB_DW_PHY_STEPS
/* The registers' values, their order and the waits are those of Apple's
   firmware for the iPod classic (2.0.5), as is OPHYUNK1 left alone. */
void usb_dw_target_phy_step(enum usb_dw_phy_step step)
{
    static const uint16_t values[] =
    {
        [USB_DW_PHY_OFF_BUS] = 0x400,
        [USB_DW_PHY_RESET]   = 0x600,
        [USB_DW_PHY_ON_BUS]  = 0,
    };
    if (step == USB_DW_PHY_ON_BUS)
        OPHYUNK4 &= ~4;
    OPHYUNK3 = values[step];
}

void usb_dw_target_enable_clocks()
{
    clockgate_enable(CLOCKGATE_USBPHY, true);
    clockgate_enable(CLOCKGATE_USBOTG, true);
    udelay(5000);
    DWC_PCGCCTL = 0;
    udelay(800);

    OPHYPWR = 0;  /* PHY: Power up */
    OPHYCLK = USB_DW_CLOCK;
    udelay(10);
    usb_dw_target_phy_step(USB_DW_PHY_OFF_BUS);
    DWC_DCTL = SDIS;
    ORSTCON = 7;  /* PHY: Assert Software Reset */
    udelay(10);
    OPHYUNK5 = (OPHYUNK5 & ~0x7ff) | 0x347;
    OPHYUNK2 |= 0xfff;
    OPHYUNK6 |= 1;
    udelay(10);
    ORSTCON = 0;  /* PHY: Deassert Software Reset */
    udelay(815);

    /* the core in device mode, by the ID pin */
    BOUNDED_WAIT(!(DWC_GINTSTS & CMOD), 25000);
}

void usb_dw_target_disable_clocks()
{
    DWC_PCGCCTL = 0;
    udelay(800);
    OPHYPWR = 0x1f;  /* PHY: Power down */
    udelay(10);
    ORSTCON = 1;  /* PHY: Assert Software Reset */
    udelay(10);
    DWC_PCGCCTL = 1;
    udelay(10);

    clockgate_enable(CLOCKGATE_USBOTG, false);
    clockgate_enable(CLOCKGATE_USBPHY, false);
}
#else
void usb_dw_target_enable_clocks()
{
    clockgate_enable(CLOCKGATE_USBOTG, true);
    clockgate_enable(CLOCKGATE_USBPHY, true);

    OPHYPWR = 0;  /* PHY: Power up */
    udelay(10);
    OPHYUNK1 = 1;
    OPHYUNK2 = 0xe3f;
    ORSTCON = 1;  /* PHY: Assert Software Reset */
    udelay(10);
    ORSTCON = 0;  /* PHY: Deassert Software Reset */
    udelay(10);
    OPHYUNK3 = 0x600;
    OPHYCLK = USB_DW_CLOCK;
    udelay(400);
}

void usb_dw_target_disable_clocks()
{
#if (CONFIG_CPU == S5L8702)
    OPHYPWR = 0xf;  /* PHY: Power down */
    udelay(10);
    ORSTCON = 7;  /* PHY: Assert Software Reset */
    udelay(10);
#elif (CONFIG_CPU == S5L8720)
    OPHYPWR = 0x1f;  /* PHY: Power down */
    ORSTCON = 1;  /* PHY: Assert Software Reset */
    udelay(1000);
#endif

    clockgate_enable(CLOCKGATE_USBOTG, false);
    clockgate_enable(CLOCKGATE_USBPHY, false);
}
#endif

void usb_dw_target_enable_irq()
{
    VICINTENABLE(IRQ_USB_FUNC >> 5) = 1 << (IRQ_USB_FUNC & 0x1f);
}

void usb_dw_target_disable_irq()
{
    VICINTENCLEAR(IRQ_USB_FUNC >> 5) = 1 << (IRQ_USB_FUNC & 0x1f);
}

void usb_dw_target_clear_irq()
{
}

/* RB API */
static int usb_status = USB_EXTRACTED;

#ifdef USB_SUPPLY_RAISED
/* 3.3 V while the controller and its PHY run, else 3.0 V as pmu_preinit()
   sets it: Apple's firmware for the iPod classic does so (2.0.5). By I2C, so
   not in an interrupt. */
static void usb_supply(bool on)
{
    const unsigned char volts = on ? 0x18 : 0x15;

    /* down once more if it failed: nothing else lowers it before the next
       connection's end or a restart */
    if (pmu_ldo_set_voltage(LDO_USB - 1, volts) != 0 && !on)
        pmu_ldo_set_voltage(LDO_USB - 1, volts);
}
#endif

/* on the USB thread, or at boot before there is one */
void usb_enable(bool on)
{
#ifdef HAVE_USBSTACK
#ifdef USB_SUPPLY_RAISED
    if (on)
    {
        usb_supply(true);
        sleep(HZ/100); /* Apple's has 5 ms before the PHY's start */
    }
#endif
    if (on) usb_core_init();
    else usb_core_exit();
#ifdef USB_SUPPLY_RAISED
    if (!on)
        usb_supply(false);
#endif
#else
    (void)on;
#endif
}

int usb_detect(void)
{
    return usb_status;
}

#ifdef USB_LOOKS_FOR_ADAPTER
#define LINE_HIGH 1346 /* mV, the PP502x's 72 counts */

static void read_lines(struct usb_lines *l)
{
    clockgate_enable(CLOCKGATE_USBPHY, true);
    clockgate_enable(CLOCKGATE_USBOTG, true);
    sleep(1); /* 5 ms, by Apple's */
    l->state = usb_drv_lines();
    clockgate_enable(CLOCKGATE_USBOTG, false);
    clockgate_enable(CLOCKGATE_USBPHY, false);
    if (l->state != 3)
        return;
    l->first = adc_read_usbdata_voltage(true);
    l->second = adc_read_usbdata_voltage(false);
}

#ifdef USB_LOGS_PLUGS
static struct usb_lines last_lines = { -1, -1, -1 };

const struct usb_lines *usb_last_lines(void)
{
    return &last_lines;
}
#endif

/* An adapter of Apple's holds both lines high; a computer, awake or not, pulls
   both low. As Apple's firmware for the iPod classic looks (2.0.5's 0x80c8eac),
   the controller and its PHY left as their stop has them. It takes the lines'
   state alone for an adapter; here both levels have to be over the lower limit
   of its older iPods too, for a state read wrong not to keep a computer from
   the disk. */
bool usb_sees_adapter(void)
{
    struct usb_lines l = { -1, -1, -1 };
    if (usb_detect() == USB_INSERTED)
        read_lines(&l);
#ifdef USB_LOGS_PLUGS
    last_lines = l;
#endif
    return l.state == 3 && l.first > LINE_HIGH && l.second > LINE_HIGH;
}
#endif /* USB_LOOKS_FOR_ADAPTER */

void usb_insert_int(void)
{
    usb_status = USB_INSERTED;
#ifdef USB_LOGS_PLUGS
    usb_dip_note(true);
#endif
#ifdef USB_STATUS_BY_EVENT
    usb_status_event(USB_INSERTED);
#endif
}

void usb_remove_int(void)
{
    usb_status = USB_EXTRACTED;
#ifdef USB_LOGS_PLUGS
    usb_dip_note(false);
#endif
#ifdef USB_STATUS_BY_EVENT
    usb_status_event(USB_EXTRACTED);
#endif
}

void usb_init_device(void)
{
    /* Power up the core clocks to allow writing
       to some registers needed to power it down */
    usb_dw_target_disable_irq();
    usb_dw_target_enable_clocks();

    usb_drv_exit();
}
