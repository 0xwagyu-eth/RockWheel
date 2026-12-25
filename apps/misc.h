/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Daniel Stenberg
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
#ifndef MISC_H
#define MISC_H

#include <stdbool.h>
#include <stdint.h>
#include <inttypes.h>
#include "config.h"
#include "screen_access.h"

extern const unsigned char * const byte_units[];
extern const unsigned char * const * const kibyte_units;
/* Returns the text shown beside a value of the unit (UNIT_SEC...), in the
   menu's language where misc.c has a phrase for it (per sec, MB, kb/s,
   units/10ms and % are the same in every language). Returns "" for UNIT_INT
   and NULL for a unit without a word, as UNIT_SIGNED. */
const char *unit_string(int unit);
/* Format a large-range value for output, using the appropriate unit so that
 * the displayed value is in the range 1 <= display < 1000 (1024 for "binary"
 * units) if possible, and 3 significant digits are shown. If a buffer is
 * given, the result is snprintf()'d into that buffer, otherwise the result is
 * voiced.*/
char *output_dyn_value(char *buf,
                       int buf_size,
                       int64_t value,
                       const unsigned char * const *units,
                       unsigned int unit_count,
                       bool binary_scale);


/* format_time_auto */
enum e_fmt_time_auto_idx
{
    UNIT_IDX_HR = 0,
    UNIT_IDX_MIN,
    UNIT_IDX_SEC,
    UNIT_IDX_MS,
    UNIT_IDX_TIME_COUNT,
};
#define UNIT_IDX_MASK       0x01FFU /*Return only Unit_IDX*/
#define UNIT_TRIM_ZERO      0x0200U /*Don't show leading zero on max_idx*/
#define UNIT_LOCK_HR        0x0400U /*Don't Auto Range below this field*/
#define UNIT_LOCK_MIN       0x0800U /*Don't Auto Range below this field*/
#define UNIT_LOCK_SEC       0x1000U /*Don't Auto Range below this field*/

/*  time_split_units()
    split time values depending on base unit
    unit_idx: UNIT_HOUR, UNIT_MIN, UNIT_SEC, UNIT_MS
    abs_value: absolute time value
    units_in: array of unsigned ints with IDX_TIME_COUNT fields
*/
unsigned int time_split_units(int unit_idx, unsigned long abs_val,
                        unsigned long (*units_in)[UNIT_IDX_TIME_COUNT]);

/* format_time_auto - return an auto ranged time string;
   buffer:  needs to be at least 25 characters for full range

   unit_idx: specifies lowest or base index of the value
   add | UNIT_LOCK_ to keep place holder of units that would normally be
   discarded.. For instance, UNIT_LOCK_HR would keep the hours place, ex: string
   00:10:10 (0 HRS 10 MINS 10 SECONDS) normally it would return as 10:10
   add | UNIT_TRIM_ZERO to supress leading zero on the largest unit

   value: should be passed in the same form as unit_idx

   supress_unit: may be set to true and in this case the
   hr, min, sec, ms identifiers will be left off the resulting string
*/
const char *format_time_auto(char *buffer, int buf_len, long value,
                                  int unit_idx, bool supress_unit);

/* Format time into buf.
 *
 * buf      - buffer to format to.
 * buf_size - size of buffer.
 * t        - time to format, in milliseconds.
 */
void format_time(char* buf, int buf_size, long t);

/* The forms format_date_text() writes, each by a phrase of the language:
   "9 Nov", "9 Nov 2026" and "Nov 2026". */
enum date_form
{
    DATE_DAY_MONTH,
    DATE_DAY_MONTH_YEAR,
    DATE_MONTH_YEAR,
};

/* Writes a date, month 1-12, in the language's order and words. Returns the
   length written, cut between characters where buf is too small. */
size_t format_date_text(char *buf, size_t size, enum date_form form,
                        int year, int month, int day);

const char* format_sleeptimer(char* buffer, size_t buffer_size,
                              int value, const char* unit);

/* A string representation of either whether a sleep timer will be started or
   canceled, and how long it will be or how long is remaining in brackets */
char* string_sleeptimer(char *buffer, size_t buffer_len);
int toggle_sleeptimer(void);
void talk_sleeptimer(int custom_duration);

#if CONFIG_RTC
void talk_timedate(void);
#endif

/* Ask the user if they really want to erase the current dynamic playlist
 * returns true if the playlist should be replaced */
bool warn_on_pl_erase(void);
/* For a DRM-protected track the listener chose, which nothing here can play:
   shows a splash and returns true. Call it before the music is changed. Only
   an MP4 file is opened, and only its atoms' headers on the way to the sound
   description are read, wherever they are in the file. */
bool track_protected_splash(const char *path);

bool show_search_progress(bool init, int count, int current, int total);

/* Read (up to) a line of text from fd into buffer and return number of bytes
 * read (which may be larger than the number of bytes stored in buffer). If
 * an error occurs, -1 is returned (and buffer contains whatever could be
 * read). A line is terminated by a LF char. Neither LF nor CR chars are
 * stored in buffer.
 */
int read_line(int fd, char* buffer, int buffer_size);
int fast_readline(int fd, char *buf, int buf_size, void *parameters,
                  int (*callback)(int n, char *buf, void *parameters));

bool settings_parseline(char* line, char** name, char** value);
long default_event_handler_ex(long event, void (*callback)(void *), void *parameter);
long default_event_handler(long event);
/* True for an event that action_userabort_busy() leaves queued until the
   operation ends: one whose default_event_handler() answer is work of its
   own, as a USB session, or waits for the audio thread, as a headphone
   unplug. */
bool event_waits_for_operation(long event);
/* Runs the work after a USB session if it is still owed and SYS_USB_AFTER is
   no longer queued. For the main menu's loop. */
void usb_after_session_work(void);
/* For get_action() as a screen waits for its keys. usb_after_poll() posts
   SYS_USB_AFTER again, a few times at most, while the work is owed and the
   event was lost before a screen read it; usb_after_read() notes it read. */
void usb_after_poll(void);
void usb_after_read(void);
/* Returns the number of USB sessions begun since boot. */
unsigned int usb_session_count(void);
/* A USB session's screen ran inside a screen's get_action() (control_center.c),
   which then gives that screen SYS_USB_CONNECTED. Its default_event_handler()
   calls back as after a session of its own and returns SYS_USB_CONNECTED with
   no second USB screen, so the screen leaves as it would. This holds until its
   next get_action() (usb_session_inside_done()). */
void usb_session_handled_inside(void);
void usb_session_inside_done(void);
bool list_stop_handler(void);
void car_adapter_mode_init(void) INIT_ATTR;
void validate_start_directory_init(void) INIT_ATTR;
/* Unicode byte order mark sequences and lengths */
#define BOM_UTF_8 "\xef\xbb\xbf"
#define BOM_UTF_8_SIZE 3
#define BOM_UTF_16_LE "\xff\xfe"
#define BOM_UTF_16_BE "\xfe\xff"
#define BOM_UTF_16_SIZE 2

int split_string(char *str, const char needle, char *vector[], int vector_length);
#ifndef O_PATH
#define O_PATH 0x2000
#endif

void fix_path_part(char* path, int offset, int count);
int open_pathfmt(char *buf, size_t size, int oflag, const char *pathfmt, ...);
int open_utf8(const char* pathname, int flags);
/* True when there is nothing to spin up: flash, as an iFlash is, no hard
   disk, or the simulator. */
bool disk_is_flash(void);
/* Whether a read now neither wakes a hard disk nor meets its spin-down: always
   on flash, and on a spinning disk if its spin-down is more than margin ticks
   away or none is set. DISK_SPINNING asks only that it spins. */
#define DISK_SPINNING (-1)
bool disk_free_for_ui(long margin);
/* RockWheel's own files, written whole or not at all through FW_CACHE
   (file_write.h). whole_file_close() takes whether every write went well and
   only then puts the file in place. */
int whole_file_open(const char *path);
bool whole_file_close(int fd, const char *path, bool ok);
bool whole_file_write(const char *path, const void *data, size_t size);
/* KB the library's files leave free, for Play Counts, settings and the like */
#define LIBRARY_RESERVE_KB (4 * 1024)
/* A whole-file or writer write failed for want of room (by errno), or a check
   found too little room. Updating Library tells it, and library_take_no_room()
   reads and clears it. */
void library_write_failed(void);
void library_no_room(void);
bool library_take_no_room(void);
int string_option(const char *option, const char *const oplist[], bool ignore_case);

/* Starts file by ROLO, which skips the shutdown. quiet keeps USB's screen for
   the new firmware (rolo_load_quiet()) and wakes its panel first. With
   HAVE_BATTERY_LEVEL_HOLD the status is saved first with the battery level
   shown, which the new boot keeps. Returns only if the file can't be started,
   and the next status save then keeps no level. The caller has stopped the
   audio (audio_hard_stop()). */
void rolo_load_saving(const char *file, bool quiet);

#ifdef BOOTFILE
#if !defined(USB_NONE) && !defined(USB_HANDLED_BY_OF) \
        || defined(HAVE_HOTSWAP_STORAGE_AS_MAIN)
void check_bootfile(bool do_rolo);
/* True when the disk holds another BOOTFILE than check_bootfile() last found,
   which check_bootfile(true) would start now. */
bool bootfile_changed(void);
#endif
#endif

enum volume_adjust_mode
{
    VOLUME_ADJUST_DIRECT,       /* adjust in units of the volume step size */
    VOLUME_ADJUST_PERCEPTUAL,   /* adjust using perceptual steps */
};

/* min/max values for global_settings.volume_adjust_norm_steps */
#define MIN_NORM_VOLUME_STEPS 10
#define MAX_NORM_VOLUME_STEPS 100

/* check range, set volume and save settings */
void setvol(void);
/* qsort for a thread behind the UI, yielding once a tick. Only for a pinned or
   static array that no other thread reads meanwhile. One caller at a time: a
   second thread's sort meanwhile runs without yielding. */
void qsort_yielding(void *base, size_t count, size_t size,
                    int (*compare)(const void *, const void *));

/* Sorts more items than the room holds (most items of size) in passes, each
   keeping a window of whole keys, from..below-1. A pass gives every item to
   key_runs_add(), and a full room lets the window's upper keys go. Then
   key_runs_sort() sorts the window, and cut means the next pass begins at
   below. An item's key is the uint32_t at its start, and cmp orders by it
   first; more than most items of one key set stuck. An add may call
   qsort_yielding(), so not from a pass that mustn't yield
   (tagcache_for_each_track()'s). */
struct key_runs {
    void *items;
    size_t size;
    int most, n;
    uint32_t from, below;
    bool cut, stuck;
    int (*cmp)(const void *, const void *);
};
void key_runs_begin(struct key_runs *r, uint32_t from);
/* Copies the item in if its key is in the window; false once stuck. */
bool key_runs_add(struct key_runs *r, const void *item);
void key_runs_sort(struct key_runs *r);

void set_normalized_volume(int vol);
int get_normalized_volume(void);
#ifdef HAVE_PERCEPTUAL_VOLUME
/* Returns the volume's step of the bar's even steps, and their count. */
int volume_get_step(int *count);
#endif
void adjust_volume(int steps);
void adjust_volume_ex(int steps, enum volume_adjust_mode mode);

#ifdef HAVE_LCD_COLOR
int hex_to_rgb(const char* hex, int* color);
#endif

/* Note: Don't rely on title being visible. It is not
         displayed on Android, or if SBS has no title. */
int confirm_delete_yesno(const char *name, const char *title);

char* strrsplt(char* str, int c);
char* skip_whitespace(char* const str);

/*
 * removes the extension of filename (if it doesn't start with a .)
 * puts the result in buffer
 */
char *strip_extension(char* buffer, int buffer_size, const char *filename);

bool parse_color(enum screen_type screen, char *text, int *value);

/* only used in USB HID and set_time screen */
#if defined(USB_ENABLE_HID) || (CONFIG_RTC != 0)
int clamp_value_wrap(int value, int max, int min);
#endif

enum current_activity {
    ACTIVITY_UNKNOWN = 0,
    ACTIVITY_MAINMENU,
    ACTIVITY_WPS,
    ACTIVITY_RECORDING,
    ACTIVITY_FM,
    ACTIVITY_PLAYLISTVIEWER,
    ACTIVITY_SETTINGS,
    ACTIVITY_FILEBROWSER,
    ACTIVITY_DATABASEBROWSER,
    ACTIVITY_PLUGINBROWSER,
    ACTIVITY_QUICKSCREEN,
    ACTIVITY_PITCHSCREEN,
    ACTIVITY_OPTIONSELECT,
    ACTIVITY_PLAYLISTBROWSER,
    ACTIVITY_PLUGIN,
    ACTIVITY_CONTEXTMENU,
    ACTIVITY_SYSTEMSCREEN,
    ACTIVITY_TIMEDATESCREEN,
    ACTIVITY_BOOKMARKSLIST,
    ACTIVITY_SHORTCUTSMENU,
    ACTIVITY_ID3SCREEN,
    ACTIVITY_USBSCREEN
};

/* custom string representation of activity */
#define MAKE_ACT_STR(act) ((char[3]){'>', 'A'+ (act), 0x0})

void beep_play(unsigned int frequency, unsigned int duration,
               unsigned int amplitude);

enum system_sound
{
    SOUND_KEYCLICK = 0,
    SOUND_TRACK_SKIP,
    SOUND_TRACK_NO_MORE,
    SOUND_LIST_EDGE_BEEP_WRAP,
    SOUND_LIST_EDGE_BEEP_NOWRAP,
};

/* Play a standard sound */
void system_sound_play(enum system_sound sound);

typedef bool (*keyclick_callback)(int action, void* data);
void keyclick_set_callback(keyclick_callback cb, void* data);
/* Produce keyclick based upon button and global settings */
void keyclick_click(bool rawbutton, int action);

/* Return current ReplayGain mode a file should have (REPLAYGAIN_TRACK or
 * REPLAYGAIN_ALBUM) if ReplayGain processing is enabled, or -1 if no
 * information present.
 */
struct mp3entry;
int id3_get_replaygain_mode(const struct mp3entry *id3);
void replaygain_update(void);
/* The phrase for a value of Sound Check (replaygain_settings.type). */
int sound_check_lang(int type);

/* Makes a DSP change heard at once. The DSP works as music is decoded, seconds
   ahead of what the PCM buffer plays, so the buffer is decoded again from what
   plays now, as a seek does. change(), if any, runs once the music has
   stopped, so that a volume that goes with it isn't heard on the old music. */
void dsp_change_heard_now(void (*change)(void));

/* Rests the effects (dsp_effects_rest()) while open, by coverflow_effects_rest
   (settings.h). Cover Flow passes true while it is lit, unless music it paused
   waits for Play, and false while dark and as it quits; plugin_load() passes
   false after any plugin. False restores them whatever the setting is now.
   Only audio decoded from then on changes. Static state alone: nothing is
   allocated as music plays. */
void effects_follow_cover_flow(bool open);

#ifdef HAVE_CAR_SETTING
/* Applies Effects in Car (car_effects, settings.h): with it off, a car's USB
   audio bypasses the headphones' effects and their precuts
   (dsp_effects_bypass()), keeping Sound Check. The analog output keeps them
   either way, as the iPod can't tell what is on it. Called as the sink, the
   setting or the settings change; the buffered music is decoded again if the
   change is heard. Static state alone: nothing is allocated as music plays. */
void car_effects_follow(void);
/* At boot: from then on every sink switch takes the rate playback wants
   (audio_sink_rate()) and has car_effects_follow() run. */
void car_output_init(void);
#endif

#ifdef HAVE_PITCHCONTROL
/* Speeds of podcasts (kind 1) and audiobooks (kind 2): the kind's setting, or
   NULL for music; its count of values; a value in per cent; and a speed's
   phrase, "1.25×", with the normal speed's "1×" if as_number, as in a row. */
int *speech_speed_setting(int kind);
int speech_speed_count(int kind);
int speech_speed_percent(int kind, int value);
const char *speech_speed_name(int percent, bool as_number);
/* Music's Pitch (music_pitch) changes speed and pitch together, in per cent
   from MUSIC_PITCH_MIN to MUSIC_PITCH_MAX. music_pitch_name() gives "Normal"
   for 100, else "85%" in buf. */
#define MUSIC_PITCH_MIN 50
#define MUSIC_PITCH_MAX 200
int music_pitch_percent(void);
const char *music_pitch_name(int percent, char *buf, size_t size);
#endif

void push_current_activity(enum current_activity screen);
/* Sets Wake Screen's controls for the context get_action() waits in. Search's
   letters set typing, where ⏮ and ⏭ type. */
void wake_screen_context(int context);
void wake_screen_set_typing(bool typing);
bool wake_screen_is_typing(void);
void push_activity_without_refresh(enum current_activity screen);
void pop_current_activity(void);
void pop_current_activity_without_refresh(void);
enum current_activity get_current_activity(void);
/* Returns the screen the work after a USB session is for: the one the
   session returned to, also under the charging screen after an eject. */
enum current_activity usb_work_activity(void);

/* Format a sound value like: "-1.05 dB"    (negative values)
 *                            " 1.05 dB"    (positive values include leading space)
 */
void format_sound_value(char *buf, size_t buf_sz, int snd, int val);

/* Volumes in dB by the share of the volume bar (settings_list.c): Off (the
   top), then 95% to 5% in steps of 5. Night Mode's volume goes by it, and the
   bar's steps at multiples of 5 have its volumes (volume_of_step()). It also
   reads a config.cfg limit given in dB alone, and gives %nv's percentage for a
   volume set elsewhere. */
#define VOLUME_STEPS 20
extern const int volume_steps[VOLUME_STEPS];
/* Returns the table's volume nearest vol, in dB. */
int volume_step_nearest(int vol);
/* Formats vol's nearest step as "80%", or Off for the top. */
const char *format_volume_step(char *buf, size_t buf_sz, int vol);

/* Volume Limit goes by the volume bar's own steps, one per cent each: 1 to 99,
   and none at VOLUME_LIMIT_NONE (volume_limit_step, its volume in
   volume_limit). Night Mode's volume keeps the table above. */
#define VOLUME_LIMIT_NONE 100
/* Returns a step's volume in dB: the bar's volume there, as the limit caps
   it. */
int volume_limit_volume(int step);
/* Returns the limit's step: the chosen one while the limit is its volume;
   else, for a limit in dB alone (Night Mode's, a config.cfg's), the table's
   step nearest it. */
int volume_limit_step(void);
/* Sets the limit's step and its volume. */
void volume_limit_set(int step);
/* Formats the limit as "73%", or Off. */
const char *format_volume_limit(char *buf, size_t buf_sz);
/* Returns the volume as %nv shows it: the share of the bar it fills, rounded,
   or the percentage of a volume_steps entry it equals. */
int volume_percent(void);
/* Formats a step not set yet, as Volume Limit's triangle shows it, as
   format_volume_limit() does. */
const char *format_volume_limit_step(char *buf, size_t buf_sz, int step);
/* True when the volume is up at the limit's step of the bar, where Now
   Playing shows the lock. */
bool volume_at_limit(void);

/* Set skin_token parameter to true to format a sound value for
 * display in themes, like:   "-1.05"       (negative values)
 *                            "1.05"        (positive values without leading space)
 *
 * (The new formatting includes a unit based on the AUDIOHW_SETTING
 * definition -- on all targets, it's defined to be "dB". But the
 * old formatting was just an integer value, and many themes append
 * "dB" manually. So we need to strip the unit to unbreak all those
 * existing themes.)
 */
void format_sound_value_ex(char *buf, size_t buf_sz, int snd, int val, bool skin_token);

/* Returns the phrase of one, few or many for n, by the forms the language
   has. */
const char *plural_str(long n, int one, int few, int many);
/* Writes n as the language writes a count (LANG_DIGIT_GROUP): digits in
   threes from 1000 or from 10000 up, as "5,677", or "5677" and "12 345". */
void format_count_grouped(char *buf, size_t size, unsigned long n);

#ifndef PLUGIN
enum core_load_bmp_error
{
    CLB_ALOC_ERR = 0,
    CLB_READ_ERR = -1,
};
struct buflib_callbacks;
int core_load_bmp(const char *filename, struct bitmap *bm, const int bmformat,
                  ssize_t *buf_reqd, struct buflib_callbacks *ops);
#endif

/* Convert a volume (in tenth dB) in the range [min_vol, max_vol]
 * to a normalized linear value in the range [0, max_norm]. */
long to_normalized_volume(long vol, long min_vol, long max_vol, long max_norm);

/* Inverse of to_normalized_volume(), returns the volume in tenth dB
 * for the given normalized volume. */
long from_normalized_volume(long norm, long min_vol, long max_vol, long max_norm);

/* clear the lcd output buffer, if update is true the cleared buffer
 * will be written to the lcd */
void clear_screen_buffer(bool update);

#endif /* MISC_H */
