/*
 * This config file is for the Apple iPod Color/Photo
 */

#define IPOD_ARCH 1

#define MODEL_NAME   "Apple iPod Color/Photo"

/* For Rolo and boot loader */
#define MODEL_NUMBER 3

/* define this if you use an ATA controller */
#define CONFIG_STORAGE STORAGE_ATA

/*define this if the ATA controller and method of USB access support LBA48 */
#define HAVE_LBA48

/* define this if you have recording possibility */
#define HAVE_RECORDING

/* Define bitmask of input sources - recordable bitmask can be defined
   explicitly if different. No FM radio, as there is no tuner below */
#define INPUT_SRC_CAPS (SRC_CAP_MIC | SRC_CAP_LINEIN)

/* define the bitmask of hardware sample rates */
#define HW_SAMPR_CAPS   (SAMPR_CAP_44)

/* define the bitmask of recording sample rates */
#define REC_SAMPR_CAPS  (SAMPR_CAP_44)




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
#define LCD_WIDTH  220
#define LCD_HEIGHT 176
/* sqrt(220^2 + 176^2) / 2.0 = 140.9 */
#define LCD_DPI 141
#define LCD_DEPTH  16   /* 65536 colours */
/* The panel takes its pixels byte-swapped, but the framebuffer is RGB565 as
   on the iPod Video, as Finder's covers and the themes' pictures are:
   lcd_update_rect() swaps the bytes on the way out */
#define LCD_PIXELFORMAT RGB565

#ifndef BOOTLOADER
/* Night Shift, Display's and Night Mode's: the pixels warmed on their way to
   the display (lcd_set_tint()) */
#define HAVE_LCD_TINT
#endif

/* Define this if the LCD can shut down */
#define HAVE_LCD_SHUTDOWN

#ifndef BOOTLOADER
/* The panel powered off while the iPod sleeps (HAVE_IDLE_SLEEP), and on again
   as it wakes, with the framebuffer's picture before the light, every
   lcd_type as Apple's firmware 1.2.1 switches it (lcd-color_nano.c;
   backlight.c, powermgmt.c). Awake and dark it stays on, readable in
   daylight: the backlight's timeout doesn't turn it off, as it does the
   Video's BCM (LCD_SLEEP_TIMEOUT never) */
#define HAVE_LCD_SLEEP
#define LCD_SLEEP_TIMEOUT (-1)
#define LCD_SLEEP_ASLEEP_ONLY
/* The panel's type as lcd_init_device() found it, for health.log
   (lcd_get_panel_info()) */
#define HAVE_LCD_PANEL_INFO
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
   firmware. As on the iPod Video */

/* Define this if you can switch on/off the accessory power supply */
#define HAVE_ACCESSORY_SUPPLY

/* Define this if you have a software controlled poweroff */
#define HAVE_SW_POWEROFF

#ifndef BOOTLOADER
/* Idle, a held Play and the Sleep Timer put the iPod to sleep, dark with all
   kept in memory, as on the iPod Video; it powers off after the hours Turn
   Off After Sleep sets, or sooner on a low battery (powermgmt.c) */
#define HAVE_IDLE_SLEEP
/* each sleep's battery in health.log, at its start, each hour of it on
   battery and at its end, kept in memory until USB, a power-off or the next
   sleep's start writes it; with HAVE_SLEEP_32KHZ its time at 32 kHz and what
   woke it there too (powermgmt.c, health_log.c) */
#define HAVE_SLEEP_LOG
#ifndef SIMULATOR
/* The WM8975's DACs and outputs off, and the master clock kept out of its
   core, while the iPod sleeps and no PCM plays, as the iPod Video's codec
   (wm8975.c, dac_standby.h) */
#define HAVE_DAC_STANDBY
/* Asleep with all done, the PP5020 stops on its 32 kHz clock with SDRAM in
   self-refresh, as Apple's firmware sleeps, until a use, Hold, the
   headphones, USB, FireWire, a charger, a remote or the PMU's alarm wakes
   it, as on the iPod Video; only with the panel off asleep, switched off
   all the way (lcd_switched_off(); sleep32.h, powermgmt.c) */
#define HAVE_SLEEP_32KHZ
#endif
#endif

/* The number of bytes reserved for loadable codecs */
#define CODEC_SIZE 0x80000

/* The number of bytes reserved for loadable plugins: Cover Flow keeps its
   covers in them while music plays, as on the iPod Video */
#define PLUGIN_BUFFER_SIZE 0x200000

/* Define this if you have the WM8975 audio codec */
#define HAVE_WM8975

#define AB_REPEAT_ENABLE
#define ACTION_WPSAB_SINGLE ACTION_WPS_BROWSE

/* define this if you have a disk storage, i.e. something
   that needs spinups and can cause skips when shaked */
#define HAVE_DISK_STORAGE

/* Define this for LCD backlight available */
#define HAVE_BACKLIGHT
#define HAVE_BACKLIGHT_BRIGHTNESS

/* Main LCD backlight brightness range and defaults */
#define MIN_BRIGHTNESS_SETTING      1
#define MAX_BRIGHTNESS_SETTING      31
#define DEFAULT_BRIGHTNESS_SETTING  20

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

#define BATTERY_CAPACITY_DEFAULT 700 /* default battery capacity */
/* Battery Capacity's range, as the iPod Video's and the classic's
   (ipodvideo.h) */
#define BATTERY_CAPACITY_MIN 300  /* min. capacity selectable */
#define BATTERY_CAPACITY_MAX 5000 /* max. capacity selectable */
#define BATTERY_CAPACITY_INC 50   /* capacity increment */


#define CONFIG_BATTERY_MEASURE VOLTAGE_MEASURE

/* Hardware controlled charging? */
#define CONFIG_CHARGING CHARGING_MONITOR

/* define this if the unit can be powered or charged via USB */
#define HAVE_USB_POWER

/* define this if the unit can have USB charging disabled by user -
 * if USB/MAIN power is discernable and hardware doesn't compel charging */
#define HAVE_USB_CHARGING_ENABLE
#define TARGET_USB_CHARGING_DEFAULT USB_CHARGING_FORCE

/* define current usage levels */
#define CURRENT_NORMAL     69  /* ~10h (700mAh), see FS#9072 */
#define CURRENT_BACKLIGHT  20  /* FIXME: this needs adjusting */
#if defined(HAVE_RECORDING)
#define CURRENT_RECORD     35  /* FIXME: this needs adjusting */
#endif
/* The most the iPod draws from its battery, lit, playing at 80 MHz with the
   hard disk seeking: the disk about 350, as the Video's drives of the same
   Toshiba family (the photo's own sheets not found), the rest about 130 from
   CURRENT_NORMAL's 69, the light and 80 MHz. The level shown on battery
   falls no faster than this would take a percent (powermgmt.c). */
#define CURRENT_MAX_DRAW  500
/* The battery's current as the level shown models it, the photo measuring
   none, in mA: asleep, awake dark (playing), lit, and added at 80 MHz. About
   0.85 of the currents estimated: 19.3 asleep (the iPod Video's at 24 MHz
   with its codec on), 45 dark (CURRENT_NORMAL's 69 less the disk's
   refills), 85 lit and the boost's 35 (powermgmt.c, level_current()).
   PROVISIONAL, as the estimates are */
#define LEVEL_COMP_SLEEP_MA 16
#define LEVEL_COMP_DARK_MA  38
#define LEVEL_COMP_LIT_MA   72
#define LEVEL_COMP_BOOST_MA 30

/* No Apple remote tuner (CONFIG_TUNER), so no Radio: Apple never offered
   the Radio Remote's radio on the iPod photo. Nor would it be heard
   here, as wm8975.c turns the outputs off for the line-in the remote's tuner
   comes in on. The remote's Play, volume and skips work as any remote's,
   through the simple remote's lingo (iap-lingo2.c) */

/* Define this if you have a PortalPlayer PP5020 */
#define CONFIG_CPU PP5020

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

#define CONFIG_LCD LCD_IPODCOLOR

/* USB On-the-go */
#define CONFIG_USBOTG USBOTG_ARC

/* enable these for the experimental usb stack */
#define HAVE_USBSTACK
#define USB_VENDOR_ID 0x05ac
#define USB_PRODUCT_ID 0x1204
#define HAVE_USB_HID_MOUSE

#if !defined(SIMULATOR) && !defined(BOOTLOADER)
/* The USB controller, its PHY and the memory bus set up as Apple's firmware
   for the iPod photo (1.2.1) sets them. Each part stands alone: without its
   define it is as on the other PP iPods. */

/* XMB_RAM_CFG, the SDRAM's, as the boot left it: none of the bits the other
   PP targets set for USB (usb-fw-pp502x.c) */
#define USB_KEEP_XMB_RAM_CFG

/* one dTD of a bulk transfer primed at a time, the next once it is done
   (usb-drv-arc.c) */
#define USB_ONE_TD_PER_PRIME

/* the disk read for a computer into internal RAM and sent from there, two
   halves of 24 KB by turns: all of it above the core's (usb_storage.c) */
#define USB_READ_IN_IRAM
#define USB_READ_BUFFER_SIZE (1024*24)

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
   order: 100 ms from the PHY's start to the controller's reset, and the
   controller reset again before its clocks go off (usb-fw-pp502x.c,
   usb-drv-arc.c) */
#define USB_APPLE_POWER_ORDER

/* a supply of the chip's, DCDC1, raised a step while USB's clocks are on
   (usb-fw-pp502x.c); needs USB_APPLE_POWER_ORDER */
#define USB_RAISES_DCDC1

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

/* Rockbox's own USB mode answers as Apple's firmware does, with its names and
   an iPod photo's description, so that Finder sees an iPod photo and syncs
   it, as on the iPod Video. A build with USB_ALWAYS_APPLE_DISK_MODE defined
   restarts into Apple's disk mode instead, as before. */
/* #define USB_ALWAYS_APPLE_DISK_MODE */
#ifndef USB_ALWAYS_APPLE_DISK_MODE
#define USB_IPOD_IDENTITY

/* the disk written from a thread of its own; without USB_WRITE_IN_IRAM, a
   USB write taken 32 KB at a time and the blocks of one command written
   while the next comes in, as on the iPod Video then */
#define USB_WRITE_BUFFER_SIZE (1024*32)
#define USB_WRITE_BEHIND
#endif

/* without a description, hand a computer over to Apple's disk mode instead */
#define USB_APPLE_DISK_MODE

/* start with a logo on black, the way the stock firmware starts, instead
   of the Rockbox logo: 12 px over the middle of the screen, which leaves
   room under it for Updating Library's bar and line */
#define STOCK_BOOT_LOGO
#define STOCK_BOOT_LOGO_Y 36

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

#define BOOTFILE_EXT "ipod"
#define BOOTFILE "rockbox." BOOTFILE_EXT

/* The bootloader mounts the disk and loads rockbox.ipod up to this many
   times, the drive reset or set up again and the disk mounted again in
   between: right after Apple's disk mode, a first read can fail
   (bootloader/ipod.c). No try starts later than BOOTLOADER_TRY_SECONDS
   after the bootloader did. */
#ifdef BOOTLOADER
#define BOOTLOADER_TRIES 5
#define BOOTLOADER_TRY_SECONDS 60
#endif

#define ICODE_ATTR_TREMOR_NOT_MDCT

#define IPOD_ACCESSORY_PROTOCOL
#define HAVE_IAP_MULTIPORT
#define HAVE_SERIAL
/* No HAVE_IAP_ACCESSORY_POLL: the PCF's input 4 (ADC_ACCESSORY) is not the
   dock's accessory detect here. Apple's photo firmware 1.2.1 never reads it,
   and reads an accessory's ID on input 7 (0x1477d4) */

/* On PP502x reads are ~8x faster by DMA; writes appeared to be ~25% slower,
 * and go by it all the same, as in Apple's firmware.
 */
#ifndef BOOTLOADER
#define HAVE_ATA_DMA
/* the disk's DMA control's bits 16-18 for each transfer (ata-pp5020.c), as
   Apple's 1.2.1 has them */
#define ATA_DMA_RANGE 5
/* a hard disk written by DMA too, not flash alone, as by Apple's firmware */
#define ATA_DMA_WRITES_ANY_DISK
#endif

/* Define this, if you can switch on/off the lineout */
#define HAVE_LINEOUT_POWEROFF

/* Define this if a programmable hotkey is mapped */
#define HAVE_HOTKEY
