/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2025-2026 David Cormier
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

/*
 * S5L8702 hardware H.264 player.
 *
 * This is deliberately a narrow production contract: non-fragmented MP4/M4V,
 * the measured iTunes 9.2.1 Constrained Baseline syntax (Level 1.3 or 3.0,
 * one or two advertised reference pictures and ordered slices),
 * <= 640x480, <= 30 fps, with optional AAC-LC audio.
 *
 * Copyright (C) 2025-2026 David Cormier
 */

#include "plugin.h"
#include "backlight.h"
#include "button.h"
#include "crc32.h"
#include "dir.h"
#include "file.h"
#include "font.h"
#include "kernel.h"
#include "lang.h"
#include "lcd.h"
#include "menu.h"
#include "misc.h"
#include "mp4_demux.h"
#include "pcmbuf.h"
#include "rbpaths.h"
#include "settings.h"
#include "sound.h"
#include "splash.h"
#include "system.h"
#include "video_audio.h"
#include "video_pcm.h"
#include "video_playback.h"
#include "sw_h264.h"
#include "sw_rgb.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VIDEO_MAX_WIDTH          640
#define VIDEO_MAX_HEIGHT         480
#define VIDEO_MAX_LEVEL          30
#define VIDEO_MAX_FPS            31  /* HandBrake makes 30.3 of a 33 ms frame */
#define VIDEO_MAX_SAMPLES        400000u
#define VIDEO_MAX_AUDIO_SAMPLES  600000u
#define VIDEO_READ_BUFFER        (512u * 1024u)
#define VIDEO_OUTPUT_BUFFER      (LCD_WIDTH * LCD_HEIGHT * 2u)
#define VIDEO_PCM_BUFFER         (256u * 1024u)
#define VIDEO_OSD_SHOW_TICKS     (HZ * 4)
#define VIDEO_OSD_ROWS           34
#define VIDEO_RESUME_MAGIC       0x48323634u
#define VIDEO_RESUME_FILE        PLUGIN_APPS_DATA_DIR \
                                 "/h264-resume-%08lx.dat"

enum video_input_action
{
    VIDEO_INPUT_NONE = 0,
    VIDEO_INPUT_EXIT,
    VIDEO_INPUT_USB,
    VIDEO_INPUT_MENU,
    VIDEO_INPUT_SEEK_BACK,
    VIDEO_INPUT_SEEK_FORWARD,
};

struct video_resume_record
{
    uint32_t magic;
    uint32_t path_crc;
    int32_t frame;
    int32_t total_frames;
};

struct video_pool
{
    uint8_t *cursor;
    uint8_t *end;
};

struct video_timing
{
    uint32_t run;
    uint32_t in_run;
    uint64_t ticks;
};

static void *video_pool_take(struct video_pool *pool, size_t size,
                             size_t alignment)
{
    uintptr_t current;
    uintptr_t aligned;

    if (pool == NULL || alignment == 0)
        return NULL;
    current = (uintptr_t)pool->cursor;
    aligned = (current + alignment - 1) & ~(uintptr_t)(alignment - 1);
    if (aligned < current || aligned > (uintptr_t)pool->end ||
        size > (size_t)(pool->end - (uint8_t *)aligned))
        return NULL;
    pool->cursor = (uint8_t *)aligned + size;
    return (void *)aligned;
}

static bool video_tables_sane(const struct mp4v_demux_res *demux)
{
    uint64_t timed_samples = 0;
    uint32_t i;
    bool video_sane =
        demux->num_samples > 0 &&
        demux->num_samples <= VIDEO_MAX_SAMPLES &&
        demux->num_stco > 0 &&
        demux->num_stco <= demux->num_samples &&
        demux->num_stsc > 0 &&
        demux->num_stsc <= demux->num_stco &&
        demux->num_stts > 0 &&
        demux->num_stss <= demux->num_samples &&
        demux->timescale > 0;
    bool audio_sane =
        (demux->audio_num_samples == 0 &&
         demux->audio_num_stco == 0 && demux->audio_num_stsc == 0) ||
        (demux->audio_num_samples > 0 &&
         demux->audio_num_samples <= VIDEO_MAX_AUDIO_SAMPLES &&
         demux->audio_num_stco > 0 &&
         demux->audio_num_stco <= demux->audio_num_samples &&
         demux->audio_num_stsc > 0 &&
         demux->audio_num_stsc <= demux->audio_num_stco);

    if (!video_sane || !audio_sane)
        return false;
    for (i = 0; i < demux->num_stts; i++)
    {
        if (demux->stts[i].sample_count == 0 ||
            demux->stts[i].sample_delta == 0 ||
            (uint64_t)demux->stts[i].sample_delta * VIDEO_MAX_FPS <
                demux->timescale)
            return false;
        timed_samples += demux->stts[i].sample_count;
        if (timed_samples > demux->num_samples)
            return false;
    }
    return timed_samples == demux->num_samples;
}

/* Validate the actual video mapping after the second, full table pass.  The
 * old independent stco/stsc caps rejected long files authored by iTunes,
 * whose normal layout is one video sample per chunk and may therefore have
 * hundreds of thousands of chunks.  The MP4 relationships themselves give
 * tighter bounds: every chunk contains samples and every stsc run starts at
 * a real chunk. */
static bool video_stsc_sane(const struct mp4v_demux_res *demux)
{
    uint64_t mapped_samples = 0;
    uint32_t i;

    if (demux->stsc == NULL || demux->num_stsc == 0 ||
        demux->stsc_cap < demux->num_stsc ||
        demux->sample_sizes == NULL ||
        demux->sample_sizes_cap < demux->num_samples ||
        demux->chunk_offsets == NULL ||
        demux->chunk_offsets_cap < demux->num_stco ||
        (demux->num_stss > 0 &&
         (demux->sync_samples == NULL ||
          demux->sync_samples_cap < demux->num_stss)))
        return false;
    for (i = 0; i < demux->num_stsc; i++)
    {
        const struct mp4v_stsc_entry *entry = &demux->stsc[i];
        uint32_t next_chunk = i + 1 < demux->num_stsc ?
            demux->stsc[i + 1].first_chunk : demux->num_stco + 1;

        if ((i == 0 && entry->first_chunk != 1) ||
            entry->first_chunk == 0 || entry->first_chunk > demux->num_stco ||
            next_chunk <= entry->first_chunk ||
            next_chunk > demux->num_stco + 1 ||
            entry->samples_per_chunk == 0 || entry->sample_desc_index == 0)
            return false;
        mapped_samples +=
            (uint64_t)(next_chunk - entry->first_chunk) *
            entry->samples_per_chunk;
        if (mapped_samples > demux->num_samples)
            return false;
    }
    if (mapped_samples != demux->num_samples)
        return false;
    for (i = 0; i < demux->num_stss; i++)
    {
        if (demux->sync_samples[i] == 0 ||
            demux->sync_samples[i] > demux->num_samples ||
            (i > 0 && demux->sync_samples[i] <=
                      demux->sync_samples[i - 1]))
            return false;
    }
    return true;
}

static uint32_t video_pts_ms(const struct mp4v_demux_res *demux,
                             const struct video_timing *timing)
{
    if (demux->timescale == 0)
        return 0;
    return (uint32_t)(timing->ticks * 1000u / demux->timescale);
}

static void video_timing_advance(const struct mp4v_demux_res *demux,
                                 struct video_timing *timing)
{
    const struct mp4v_stts_entry *entry;

    if (timing->run >= demux->num_stts)
        return;
    entry = &demux->stts[timing->run];
    timing->ticks += entry->sample_delta;
    timing->in_run++;
    if (timing->in_run >= entry->sample_count)
    {
        timing->run++;
        timing->in_run = 0;
    }
}

static uint32_t video_duration_ms(const struct mp4v_demux_res *demux)
{
    uint64_t ticks = 0;
    uint32_t i;

    if (demux->timescale == 0)
        return 0;
    for (i = 0; i < demux->num_stts; i++)
        ticks += (uint64_t)demux->stts[i].sample_count *
                 demux->stts[i].sample_delta;
    return (uint32_t)(ticks * 1000u / demux->timescale);
}

static void video_timing_for_sample(const struct mp4v_demux_res *demux,
                                    uint32_t sample,
                                    struct video_timing *timing)
{
    uint32_t remaining = sample;

    rb->memset(timing, 0, sizeof(*timing));
    while (timing->run < demux->num_stts)
    {
        const struct mp4v_stts_entry *entry =
            &demux->stts[timing->run];

        if (remaining < entry->sample_count)
        {
            timing->in_run = remaining;
            timing->ticks += (uint64_t)remaining * entry->sample_delta;
            return;
        }
        timing->ticks += (uint64_t)entry->sample_count *
                         entry->sample_delta;
        remaining -= entry->sample_count;
        timing->run++;
    }
}

static uint32_t video_sample_for_ms(const struct mp4v_demux_res *demux,
                                    uint32_t target_ms,
                                    struct video_timing *timing)
{
    uint64_t target_ticks;
    uint64_t ticks = 0;
    uint32_t sample = 0;
    uint32_t run;

    if (demux->timescale == 0)
    {
        rb->memset(timing, 0, sizeof(*timing));
        return 0;
    }
    target_ticks = (uint64_t)target_ms * demux->timescale / 1000u;
    for (run = 0; run < demux->num_stts; run++)
    {
        const struct mp4v_stts_entry *entry = &demux->stts[run];
        uint64_t run_ticks = (uint64_t)entry->sample_count *
                             entry->sample_delta;

        if (target_ticks < ticks + run_ticks)
        {
            uint32_t in_run = entry->sample_delta == 0 ? 0 :
                (uint32_t)((target_ticks - ticks) / entry->sample_delta);

            if (in_run >= entry->sample_count)
                in_run = entry->sample_count - 1;
            sample += in_run;
            break;
        }
        ticks += run_ticks;
        sample += entry->sample_count;
    }
    if (sample >= demux->num_samples)
        sample = demux->num_samples - 1;
    while (sample > 0 && !mp4v_is_keyframe(demux, sample))
        sample--;
    video_timing_for_sample(demux, sample, timing);
    return sample;
}

static void video_resume_filename(const char *path, char *filename,
                                  size_t size, uint32_t *crc_out)
{
    uint32_t crc = rb->crc_32(path, rb->strlen(path), 0xffffffff);

    rb->snprintf(filename, size, VIDEO_RESUME_FILE, (unsigned long)crc);
    if (crc_out != NULL)
        *crc_out = crc;
}

static uint32_t video_resume_load(const char *path, uint32_t total_samples)
{
    struct video_resume_record record;
    char filename[MAX_PATH];
    uint32_t crc;
    int fd;

    video_resume_filename(path, filename, sizeof(filename), &crc);
    fd = rb->open(filename, O_RDONLY);
    if (fd < 0)
        return 0;
    if (rb->read(fd, &record, sizeof(record)) != sizeof(record))
    {
        rb->close(fd);
        return 0;
    }
    rb->close(fd);
    if (record.magic != VIDEO_RESUME_MAGIC || record.path_crc != crc ||
        record.total_frames != (int32_t)total_samples || record.frame <= 0 ||
        record.frame >= (int32_t)(total_samples * 95u / 100u))
        return 0;
    return (uint32_t)record.frame;
}

static void video_resume_save(const char *path, uint32_t sample,
                              uint32_t total_samples)
{
    struct video_resume_record record;
    char filename[MAX_PATH];
    uint32_t crc;
    int fd;

    video_resume_filename(path, filename, sizeof(filename), &crc);
    if (sample == 0 || sample >= total_samples * 95u / 100u)
    {
        rb->remove(filename);
        return;
    }
    rb->mkdir(PLUGIN_APPS_DATA_DIR);
    record.magic = VIDEO_RESUME_MAGIC;
    record.path_crc = crc;
    record.frame = (int32_t)sample;
    record.total_frames = (int32_t)total_samples;
    fd = rb->open(filename, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    (void)rb->write(fd, &record, sizeof(record));
    rb->close(fd);
}

static void video_resume_clear(const char *path)
{
    char filename[MAX_PATH];

    video_resume_filename(path, filename, sizeof(filename), NULL);
    rb->remove(filename);
}

static void video_volume_change(int delta)
{
    int minimum = rb->sound_min(SOUND_VOLUME);
    int maximum = rb->sound_max(SOUND_VOLUME);
    int volume = rb->global_status->volume + delta;

    if (volume < minimum)
        volume = minimum;
    if (volume > maximum)
        volume = maximum;
    if (volume != rb->global_status->volume)
        rb->sound_set(SOUND_VOLUME, volume);
}

static void video_set_paused(bool pause, bool *paused, long *start_tick,
                             long *pause_started, bool have_audio,
                             bool *cpu_boosted)
{
    if (pause == *paused)
        return;
    if (pause)
    {
        *paused = true;
        *pause_started = (*rb->current_tick);
        if (have_audio)
        {
            video_audio_pause();
            video_pcm_pause(true);
        }
        if (*cpu_boosted)
        {
            rb->cpu_boost(false);
            *cpu_boosted = false;
        }
    }
    else
    {
        if (!*cpu_boosted)
        {
            rb->cpu_boost(true);
            *cpu_boosted = true;
        }
        *paused = false;
        *start_tick += (*rb->current_tick) - *pause_started;
        if (have_audio)
        {
            video_audio_resume();
            video_pcm_pause(false);
        }
    }
}

/* the software player's, to save its figures before the USB screen */
static void (*video_before_usb)(void);

static enum video_input_action video_input(bool *paused, long *start_tick,
                                           long *pause_started,
                                           bool have_audio,
                                           bool *cpu_boosted,
                                           long *overlay_until,
                                           bool *redraw)
{
    int action = rb->get_action(CONTEXT_WPS, TIMEOUT_NOBLOCK);

    *redraw = false;
    if (action == ACTION_NONE)
        return VIDEO_INPUT_NONE;
    if (action == ACTION_WPS_MENU)
        return VIDEO_INPUT_MENU;
    if (action == ACTION_WPS_STOP)
        return VIDEO_INPUT_EXIT;
    if (action == ACTION_WPS_VOLUP)
    {
        video_volume_change(1);
        *overlay_until = (*rb->current_tick) + VIDEO_OSD_SHOW_TICKS;
        *redraw = true;
        return VIDEO_INPUT_NONE;
    }
    if (action == ACTION_WPS_VOLDOWN)
    {
        video_volume_change(-1);
        *overlay_until = (*rb->current_tick) + VIDEO_OSD_SHOW_TICKS;
        *redraw = true;
        return VIDEO_INPUT_NONE;
    }
    if (action == ACTION_WPS_SKIPPREV || action == ACTION_WPS_SEEKBACK)
        return VIDEO_INPUT_SEEK_BACK;
    if (action == ACTION_WPS_SKIPNEXT || action == ACTION_WPS_SEEKFWD)
        return VIDEO_INPUT_SEEK_FORWARD;
    if (action == ACTION_WPS_PLAY)
    {
        video_set_paused(!*paused, paused, start_tick, pause_started,
                         have_audio, cpu_boosted);
        *overlay_until = (*rb->current_tick) + VIDEO_OSD_SHOW_TICKS;
        *redraw = true;
    }
    if (action == SYS_USB_CONNECTED && video_before_usb)
        video_before_usb();
    if (rb->default_event_handler(action) == SYS_USB_CONNECTED)
        return VIDEO_INPUT_USB;
    return VIDEO_INPUT_NONE;
}

enum video_menu_item
{
    VIDEO_MENU_RESUME = 0,
    VIDEO_MENU_QUIT,
};

static enum video_input_action video_show_menu(
    bool *paused, long *start_tick, long *pause_started, bool have_audio,
    bool *cpu_boosted, long *overlay_until, bool *redraw)
{
    bool resume_after = !*paused;
    int selection;

    MENUITEM_STRINGLIST(menu, "H.264 Player", NULL,
                        ID2P(LANG_RESUME_PLAYBACK),
                        ID2P(LANG_MENU_QUIT));

    video_set_paused(true, paused, start_tick, pause_started, have_audio,
                     cpu_boosted);
    rb->button_clear_queue();
    selection = rb->do_menu(&menu, NULL, NULL, false);
    rb->button_clear_queue();
    if (selection == MENU_ATTACHED_USB)
        return VIDEO_INPUT_USB;
    if (selection == VIDEO_MENU_QUIT)
        return VIDEO_INPUT_EXIT;
    if (resume_after)
        video_set_paused(false, paused, start_tick, pause_started,
                         have_audio, cpu_boosted);
    *overlay_until = (*rb->current_tick) + VIDEO_OSD_SHOW_TICKS;
    *redraw = true;
    return VIDEO_INPUT_NONE;
}

static void video_scale_plane(uint8_t *destination, int destination_stride,
                              int destination_width, int destination_height,
                              const uint8_t *source, int source_stride,
                              int source_width, int source_height)
{
    uint32_t source_y = 0;
    uint32_t step_y;
    uint32_t step_x;
    int row;

    if (destination_width <= 0 || destination_height <= 0 ||
        source_width <= 0 || source_height <= 0)
        return;
    step_x = ((uint32_t)source_width << 16) / destination_width;
    step_y = ((uint32_t)source_height << 16) / destination_height;
    for (row = 0; row < destination_height; row++)
    {
        const uint8_t *source_row = source +
            (source_y >> 16) * source_stride;
        uint8_t *destination_row = destination +
            row * destination_stride;
        uint32_t source_x = 0;
        int column;

        for (column = 0; column < destination_width; column++)
        {
            destination_row[column] = source_row[source_x >> 16];
            source_x += step_x;
        }
        source_y += step_y;
    }
}

static uint8_t video_clamp_yuv(int value)
{
    if (value < 0)
        return 0;
    if (value > 255)
        return 255;
    return (uint8_t)value;
}

static void video_yuv_color(int red, int green, int blue,
                            uint8_t *y, uint8_t *u, uint8_t *v)
{
    *y = video_clamp_yuv(
        ((66 * red + 129 * green + 25 * blue + 128) >> 8) + 16);
    *u = video_clamp_yuv(
        ((-38 * red - 74 * green + 112 * blue + 128) >> 8) + 128);
    *v = video_clamp_yuv(
        ((112 * red - 94 * green - 18 * blue + 128) >> 8) + 128);
}

static void video_yuv_pixel(uint8_t * const *planes, int x, int y,
                            int red, int green, int blue)
{
    uint8_t py;
    uint8_t pu;
    uint8_t pv;

    if (x < 0 || x >= LCD_WIDTH || y < 0 || y >= LCD_HEIGHT)
        return;
    if (planes[1] == NULL)
    {
        /* the software player's, in the screen's format */
        ((uint16_t *)(void *)planes[0])[y * LCD_WIDTH + x] =
            (red >> 3) << 11 | (green >> 2) << 5 | blue >> 3;
        return;
    }
    video_yuv_color(red, green, blue, &py, &pu, &pv);
    planes[0][y * LCD_WIDTH + x] = py;
    planes[1][(y / 2) * (LCD_WIDTH / 2) + x / 2] = pu;
    planes[2][(y / 2) * (LCD_WIDTH / 2) + x / 2] = pv;
}

static void video_yuv_rect(uint8_t * const *planes, int x, int y,
                           int width, int height,
                           int red, int green, int blue)
{
    int row;
    int column;

    for (row = MAX(0, y); row < MIN(LCD_HEIGHT, y + height); row++)
        for (column = MAX(0, x);
             column < MIN(LCD_WIDTH, x + width); column++)
            video_yuv_pixel(planes, column, row, red, green, blue);
}

static int video_yuv_text_width(const char *text)
{
    struct font *font = rb->font_get(FONT_SYSFIXED);
    int width = 0;

    if (font == NULL)
        return 0;
    while (*text != '\0')
        width += rb->font_get_width(font, (unsigned char)*text++);
    return width;
}

static void video_yuv_text(uint8_t * const *planes, int x, int y,
                           const char *text,
                           int red, int green, int blue)
{
    struct font *font = rb->font_get(FONT_SYSFIXED);

    if (font == NULL || font->depth != 0)
        return;
    while (*text != '\0' && x < LCD_WIDTH)
    {
        unsigned char ch = *text++;
        int glyph_width = rb->font_get_width(font, ch);
        const unsigned char *bits = rb->font_get_bits(font, ch);
        int column;

        for (column = 0; column < glyph_width; column++)
        {
            const unsigned char *source = bits + column;
            int row;

            for (row = 0; row < (int)font->height; row++)
                if (source[(row >> 3) * glyph_width] &
                    (1u << (row & 7)))
                    video_yuv_pixel(planes, x + column, y + row,
                                    red, green, blue);
        }
        x += glyph_width;
    }
}

static void video_time_text(uint32_t milliseconds, char *text, size_t size)
{
    uint32_t seconds = milliseconds / 1000u;

    if (seconds >= 3600u)
        rb->snprintf(text, size, "%lu:%02lu:%02lu",
                 (unsigned long)(seconds / 3600u),
                 (unsigned long)((seconds / 60u) % 60u),
                 (unsigned long)(seconds % 60u));
    else
        rb->snprintf(text, size, "%lu:%02lu",
                 (unsigned long)(seconds / 60u),
                 (unsigned long)(seconds % 60u));
}

static void video_draw_status_icon(uint8_t * const *planes, int x, int y,
                                   bool paused)
{
    int row;

    if (paused)
    {
        video_yuv_rect(planes, x, y, 2, 9, 255, 255, 255);
        video_yuv_rect(planes, x + 5, y, 2, 9, 255, 255, 255);
        return;
    }
    for (row = 0; row < 9; row++)
    {
        int width = row <= 4 ? row + 1 : 9 - row;

        video_yuv_rect(planes, x, y + row, width, 1, 255, 255, 255);
    }
}

static void video_draw_overlay(uint8_t * const *planes, bool paused,
                               uint32_t position_ms, uint32_t duration_ms,
                               bool visible)
{
    char current[20];
    char duration[20];
    char volume[20];
    char minimum_volume[20];
    const char *unit = rb->sound_unit(SOUND_VOLUME);
    int top = LCD_HEIGHT - VIDEO_OSD_ROWS;
    int bar_x = 2;
    int bar_y = top + 21;
    int bar_height = 8;
    int volume_right = LCD_WIDTH - 2;
    int volume_field_width;
    int volume_width;
    int space_width;
    int bar_width;
    int fill_width;
    int duration_width;

    if (!visible)
        return;

    video_time_text(position_ms, current, sizeof(current));
    video_time_text(duration_ms, duration, sizeof(duration));
    rb->snprintf(volume, sizeof(volume), "%d%s",
             rb->sound_val2phys(SOUND_VOLUME, rb->global_status->volume), unit);
    rb->snprintf(minimum_volume, sizeof(minimum_volume), "%d%s",
             rb->sound_val2phys(SOUND_VOLUME,
                                rb->sound_min(SOUND_VOLUME)), unit);
    volume_field_width = video_yuv_text_width(minimum_volume);
    volume_width = video_yuv_text_width(volume);
    space_width = video_yuv_text_width(" ");
    bar_width = volume_right - volume_field_width - space_width - bar_x;
    fill_width = duration_ms == 0 ? 0 :
        (int)((uint64_t)MIN(position_ms, duration_ms) *
              (bar_width - 2) / duration_ms);
    duration_width = video_yuv_text_width(duration);

    /* Match MPEG player's raised purple OSD and element placement. */
    video_yuv_rect(planes, 0, top, LCD_WIDTH, VIDEO_OSD_ROWS, 115, 117, 189);
    video_yuv_rect(planes, 0, top, LCD_WIDTH, 1, 220, 221, 239);
    video_yuv_rect(planes, 0, top + 1, LCD_WIDTH, 1, 159, 160, 210);
    video_yuv_rect(planes, 0, LCD_HEIGHT - 2, LCD_WIDTH, 1, 93, 95, 153);
    video_yuv_rect(planes, 0, LCD_HEIGHT - 1, LCD_WIDTH, 1, 57, 58, 94);
    video_yuv_text(planes, bar_x, top + 6, current, 255, 255, 255);
    video_yuv_text(planes, bar_x + bar_width - duration_width, top + 6,
                   duration, 255, 255, 255);
    video_draw_status_icon(planes,
                           bar_x + (bar_width - 7) / 2,
                           top + 5, paused);
    video_yuv_rect(planes, bar_x, bar_y, bar_width, bar_height,
                   255, 255, 255);
    video_yuv_rect(planes, bar_x + 1, bar_y + 1,
                   bar_width - 2, bar_height - 2, 0, 0, 0);
    video_yuv_rect(planes, bar_x + 1, bar_y + 1,
                   fill_width, bar_height - 2, 255, 255, 255);
    video_yuv_text(planes, volume_right - volume_width, bar_y,
                   volume, 255, 255, 255);
}

/* where a picture of that size goes on the screen, all of it, as large as
 * fits */
static void video_fit(int width, int height, int *x, int *y,
                      int *draw_width, int *draw_height)
{
    *draw_width = LCD_WIDTH;
    *draw_height = (int)((int64_t)height * LCD_WIDTH / width);
    if (*draw_height > LCD_HEIGHT)
    {
        *draw_height = LCD_HEIGHT;
        *draw_width = (int)((int64_t)width * LCD_HEIGHT / height);
    }
    *draw_width &= ~1;
    *draw_height &= ~1;
    *x = ((LCD_WIDTH - *draw_width) / 2) & ~1;
    *y = ((LCD_HEIGHT - *draw_height) / 2) & ~1;
}

/* A picture to the screen by the display compositor, which reads it where it
 * is, till video_hw_finish() or the next that's shown. overlay: a screen in
 * RGB565 with the bar drawn in it, read as long, or NULL. 0, or less than 0
 * for one it doesn't show: HW_VIDEO_DISPLAY_BUSY for now, else not at all,
 * as with the video output on, and the CPU is to draw it. */
static int video_hw_present(const uint8_t *y, const uint8_t *cb,
                            const uint8_t *cr, int width, int height,
                            int stride, const uint8_t *overlay)
{
    struct hw_video_frame f;
    int left, top, w, h;

    rb->memset(&f, 0, sizeof(f));
    f.plane[0] = y;
    f.plane[1] = cb;
    f.plane[2] = cr;
    f.stride[0] = stride;
    f.stride[1] = f.stride[2] = stride / 2;
    f.width = width & ~1;
    f.height = height & ~1;
    f.format = HW_VIDEO_I420;
    video_fit(width, height, &left, &top, &w, &h);
    if (overlay)
        overlay += (LCD_HEIGHT - VIDEO_OSD_ROWS) * LCD_WIDTH * 2;
    rb->hw_video_display->set_overlay(
        (const uint16_t *)(const void *)overlay,
        LCD_HEIGHT - VIDEO_OSD_ROWS, VIDEO_OSD_ROWS);
    return rb->hw_video_display->present(&f, left, top, w, h);
}

static void video_hw_finish(void)
{
    rb->hw_video_display->finish();
}

static void video_draw_frame(const uint8_t *y, const uint8_t *cb,
                             const uint8_t *cr, int width, int height,
                             int stride, uint8_t *scaled, bool paused,
                             uint32_t position_ms, uint32_t duration_ms,
                             bool overlay_visible)
{
    unsigned char *planes[3];
    int draw_width;
    int draw_height;
    int x;
    int y_pos;

    if (y == NULL || cb == NULL || cr == NULL || scaled == NULL ||
        width <= 0 || height <= 0 || stride < width)
        return;

    /* the one before off the screen's way, and its bar free to draw in */
    video_hw_finish();
    planes[0] = scaled;
    planes[1] = planes[2] = NULL;
    video_draw_overlay(planes, paused, position_ms, duration_ms,
                       overlay_visible);
    if (video_hw_present(y, cb, cr, width, height, stride,
                         overlay_visible ? scaled : NULL) == 0)
        return;

    video_fit(width, height, &x, &y_pos, &draw_width, &draw_height);
    planes[1] = scaled + LCD_WIDTH * LCD_HEIGHT;
    planes[2] = planes[1] + LCD_WIDTH * LCD_HEIGHT / 4;
    rb->memset(planes[0], 16, LCD_WIDTH * LCD_HEIGHT);
    rb->memset(planes[1], 128, LCD_WIDTH * LCD_HEIGHT / 4);
    rb->memset(planes[2], 128, LCD_WIDTH * LCD_HEIGHT / 4);
    video_scale_plane(planes[0] + y_pos * LCD_WIDTH + x, LCD_WIDTH,
                      draw_width, draw_height, y, stride, width, height);
    video_scale_plane(planes[1] + (y_pos / 2) * (LCD_WIDTH / 2) + x / 2,
                      LCD_WIDTH / 2, draw_width / 2, draw_height / 2,
                      cb, stride / 2, width / 2, height / 2);
    video_scale_plane(planes[2] + (y_pos / 2) * (LCD_WIDTH / 2) + x / 2,
                      LCD_WIDTH / 2, draw_width / 2, draw_height / 2,
                      cr, stride / 2, width / 2, height / 2);
    video_draw_overlay(planes, paused, position_ms, duration_ms,
                       overlay_visible);
    rb->lcd_blit_yuv(planes, 0, 0, LCD_WIDTH, 0, 0,
                 LCD_WIDTH, LCD_HEIGHT);
}

static void video_redraw_frame(struct vpu_h264 *decoder, uint8_t *scaled,
                               bool paused, uint32_t position_ms,
                               uint32_t duration_ms, bool overlay_visible)
{
    const uint8_t *frame_y;
    const uint8_t *frame_cb;
    const uint8_t *frame_cr;
    int width;
    int height;
    int stride;

    rb->hw_h264->get_frame(decoder, &frame_y, &frame_cb, &frame_cr,
                       &width, &height, &stride);
    video_draw_frame(frame_y, frame_cb, frame_cr, width, height, stride,
                     scaled, paused, position_ms, duration_ms,
                     overlay_visible);
}

/* ---- Main profile: the software decoder ----
 *
 * Pictures are decoded ahead into a queue, so those that take long are made up
 * for by those that don't. They stay where they were decoded, for the display
 * compositor to show from there: the CPU neither scales nor copies them. Only
 * when it can't, as with the video output on, are they drawn by the CPU, as
 * they are shown. With too little memory for a queue of those, it is of
 * pictures already of the screen's size and format, by the CPU. The queue is
 * shown from the decoder's row callback as well, on time while a picture is
 * decoded. When it runs low the pictures no other refers to go without
 * deblocking, and when late without decoding. */

#define SW_FRAME_BYTES      (LCD_WIDTH * LCD_HEIGHT * 2)
#define SW_QUEUE_MAX        96
#define SW_QUEUE_MIN        4
#define SW_HELD_MIN         32      /* as they were decoded; else drawn ones */
#define SW_KEEP_FREE        (256 * 1024)
#define SW_SCREEN_US        23800   /* a picture's way to the screen */
/* A number of seconds in it: the next video plays for that long, with two
 * skips forward and one back, to test without a hand on the iPod. */
#define SW_TEST_FILE        ROCKBOX_DIR "/h264-test-seconds.txt"
#define SW_LOG_FILE         ROCKBOX_DIR "/h264-stats.txt"

struct sw_stats
{
    uint32_t decoded, fast, skipped, shown, dropped, damaged;
    uint32_t blit_max_us, slow_blits;   /* those over 3 ms */
    uint32_t gap_ms, gaps;      /* the longest, and those over 70 ms */
    int least;                  /* the emptiest the queue was */
    uint32_t decode_us, scale_us, blit_us, other_us, read_us;
    uint32_t decode_max_us;
    uint32_t start_us, end_us;
    uint32_t composed;          /* of those shown, by the compositor */
    uint32_t busy;              /* times it wasn't done with the one before */
};

struct sw_player
{
    const struct mp4v_demux_res *demux;
    struct swh264 *decoder;
    bool held;                  /* the queue is of the decoder's pictures */
    struct swh264_frame queue[SW_QUEUE_MAX], on_screen;
    uint8_t *frames;            /* or of these */
    uint32_t pts[SW_QUEUE_MAX];
    int size, head, count;
    uint8_t *window;            /* of the file */
    uint32_t window_at, window_len;
    int fd;
    /* where the sample after the one read last is: next in its chunk, of
       those left there, in chunks of a run of the file's table */
    uint32_t next_sample, next_offset, chunk_left, chunk, run;
    bool audio_master, paused;
    bool have_frame, overlay_drawn;
    long start_tick;
    long overlay_until;
    uint32_t displayed_ms, duration_ms;
    size_t room;                /* that the copies and the queue have */
    uint8_t *copies;            /* two, for the overlay */
    int copy;
    uint32_t sent_us;           /* the last picture, to the screen */
    int owed;                   /* pictures to leave out, in 256ths */
    bool filling;               /* the queue, after a seek */
    uint8_t *last;              /* the queue's picture on the screen */
    uint32_t aside_us;          /* taken in the row callback */
    bool logged;
    struct sw_stats stats;
};

/* ---- the video chip, for the decoder ---- */

static struct vpu_h264 *sw_chip;

static int sw_chip_start(void *arg, const struct swh264_picture *s)
{
    struct hw_h264_picture p;
    int i, k;

    (void)arg;
    rb->memset(&p, 0, sizeof(p));
    p.data = s->data;
    p.size = s->size;
    p.type = s->intra ? 2 : 0;
    p.qp = s->qp;
    p.chroma_qp_offset = s->chroma_qp_offset;
    p.deblock_idc = s->deblock_idc;
    p.alpha_div2 = s->alpha_div2;
    p.beta_div2 = s->beta_div2;
    p.width_mbs = s->width_mbs;
    p.height_mbs = s->height_mbs;
    p.stride = s->stride;
    p.num_refs = s->num_refs;
    for (k = 0; k < 3; k++)
    {
        p.out[k] = s->out[k];
        for (i = 0; i < s->num_refs; i++)
            p.ref[i][k] = s->ref[i][k];
    }
    rb->commit_discard_dcache();
    return rb->hw_h264->submit(sw_chip, &p);
}

static int sw_chip_finish(void *arg)
{
    (void)arg;
    return rb->hw_h264->wait(sw_chip, HZ / 2, true);
}

static const struct swh264_chip sw_chip_calls =
    { sw_chip_start, sw_chip_finish, NULL };

static uint32_t sw_clock_ms(const struct sw_player *p)
{
    return p->audio_master ? video_pcm_get_clock_ms() :
        (uint32_t)(((*rb->current_tick) - p->start_tick) * 1000 / HZ);
}

/* The decoder's picture to the screen. False if the one before is still on its
 * way there, which it doesn't wait for. */
static bool sw_show(struct sw_player *p, const struct swh264_frame *f,
                    bool overlay)
{
    /* the bar, or all of the picture, in the one of the two that's not on its
       way to the screen */
    unsigned char *planes[3] =
        { p->copies + (p->copy ^ 1) * SW_FRAME_BYTES, NULL, NULL };
    int result;

    video_draw_overlay(planes, p->paused, p->displayed_ms, p->duration_ms,
                       overlay);
    result = video_hw_present(f->y, f->cb, f->cr, f->width, f->height,
                              f->stride, overlay ? planes[0] : NULL);
    if (result == HW_VIDEO_DISPLAY_BUSY)
    {
        p->stats.busy++;
        return false;
    }
    if (result < 0)
    {
        video_hw_finish();
        sw_rgb_frame((uint16_t *)(void *)planes[0], f);
        video_draw_overlay(planes, p->paused, p->displayed_ms,
                           p->duration_ms, overlay);
        rb->lcd_blit_yuv(planes, 0, 0, LCD_WIDTH, 0, 0, LCD_WIDTH,
                         LCD_HEIGHT);
    }
    else
        p->stats.composed++;
    if (result < 0 || overlay)
        p->copy ^= 1;
    p->overlay_drawn = overlay;
    p->sent_us = USEC_TIMER;
    return true;
}

/* the first of the queue off it, not shown */
static void sw_drop(struct sw_player *p)
{
    if (p->held)
        swh264_hold(&p->queue[p->head], false);
    p->head = (p->head + 1) % p->size;
    p->count--;
}

/* The one before is let go of only now: it was read till this one was
 * started. */
static void sw_on_screen(struct sw_player *p, const struct swh264_frame *f)
{
    if (p->on_screen.pic)
        swh264_hold(&p->on_screen, false);
    p->on_screen = *f;
}

/* 3:2 both ways: of three samples the first, and the average of the others */
static void sw_blit(struct sw_player *p, uint8_t *frame, bool overlay)
{
    /* no more planes: RGB565, sent from where it is */
    unsigned char *planes[3] = { frame, NULL, NULL };

    if (overlay)
    {
        /* over a copy, as the picture is wanted again without; of two, as
           the one before may still be on its way to the screen */
        p->copy ^= 1;
        planes[0] = p->copies + p->copy * SW_FRAME_BYTES;
        rb->memcpy(planes[0], frame, SW_FRAME_BYTES);
        video_draw_overlay(planes, p->paused, p->displayed_ms,
                           p->duration_ms, true);
    }
    rb->lcd_blit_yuv(planes, 0, 0, LCD_WIDTH, 0, 0, LCD_WIDTH, LCD_HEIGHT);
    p->overlay_drawn = overlay;
    p->sent_us = USEC_TIMER;
}

/* what is due to the screen; the slot shown last stays out of the queue */
static void sw_show_due(struct sw_player *p)
{
    uint32_t now, t, before;
    bool overlay;

    if (p->paused || p->count == 0)
        return;
    now = sw_clock_ms(p) + 2;
    if (p->pts[p->head] > now)
        return;
    /* the one before is still on its way: sending would wait for it, where
       the next can be decoded meanwhile */
    if (USEC_TIMER - p->sent_us < SW_SCREEN_US)
        return;
    /* one a little late is shown still: the ones after it can come sooner
       after another than they are due, and make up for it */
    while (p->count > 2 && p->pts[(p->head + 2) % p->size] <= now)
    {
        sw_drop(p);
        p->stats.dropped++;
    }
    t = USEC_TIMER;
    before = p->displayed_ms;
    p->displayed_ms = p->pts[p->head];
    overlay = TIME_BEFORE((*rb->current_tick), p->overlay_until);
    if (p->held)
    {
        if (!sw_show(p, &p->queue[p->head], overlay))
        {
            p->displayed_ms = before;
            return;
        }
        sw_on_screen(p, &p->queue[p->head]);
    }
    else
    {
        p->last = p->frames + p->head * SW_FRAME_BYTES;
        sw_blit(p, p->last, overlay);
    }
    if (p->have_frame)
    {
        uint32_t gap = p->displayed_ms - before;
        p->stats.gap_ms = MAX(p->stats.gap_ms, gap);
        p->stats.gaps += gap > 70;
    }
    p->have_frame = true;
    p->head = (p->head + 1) % p->size;
    p->count--;
    p->stats.shown++;
    t = USEC_TIMER - t;
    p->stats.blit_us += t;
    p->stats.blit_max_us = MAX(p->stats.blit_max_us, t);
    p->stats.slow_blits += t > 3000;
}

static void sw_row(void *arg)
{
    struct sw_player *p = arg;
    uint32_t t = USEC_TIMER;

    sw_show_due(p);
    rb->yield();
    rb->hang_ui_alive();
    rb->reset_poweroff_timer();     /* the sound isn't the iPod's own */
    p->aside_us += USEC_TIMER - t;
}

/* mp4v_get_sample_offset(), which looks through the table from its start, for
 * samples in turn: it may have thousands of runs */
static int sw_offset(struct sw_player *p, uint32_t sample, uint32_t *offset,
                     uint32_t *size)
{
    const struct mp4v_demux_res *m = p->demux;

    if (sample >= m->num_samples)
        return -1;
    if (sample == 0 || sample != p->next_sample)
    {
        uint32_t at = 0, n = 0, i;
        if (mp4v_get_sample_offset(m, sample, offset, size) < 0)
            return -1;
        for (i = 0; i < m->num_stsc; i++)
        {
            uint32_t end = i + 1 < m->num_stsc ?
                m->stsc[i + 1].first_chunk - 1 : m->num_stco;
            n = (end - (m->stsc[i].first_chunk - 1)) *
                m->stsc[i].samples_per_chunk;
            if (at + n > sample)
                break;
            at += n;
        }
        if (i == m->num_stsc)
            return -1;
        n = m->stsc[i].samples_per_chunk;
        p->run = i;
        p->chunk = m->stsc[i].first_chunk - 1 + (sample - at) / n;
        p->chunk_left = n - (sample - at) % n;
    }
    else
    {
        if (p->chunk_left == 0)
        {
            p->chunk++;
            if (p->run + 1 < m->num_stsc &&
                p->chunk >= m->stsc[p->run + 1].first_chunk - 1)
                p->run++;
            if (p->chunk >= m->num_stco)
                return -1;
            p->chunk_left = m->stsc[p->run].samples_per_chunk;
            p->next_offset = m->chunk_offsets[p->chunk];
        }
        *offset = p->next_offset;
        *size = m->sample_sizes[sample];
    }
    p->chunk_left--;
    p->next_offset = *offset + *size;
    p->next_sample = sample + 1;
    return 0;
}

/* the sample in the window of the file; NULL if it can't be read */
static const uint8_t *sw_read(struct sw_player *p, uint32_t sample,
                              uint32_t *size)
{
    uint32_t offset, t;
    ssize_t got;

    if (sw_offset(p, sample, &offset, size) < 0 || *size == 0 ||
        *size > VIDEO_READ_BUFFER / 2)
        return NULL;
    if (offset < p->window_at ||
        offset + *size > p->window_at + p->window_len)
    {
        t = USEC_TIMER;
        p->window_at = offset & ~511u;
        p->window_len = 0;
        if (rb->lseek(p->fd, p->window_at, SEEK_SET) < 0)
            return NULL;
        /* in parts: each lets the audio have its turn */
        while (p->window_len < VIDEO_READ_BUFFER)
        {
            got = rb->read(p->fd, p->window + p->window_len, 64 * 1024);
            if (got <= 0)
                break;
            p->window_len += got;
            if (p->decoder)
                sw_show_due(p);
            rb->yield();
        }
        p->stats.read_us += USEC_TIMER - t;
        if (offset + *size > p->window_at + p->window_len)
        {
            p->window_len = 0;
            return NULL;
        }
    }
    return p->window + (offset - p->window_at);
}

static uint32_t sw_pts_ms(const struct sw_player *p, uint32_t sample)
{
    struct video_timing timing;
    if (sample >= p->demux->num_samples)
        sample = p->demux->num_samples - 1;
    video_timing_for_sample(p->demux, sample, &timing);
    return video_pts_ms(p->demux, &timing);
}

/* decode sample, of the group whose keyframe is first, and queue what comes */
static int sw_decode(struct sw_player *p, uint32_t sample, uint32_t first,
                     int flags)
{
    uint32_t size, t;
    const uint8_t *data = sw_read(p, sample, &size);
    int result;

    if (!data)
    {
        p->stats.damaged++;
        return -1;
    }
    p->aside_us = 0;
    t = USEC_TIMER;
    result = swh264_decode(p->decoder, data, size, first, flags);
    t = USEC_TIMER - t - p->aside_us;
    p->stats.decode_us += t;
    p->stats.other_us += p->aside_us;
    if (t > p->stats.decode_max_us)
        p->stats.decode_max_us = t;
    if (result > 0)
        p->stats.decoded++;
    else if (result == 0)
        p->stats.skipped++;
    else
        p->stats.damaged++;
    if (flags & SWH264_FAST_NONREF)
        p->stats.fast++;
    return result;
}

/* Whether to do without the next picture, if no other needs it. The emptier
 * the queue the more are left out, evenly between the others: as many as it
 * takes to keep up and no more, where the queue then stays as it is. It may
 * be short at the start, before it has filled once. */
static bool sw_leave_out(struct sw_player *p)
{
    int most = p->filling ? p->size / 5 : p->size / 2;
    int least = p->filling ? 2 : p->size / 8;

    if (!p->filling)
        p->stats.least = MIN(p->stats.least, p->count);
    if (p->count >= p->size * 3 / 4)
        p->filling = false;
    if (p->paused || p->count >= most)
        p->owed = 0;
    else
        p->owed += (most - p->count) * 256 / (most - least);
    if (p->owed > 512)
        p->owed = 512;
    return p->owed >= 256;
}

static void sw_collect(struct sw_player *p, bool flush)
{
    struct swh264_frame f;

    /* one slot is on the screen, for the overlay */
    while (p->count < p->size - 1 &&
           swh264_get_frame(p->decoder, flush, &f))
    {
        int slot;
        uint32_t t;
        sw_show_due(p);
        slot = (p->head + p->count) % p->size;
        t = USEC_TIMER;
        if (p->held)
        {
            swh264_hold(&f, true);
            p->queue[slot] = f;
        }
        else
            sw_rgb_frame((uint16_t *)(void *)(p->frames +
                                              slot * SW_FRAME_BYTES), &f);
        p->pts[slot] = sw_pts_ms(p, f.tag + f.order);
        p->count++;
        p->stats.scale_us += USEC_TIMER - t;
    }
}

static void sw_log(const struct sw_player *p, const char *title)
{
    const struct sw_stats *s = &p->stats;
    uint32_t n = MAX(s->decoded, 1), m = MAX(s->shown, 1);
    uint32_t wall = (s->end_us - s->start_us) / 1000;
    int fd = rb->open(SW_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0666);

    if (fd < 0)
        return;
    rb->fdprintf(fd, "%s: %dx%d, %lu ms, queue %d\n", title,
                 p->demux->width, p->demux->height, (unsigned long)wall,
                 p->size);
    rb->fdprintf(fd, "  decoded %lu (fast %lu) skipped %lu damaged %lu "
                 "shown %lu dropped %lu; longest gap %lu ms, over 70: %lu; "
                 "least queued %d; slow to the screen %lu, most %lu us\n",
                 (unsigned long)s->decoded, (unsigned long)s->fast,
                 (unsigned long)s->skipped, (unsigned long)s->damaged,
                 (unsigned long)s->shown, (unsigned long)s->dropped,
                 (unsigned long)s->gap_ms, (unsigned long)s->gaps, s->least,
                 (unsigned long)s->slow_blits, (unsigned long)s->blit_max_us);
    rb->fdprintf(fd, "  us a picture: decode %lu (most %lu) scale %lu "
                 "blit %lu; read %lu ms, rows' callback %lu ms in all\n",
                 (unsigned long)(s->decode_us / n),
                 (unsigned long)s->decode_max_us,
                 (unsigned long)(s->scale_us / n),
                 (unsigned long)(s->blit_us / m),
                 (unsigned long)(s->read_us / 1000),
                 (unsigned long)(s->other_us / 1000));
    rb->fdprintf(fd, "  by the compositor %lu, busy %lu; held %d\n",
                 (unsigned long)s->composed, (unsigned long)s->busy,
                 (int)p->held);
    rb->close(fd);
}

static struct sw_player player;

static void sw_log_played(void)
{
    struct sw_player *p = &player;

    if (p->logged)
        return;
    p->logged = true;
    if (p->stats.end_us == 0)
        p->stats.end_us = USEC_TIMER;
    sw_log(p, "played");
}

#ifdef CPU_ARM
/* The memory's speed, which the decoder's is most of: ns for each 32 bytes
 * (a cache line), over a megabyte of the queue's room. */
#define SW_BENCH_BYTES      (1024 * 1024)

static uint32_t sw_bench_read(const uint8_t *b, int step, uint32_t bytes)
{
    uint32_t lines = bytes / 32, at = 0, i, t, x;

    rb->commit_discard_dcache();
    t = USEC_TIMER;
    for (i = 0; i < lines; i++)
    {
        asm volatile ("ldr %0, [%1, %2]\n\tmov %0, %0" : "=&r" (x)
                      : "r" (b), "r" (at));
        at = (at + step) & (SW_BENCH_BYTES - 1);
    }
    t = USEC_TIMER - t;
    return (uint32_t)((uint64_t)t * 1000 / lines);
}

static uint32_t sw_bench_write(uint8_t *b, int kind)
{
    uint8_t *e = b + SW_BENCH_BYTES;
    uint32_t t;

    rb->commit_discard_dcache();
    t = USEC_TIMER;
    if (kind == 0)
        asm volatile ("1: strb r3, [%0], #1\n\tcmp %0, %1\n\tblo 1b"
                      : "+r" (b) : "r" (e) : "r3", "cc", "memory");
    else if (kind == 1)
        asm volatile ("1: str r3, [%0], #4\n\tcmp %0, %1\n\tblo 1b"
                      : "+r" (b) : "r" (e) : "r3", "cc", "memory");
    else
        asm volatile ("1: stmia %0!, {r2-r5}\n\tstmia %0!, {r2-r5}\n\t"
                      "cmp %0, %1\n\tblo 1b"
                      : "+r" (b) : "r" (e) : "r2", "r3", "r4", "r5", "cc",
                      "memory");
    t = USEC_TIMER - t;
    return (uint32_t)((uint64_t)t * 1000 / (SW_BENCH_BYTES / 32));
}

static void sw_bench(struct sw_player *p)
{
    uint8_t *b = p->frames;
    uint32_t n = 1000000, loop, line, column, bytes, words, multiple, copy;
    uint32_t busy_line, busy_words, cache, free_blit, late_blit;
    int fd;

    if (p->room < 2 * SW_BENCH_BYTES + 2 * SW_FRAME_BYTES)
        return;
    loop = USEC_TIMER;
    asm volatile ("1: subs %0, %0, #1\n\tbne 1b" : "+r" (n) : : "cc");
    loop = USEC_TIMER - loop;
    line = sw_bench_read(b, 32, SW_BENCH_BYTES);
    column = sw_bench_read(b, 544, SW_BENCH_BYTES);
    bytes = sw_bench_write(b, 0);
    words = sw_bench_write(b, 1);
    multiple = sw_bench_write(b, 2);
    rb->commit_discard_dcache();
    copy = USEC_TIMER;
    rb->memcpy(b + SW_BENCH_BYTES, b, SW_BENCH_BYTES);
    copy = (uint32_t)((uint64_t)(USEC_TIMER - copy) * 1000 /
                      (SW_BENCH_BYTES / 32));
    /* the same while the screen's DMA reads its picture */
    rb->memset(b, 0, SW_FRAME_BYTES);
    sw_blit(p, b, false);
    busy_line = sw_bench_read(b, 32, SW_BENCH_BYTES / 2);
    sw_blit(p, b, false);
    busy_words = sw_bench_write(b, 1);
    /* a picture's way to the screen: the second waits for the first */
    rb->sleep(HZ / 10);
    free_blit = USEC_TIMER;
    sw_blit(p, b, false);
    free_blit = USEC_TIMER - free_blit;
    late_blit = USEC_TIMER;
    sw_blit(p, b, false);
    late_blit = USEC_TIMER - late_blit;
    fd = rb->open(SW_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        return;
    rb->fdprintf(fd, "to the screen: %lu us, right after another %lu us\n",
                 (unsigned long)free_blit, (unsigned long)late_blit);
    asm volatile ("mrc p15, 0, %0, c0, c0, 1" : "=r" (cache));
    rb->fdprintf(fd, "cache %08lx\nmemory: %ld Hz, 1M loops %lu us; ns a line: read %lu, "
                 "down a column %lu; written by bytes %lu, words %lu, "
                 "fours %lu; copied %lu; with the screen's DMA read %lu, "
                 "words %lu\n",
                 (unsigned long)cache, *rb->cpu_frequency,
                 (unsigned long)loop,
                 (unsigned long)line, (unsigned long)column,
                 (unsigned long)bytes, (unsigned long)words,
                 (unsigned long)multiple, (unsigned long)copy,
                 (unsigned long)busy_line, (unsigned long)busy_words);
    rb->close(fd);
}
#else
#define sw_bench(p) ((void)(p))
#endif

static void sw_log_times(const struct swh264_times *t, uint32_t pictures)
{
    int fd = rb->open(SW_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        return;
    rb->fdprintf(fd, "  us a picture by stage: predict %lu deblock %lu "
                 "edges %lu wait %lu rest %lu\n",
                 (unsigned long)(t->us[SWH264_PREDICT] / pictures),
                 (unsigned long)(t->us[SWH264_DEBLOCK] / pictures),
                 (unsigned long)(t->us[SWH264_EDGES] / pictures),
                 (unsigned long)(t->us[SWH264_WAIT] / pictures),
                 (unsigned long)(t->us[SWH264_REST] / pictures));
    rb->close(fd);
}

/* a picture's checksums, to compare with the decoder's on a computer */
static void sw_check(int fd, const struct swh264_frame *f)
{
    uint32_t crc[3];
    int k, y;

    for (k = 0; k < 3; k++)
    {
        const uint8_t *s = k == 0 ? f->y : k == 1 ? f->cb : f->cr;
        int w = k ? f->width / 2 : f->width, h = k ? f->height / 2 : f->height;
        crc[k] = 0xffffffffu;
        for (y = 0; y < h; y++)
            crc[k] = rb->crc_32(s + y * (k ? f->stride / 2 : f->stride), w,
                                crc[k]);
    }
    rb->fdprintf(fd, "%08lx %08lx %08lx\n", (unsigned long)crc[0],
                 (unsigned long)crc[1], (unsigned long)crc[2]);
}

/* A file whose name has "speedtest" in it: as fast as it goes, without sound,
 * the first 300 pictures in each way, then the figures. */
static void sw_speed_test(struct sw_player *p)
{
    static const char * const names[3] =
        { "timed", "checked", "with the screen" };
    static struct swh264_times times;
    uint32_t fps10[3];
    int pass, crcs, shots;

    rb->splash(0, "Measuring the memory...");
    sw_bench(p);                /* writes over the queue's memory */
    if (p->held)
        swh264_add_extra(p->decoder, p->frames, p->size);
    crcs = rb->open(ROCKBOX_DIR "/h264-check.txt",
                    O_WRONLY | O_CREAT | O_TRUNC, 0666);
    shots = rb->open(ROCKBOX_DIR "/h264-shots.rgb",
                     O_WRONLY | O_CREAT | O_TRUNC, 0666);

    for (pass = 0; pass < 3; pass++)
    {
        uint32_t sample, first = 0;
        uint32_t end = MIN(p->demux->num_samples, 300);

        rb->splashf(0, "Speed test %d of 3...", pass + 1);
        rb->memset(&p->stats, 0, sizeof(p->stats));
        swh264_reset(p->decoder);
        p->head = p->count = 0;
        sw_read(p, 0, &sample);
        p->stats.read_us = 0;
#ifdef CPU_ARM
        if (pass == 0)
        {
            rb->memset(&times, 0, sizeof(times));
            times.timer = &TECNT;
            times.last = USEC_TIMER;
            swh264_set_times(p->decoder, &times);
        }
#endif
        p->stats.start_us = USEC_TIMER;
        for (sample = 0; sample < end; sample++)
        {
            struct swh264_frame f;
            rb->hang_ui_alive();    /* else it's taken for hung in 20 s */
            if (mp4v_is_keyframe(p->demux, sample))
                first = sample;
            sw_decode(p, sample, first, pass < 2 ? 0 : SWH264_FAST_NONREF);
            while (swh264_get_frame(p->decoder, false, &f))
            {
                uint32_t t = USEC_TIMER;
                uint8_t *frame;
                if (pass == 1 && crcs >= 0)
                    sw_check(crcs, &f);
                if (pass < 2)
                    continue;
                if (p->held)
                {
                    video_hw_finish();
                    swh264_hold(&f, true);
                    sw_show(p, &f, false);
                    sw_on_screen(p, &f);
                    p->stats.shown++;
                    p->stats.blit_us += USEC_TIMER - t;
                    continue;
                }
                frame = p->frames + (p->stats.shown & 1) * SW_FRAME_BYTES;
                sw_rgb_frame((uint16_t *)(void *)frame, &f);
                p->stats.scale_us += USEC_TIMER - t;
                t = USEC_TIMER;
                sw_blit(p, frame, false);
                p->stats.shown++;
                p->stats.blit_us += USEC_TIMER - t;
                if (p->stats.shown % 70 == 0 && shots >= 0)
                    rb->write(shots, frame, SW_FRAME_BYTES);
            }
        }
        p->stats.end_us = USEC_TIMER;
        swh264_set_times(p->decoder, NULL);
        fps10[pass] = (uint32_t)((uint64_t)end * 10000000u /
            MAX(p->stats.end_us - p->stats.start_us - p->stats.read_us, 1));
        sw_log(p, names[pass]);
        if (pass == 0)
            sw_log_times(&times, end);
    }
    rb->close(crcs);
    rb->close(shots);
    rb->button_clear_queue();
    rb->splashf(rb->usb_inserted() ? HZ * 2 : HZ * 20, "Full %lu.%lu fps\nFast %lu.%lu fps\n"
                "Fast + screen %lu.%lu fps",
                (unsigned long)(fps10[0] / 10), (unsigned long)(fps10[0] % 10),
                (unsigned long)(fps10[1] / 10), (unsigned long)(fps10[1] % 10),
                (unsigned long)(fps10[2] / 10),
                (unsigned long)(fps10[2] % 10));
}

static int sw_test_seconds(void)
{
    char text[8];
    int n, fd = rb->open(SW_TEST_FILE, O_RDONLY);
    if (fd < 0)
        return 0;
    n = rb->read(fd, text, sizeof(text) - 1);
    rb->close(fd);
    rb->remove(SW_TEST_FILE);
    text[MAX(n, 0)] = '\0';
    return rb->atoi(text);
}

/* the last keyframe at or before a sample */
static uint32_t sw_keyframe(const struct mp4v_demux_res *demux,
                            uint32_t sample)
{
    if (sample >= demux->num_samples)
        sample = demux->num_samples - 1;
    while (sample > 0 && !mp4v_is_keyframe(demux, sample))
        sample--;
    return sample;
}


/* as video_h264_play(), from when the file's tables are read */
static int video_sw_play(const char *filepath,
                         struct mp4v_demux_res *demux,
                         struct video_pool *pool, void *decoder_buffer,
                         size_t decoder_size, uint8_t *read_buffer,
                         void *audio_workspace,
                         size_t audio_workspace_size, void *pcm_buffer)
{
    struct sw_player *p = &player;
    struct video_timing timing;
    uint32_t sample, first, at_ms;
    long pause_started = 0;
    bool have_audio = false, cpu_boosted = true;
    enum video_input_action action = VIDEO_INPUT_NONE;
    size_t room;
    void *chip_buffer;
    long test_ticks, test_start;
    int test_step = 0;
    int result = -1;

    rb->memset(p, 0, sizeof(*p));
    sw_chip = NULL;
    p->demux = demux;
    p->fd = -1;
    p->window = read_buffer;
    p->duration_ms = video_duration_ms(demux);
    chip_buffer = video_pool_take(pool, rb->hw_h264->buf_size(
        (demux->width + 15) & ~15, (demux->height + 15) & ~15), 4096);
    if (chip_buffer == NULL)
    {
        rb->splash(HZ * 2, "Not enough video memory");
        return -1;
    }
    room = pool->end - pool->cursor;
    room = room > SW_KEEP_FREE ? room - SW_KEEP_FREE : 0;
    p->room = room & ~(size_t)31;
    p->frames = video_pool_take(pool, p->room, 32);
    if (p->frames == NULL || room < (SW_QUEUE_MIN + 2) * SW_FRAME_BYTES)
    {
        rb->splash(HZ * 2, "Not enough video memory");
        return -1;
    }
    sw_rgb_init();
    {
        int w = (demux->width + 15) & ~15, h = (demux->height + 15) & ~15;
        size_t size = rb->hw_h264->buf_size(w, h);
        sw_chip = rb->hw_h264->open(chip_buffer, size, w, h);
    }
    p->decoder = sw_chip ?
        swh264_open(decoder_buffer, decoder_size, demux->codecdata,
                    demux->codecdata_len, &sw_chip_calls) : NULL;
    if (p->decoder == NULL)
    {
        rb->splash(HZ * 2, "H.264 decoder init failed");
        if (sw_chip)
            rb->hw_h264->close(sw_chip);
        return -1;
    }
    /* two for the CPU to draw in, then the queue's */
    p->copies = p->frames;
    p->frames += 2 * SW_FRAME_BYTES;
    room = p->room - 2 * SW_FRAME_BYTES;
    p->size = MIN(room / swh264_extra_size(p->decoder), SW_QUEUE_MAX);
    p->held = p->size >= SW_HELD_MIN;
    if (!p->held)
        p->size = MIN(room / SW_FRAME_BYTES, SW_QUEUE_MAX);
    else if (!rb->strcasestr(filepath, "speedtest"))
        swh264_add_extra(p->decoder, p->frames, p->size);
    p->fd = rb->open(filepath, O_RDONLY);
    if (p->fd < 0)
    {
        rb->hw_h264->close(sw_chip);
        return -1;
    }

    rb->backlight_on();
    rb->backlight_set_timeout(0);
    if (rb->strcasestr(filepath, "speedtest"))
    {
        sw_speed_test(p);
        result = 0;
        goto done;
    }

    sample = first = sw_keyframe(demux,
                                 video_resume_load(filepath,
                                                   demux->num_samples));
    video_timing_for_sample(demux, sample, &timing);
    at_ms = video_pts_ms(demux, &timing);
    rb->pcmbuf_fade(false, true);
    rb->sound_set(SOUND_VOLUME, rb->global_status->volume);
    rb->lcd_set_foreground(LCD_BLACK);
    rb->lcd_clear_display();
    rb->lcd_update();

    /* some pictures first, so the sound doesn't start ahead of them */
    p->paused = p->filling = true;
    while (sample < demux->num_samples && p->count < MIN(p->size - 1, 24))
    {
        if (mp4v_is_keyframe(demux, sample))
            first = sample;
        sw_decode(p, sample++, first, 0);
        sw_collect(p, false);
    }
    p->paused = false;
    p->start_tick = (*rb->current_tick) -
        (long)((uint64_t)at_ms * HZ / 1000u);
    p->overlay_until = (*rb->current_tick) + VIDEO_OSD_SHOW_TICKS;
    if (demux->audio_format == MAKEFOURCC('m', 'p', '4', 'a') &&
        demux->audio_codecdata_len > 0 && audio_workspace != NULL &&
        video_audio_init(filepath, demux, audio_workspace,
                         audio_workspace_size, pcm_buffer,
                         VIDEO_PCM_BUFFER) == 0)
    {
        int wait = 0;
        have_audio = p->audio_master = true;
        video_audio_play();
        if (at_ms > 0)
            video_audio_seek(at_ms);
        while (!video_audio_ready() && !video_audio_failed() && wait++ < HZ)
            rb->sleep(1);
        if (video_audio_failed())
        {
            video_audio_stop();
            have_audio = p->audio_master = false;
        }
    }
    p->stats.start_us = USEC_TIMER;
    p->stats.least = p->size;
    test_ticks = sw_test_seconds() * HZ;
    test_start = *rb->current_tick;
    video_before_usb = sw_log_played;
    swh264_set_row_callback(p->decoder, sw_row, p);

    while (action == VIDEO_INPUT_NONE &&
           (sample < demux->num_samples || p->count > 0))
    {
        bool redraw;
        uint32_t clock_ms;

        action = video_input(&p->paused, &p->start_tick, &pause_started,
                             have_audio, &cpu_boosted, &p->overlay_until,
                             &redraw);
        if (action == VIDEO_INPUT_MENU)
        {
            action = video_show_menu(&p->paused, &p->start_tick,
                                     &pause_started, have_audio,
                                     &cpu_boosted, &p->overlay_until, &redraw);
            rb->backlight_set_timeout(0);
        }
        if (test_ticks > 0 && action == VIDEO_INPUT_NONE)
        {
            long t = *rb->current_tick - test_start;
            if (t > test_ticks)
                break;
            if (t > test_ticks * (test_step + 1) / 4)
                action = ++test_step == 3 ? VIDEO_INPUT_SEEK_BACK :
                    VIDEO_INPUT_SEEK_FORWARD;
        }
        if (action == VIDEO_INPUT_SEEK_BACK ||
            action == VIDEO_INPUT_SEEK_FORWARD)
        {
            int64_t target = (int64_t)sw_clock_ms(p) +
                (action == VIDEO_INPUT_SEEK_BACK ? -10000 : 10000);
            uint32_t from = sample, to;

            if (target < 0)
                target = 0;
            if (p->duration_ms > 0 && (uint64_t)target >= p->duration_ms)
                target = p->duration_ms - 1;
            to = sw_keyframe(demux, video_sample_for_ms(demux,
                                                        (uint32_t)target,
                                                        &timing));
            /* keyframes may be as far apart as the step: on to the next */
            if (action == VIDEO_INPUT_SEEK_FORWARD &&
                sw_pts_ms(p, to) <= sw_clock_ms(p))
            {
                to = from;
                while (to < demux->num_samples && !mp4v_is_keyframe(demux, to))
                    to++;
                if (to >= demux->num_samples)
                    to = sw_keyframe(demux, from);
            }
            sample = first = to;
            at_ms = sw_pts_ms(p, sample);
            swh264_reset(p->decoder);
            while (p->count > 0)
                sw_drop(p);
            p->head = 0;
            p->have_frame = false;
            p->filling = true;
            if (have_audio)
                video_audio_seek(at_ms);
            p->start_tick = (*rb->current_tick) -
                (long)((uint64_t)at_ms * HZ / 1000u);
            pause_started = (*rb->current_tick);
            p->overlay_until = (*rb->current_tick) + VIDEO_OSD_SHOW_TICKS;
            action = VIDEO_INPUT_NONE;
            continue;
        }
        if (action != VIDEO_INPUT_NONE)
            break;
        if (p->have_frame && p->count < p->size &&
            (redraw || (p->overlay_drawn &&
             !TIME_BEFORE((*rb->current_tick), p->overlay_until))))
        {
            if (p->held)
            {
                video_hw_finish();
                sw_show(p, &p->on_screen, redraw);
            }
            else
                sw_blit(p, p->last, redraw);
        }
        clock_ms = sw_clock_ms(p);
        if (p->audio_master && !p->paused &&
            (video_audio_failed() ||
             (!video_audio_is_active() && video_pcm_empty())))
        {
            /* the sound is over before the pictures: on by the clock */
            video_audio_stop();
            have_audio = p->audio_master = false;
            p->start_tick = (*rb->current_tick) -
                (long)((uint64_t)clock_ms * HZ / 1000u);
        }
        sw_show_due(p);
        if (sample < demux->num_samples && p->count < p->size - 1)
        {
            int flags = 0;
            bool key = mp4v_is_keyframe(demux, sample);

            /* behind: first those that cost less, then fewer */
            if (p->count < (p->filling ? p->size / 2 : p->size * 3 / 4))
                flags |= SWH264_FAST_NONREF;
            if (sw_leave_out(p))
                flags |= SWH264_SKIP_NONREF;
            if (key)
                first = sample;
            if (sw_decode(p, sample++, first, flags) == 0)
                p->owed -= 256;
            sw_collect(p, sample == demux->num_samples);
        }
        else if (sample >= demux->num_samples && p->count < p->size - 1)
        {
            sw_collect(p, true);
            rb->sleep(1);
        }
        else
            rb->sleep(1);
        rb->yield();
    }
    video_before_usb = NULL;
    if (!p->logged)
        p->stats.end_us = USEC_TIMER;
    result = action == VIDEO_INPUT_USB ? 2 :
        (action == VIDEO_INPUT_EXIT ? 1 : 0);
    if (result == 0)
        video_resume_clear(filepath);
    else
        video_resume_save(filepath,
                          video_sample_for_ms(demux, p->displayed_ms, &timing),
                          demux->num_samples);
    if (have_audio)
        video_audio_stop();
    sw_log_played();
done:
    rb->close(p->fd);
    rb->hw_video_display->off();
    swh264_reset(p->decoder);       /* waits for the chip */
    rb->hw_h264->close(sw_chip);
    if (!cpu_boosted)
        rb->cpu_boost(true);    /* the caller's, that it ends */
    return result;
}

int video_h264_play(const char *filepath, void *buffer, size_t buffer_size)
{
    static struct mp4v_demux_res demux;
    static uint32_t probe_video_sample[1];
    static uint32_t probe_video_chunk[1];
    static uint32_t probe_video_sync[1];
    struct video_pool pool;
    struct video_timing timing;
    struct vpu_h264 *decoder = NULL;
    struct mp4v_stsc_entry *video_stsc;
    uint32_t *video_samples;
    uint32_t *video_chunks;
    uint32_t *video_sync;
    uint8_t *decoder_buffer;
    uint8_t *read_buffer;
    uint8_t *scale_buffer;
    void *audio_codec_workspace;
    void *pcm_buffer;
    size_t decoder_size;
    size_t audio_codec_workspace_size;
    int video_fd = -1;
    uint32_t duration_ms;
    uint32_t displayed_ms = 0;
    uint32_t sample = 0;
    uint32_t last_sample = 0;
    long start_tick;
    long pause_started = 0;
    long overlay_until;
    bool paused = false;
    bool cpu_boosted = false;
    bool have_audio = false;
    bool have_frame = false;
    bool overlay_drawn = false;
    bool audio_master = false;
    enum video_input_action action = VIDEO_INPUT_NONE;
    int result = -1;
    bool software;

    if (filepath == NULL || filepath[0] == '\0' || buffer == NULL ||
        buffer_size == 0)
        return -1;

    rb->splash(0, "Loading video...");
    rb->cpu_boost(true);
    cpu_boosted = true;
    rb->memset(&demux, 0, sizeof(demux));
    if (mp4v_demux_open(filepath, &demux,
                        probe_video_sample, 1,
                        probe_video_chunk, 1, NULL, 0,
                        probe_video_sync, 1) < 0)
    {
        rb->splash(HZ * 2, "Invalid MP4/M4V file");
        goto cleanup;
    }
    software = demux.format == MAKEFOURCC('a', 'v', 'c', '1') &&
        demux.avc_profile == 77 &&
        swh264_probe(demux.codecdata, demux.codecdata_len, &sw_chip_calls,
                     &decoder_size);
    if (demux.format != MAKEFOURCC('a', 'v', 'c', '1') ||
        (!software && (demux.avc_profile != 66 ||
                       demux.avc_level > VIDEO_MAX_LEVEL)) ||
        demux.width == 0 || demux.height == 0 ||
        demux.width > VIDEO_MAX_WIDTH || demux.height > VIDEO_MAX_HEIGHT ||
        demux.nalu_len_size < 1 || demux.nalu_len_size > 4)
    {
        rb->splash(HZ * 3, "Unsupported H.264 video\nMax 640x480");
        goto cleanup;
    }
    if (!video_tables_sane(&demux))
    {
        rb->splash(HZ * 3, "Movie tables exceed safe limit");
        goto cleanup;
    }

    pool.cursor = buffer;
    pool.end = (uint8_t *)buffer + buffer_size;
    video_samples = video_pool_take(
        &pool, demux.num_samples * sizeof(*video_samples), 32);
    video_chunks = video_pool_take(
        &pool, demux.num_stco * sizeof(*video_chunks), 32);
    video_stsc = video_pool_take(
        &pool, demux.num_stsc * sizeof(*video_stsc), 32);
    video_sync = demux.num_stss > 0 ? video_pool_take(
        &pool, demux.num_stss * sizeof(*video_sync), 32) : NULL;
    if (!software)
        decoder_size = rb->hw_h264->buf_size(
            (demux.width + 15) & ~15, (demux.height + 15) & ~15);
    decoder_buffer = video_pool_take(&pool, decoder_size, 4096);
    read_buffer = video_pool_take(&pool, VIDEO_READ_BUFFER, 32);
    scale_buffer = video_pool_take(&pool, VIDEO_OUTPUT_BUFFER, 32);
    audio_codec_workspace_size = demux.audio_num_samples > 0 ?
        video_audio_workspace_size(&demux) : 0;
    audio_codec_workspace = audio_codec_workspace_size > 0 ?
        video_pool_take(&pool, audio_codec_workspace_size,
                        CACHEALIGN_SIZE) : NULL;
    pcm_buffer = audio_codec_workspace_size > 0 ?
        video_pool_take(&pool, VIDEO_PCM_BUFFER, CACHEALIGN_SIZE) : NULL;
    if (video_samples == NULL || video_chunks == NULL ||
        video_stsc == NULL ||
        (demux.num_stss > 0 && video_sync == NULL) ||
        decoder_buffer == NULL || read_buffer == NULL ||
        scale_buffer == NULL ||
        (demux.audio_num_samples > 0 &&
         (audio_codec_workspace == NULL || pcm_buffer == NULL)))
    {
        rb->splash(HZ * 2, "Not enough video memory");
        goto cleanup;
    }
    rb->splash(0, "Loading movie index...");
    if (mp4v_demux_open(filepath, &demux,
                        video_samples, demux.num_samples,
                        video_chunks, demux.num_stco,
                        video_stsc, demux.num_stsc,
                        video_sync, demux.num_stss) < 0 ||
        !video_tables_sane(&demux) || !video_stsc_sane(&demux))
    {
        rb->splash(HZ * 2, "MP4 table parse failed");
        goto cleanup;
    }
    if (software)
    {
        result = video_sw_play(filepath, &demux, &pool, decoder_buffer,
                               decoder_size, read_buffer,
                               audio_codec_workspace,
                               audio_codec_workspace_size, pcm_buffer);
        goto cleanup;
    }
    duration_ms = video_duration_ms(&demux);
    sample = video_resume_load(filepath, demux.num_samples);
    while (sample > 0 && !mp4v_is_keyframe(&demux, sample))
        sample--;
    video_timing_for_sample(&demux, sample, &timing);

    /* Preparation, decode, and LCD presentation need the 108 MHz bus clock.
     * Keep one boost reference from table parsing through active playback. */
    rb->splash(0, "Starting video...");
    decoder = rb->hw_h264->open(
        decoder_buffer, decoder_size,
        (demux.width + 15) & ~15, (demux.height + 15) & ~15);
    if (decoder == NULL ||
        rb->hw_h264->configure(decoder, demux.codecdata,
                           demux.codecdata_len) < 0)
    {
        rb->splash(HZ * 2, "H.264 decoder init failed");
        goto cleanup;
    }
    video_fd = rb->open(filepath, O_RDONLY);
    if (video_fd < 0)
        goto cleanup;

    rb->pcmbuf_fade(false, true);
    rb->sound_set(SOUND_VOLUME, rb->global_status->volume);
    start_tick = (*rb->current_tick) -
        (long)((uint64_t)video_pts_ms(&demux, &timing) * HZ / 1000u);
    overlay_until = (*rb->current_tick) + VIDEO_OSD_SHOW_TICKS;
    if (demux.audio_format == MAKEFOURCC('m', 'p', '4', 'a') &&
        demux.audio_codecdata_len > 0 &&
        video_audio_init(filepath, &demux, audio_codec_workspace,
                         audio_codec_workspace_size, pcm_buffer,
                         VIDEO_PCM_BUFFER) == 0)
    {
        int wait = 0;
        uint32_t initial_ms = video_pts_ms(&demux, &timing);

        have_audio = true;
        audio_master = true;
        video_audio_play();
        if (initial_ms > 0)
            video_audio_seek(initial_ms);
        while (!video_audio_ready() && wait < HZ && action == VIDEO_INPUT_NONE)
        {
            bool redraw_requested;

            action = video_input(&paused, &start_tick,
                                 &pause_started, true, &cpu_boosted,
                                 &overlay_until, &redraw_requested);
            if (action == VIDEO_INPUT_MENU)
                action = video_show_menu(
                    &paused, &start_tick, &pause_started, true,
                    &cpu_boosted, &overlay_until, &redraw_requested);
            rb->sleep(1);
            wait++;
        }
        if (video_audio_failed())
        {
            video_audio_stop();
            have_audio = false;
            audio_master = false;
        }
    }

    rb->lcd_set_foreground(LCD_BLACK);
    rb->lcd_clear_display();
    rb->lcd_update();
    rb->backlight_on();
    rb->backlight_set_timeout(0);
    while (sample < demux.num_samples && action == VIDEO_INPUT_NONE)
    {
        uint32_t offset;
        uint32_t size;
        uint32_t pts_ms = video_pts_ms(&demux, &timing);
        bool seek_requested = false;
        int decoded;

        while (action == VIDEO_INPUT_NONE)
        {
            uint32_t clock_ms;
            bool redraw_requested;

            action = video_input(&paused, &start_tick,
                                 &pause_started, have_audio, &cpu_boosted,
                                 &overlay_until, &redraw_requested);
            if (action == VIDEO_INPUT_MENU)
                action = video_show_menu(
                    &paused, &start_tick, &pause_started, have_audio,
                    &cpu_boosted, &overlay_until, &redraw_requested);
            if (redraw_requested && have_frame)
            {
                video_redraw_frame(decoder, scale_buffer, paused,
                                   displayed_ms, duration_ms, true);
                overlay_drawn = true;
            }
            if (action == VIDEO_INPUT_SEEK_BACK ||
                action == VIDEO_INPUT_SEEK_FORWARD)
            {
                int64_t target =
                    (int64_t)(audio_master ? video_pcm_get_clock_ms() :
                              pts_ms) +
                    (action == VIDEO_INPUT_SEEK_BACK ? -10000 : 10000);

                if (target < 0)
                    target = 0;
                if ((uint64_t)target >= duration_ms && duration_ms > 0)
                    target = duration_ms - 1;
                sample = video_sample_for_ms(&demux, (uint32_t)target,
                                             &timing);
                pts_ms = video_pts_ms(&demux, &timing);
                video_hw_finish();      /* open() clears the pictures */
                rb->hw_h264->close(decoder);
                decoder = rb->hw_h264->open(
                    decoder_buffer, decoder_size,
                    (demux.width + 15) & ~15,
                    (demux.height + 15) & ~15);
                if (decoder == NULL ||
                    rb->hw_h264->configure(decoder, demux.codecdata,
                                       demux.codecdata_len) < 0)
                {
                    rb->splash(HZ * 2, "H.264 seek failed");
                    decoder = NULL;
                    goto cleanup;
                }
                if (have_audio)
                    video_audio_seek(pts_ms);
                start_tick = (*rb->current_tick) -
                    (long)((uint64_t)pts_ms * HZ / 1000u);
                overlay_until = (*rb->current_tick) + VIDEO_OSD_SHOW_TICKS;
                action = VIDEO_INPUT_NONE;
                seek_requested = true;
                break;
            }
            if (action != VIDEO_INPUT_NONE)
                break;
            if (paused)
            {
                if (overlay_drawn &&
                    !TIME_BEFORE((*rb->current_tick), overlay_until))
                {
                    video_redraw_frame(decoder, scale_buffer, true,
                                       displayed_ms, duration_ms, false);
                    overlay_drawn = false;
                }
                rb->sleep(1);
                continue;
            }
            clock_ms = audio_master ? video_pcm_get_clock_ms() :
                (uint32_t)(((*rb->current_tick) - start_tick) * 1000 / HZ);
            if (audio_master &&
                (video_audio_failed() ||
                 (!video_audio_is_active() && video_pcm_empty())))
            {
                video_audio_stop();
                have_audio = false;
                audio_master = false;
                start_tick = (*rb->current_tick) -
                    (long)((uint64_t)clock_ms * HZ / 1000u);
            }
            if (clock_ms + 2 >= pts_ms)
                break;
            rb->sleep(1);
        }
        if (action != VIDEO_INPUT_NONE)
            break;
        if (seek_requested)
            continue;
        if (mp4v_get_sample_offset(&demux, sample, &offset, &size) < 0 ||
            size == 0 || size > VIDEO_READ_BUFFER ||
            rb->lseek(video_fd, offset, SEEK_SET) < 0 ||
            rb->read(video_fd, read_buffer, size) != (ssize_t)size)
        {
            rb->splash(HZ * 2, "Video sample read failed");
            goto cleanup;
        }
        decoded = rb->hw_h264->decode_sample(
            decoder, read_buffer, size, demux.nalu_len_size);
        if (decoded < 0)
        {
            rb->splash(HZ * 2, "VPU sample decode failed");
            goto cleanup;
        }
        if (decoded > 0)
        {
            const uint8_t *frame_y;
            const uint8_t *frame_cb;
            const uint8_t *frame_cr;
            int width;
            int height;
            int stride;
            bool overlay_visible =
                TIME_BEFORE((*rb->current_tick), overlay_until);

            rb->hw_h264->get_frame(decoder, &frame_y, &frame_cb, &frame_cr,
                               &width, &height, &stride);
            video_draw_frame(frame_y, frame_cb, frame_cr, width, height,
                             stride, scale_buffer, paused, pts_ms,
                             duration_ms, overlay_visible);
            displayed_ms = pts_ms;
            have_frame = true;
            overlay_drawn = overlay_visible;
        }
        last_sample = sample;
        video_timing_advance(&demux, &timing);
        sample++;
    }
    result = action == VIDEO_INPUT_USB ? 2 :
        (action == VIDEO_INPUT_EXIT ? 1 : 0);
    if (result == 0)
        video_resume_clear(filepath);
    else
        video_resume_save(filepath, last_sample, demux.num_samples);

cleanup:
    if (have_audio)
        video_audio_stop();
    if (video_fd >= 0)
        rb->close(video_fd);
    rb->hw_video_display->off();
    if (decoder != NULL)
        rb->hw_h264->close(decoder);
    rb->pcmbuf_fade(false, false);
    rb->backlight_set_timeout(rb->global_settings->backlight_timeout);
    rb->lcd_set_foreground(LCD_BLACK);
    rb->lcd_clear_display();
    rb->lcd_update();
    if (cpu_boosted)
        rb->cpu_boost(false);
    return result;
}
