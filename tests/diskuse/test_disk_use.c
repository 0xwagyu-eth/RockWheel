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

/* About's disk use (apps/disk_use.c, built here itself to reach its state):
   the count of random disks against the rule written out plainly, by its own
   walk and with the songs' bytes of the library check's (tagcache.c's, taken
   out by make_src.py); that no count outlives what it was made of, over USB
   sessions, power cuts, stopped counts and removals; and that a change made
   without RockWheel, and no other, owes the free space's (free_space.c). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
/* the clock goes on as it is read, for the walk's looks at go_on() */
static long ticks;
#define current_tick (++ticks)
/* the changes made without RockWheel told of */
static int outside;
#include "free_space.h"
#define free_space_disk_changed() (outside++)
#include "../../apps/disk_use.c"
#include "mv.h"
#include "tagcache.h"
#include "itunesdb.h"
#include "check.h"
#include "stubs.h"

/* tagcache.c's own names and helpers the walk reads */
#define TAGCACHE_FILE_TEMP       "database_tmp.tcd"
#define TAGCACHE_FILE_MASTER     "database_idx.tcd"
#define TAGCACHE_FILE_CHANGELOG  "database_changelog.txt"
#define TAGCACHE_STATEFILE       "database_state.tcd"
#define SCAN_MARK_SIM_FILE       "scan_mark.dat"
#define windows_bin check_windows_bin   /* disk_use.c has its own */
/* what the check can't be skipped for whatever the files, nothing here */
static const char *doubt;
static const char *fp_doubt(bool importing)
{
    (void)importing;
    return doubt;
}
bool sim_root_is_volume(void)
{
    return false;
}
bool ns_volume_is_visible(int volume)
{
    return volume == 0;
}
/* folders cached in part, which the walk of the simulator's folders has none
   of */
static unsigned int cut_folders;
#include DISKUSE_SRC

static char root[] = "/tmp/rb-diskuse-XXXXXX";

/* What Rockbox plays, of what the disks below hold. */
unsigned int probe_file_format(const char *filename)
{
    static const char *const ext[] = { "mp3", "m4a", "mp4", "flac", "wmv",
                                       "iso" };
    const char *dot = strrchr(filename, '.');
    for (size_t i = 0; dot && i < ARRAYLEN(ext); i++)
    {
        if (!strcasecmp(dot + 1, ext[i]))
            return i + 1;
    }
    return AFMT_UNKNOWN;
}

static uint32_t itunesdb_size = 1;
bool itunesdb_stamp(uint32_t *size, uint32_t *mtime)
{
    *size = itunesdb_size;
    *mtime = 2;
    return true;
}

static void put(const char *name, unsigned size)
{
    char p[MAX_PATH * 2];
    static const char zeros[8192];
    FILE *f = fopen(simfs_path(name, p, sizeof(p)), "wb");
    CHECK(f && fwrite(zeros, 1, size, f) == size);
    if (f)
        fclose(f);
}

static void folder_at(const char *name)
{
    mkdir(name);
}

static void wipe(void)
{
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "find %s -mindepth 1 -delete", root);
    CHECK_EQ(system(cmd), 0);
    folder_at(ROCKBOX_DIR);
}

static unsigned long long seed;

static unsigned rnd(unsigned n)
{
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return (seed >> 33) % n;
}

#define AT_SIZE (MAX_PATH * 2)

/* a disk of folders and files of names the rule tells apart, marks or not */
static void random_folder(char *at, int depth, bool marks)
{
    static const char *const dirs[] = {
        "Photos", "iPod_Control", "Music", "F00", "F01", "Album", "RECYCLED",
        "recycled", "$Recycle.Bin", ".Trashes", "...Baby", "photos copy", "iTunes",
    };
    static const char *const names[] = {
        "a.mp3", "b.M4A", "c.mp4", "d.wmv", "e.ISO", "f.jpg", "._a.mp3",
        "noext", "x.flac", "trail.", "g.Mp4", "h.unignored", "...y.mp3",
    };
    const size_t len = strlen(at);
    for (size_t i = 0; i < ARRAYLEN(names); i++)
    {
        if (rnd(3))
            continue;
        snprintf(at + len, AT_SIZE - len, "/%s", names[i]);
        put(at, 1 + rnd(5000));
    }
    static const char *const mark[] = { "Database.Ignore", "database.unignore" };
    for (int i = 0; marks && i < 2; i++)
    {
        if (rnd(4))
            continue;
        snprintf(at + len, AT_SIZE - len, "/%s", mark[i]);
        put(at, rnd(2));
    }
    for (size_t i = 0; depth < 10 && i < ARRAYLEN(dirs); i++)
    {
        /* Finder's folder more often than others */
        const bool finder = depth == 1 && !strcmp(at, "/iPod_Control")
                            && !strcmp(dirs[i], "Music");
        if (rnd(depth == 0 || finder ? 2 : depth < 3 ? 7 : 13))
            continue;
        snprintf(at + len, AT_SIZE - len, "/%s", dirs[i]);
        folder_at(at);
        random_folder(at, depth + 1, marks);
    }
    at[len] = '\0';
}

/* The rule as disk_use.c's comments have it, each folder's marks looked for
   by their paths before its files. */
struct truth { unsigned long long audio, photos; };

static void rule(struct truth *t, const char *at, int depth, bool finder,
                 bool counted)
{
    char p[MAX_PATH];
    const bool control = !strncasecmp(at, "/iPod_Control", 13)
                         && (at[13] == '/' || !at[13]);
    const bool photo = !strncasecmp(at, "/Photos", 7)
                       && (at[7] == '/' || !at[7]);
    if (!photo && (!control || depth == 1 || (finder && depth == 2)))
    {
        snprintf(p, sizeof(p), "%s/database.ignore", at);
        const bool ignore = file_exists(p);
        snprintf(p, sizeof(p), "%s/database.unignore", at);
        if (ignore != file_exists(p))
            counted = !ignore;
    }
    DIR *dir = opendir(*at ? at : "/");
    struct dirent *e;
    while (dir && (e = readdir(dir)))
    {
        const char *name = e->d_name;
        const struct dirinfo info = dir_get_info(dir, e);
        if (!strcmp(name, ".") || !strcmp(name, "..") || is_macos_name(name))
            continue;
        snprintf(p, sizeof(p), "%s/%s", at, name);
        if (info.attribute & ATTR_DIRECTORY)
        {
            if (depth < 8 && !(depth == 0 && (!strcasecmp(name, ".rockbox")
                                              || !strcmp(name, "RECYCLED")
                                              || !strcasecmp(name, "$recycle.bin"))))
                rule(t, p, depth + 1,
                     finder || !strcasecmp(p, "/iPod_Control/Music"), counted);
            continue;
        }
        const char *dot = strrchr(name, '.');
        if (photo)
            t->photos += info.size;
        else if (counted && dot && (finder || !control)
                 && (!strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".m4a")
                     || !strcasecmp(dot, ".flac")
                     || (!strcasecmp(dot, ".mp4") && !finder)))
            t->audio += info.size;
    }
    if (dir)
        closedir(dir);
}

static struct truth truth_now(void)
{
    struct truth t = { 0, 0 };
    rule(&t, "", 0, false, true);
    return t;
}

/* the check's walks; whether they gave the songs' bytes */
static bool check_walks(void)
{
    struct fp_record now;
    fp_files_take(&now, false);
    return checked.known;
}

/* a boot: nothing is left but the disk */
static void boot(void)
{
    looked = have = tells = owed = dirty = false;
    audio = photos = 0;
    outside = 0;
    disk_use_songs(false, 0);
    folder.known = false;
}

static void usb(void)
{
    disk_use_usb_connected();
    disk_use_usb_ended();
}

/* Counts it and checks it against the rule. */
static void counted_right(const char *what)
{
    check_case = what;
    const struct truth t = truth_now();
    uint64_t a = 1, p = 1;
    CHECK(disk_use_count(NULL, NULL));
    CHECK(disk_use_get(&a, &p));
    CHECK_EQ(a, t.audio);
    CHECK_EQ(p, t.photos);
    /* and as the next boot has it, without a count */
    boot();
    CHECK(!disk_use_due());
    CHECK(disk_use_get(&a, &p));
    CHECK_EQ(a, t.audio);
    CHECK_EQ(p, t.photos);
    check_case = NULL;
}

static void random_disks(void)
{
    int summed = 0;
    for (int i = 0; i < 60; i++)
    {
        char at[AT_SIZE] = "", what[40];
        seed = 1000 + i;
        wipe();
        random_folder(at, 0, i % 3 != 0);
        boot();
        snprintf(what, sizeof(what), "disk %d by its own walk", i);
        counted_right(what);
        const unsigned long all = files;
        usb();
        snprintf(what, sizeof(what), "disk %d after the check's walk", i);
        const bool songs = check_walks() && !finder_ignored();
        counted_right(what);
        if (songs)
        {
            summed++;
            CHECK(files < all);
        }
        CHECK(!checked.known);
    }
    CHECK(summed >= 20);
}

static bool stop(void)
{
    return false;
}

static int turns;

static bool stop_later(void)
{
    return --turns > 0;
}

static void lives(void)
{
    uint64_t a, p;
    wipe();
    folder_at("/iPod_Control");
    folder_at("/iPod_Control/Music");
    folder_at("/iPod_Control/Music/F00");
    folder_at("/Photos");
    folder_at("/Music");
    put("/iPod_Control/Music/F00/A.m4a", 1000);
    put("/iPod_Control/Music/F00/V.mp4", 700);
    put("/Music/b.mp3", 300);
    put("/Photos/Photo Database", 50);
    boot();
    counted_right("a first boot");

    /* Finder's songs by the check's walk, but where a database.ignore, which
       it doesn't look for there, leaves them out */
    usb();
    CHECK(check_walks());
    counted_right("Finder's songs by the check");
    static const char *const finder_mark[] = {
        "/iPod_Control/database.ignore", "/iPod_Control/Music/database.ignore",
    };
    for (size_t i = 0; i < ARRAYLEN(finder_mark); i++)
    {
        put(finder_mark[i], 0);
        usb();
        CHECK(check_walks());
        counted_right(finder_mark[i]);
        remove(finder_mark[i]);
    }

    /* the power cut during a session, and before the count after it */
    disk_use_usb_connected();
    put("/Music/c.mp3", 11);
    boot();
    CHECK(disk_use_due());
    CHECK(!disk_use_get(&a, &p));
    counted_right("a boot after a session cut");
    usb();
    check_walks();
    boot();
    CHECK(disk_use_due());
    counted_right("a boot after a session, its count not made");

    /* a change the check found, the power cut as the database changes and
       before its count */
    put("/Music/c2.mp3", 13);
    disk_use_outdated();
    boot();
    CHECK(disk_use_due());
    counted_right("a boot after a change cut short");
    put("/Music/c2.mp3", 12);
    disk_use_library_changed();
    boot();
    CHECK(disk_use_due());
    counted_right("a boot after a change not counted");
    /* a folder the cache has in part, its other songs unknown to the walk */
    put("/Music/c2.mp3", 13);
    usb();
    cut_folders = 1;
    CHECK(!check_walks());
    cut_folders = 0;
    counted_right("a folder cached in part");
    /* one nothing told of: the next check's walk tells */
    put("/Music/c2.mp3", 14);
    boot();
    CHECK(!disk_use_due());
    CHECK(check_walks());
    counted_right("a song replaced in a card reader");
    /* but not where Finder's songs are ignored, nor with nothing changed */
    for (int i = 0; i < 2; i++)
    {
        if (i)
            put(finder_mark[0], 0);
        disk_use_library_changed();
        counted_right("before a boot with nothing changed");
        CHECK(check_walks());
        files = 12345;
        counted_right("a boot with nothing changed");
        CHECK_EQ(files, 12345);
    }
    remove(finder_mark[0]);
    disk_use_library_changed();
    counted_right("Finder's songs counted again");

    /* a walk before the session is no walk of what it left */
    check_walks();
    disk_use_usb_connected();
    put("/Music/d.mp3", 17);
    disk_use_usb_ended();
    counted_right("a session after the check's walk");
    /* nor one that a later walk with a doubt followed */
    usb();
    CHECK(check_walks());
    put("/Music/e.mp3", 19);
    doubt = "the dircache not ready";
    CHECK(!check_walks());
    doubt = NULL;
    counted_right("a walk that gave none after one that did");
    /* one not used by the Updating Library it was made in */
    check_walks();
    CHECK(disk_use_count(NULL, NULL));
    put("/Music/f.mp3", 23);
    disk_use_library_changed();
    counted_right("a change after a check that found nothing");
    /* one its count was stopped in */
    usb();
    check_walks();
    CHECK(!disk_use_count(NULL, stop));
    CHECK(disk_use_due());
    put("/Music/g.mp3", 29);
    counted_right("a count stopped, then a change");

    /* an episode the iPod removed: after the count, and between the check's
       walk and it */
    disk_use_get(&a, &p);
    disk_use_removing("/iPod_Control/Music/F00/A.m4a");
    remove("/iPod_Control/Music/F00/A.m4a");
    disk_use_removed();
    disk_use_flush();
    uint64_t less = 0;
    CHECK(disk_use_get(&less, &p));
    CHECK_EQ(less, a - 1000);
    boot();
    CHECK(disk_use_get(&less, &p));
    CHECK_EQ(less, a - 1000);
    put("/iPod_Control/Music/F00/B.m4a", 2000);
    usb();
    check_walks();
    disk_use_removing("/iPod_Control/Music/F00/B.m4a");
    remove("/iPod_Control/Music/F00/B.m4a");
    disk_use_removed();
    counted_right("a removal after the check's walk");

    /* stopped in the walk: no file, owed still */
    usb();
    turns = 2;
    CHECK(!disk_use_count(NULL, stop_later));
    CHECK(disk_use_due());
    CHECK(!disk_use_get(&a, &p));
    CHECK(!file_exists(USE_FILE));
    boot();
    CHECK(disk_use_due());

    /* another file under the count's name */
    counted_right("before another magic");
    char path_at[MAX_PATH * 2];
    const int fd = open(USE_FILE, O_WRONLY);
    CHECK_EQ(write(fd, "DUS1", 4), 4);
    close(fd);
    boot();
    CHECK(disk_use_due());

    /* a count's file cut short */
    counted_right("before a cut write");
    CHECK_EQ(truncate(simfs_path(USE_FILE, path_at, sizeof(path_at)), 20), 0);
    boot();
    CHECK(disk_use_due());
    counted_right("a file cut short");
}

/* a boot's steps, the check's walk giving the songs' bytes or not, its import
   changing the database or not: the changes told of before the count is kept */
static int told(bool walked, bool imported)
{
    boot();
    disk_use_look();
    if (walked)
        CHECK(check_walks());
    disk_use_look();
    const int before = outside;
    if (imported)
    {
        disk_use_outdated();
        disk_use_library_changed();
    }
    CHECK(disk_use_count(NULL, NULL));
    const int n = outside;
    if (walked) /* known before the count too */
        CHECK_EQ(before, n);
    CHECK(disk_use_count(NULL, NULL));
    CHECK_EQ(outside, n);
    return n;
}

static void changes(void)
{
    wipe();
    folder_at("/iPod_Control");
    folder_at("/iPod_Control/Music");
    folder_at("/iPod_Control/Music/F00");
    folder_at("/Photos");
    folder_at("/Music");
    put("/iPod_Control/Music/F00/A.m4a", 1000);
    put("/Music/a.mp3", 300);
    put("/Photos/Photo Database", 50);
    CHECK_EQ(told(true, true), 0); /* a first boot */

    /* the check's walk, or the count's own after an import */
    for (int walked = 0; walked < 2; walked++)
    {
        for (int imported = !walked; imported < 2; imported++)
        {
            char name[40];
            snprintf(name, sizeof(name), "walked %d, imported %d", walked,
                     imported);
            check_case = name;
            CHECK_EQ(told(walked, imported), 0);
            put("/Music/b.mp3", 100 + walked * 10 + imported);
            CHECK_EQ(told(walked, imported), 1);
            CHECK_EQ(told(walked, imported), 0);
            itunesdb_size++;
            put("/iPod_Control/Music/F00/B.m4a", 200 + itunesdb_size);
            CHECK_EQ(told(walked, imported), 1);
            CHECK_EQ(told(walked, imported), 0);
            put("/Photos/Photo Database", 60 + walked * 10 + imported);
            CHECK_EQ(told(walked, imported), 1);
            CHECK_EQ(told(walked, imported), 0);
        }
    }
    check_case = NULL;

    /* the library's thread at the file before the first look, and the power
       cut before the count: the next boot tells still */
    put("/Music/b.mp3", 1);
    boot();
    disk_use_outdated();
    CHECK(check_walks());
    boot();
    disk_use_library_changed();
    CHECK_EQ(told(true, false), 1);
    itunesdb_size++;
    boot();
    disk_use_outdated();
    CHECK_EQ(told(false, true), 1);
    /* RockWheel's own such cut, with nothing changed */
    disk_use_library_changed();
    CHECK_EQ(told(true, false), 0);

    /* RockWheel's own changes: an episode, and one after its library changed;
       then another's again */
    disk_use_removing("/Music/b.mp3");
    remove("/Music/b.mp3");
    disk_use_removed();
    disk_use_flush();
    CHECK_EQ(told(true, false), 0);
    put("/Music/c.mp3", 400);
    CHECK_EQ(told(true, false), 1);
    disk_use_library_changed();
    disk_use_removing("/Music/c.mp3");
    remove("/Music/c.mp3");
    disk_use_removed();
    disk_use_flush();
    CHECK_EQ(told(true, false), 0);
    put("/Music/c.mp3", 500);
    CHECK_EQ(told(true, false), 1);

    /* a session's changes are its own, cut short or not */
    disk_use_usb_connected();
    put("/Music/usb.mp3", 800);
    itunesdb_size++;
    CHECK_EQ(told(true, true), 0);
    usb();
    put("/Music/usb.mp3", 900);
    CHECK(check_walks());
    CHECK(disk_use_count(NULL, NULL));
    CHECK_EQ(outside, 0);

    /* Finder's songs ignored count in the walk's bytes alone */
    put("/iPod_Control/database.ignore", 0);
    disk_use_library_changed();
    CHECK(disk_use_count(NULL, NULL));
    CHECK_EQ(told(true, false), 0);
    CHECK_EQ(told(true, true), 0);
}

/* a path with its volume's name, as the check and the database have it on the
   iPod, is counted as without */
static void volumes(void)
{
    static const struct { const char *path; bool counted; } at[] = {
        { "/a.mp3", true }, { "/Music/a.mp3", true }, { "/Music/a.jpg", false },
        { "/Photos/a.mp3", false }, { "/iPod_Control/a.mp3", false },
        { "/iPod_Control/Music/F00/a.m4a", true },
        { "/iPod_Control/Music/F00/a.mp4", false }, { "/Music/a.mp4", true },
        { "/iPod_Control/Artwork/a.mp3", false }, { "/.rockbox/a.mp3", false },
        { "/Music/.rockbox/a.mp3", true }, { "/.Trashes/501/a.mp3", false },
        { "/Music/._a.mp3", false }, { "/RECYCLED/a.mp3", false },
        { "/1/2/3/4/5/6/7/8/a.mp3", true },
        { "/1/2/3/4/5/6/7/8/9/a.mp3", false },
    };
    for (size_t i = 0; i < ARRAYLEN(at); i++)
    {
        char p[MAX_PATH];
        check_case = at[i].path;
        CHECK_EQ(disk_use_counts(at[i].path), at[i].counted);
        snprintf(p, sizeof(p), "/<HDD0>%s", at[i].path);
        CHECK_EQ(disk_use_counts(p), at[i].counted);
        /* nor a second volume's, whose folder the walk passes over */
        snprintf(p, sizeof(p), "/<HDD1>%s", at[i].path);
        CHECK(!disk_use_counts(p));
    }
    check_case = NULL;
}

int main(void)
{
    CHECK(mkdtemp(root) != NULL);
    simfs_root(root);
    volumes();
    random_disks();
    lives();
    changes();
    wipe();
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", root);
    CHECK_EQ(system(cmd), 0);
    return check_done("disk use");
}
