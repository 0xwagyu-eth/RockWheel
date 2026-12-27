/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 David Cormier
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

#include "plugin.h"
#include "video_playback.h"

#if defined(IPOD_6G) && !defined(SIMULATOR)
#include "chip_test.h"
#define CHIP_TEST
#endif

/* An MP4 without video, such as AAC music: played as audio. It takes the
 * queue's place. */
static enum plugin_status play_audio(const char *path)
{
    if (!rb->warn_on_pl_erase())
        return PLUGIN_OK;
    if (rb->playlist_create(NULL, NULL) < 0 ||
        rb->playlist_insert_track(NULL, path, PLAYLIST_INSERT_LAST,
                                  false, true) < 0)
        return PLUGIN_ERROR;
    rb->playlist_start(0, 0, 0);
    return PLUGIN_GOTO_WPS;
}

static enum plugin_status play_file(const char *path)
{
    size_t buffer_size = 0;
    void *buffer;
    enum video_result result;

    /* stopped as by the user, which keeps the music's place: taking its memory
     * only cuts it off */
    rb->audio_stop();
    buffer = rb->plugin_get_audio_buffer(&buffer_size);
    if (buffer == NULL || buffer_size == 0)
        return PLUGIN_ERROR;
#ifdef CHIP_TEST
    if (rb->strcasestr(path, "chip test"))
    {
        const bool usb = chip_test_run(path, buffer, buffer_size) == 1;
        rb->plugin_release_audio_buffer();
        return usb ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
    }
#endif
    result = video_h264_play(path, buffer, buffer_size);
    rb->button_clear_pressed();
    if (result == VIDEO_FOR_USB)
        return PLUGIN_USB_CONNECTED;
    return result == VIDEO_NO_VIDEO ? play_audio(path) : PLUGIN_OK;
}

/* ---- the videos' folder, when opened without a file: Extras > Videos ---- */

#define VIDEO_DIR       "/Videos"
#define BROWSE_MAX      512

struct browse
{
    char *names[BROWSE_MAX];    /* the first byte: '0' a folder, '1' a file */
    int count;
    int prefix;                 /* what all names start with, not shown */
};

static bool is_video(const char *name)
{
    const char *ext = rb->strrchr(name, '.');
    return ext && (!rb->strcasecmp(ext, ".mp4") ||
                   !rb->strcasecmp(ext, ".m4v") ||
                   !rb->strcasecmp(ext, ".mov") ||
                   !rb->strcasecmp(ext, ".mkv"));
}

static int compare_names(const void *a, const void *b)
{
    return rb->strcasecmp(*(char * const *)a, *(char * const *)b);
}

static void browse_read(struct browse *b, const char *path, char *pool,
                        size_t size)
{
    DIR *dir = rb->opendir(path);
    struct dirent *entry;
    int i, k;

    b->count = b->prefix = 0;
    if (dir == NULL)
        return;
    while (b->count < BROWSE_MAX && (entry = rb->readdir(dir)) != NULL)
    {
        const char *name = (const char *)entry->d_name;
        struct dirinfo info = rb->dir_get_info(dir, entry);
        bool folder = info.attribute & ATTR_DIRECTORY;
        size_t length = rb->strlen(name) + 2;

        if (name[0] == '.' || (!folder && !is_video(name)))
            continue;
        if (length > size)
            break;
        pool[0] = folder ? '0' : '1';
        rb->memcpy(pool + 1, name, length - 1);
        b->names[b->count++] = pool;
        pool += length;
        size -= length;
    }
    rb->closedir(dir);
    rb->qsort(b->names, b->count, sizeof(b->names[0]), compare_names);
    if (b->count < 2)
        return;
    /* "The Simpsons " of each: to the last space all have */
    for (k = 1; b->names[0][k]; k++)
    {
        for (i = 1; i < b->count; i++)
            if (b->names[i][k] != b->names[0][k])
                return;
        if (b->names[0][k] == ' ')
            b->prefix = k;
    }
}

static const char *browse_name(int selected, void *data, char *buffer,
                               size_t size)
{
    const struct browse *b = data;
    const char *name = b->names[selected];
    char *ext;

    rb->strlcpy(buffer, name + 1 + b->prefix, size);
    ext = name[0] == '1' ? rb->strrchr(buffer, '.') : NULL;
    if (ext && ext != buffer)
        *ext = '\0';
    return buffer;
}

static enum plugin_status browse_videos(void)
{
    static struct browse list;
    static char path[MAX_PATH];
    static int at[8];
    int depth = 0;
    size_t size;
    char *pool = rb->plugin_get_buffer(&size);

    rb->strlcpy(path, VIDEO_DIR, sizeof(path));
    for (;;)
    {
        struct simplelist_info info;
        size_t length = rb->strlen(path);
        const char *name;

        browse_read(&list, path, pool, size);
        if (list.count == 0 && depth == 0)
        {
            rb->splash(HZ * 3, "No videos in the Videos folder");
            return PLUGIN_OK;
        }
        rb->simplelist_info_init(&info, depth ? rb->strrchr(path, '/') + 1 :
                                 "Videos", list.count, &list);
        info.get_name = browse_name;
        info.selection = at[depth] < list.count ? at[depth] : 0;
        if (rb->simplelist_show_list(&info))
            return PLUGIN_USB_CONNECTED;
        if (info.selection < 0 || list.count == 0)
        {
            if (depth == 0)
                return PLUGIN_OK;
            *rb->strrchr(path, '/') = '\0';
            depth--;
            continue;
        }
        at[depth] = info.selection;
        name = list.names[info.selection];
        if (length + rb->strlen(name) + 1 >= sizeof(path))
            continue;
        path[length] = '/';
        rb->strcpy(path + length + 1, name + 1);
        if (name[0] == '0')
        {
            if (depth < (int)(sizeof(at) / sizeof(at[0])) - 1)
                at[++depth] = 0;
            else
                path[length] = '\0';
            continue;
        }
        const enum plugin_status status = play_file(path);
        if (status == PLUGIN_USB_CONNECTED || status == PLUGIN_GOTO_WPS)
            return status;
        path[length] = '\0';
    }
}

enum plugin_status plugin_start(const void *parameter)
{
    const char *path = parameter;

    if (path == NULL || path[0] == '\0')
        return browse_videos();
    return play_file(path);
}
