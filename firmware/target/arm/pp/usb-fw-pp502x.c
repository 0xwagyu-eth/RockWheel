/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Linus Nielsen Feltzing
 *
 * iPod driver based on code from the ipodlinux project - http://ipodlinux.org
 * Adapted for Rockbox in January 2006
 * Original file: podzilla/usb.c
 * Copyright (C) 2005 Adam Johnston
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
#include "system.h"
#include "kernel.h"
#include "usb.h"
#include "button.h"
#include "ata.h"
#include "string.h"
#include "usb_core.h"
#include "usb_drv.h"
#include "restart_mark.h"
#include "bounded_wait.h"
#ifdef USB_RAISES_DCDC1
#include "pcf5060x.h"
#include "pcf50605.h"
#endif
#ifdef USB_LOOKS_FOR_ADAPTER
#include "adc.h"
#include "hwcompat.h"
#endif

#if defined(IPOD_4G) || defined(IPOD_COLOR) \
 || defined(IPOD_MINI) || defined(IPOD_MINI2G)
    /* GPIO D bit 3 is usb detect */
#define USB_GPIO        GPIOD
#define USB_GPIO_MASK   0x08
#define USB_GPIO_VAL    0x08

#elif defined(IPOD_NANO) || defined(IPOD_VIDEO)
    /* GPIO L bit 4 is usb detect */
#define USB_GPIO        GPIOL
#define USB_GPIO_MASK   0x10
#define USB_GPIO_VAL    0x10

#elif defined(SANSA_C200)
    /* GPIO H bit 1 is usb/charger detect */
#define USB_GPIO        GPIOH
#define USB_GPIO_MASK   0x02
#define USB_GPIO_VAL    0x02

#elif defined(SANSA_E200)
    /* GPIO B bit 4 is usb/charger detect */
#define USB_GPIO        GPIOB
#define USB_GPIO_MASK   0x10
#define USB_GPIO_VAL    0x10

#elif defined(IRIVER_H10) || defined(IRIVER_H10_5GB) || defined(MROBE_100)
    /* GPIO L bit 2 is usb detect */
#define USB_GPIO        GPIOL
#define USB_GPIO_MASK   0x04
#define USB_GPIO_VAL    0x04

#elif defined(PHILIPS_SA9200)
    /* GPIO B bit 6 (high) is usb bus power detect */
#define USB_GPIO        GPIOB
#define USB_GPIO_MASK   0x40
#define USB_GPIO_VAL    0x40

#elif defined(PHILIPS_HDD1630) || defined(PHILIPS_HDD6330)
    /* GPIO E bit 2 is usb detect */
#define USB_GPIO        GPIOE
#define USB_GPIO_MASK   0x04
#define USB_GPIO_VAL    0x04

#elif defined(SAMSUNG_YH820) || defined(SAMSUNG_YH920) || defined(SAMSUNG_YH925)
    /* GPIO D bit 4 is usb detect */
#define USB_GPIO        GPIOD
#define USB_GPIO_MASK   0x10
#define USB_GPIO_VAL    0x10

#elif defined(PBELL_VIBE500)
    /* GPIO L bit 3 is usb detect */
#define USB_GPIO        GPIOL
#define USB_GPIO_MASK   0x04
#define USB_GPIO_VAL    0x04

#else
#error No USB GPIO config specified
#endif

#define USB_GPIO_ENABLE      GPIO_ENABLE(USB_GPIO)
#define USB_GPIO_OUTPUT_EN   GPIO_OUTPUT_EN(USB_GPIO)
#define USB_GPIO_INPUT_VAL   GPIO_INPUT_VAL(USB_GPIO)
#define USB_GPIO_INT_EN      GPIO_INT_EN(USB_GPIO)
#define USB_GPIO_INT_LEV     GPIO_INT_LEV(USB_GPIO)
#define USB_GPIO_INT_CLR     GPIO_INT_CLR(USB_GPIO)
#define USB_GPIO_HI_INT_MASK GPIO_HI_INT_MASK(USB_GPIO)

/* PP_VER1 is "22C " on a PP5022 and starts with "21" on the 5G's PP5021 and
   "20" on a PP5020, whose PHYs Apple's firmware pulses on the 4G alone */
static inline bool is_pp5022(void)
{
    return ((PP_VER1 >> 16) & 0xff) == '2';
}

#ifdef USB_RAISES_DCDC1
/* The PMU's DCDC1, by Apple's firmware on any chip but a PP5022: 2.1 V while
   USB's clocks are on, 1.8 V without. The volts are the PCF50606's data
   sheet's, table 21: the codes above 24 are 0.3 V apart. Only from one of the
   two: another value would be a board Apple's rule isn't for. Its register
   lasts through a restart. */
#define DCDC1_1V8       0xf9 /* ON */
#define DCDC1_2V1       0xfa
#define DCDC4_AS_APPLES 0x30 /* DCDC1's current limit, 1.25 A */

static void usb_supply(bool on)
{
    if (is_pp5022())
        return;
    const int now = pcf50605_read(PCF5060X_DCDC1);
    if (now != DCDC1_1V8 && now != DCDC1_2V1)
        return;
    pcf50605_write(PCF5060X_DCDC1, on ? DCDC1_2V1 : DCDC1_1V8);
    pcf50605_write(PCF5060X_DCDC4, DCDC4_AS_APPLES);
}
#endif

static void usb_reset_controller(void)
{
#ifndef USB_KEEP_7000002C
    /* enable usb module */
    outl(inl(0x7000002C) | 0x3000000, 0x7000002C);
#endif

    DEV_EN |= DEV_USB0;
    DEV_EN |= DEV_USB1;

    /* reset both USBs */
    DEV_RS |= DEV_USB0;
    DEV_RS &=~DEV_USB0;
    DEV_RS |= DEV_USB1;
    DEV_RS &=~DEV_USB1;

    DEV_INIT2 |= INIT_USB;

    /* the PHY's ready bit, as in usb_drv_reset(): given up after 500 ms, the
       block still reset and switched off below */
    if (!BOUNDED_WAIT(inl(0x70000028) & 0x80, 500000))
        usb_drv_wait_given_up("the PHY after a block reset");
    outl(inl(0x70000028) | 0x2, 0x70000028);
    udelay(100000);
#ifndef USB_KEEP_XMB_RAM_CFG
    XMB_RAM_CFG |= 0x47A;
#endif

    /* disable USB-devices until USB is detected via GPIO */
#ifndef BOOTLOADER
    /* Disabling USB0 in the bootloader makes the OF not load,
       Also something here breaks usb pin detect in bootloader.
       leave it all enabled untill rockbox main loads */
    DEV_EN &= ~DEV_USB0;
    DEV_EN &= ~DEV_USB1;
    DEV_INIT2 &= ~INIT_USB;
#endif
}

#ifdef USB_APPLE_POWER_ORDER
/* the USB driver's waits given up before this connection */
static unsigned int waits_given_up;

static bool pulses_phy(void)
{
#ifdef USB_PHY_TRIM_ALWAYS
    return true;
#else
    return is_pp5022();
#endif
}

static void phy_pulse(unsigned long bit)
{
    outl(inl(0x70000028) | bit, 0x70000028);
    outl(inl(0x70000028) & ~bit, 0x70000028);
}

/* DEV_USB0 as well: Apple's firmware runs with it on, and doesn't start
   without it (usb_reset_controller()). The other core changes DEV_INIT2 too,
   as it sets the clock (set_cpu_frequency()), and the tick DEV_EN. */
static void usb_clock_bits(bool on)
{
    const int level = disable_irq_save();
    cpu_boost_lock();
    if (on)
    {
        DEV_INIT2 |= INIT_USB;
        DEV_EN |= DEV_USB0 | DEV_USB1;
    }
    else
    {
        DEV_EN &= ~(DEV_USB0 | DEV_USB1);
        DEV_INIT2 &= ~INIT_USB;
    }
    cpu_boost_unlock();
    restore_irq(level);
}

/* false: the PHY didn't get ready, by the bound of usb_drv_reset()'s wait */
static bool usb_clocks_on(void)
{
    usb_clock_bits(true);
    if (pulses_phy())
        phy_pulse(0x800);
    return BOUNDED_WAIT(inl(0x70000028) & 0x80, 500000);
}

static void usb_clocks_off(void)
{
    if (pulses_phy())
    {
        phy_pulse(0x10000);
        udelay(10);
    }
    usb_clock_bits(false);
}

static void usb_power_up(void)
{
    waits_given_up = usb_drv_get_counters()->waits_given_up;
#ifdef USB_RAISES_DCDC1
    usb_supply(true);
#endif
    if (!usb_clocks_on())
        usb_drv_wait_given_up("the PHY at the start");
    outl(inl(0x70000028) | 0x2, 0x70000028);
    /* Apple's time for the PHY to settle, before usb_drv_reset() */
    sleep(HZ/10);
}

static void usb_power_down(bool reset)
{
    /* a controller that didn't do as told, or stopped amid a send, is reset
       whole */
    if (reset || usb_drv_get_counters()->waits_given_up != waits_given_up
        || usb_drv_stopped_sending())
    {
        DEV_RS |= DEV_USB0 | DEV_USB1;
        DEV_RS &= ~(DEV_USB0 | DEV_USB1);
    }
    /* off already but at the boot, which has no usb_drv_exit() */
    outl(inl(0x70000028) & ~0x2, 0x70000028);
    usb_clocks_off();
#ifdef USB_RAISES_DCDC1
    usb_supply(false);
#endif
}

#ifdef USB_LOOKS_FOR_ADAPTER
/* the data lines' switches to the PMU's ADC, in the order read */
#ifdef IPOD_VIDEO
#define LINE_FIRST  0x10 /* GPIOJ */
#define LINE_SECOND 0x08
#else
#define LINE_FIRST  0x800 /* GPO32 */
#define LINE_SECOND 0x400
#endif

/* on: one of them, or 0; outputs, as Apple's firmware has them from its
   start */
static void switch_line(unsigned long on)
{
    const unsigned long both = LINE_FIRST | LINE_SECOND;
#ifdef IPOD_VIDEO
    GPIO_WRITE_BITWISE(GPIOJ_OUTPUT_VAL, on, both);
    GPIO_SET_BITWISE(GPIOJ_OUTPUT_EN, both);
    GPIO_SET_BITWISE(GPIOJ_ENABLE, both);
#else
    const int level = disable_irq_save();
    GPO32_VAL = (GPO32_VAL & ~both) | on;
    outl(inl(0x7000008C) & ~both, 0x7000008C); /* its inputs */
    GPO32_ENABLE |= both;
    restore_irq(level);
#endif
}

/* The boards that have the switches, by Apple's firmware */
static bool lines_measured(void)
{
    const unsigned long board = IPOD_HW_REVISION >> 16;
#if defined(IPOD_VIDEO)
    return board == 11;
#elif defined(IPOD_COLOR)
    return board == 6;
#else
    return board == 5 && (IPOD_HW_REVISION & 0xffff) >= 19;
#endif
}

static void read_lines(struct usb_lines *l)
{
    if (usb_clocks_on())
    {
        if (inl(0x70000028) & 0x4)
            phy_pulse(0x800);
        sleep(1); /* 5 ms, by Apple's */
        l->state = usb_drv_lines();
    }
    usb_clocks_off();
    if (l->state != 3)
        return;
    switch_line(LINE_FIRST);
    l->first = adc_scan(ADC_USB_LINE) >> 2;
    switch_line(LINE_SECOND);
    l->second = adc_scan(ADC_USB_LINE) >> 2;
    switch_line(0);
}

#ifdef USB_LOGS_PLUGS
static struct usb_lines last_lines = { -1, -1, -1 };

const struct usb_lines *usb_last_lines(void)
{
    return &last_lines;
}
#endif

/* An adapter of Apple's holds both lines high, its current told by the levels;
   a computer, awake or not, pulls both low. As Apple's firmwares look, once a
   plug counts and before USB's supply is raised (1.3's 0x2655f4, 1.2.1's
   0x147270, 3.1.1's 0x10ed10). Only the levels of 500 mA and 1 A: what they
   take for an adapter by the lines' state alone, on the 4G's first boards and,
   in 1.3, at lower levels, may be loose lines. */
bool usb_sees_adapter(void)
{
    struct usb_lines l = { -1, -1, -1 };
    if (lines_measured() && usb_plugged())
        read_lines(&l);
#ifdef USB_LOGS_PLUGS
    last_lines = l;
#endif
    return l.state == 3 && l.first <= 108 && l.second > 72 && l.second <= 144;
}
#endif /* USB_LOOKS_FOR_ADAPTER */
#endif /* USB_APPLE_POWER_ORDER */

/* Enable raw status pin read only - not interrupt */
void usb_pin_init(void)
{
    GPIO_CLEAR_BITWISE(USB_GPIO_OUTPUT_EN, USB_GPIO_MASK);
    GPIO_SET_BITWISE(USB_GPIO_ENABLE, USB_GPIO_MASK);
#ifdef USB_FIREWIRE_HANDLING
    /* GPIO C bit 1 is firewire detect */
    GPIO_CLEAR_BITWISE(GPIOC_OUTPUT_EN, 0x02);
    GPIO_SET_BITWISE(GPIOC_ENABLE, 0x02);
#endif
}

void usb_init_device(void)
{
    usb_reset_controller();
#ifdef USB_RAISES_DCDC1
    usb_supply(false); /* a restart may have left it raised */
#endif

    /* Do one-time inits (no dependency on controller) */
    usb_drv_startup();

    usb_pin_init();

    /* These set INT_LEV to the inserted level so it will fire if already
     * inserted at the time they are enabled. */
#ifdef USB_STATUS_BY_EVENT
    GPIO_CLEAR_BITWISE(USB_GPIO_INT_EN, USB_GPIO_MASK);
    GPIO_WRITE_BITWISE(USB_GPIO_INT_LEV, USB_GPIO_VAL, USB_GPIO_MASK);
    USB_GPIO_INT_CLR = USB_GPIO_MASK;
    GPIO_SET_BITWISE(USB_GPIO_INT_EN, USB_GPIO_MASK);
    CPU_HI_INT_EN = USB_GPIO_HI_INT_MASK;

#ifdef USB_FIREWIRE_HANDLING
    /* GPIO C bit 1 is firewire detect */
    GPIO_CLEAR_BITWISE(GPIOC_INT_EN, 0x02);
    GPIO_WRITE_BITWISE(GPIOC_INT_LEV, 0x00, 0x02);
    GPIOC_INT_CLR = 0x02;
    GPIO_SET_BITWISE(GPIOC_INT_EN, 0x02);
    CPU_HI_INT_EN = GPIO0_MASK;
#endif
    CPU_INT_EN = HI_MASK;
#endif /* USB_STATUS_BY_EVENT */
}

/* after the core's exit; reset: the controller's block too, whatever its
   state */
static void controller_off(bool reset)
{
    restart_mark_usb_step(RESTART_STEP_CONTROLLER);
    /* Disable USB devices */
#ifdef USB_APPLE_POWER_ORDER
    usb_power_down(reset);
#else
    (void)reset; /* always */
    usb_reset_controller();
#endif
    restart_mark_usb_step(RESTART_STEP_OFF);
}

#ifdef USB_SILENT_RECONNECT
void usb_leave_bus(void)
{
    restart_mark_usb_step(RESTART_STEP_CORE_EXIT);
    usb_core_exit_keeping_disk();
    controller_off(true);
}
#endif

void usb_enable(bool on)
{
    if (on) {
        restart_mark_usb_step(RESTART_STEP_ON);
        /* if USB is detected, re-enable the USB-devices, otherwise make sure it's disabled */
#ifdef USB_APPLE_POWER_ORDER
        usb_power_up();
#else
        DEV_EN |= DEV_USB0;
        DEV_EN |= DEV_USB1;
        DEV_INIT2 |= INIT_USB;
#endif
        usb_core_init();
    }
    else {
        restart_mark_usb_step(RESTART_STEP_CORE_EXIT);
        usb_core_exit();
        controller_off(false);
    }
}

void usb_attach(void)
{
}

bool usb_plugged(void)
{
    return (USB_GPIO_INPUT_VAL & USB_GPIO_MASK) == USB_GPIO_VAL;
}

#ifdef USB_STATUS_BY_EVENT
/* Cannot always tell power pin from USB pin */
static int usb_status = USB_EXTRACTED;

#ifndef USB_PIN_STEADY
#define USB_PIN_STEADY (HZ/5)
#endif

static int usb_timeout_event(struct timeout *tmo)
{
    usb_status_event(tmo->data == USB_GPIO_VAL ? USB_INSERTED : USB_EXTRACTED);
    return 0;
}

void usb_insert_int(void)
{
    static struct timeout usb_oneshot;
    unsigned long val = USB_GPIO_INPUT_VAL & USB_GPIO_MASK;
    usb_status = (val == USB_GPIO_VAL) ? USB_INSERTED : USB_EXTRACTED;
    restart_mark_flag(val == USB_GPIO_VAL ? RESTART_F_EDGE_IN
                                          : RESTART_F_EDGE_OUT, true);
    GPIO_WRITE_BITWISE(USB_GPIO_INT_LEV, val ^ USB_GPIO_MASK, USB_GPIO_MASK);
    USB_GPIO_INT_CLR = USB_GPIO_MASK;
#ifdef USB_LOGS_PLUGS
    usb_dip_note(val == USB_GPIO_VAL);
#endif
    timeout_register(&usb_oneshot, usb_timeout_event, USB_PIN_STEADY, val);
}
#endif /* USB_STATUS_BY_EVENT */

void usb_drv_int_enable(bool enable)
{
    /* enable/disable USB IRQ in CPU */
    if(enable) {
        CPU_INT_EN = USB_MASK;
    }
    else {
        CPU_INT_DIS = USB_MASK;
    }
}

/* detect host or charger (INSERTED or EXTRACTED) */
int usb_detect(void)
{
#ifdef USB_STATUS_BY_EVENT
    return usb_status;
#else
    return usb_plugged() ? USB_INSERTED : USB_EXTRACTED;
#endif
}

#ifdef USB_FIREWIRE_HANDLING
#ifdef USB_STATUS_BY_EVENT
static bool firewire_status = false;
#endif

bool firewire_detect(void)
{
#ifdef USB_STATUS_BY_EVENT
    return firewire_status;
#else
    /* GPIO C bit 1 is firewire detect */
    /* no charger detection needed for firewire */
    return (GPIOC_INPUT_VAL & 0x02) == 0x00;
#endif
}

#ifdef USB_STATUS_BY_EVENT
static int firewire_timeout_event(struct timeout *tmo)
{
    if (tmo->data == 0x00)
        usb_firewire_connect_event();
    return 0;
}

void firewire_insert_int(void)
{
    static struct timeout firewire_oneshot;
    unsigned long val = GPIOC_INPUT_VAL & 0x02;
    firewire_status = val == 0x00;
    GPIO_WRITE_BITWISE(GPIOC_INT_LEV, val ^ 0x02, 0x02);
    GPIOC_INT_CLR = 0x02;
    timeout_register(&firewire_oneshot, firewire_timeout_event, HZ/5, val);
}
#endif /* USB_STATUS_BY_EVENT */
#endif /* USB_FIREWIRE_HANDLING */
