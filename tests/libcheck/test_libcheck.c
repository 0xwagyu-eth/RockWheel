/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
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

/* The library check's fingerprint (tagcache.c's, taken out by make_src.py)
   over a small disk: with any folders to scan, a check that went through is
   skipped while nothing changed, and never after a song, an image, a mark or
   the folders to scan did, inside those folders or outside them; and none is
   skipped or saved with a folder its walks don't enter. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "string-extra.h"
#include "crc32.h"
#include "file.h"
#include "dir.h"
#include "mv.h"
#include "misc.h"
#include "pathfuncs.h"
#include "rbpaths.h"
#include "settings.h"
#include "metadata.h"
#include "tagcache.h"
#include "itunesdb.h"
#include "file_write.h"
#include "health_log.h"
#include "check.h"
#include "stubs.h"

/* what the fingerprint reads of the database, whole and in memory */
#define TAGCACHE_FINGERPRINT
#define SCAN_MARK_SIM_FILE  "scan_mark.dat"
static struct tagcache_stat tc_stat = {
    .db_path = ROCKBOX_DIR, .ready = true, .ramcache = true,
};
static bool restore_pending, no_space, commit_no_memory, update_left_out;
static bool ram_names_overflow;
static int ram_names_handle = 1;
static uint32_t outside_images;
static const char rbversion[] = "test";

static unsigned language_first(void)
{
    return 0;
}
static bool sort_fields_wanted(void)
{
    return true;
}
static bool ram_paths_all(void)
{
    return true;
}
bool tagcache_ram_pending(void)
{
    return false;
}
bool itunesdb_pass_due(void)
{
    return false;
}
bool itunesdb_songs_sum(uint64_t *sum)
{
    (void)sum;
    return false;
}
bool itunesdb_synced_path(const char *path)
{
#ifdef HAVE_MULTIVOLUME
    path_strip_volume(path, &path, false);
#endif
    return !strncasecmp(path, ITUNESDB_MUSIC_DIR "/", sizeof(ITUNESDB_MUSIC_DIR));
}
/* About's count of the songs' bytes is tests/diskuse's */
bool disk_use_counts(const char *path)
{
    (void)path;
    return false;
}
void disk_use_songs(bool known, uint64_t bytes)
{
    (void)known; (void)bytes;
}
static bool volumes; /* the iPod's: "/" is the volume 0's root, by its name */
bool sim_root_is_volume(void)
{
    return volumes;
}
bool ns_volume_is_visible(int volume)
{
    return volume == 0;
}
unsigned int probe_file_format(const char *filename)
{
    const char *dot = strrchr(filename, '.');
    return dot && (!strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".m4a"))
           ? AFMT_MPA_L3 : AFMT_UNKNOWN;
}
int split_string(char *str, const char split_char, char *vector[],
                 const int vector_length)
{
    const char sep[2] = { split_char, '\0' };
    char *e, *p = strtok_r(str, sep, &e);
    int i;
    for (i = 0; i < vector_length && p; i++, p = strtok_r(NULL, sep, &e))
        vector[i] = p;
    return i;
}
#include LIBCHECK_SRC

static char root[] = "/tmp/rb-libcheck-XXXXXX";

static void stamp(const char *name, long time)
{
    char p[MAX_PATH * 2];
    const struct timeval t[2] = { { time, 0 }, { time, 0 } };
    CHECK_EQ(utimes(simfs_path(name, p, sizeof(p)), t), 0);
}

static void put(const char *name, unsigned size, long time)
{
    char p[MAX_PATH * 2];
    FILE *f = fopen(simfs_path(name, p, sizeof(p)), "wb");
    CHECK(f != NULL);
    for (unsigned i = 0; f && i < size; i++)
        fputc(0, f);
    if (f)
        fclose(f);
    stamp(name, time);
}

static void folders_to_scan(const char *paths)
{
    strmemccpy((char *)global_settings.tagcache_scan_paths, paths,
               sizeof(global_settings.tagcache_scan_paths));
}

/* a check that goes through; whether its fingerprint was saved */
static bool check_whole(void)
{
    struct fp_record now;
    fp_saved_valid = false;
    if (fp_files_now("test", &now))
        fp_check_end(NULL);
    /* as the next boot reads it */
    const bool saved = fp_saved_valid;
    fp_saved_valid = false;
    memset(&fp_saved, 0, sizeof(fp_saved));
    if (saved)
        fp_load();
    CHECK_EQ(fp_saved_valid, saved);
    return saved;
}

static const char *const song = "/Music/Album/a.mp3";
static const char *const other = "/Audiobooks/b.mp3";
static const char *const synced = "/iPod_Control/Music/F00/c.m4a";

static void disk(void)
{
    static const char *const dirs[] = {
        ROCKBOX_DIR, "/Music", "/Music/Album", "/Audiobooks", "/Empty",
        "/iPod_Control", "/iPod_Control/Music", "/iPod_Control/Music/F00",
        "/iPod_Control/iTunes",
    };
    for (size_t i = 0; i < ARRAYLEN(dirs); i++)
        mkdir(dirs[i]);
    put(song, 100, 1000);
    put(other, 200, 2000);
    put(synced, 300, 3000);
    put("/iPod_Control/iTunes/iTunesDB", 50, 4000);
    put(ROCKBOX_DIR "/database_idx.tcd", 24, 5000);
    put(ROCKBOX_DIR "/database_0.tcd", 24, 5000);
}

static const char *const folders[] = {
    "/", "/Music", "/Audiobooks", "/Music:/Audiobooks", "/Audiobooks:/Music",
    "/Music/Album", "/iPod_Control/Music:/Music",
    "/iPod_Control/Music", "/iPod_Control/Music/F00", "/Gone",
};

/* one change to the disk at a time, each noticed and each undone */
static void changes(const char *at)
{
    static const struct { const char *path; bool there; } file[] = {
        { "/Music/Album/a.mp3", true }, { "/Audiobooks/b.mp3", true },
        { "/iPod_Control/Music/F00/c.m4a", true }, { "/Music/new.mp3", false },
        { "/Empty/new.mp3", false }, { "/new.mp3", false },
        { "/iPod_Control/Music/F00/new.mp3", false },
        { "/Music/Album/cover.jpg", false }, { "/Audiobooks/cover.jpg", false },
        { "/Music/database.ignore", false },
        { "/Audiobooks/database.unignore", false },
        { "/iPod_Control/Music/database.ignore", false },
    };
    CHECK(fp_check_skip());
    for (size_t i = 0; i < ARRAYLEN(file); i++)
    {
        char name[80];
        snprintf(name, sizeof(name), "%s: %s", at, file[i].path);
        check_case = name;
        if (file[i].there)
        {
            char p[MAX_PATH * 2];
            struct stat st;
            CHECK_EQ(stat(simfs_path(file[i].path, p, sizeof(p)), &st), 0);
            put(file[i].path, st.st_size, st.st_mtime + 2);
            CHECK(!fp_check_skip());
            put(file[i].path, st.st_size + 1, st.st_mtime);
            CHECK(!fp_check_skip());
            remove(file[i].path);
            CHECK(!fp_check_skip());
            put(file[i].path, st.st_size, st.st_mtime);
        }
        else
        {
            put(file[i].path, 10, 1000);
            CHECK(!fp_check_skip());
            remove(file[i].path);
        }
        CHECK(fp_check_skip());
    }
    check_case = NULL;
}

static void folders_set(void)
{
    for (size_t i = 0; i < ARRAYLEN(folders); i++)
    {
        folders_to_scan(folders[i]);
        check_case = folders[i];
        CHECK(check_whole());
        changes(folders[i]);
        /* and the folders to scan themselves, each other set of them */
        for (size_t j = 0; j < ARRAYLEN(folders); j++)
        {
            folders_to_scan(folders[j]);
            check_case = folders[j];
            CHECK_EQ(fp_check_skip(), i == j);
        }
    }
    check_case = NULL;
}

static void folders_not_walked(void)
{
    static const char *const bad[] = {
        "", ":", "/.rockbox", "/.rockbox/recordings", "/.Trashes", "/RECYCLED",
        "/iPod_Control", "/iPod_Control/iTunes", "/iPod_Control/Artwork",
        "/Music:/.rockbox", "/Music:/iPod_Control",
        "/Music/", "Music", "/Music/../.rockbox", "/._Music",
    };
    folders_to_scan("/Music");
    CHECK(check_whole());
    const struct fp_record was = fp_saved;
    for (size_t i = 0; i < ARRAYLEN(bad); i++)
    {
        check_case = bad[i];
        folders_to_scan(bad[i]);
        CHECK(!fp_check_skip());
        CHECK(!check_whole());
        fp_saved = was;
        fp_saved_valid = true;
    }
    check_case = NULL;
}

/* the bar's plan: the songs of a walk of the whole disk are those of the
   scan's only from "/" */
static void songs_counted(void)
{
    struct fp_record now;
    folders_to_scan("/");
    CHECK(fp_files_now("test", &now));
    CHECK_EQ(fp_outside_songs(), 2);
    folders_to_scan("/Music");
    CHECK(fp_files_now("test", &now));
    CHECK_EQ(fp_outside_songs(), -1);
    folders_to_scan("/");
    put("/Empty/database.ignore", 0, 1000);
    CHECK(fp_files_now("test", &now));
    CHECK_EQ(fp_outside_songs(), -1);
    remove("/Empty/database.ignore");
}

/* the entries whose files the walk reads: of "/", by the volume's name on the
   iPod; of a folder set by hand, without */
static void entries_walked(void)
{
    static const struct { const char *path; bool walked; } at[] = {
        { "/Music/Album/a.mp3", true }, { "/a.mp3", true },
        { "/iPod_Control/Music/F00/c.m4a", false }, { "/.rockbox/a.mp3", false },
        { "/Music/.Trashes/a.mp3", false }, { "Music/a.mp3", false },
    };
    for (int v = 0; v < 2; v++)
    {
        volumes = v;
        for (size_t i = 0; i < ARRAYLEN(at); i++)
        {
            check_case = at[i].path;
            CHECK_EQ(scan_walks_folder_of(at[i].path), at[i].walked);
        }
    }
    check_case = NULL;
    CHECK(scan_walks_folder_of("/<HDD0>/Music/a.mp3"));
    CHECK(!scan_walks_folder_of("/<HDD0>/iPod_Control/Music/F00/c.m4a"));
    CHECK(!scan_walks_folder_of("/<HDD1>/Music/a.mp3"));
    folders_to_scan("/<HDD0>/Music:/<HDD0>/iPod_Control/Music");
    CHECK(fp_walks_folders());
    folders_to_scan("/<HDD1>/Music");
    CHECK(!fp_walks_folders());
    volumes = false;
}

int main(void)
{
    CHECK(mkdtemp(root) != NULL);
    simfs_root(root);
    disk();
    folders_set();
    folders_not_walked();
    songs_counted();
    entries_walked();
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", root);
    CHECK_EQ(system(cmd), 0);
    return check_done("library check");
}
