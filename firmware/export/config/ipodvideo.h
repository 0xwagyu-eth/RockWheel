/*
 * This config file is for the Apple iPod Video
 */

#define IPOD_ARCH 1

#define MODEL_NAME   "Apple iPod Video"

/* For Rolo and boot loader */
#define MODEL_NUMBER 5

/* define this if you use an ATA controller */
#define CONFIG_STORAGE STORAGE_ATA

/* define this if the ATA controller and method of USB access support LBA48 */
#define HAVE_LBA48

/* define this if you have recording possibility */
#define HAVE_RECORDING

/* Define bitmask of input sources - recordable bitmask can be defined
   explicitly if different */
#define INPUT_SRC_CAPS (SRC_CAP_LINEIN | SRC_CAP_FMRADIO)

/* define the bitmask of hardware sample rates */
#define HW_SAMPR_CAPS   (SAMPR_CAP_48 | SAMPR_CAP_44 | SAMPR_CAP_32 | \
                         SAMPR_CAP_24 | SAMPR_CAP_22 | SAMPR_CAP_16 | \
                         SAMPR_CAP_12 | SAMPR_CAP_11 | SAMPR_CAP_8)

/* define the bitmask of recording sample rates */
#define REC_SAMPR_CAPS  HW_SAMPR_CAPS




/* define this if you have a colour LCD */
#define HAVE_LCD_COLOR

/* define this if you want album art for this target */
#define HAVE_ALBUMART

/* define this to enable bitmap scaling */
#define HAVE_BMP_SCALING

/* define this to enable JPEG decoding */
#define HAVE_JPEG

/* define this if you have access to the quickscreen */
#define HAVE_QUICKSCREEN

/* define this if you would like tagcache to build on this target */
#define HAVE_TAGCACHE

/* LCD dimensions */
#define LCD_WIDTH  320
#define LCD_HEIGHT 240
/* sqrt(320^2 + 240^2) / 2.5 = 160.0 */
#define LCD_DPI 160
#define LCD_DEPTH  16   /* 65536 colours */
#define LCD_PIXELFORMAT RGB565 /* rgb565 */

#ifndef BOOTLOADER
/* Night Shift, Display's and Night Mode's: the pixels warmed on their way to
   the display (lcd_set_tint()) */
#define HAVE_LCD_TINT
#endif

/* LCD stays visible without backlight - simulator hint */
#define HAVE_TRANSFLECTIVE_LCD

#define CONFIG_KEYPAD IPOD_4G_PAD

/* Define this to have CPU boosted while scrolling in the UI */
#define HAVE_GUI_BOOST

/* Define this to enable morse code input */
#define HAVE_MORSE_INPUT




/* define this if you have a real-time clock */
#define CONFIG_RTC RTC_PCF50605

/* No HAVE_RTC_ALARM, though the PMU can wake the iPod: an alarm's wake can't
   be told from the clock on every iPod, and Hold at that time starts Apple's
   firmware. rtc_init() disarms an alarm an earlier version left in the PMU */

/* Define this if you can switch on/off the accessory power supply */
#define HAVE_ACCESSORY_SUPPLY
#if !defined(SIMULATOR) && !defined(BOOTLOADER)
/* The supply is ECO asleep and off at the power-off, as Apple's 1.3 has it
   (powermgmt-ipod-pcf.c) */
#define HAVE_ACCESSORY_SUPPLY_SLEEP
#endif

/* Define this, if you can switch on/off the lineout */
#define HAVE_LINEOUT_POWEROFF

/* Define this if you have a software controlled poweroff */
#define HAVE_SW_POWEROFF

#ifndef BOOTLOADER
/* Idle, a held Play and the Sleep Timer put the iPod to sleep, dark with all
   kept in memory, as Apple's firmware does; it powers off after the hours
   Turn Off After Sleep sets, or sooner on a low battery (powermgmt.c) */
#define HAVE_IDLE_SLEEP
#ifndef SIMULATOR
/* The WM8758's PLL, DAC, mixers and outputs can be off while no PCM plays
   (wm8758.c, dac_standby.h) */
#define HAVE_DAC_STANDBY
/* Asleep with all done, the PP5022 stops on its 32 kHz clock with SDRAM in
   self-refresh, as Apple's firmware sleeps, until a use, Hold, the
   headphones, USB, a charger or the PMU's alarm wakes it (sleep32.h,
   powermgmt.c) */
#define HAVE_SLEEP_32KHZ
/* each sleep in health.log: its battery at its start, each hour of it on
   battery and at its end, its time at 32 kHz and what woke it there, kept
   in memory until USB, a power-off or the next sleep writes it
   (powermgmt.c, health_log.c) */
#define HAVE_SLEEP_LOG
#endif
#endif

/* The number of bytes reserved for loadable codecs */
#define CODEC_SIZE 0x80000

/* The number of bytes reserved for loadable plugins: Cover Flow keeps its
   covers in them while music plays, and 512K held 7, fewer than it shows */
#define PLUGIN_BUFFER_SIZE 0x200000

/* Define this if you have the WM8758 audio codec */
#define HAVE_WM8758

#define AB_REPEAT_ENABLE
#define ACTION_WPSAB_SINGLE ACTION_WPS_BROWSE

/* define this if you have a disk storage, i.e. something
   that needs spinups and can cause skips when shaked */
#define HAVE_DISK_STORAGE

/* Define this for LCD backlight available */
#define HAVE_BACKLIGHT
#define HAVE_BACKLIGHT_BRIGHTNESS

#ifndef BOOTLOADER
/* Support for LCD sleep/BCM shutdown */
#define HAVE_LCD_SLEEP
#define HAVE_LCD_SLEEP_SETTING
/* The same code may also be used when shutting down the iPod */
#define HAVE_LCD_SHUTDOWN
#ifndef SIMULATOR
/* While the LCD sleeps the CPU runs at 24 MHz unboosted, the PLL off,
   instead of at 30 MHz on it (lcd-video.c); a DMA transfer the disk driver
   doesn't boost holds it at 30 MHz at least until it ends (ata-pp5020.c) */
#define HAVE_LCD_SLEEP_LOW_CLOCK
/* The BCM can be given up still powered (lcd-video.c): lcd_powered() */
#define HAVE_LCD_GIVE_UP
/* While the host has the disk the BCM isn't powered down as the light goes
   out (backlight.c): its start at the next press, the vmcs's upload, would
   come in the middle of the host's transfers */
#define LCD_AWAKE_IN_USB_SESSION
#endif
#endif

/* We can fade the backlight by using PWM */
#define CONFIG_BACKLIGHT_FADING BACKLIGHT_FADING_PWM

/* Main LCD backlight brightness range and defaults */
#define MIN_BRIGHTNESS_SETTING      1
#define MAX_BRIGHTNESS_SETTING      32
#define DEFAULT_BRIGHTNESS_SETTING  16


/* define this if the unit uses a scrollwheel for navigation */
#define HAVE_SCROLLWHEEL
/* define to activate advanced wheel acceleration code */
#define HAVE_WHEEL_ACCELERATION
/* define from which rotation speed [degree/sec] on the acceleration starts */
#define WHEEL_ACCEL_START 360
/* define type of acceleration (1 = ^2, 2 = ^3, 3 = ^4) */
#define WHEEL_ACCELERATION 3

/* Define this if you can detect headphones */
#define HAVE_HEADPHONE_DETECTION

/* Type of mobile power */
#define BATTERY_CAPACITY_DEFAULT  400  /* only for variable initialisation */
#define BATTERY_CAPACITY_DEFAULT_THIN  400 /* default battery capacity for the
                                              30GB model */
#define BATTERY_CAPACITY_DEFAULT_THICK 600 /* default battery capacity for the
                                              60/80GB model */
/* Battery Capacity's range, as the iPod photo's and the classic's:
   replacement cells are labelled up to 3800 mAh, with room above, and many
   hold 10 to 20 % less than their labels say, so a finer step tells nothing */
#define BATTERY_CAPACITY_MIN      300 /* min. capacity selectable */
#define BATTERY_CAPACITY_MAX     5000 /* max. capacity selectable */
#define BATTERY_CAPACITY_INC       50 /* capacity increment */


#define CONFIG_BATTERY_MEASURE VOLTAGE_MEASURE

/* Hardware controlled charging with monitoring */
#define CONFIG_CHARGING CHARGING_MONITOR

/* define this if the unit can be powered or charged via USB */
#define HAVE_USB_POWER

/* define this if the unit can have USB charging disabled by user -
 * if USB/MAIN power is discernable and hardware doesn't compel charging */
#define HAVE_USB_CHARGING_ENABLE
#define TARGET_USB_CHARGING_DEFAULT USB_CHARGING_FORCE

/* define current usage levels */
#define CURRENT_NORMAL     24  /* 30MHz clock, LCD off, accessory supply on */
#define CURRENT_BACKLIGHT  20  /* FIXME: this needs adjusting */
#if defined(HAVE_RECORDING)
#define CURRENT_RECORD     35  /* FIXME: this needs adjusting */
#endif
/* The most the iPod draws from its battery, lit, playing at 80 MHz with the
   hard disk seeking: the disk 350 (Toshiba's sheets of the 5G's drives, 1.1
   to 1.15 W at 3.3 V), the rest about 90 (the dark idle's 22 mA and 80 MHz's
   10, measured; playback and the light). The level shown on battery falls no
   faster than this would take a percent (powermgmt.c). */
#define CURRENT_MAX_DRAW  450

/* Define Apple remote tuner */
#define CONFIG_TUNER IPOD_REMOTE_TUNER
#define HAVE_RDS_CAP
#define CONFIG_RDS RDS_CFG_PUSH

/* Define this if you have a PortalPlayer PP5022 */
#define CONFIG_CPU PP5022

/* Define this if you want to use the PP5020 i2c interface */
#define CONFIG_I2C I2C_PP5020

/* We're able to shut off power to the HDD */
#define HAVE_ATA_POWER_OFF

/* Turn on SMART support */
#define HAVE_ATA_SMART

/* define this if the hardware can be powered off while charging */
//#define HAVE_POWEROFF_WHILE_CHARGING

/* The start address index for ROM builds */
#define ROM_START 0x00000000

/* The size of the flash ROM */
#define FLASH_SIZE 0x100000

/* Define this to the CPU frequency */
#define CPU_FREQ      11289600

#define CONFIG_LCD LCD_IPODVIDEO

/* USB On-the-go */
#define CONFIG_USBOTG USBOTG_ARC

/* enable these for the experimental usb stack */
#define HAVE_USBSTACK
#define USB_VENDOR_ID 0x05ac
#define USB_PRODUCT_ID 0x1209
#define HAVE_USB_HID_MOUSE

/* Rockbox's own USB mode answers as Apple's firmware does, with its names and
   this iPod's description, which lists the photo format 1024 for the main
   menu's covers: iPod_Control/Device/SysInfoExtended when it is this iPod's
   and lists it in Apple's shape, else one made from its SysCfg
   (usb_storage.c), so that Finder sees an iPod and syncs it */
#define USB_IPOD_IDENTITY

/* without a description, hand a computer over to Apple's disk mode instead */
#define USB_APPLE_DISK_MODE

/* without USB_WRITE_IN_IRAM, the part of a USB write taken at a time instead
   of the 24 KB ATA targets get by default: of 16, 32 and 64 KB, the fastest
   copy onto the iPod */
#define USB_WRITE_BUFFER_SIZE (1024*32)
/* the disk written from a thread of its own; without USB_WRITE_IN_IRAM, the
   blocks of one command while the next comes in */
#define USB_WRITE_BEHIND

#if !defined(SIMULATOR) && !defined(BOOTLOADER)
/* The USB controller, its PHY and the memory bus set up as Apple's firmware
   for the iPod Video (1.3) sets them. Each part stands alone: without its
   define it is as on the other PP iPods. */

/* XMB_RAM_CFG, the SDRAM's, as the boot left it: none of the bits the other
   PP targets set for USB (usb-fw-pp502x.c) */
#define USB_KEEP_XMB_RAM_CFG

/* one dTD of a bulk transfer primed at a time, the next once it is done
   (usb-drv-arc.c) */
#define USB_ONE_TD_PER_PRIME

/* the disk read for a computer into internal RAM and sent from there, two
   halves of 32 KB by turns (usb_storage.c) */
#define USB_READ_IN_IRAM
#define USB_READ_BUFFER_SIZE (1024*32)

/* what a computer writes received into the same halves and written to the
   disk from there (usb_storage.c) */
#define USB_WRITE_IN_IRAM

/* the register at 0x7000002C as the boot left it (usb-fw-pp502x.c) */
#define USB_KEEP_7000002C

/* a computer's CLEAR_FEATURE(HALT) ends the disk's transfer primed on that
   endpoint, failed (usb-drv-arc.c), and the disk answers it at once
   (usb_storage.c) */
#define USB_CLEAR_HALT_ENDS_TRANSFER

/* an error on the bus ends the disk's transfer, failed (usb-drv-arc.c), and
   the rest of its data is halted before the answer (usb_storage.c). Needs
   USB_CLEAR_HALT_ENDS_TRANSFER */
#define USB_ERROR_ENDS_TRANSFER

/* a disk's command that moved less data than the host asked for halts the
   data's endpoint before the answer, one that went well too (usb_storage.c) */
#define USB_HALT_SHORT_DATA

/* the disk's next command is received once the last one's answer was taken,
   and anything but a whole one is received again or halts both endpoints
   (usb_storage.c). Needs USB_ERROR_ENDS_TRANSFER */
#define USB_CBW_AFTER_CSW

/* bytes from which a command's parts overlap, the disk at one while the
   computer has the other; a shorter one's go one after the other, as by
   Apple's firmware (usb_storage.c) */
#define USB_OVERLAP_FROM (128*512)
/* what is primed on the other endpoints is flushed and primed again by it */
#define USB_CLEAR_HALT_REPRIMES

/* 100 ms from a Bulk-Only reset's flush to the next command's receive and the
   answer (usb_storage.c) */
#define USB_BULK_RESET_WAIT

/* the disk on 0x82 IN and 0x01 OUT, the endpoint directions not in use left
   off (usb_core.c, usb-drv-arc.c) */
#define USB_DISK_IN_FROM_TOP

/* the controller's interrupts at once, not gathered for a millisecond, and
   the bus's suspend among them (usb-drv-arc.c) */
#define USB_NO_INT_THRESHOLD

/* with the disk's endpoints in use the controller's interrupts leave their
   work, the next dTD's prime with it, to a thread, and most of them are off
   until it is done (usb-drv-arc.c) */
#define USB_WORK_IN_THREAD

/* with the disk's endpoints in use, what is primed there and not begun is
   flushed and primed again after a second without an interrupt, as by the
   PP5022's 1.3 (usb-drv-arc.c). Needs USB_CLEAR_HALT_REPRIMES and
   USB_WORK_IN_THREAD */
#define USB_IDLE_REPRIMES

/* the end of the cable's power interrupts too, while the controller runs, and
   is acknowledged (usb-drv-arc.c) */
#define USB_SESSION_END_INT

/* a request that comes while a bus reset waits for the USB thread, busy with
   the disk, is answered after it (usb_core.c) */
#define USB_KEEP_SETUP_AT_RESET

/* the flush of all endpoints, a bus reset's among them, again until none has
   anything primed (usb-drv-arc.c) */
#define USB_FLUSH_ALL_AGAIN

/* the controller and its PHY started and stopped for a connection in Apple's
   order, by the chip's version: 100 ms from the PHY's start to the
   controller's reset, and the controller reset again before its clocks go
   off (usb-fw-pp502x.c, usb-drv-arc.c) */
#define USB_APPLE_POWER_ORDER

/* a bus gone silent amid a command of the disk's, its port shut by the
   computer: the iPod leaves the bus and comes back, the disk staying the
   computer's (usb.c) */
#define USB_SILENT_RECONNECT

/* the time without a change of USB's pin after which a plug or an unplug
   counts: a shorter dip of the power ends no connection (usb-fw-pp502x.c) */
#define USB_PIN_STEADY (2*HZ/5)

/* the data lines looked at before USB starts: an adapter that Apple's
   firmware knows by their levels gets 500 mA at once, and USB isn't started
   for it (usb.c, usb-fw-pp502x.c). Needs USB_APPLE_POWER_ORDER */
#define USB_LOOKS_FOR_ADAPTER

/* the dips of USB's power and what the last plug met, for health.log (usb.h).
   Needs USB_LOOKS_FOR_ADAPTER */
#define USB_LOGS_PLUGS
#endif

/* start with a logo on black, the way the stock firmware starts, instead of
   the Rockbox logo and version; its top where the stock boot screen has one */
#define STOCK_BOOT_LOGO
#define STOCK_BOOT_LOGO_Y 81

/* Define this if you have adjustable CPU frequency */
#define HAVE_ADJUSTABLE_CPU_FREQ

/* Define this if you can read an absolute wheel position */
#define HAVE_WHEEL_POSITION

#define HAVE_HARDWARE_CLICK

#ifndef BOOTLOADER
/* Settings > Clicker > Hold Clicks: two pulses of the clicker as Hold is
   switched (backlight.c, piezo_pulse()) */
#define HAVE_HOLD_CLICKS
#endif

#ifndef BOOTLOADER
/* Five thread slots more than the 17: those in use reach 18 in normal use,
   the serial iAP and USB driver threads made at boot among them, 19 once a
   car or dock over USB was used (its iAP worker, usbstack/usb_iap.c), 20 with
   a voice file as well, and 22 at most; a thread that can't be made costs MP3
   playback, Cover Flow or USB's write-behind */
#define TARGET_EXTRA_THREADS 5
#endif

/* define this if the device has larger sectors when accessed via USB */
#define MAX_VIRT_SECTOR_SIZE 2048

/* If we have no valid paritions, advertise this as our sector size */
#define DEFAULT_VIRT_SECTOR_SIZE 2048

/* define this if the hard drive uses large physical sectors (ATA-7 feature) */
/* and doesn't handle them in the drive firmware */
#define MAX_PHYS_SECTOR_SIZE 1024

/* define this if we want to support 512n and 4Kn drives */
//#define MAX_VARIABLE_LOG_SECTOR 4096

#define BOOTFILE_EXT "ipod"
#define BOOTFILE "rockbox." BOOTFILE_EXT

#define IPOD_ACCESSORY_PROTOCOL
#define HAVE_SERIAL
#if !defined(SIMULATOR) && !defined(BOOTLOADER)
/* The dock's accessory detect, read through the PCF's I2C, is polled from
   the iAP thread to end a session when the accessory goes (iap-core.c) */
#define HAVE_IAP_ACCESSORY_POLL
#endif

/* On PP502x reads are ~8x faster by DMA; writes appeared to be ~25% slower,
 * and go by it all the same, as in Apple's firmware.
 */
#ifndef BOOTLOADER
#define HAVE_ATA_DMA
/* the disk's DMA control's bits 16-18 for each transfer (ata-pp5020.c), as
   Apple's 1.3 has them */
#define ATA_DMA_RANGE 3
/* a hard disk written by DMA too, not flash alone, as by Apple's firmware */
#define ATA_DMA_WRITES_ANY_DISK
#endif

/* Define this if a programmable hotkey is mapped */
#define HAVE_HOTKEY
