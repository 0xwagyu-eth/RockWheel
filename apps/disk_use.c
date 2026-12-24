/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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

/* What About's capacity bar divides the used space by. Audio is the files
   the database's scan would take by their names, with its exclusions
   (walk(), audio_name()); Photos is every file in /Photos, where Finder syncs
   the photos, their database and thumbnails. The rest of the used space is
   Other, and the free space is the file system's own count (free_space.c).
   Sizes are the files' lengths, so their clusters' slack is Other; a file of
   2 GB or more reads as 0, as dir.c gives it, and is Other too. */

#include "config.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "string-extra.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "rbpaths.h"
#include "pathfuncs.h"
#include "metadata.h"
#include "health_log.h"
#ifdef HAVE_TAGCACHE
#include "itunesdb.h"
#endif
#include "free_space.h"
#include "disk_use.h"

/* USE_FILE keeps the count. When it doesn't hold any more:
   - USB removes it at the connection, so that the boot after a session whose
     end the iPod didn't see, as in Apple's disk mode, counts again;
   - the library's thread marks it outdated before it changes the database, as
     a power-off may come before the new count (disk_use_outdated());
   - a change made without RockWheel, as in a disk mode entered with the
     buttons, shows at boot by the stamps kept with the count or by the songs'
     bytes the library check's walk met (disk_use_songs()). The free space is
     then counted again too (changed_outside()).
   An episode the iPod removes (tagcache_delete_track()) is just taken off.
   After the check's walk only the photos are left to count. */
#define USE_FILE    ROCKBOX_DIR "/disk_use.dat"
#define USE_MAGIC   0x32535544  /* "DUS2": the count holds */
/* "DUSO": outdated; its stamps and songs' bytes still tell a change made
   without RockWheel. An older firmware takes it for no count. */
#define USE_OUTDATED 0x4f535544
#define PHOTOS_DIR  "Photos"    /* at the volume's root */
#define PHOTO_DB    "Photo Database"
/* Folders in folders below the root: deeper ones are Other, as are those
   whose path is too long. With the root's, one more is open at once. */
#define MAX_DEPTH   8

struct use_file
{
    uint32_t magic;
    uint32_t unused;
    uint64_t audio;
    uint64_t photos;
    /* as they were at the count: others at boot have it made again */
    uint32_t stamp[4];  /* iTunesDB's size and time, the Photo Database's */
};

static bool looked;     /* the file read, at the first call */
static bool have;       /* audio and photos hold */
static bool tells;      /* other songs' bytes than audio are a change made
                           without RockWheel */
static bool owed;
static bool dirty;      /* a removal taken off, not written yet */
static uint64_t audio, photos;

/* the songs' bytes by the library check's walk, used by the next count alone;
   USB and a removal drop them */
static struct {
    bool known;
    uint64_t bytes;
} checked;

/* where in the disk a folder is: its files' kind goes by it */
enum place { ANYWHERE, IN_PHOTOS, IN_IPOD_CONTROL, IN_FINDER };

/* The audio of a folder and those below it, summed for both cases, the folder
   above it being counted or not: whether it has a database.unignore or
   database.ignore itself is known only at its listing's end. */
struct audio_sum { uint64_t counted, ignored; };

/* the walk's */
static char path[MAX_PATH];
static void (*show_files)(unsigned long files);
static bool (*keep_going)(void);
static bool stopped;
static long next_look;
static long cluster[MAX_DEPTH + 1]; /* the folders it is in, by first cluster */
static unsigned long files, unopened, loops;
static uint64_t walk_photos;

static uint64_t removing;   /* the size of an audio file being removed */

/* The Photo Database's size and time, as Photos' panel takes them */
static void photo_db_stamp(uint32_t *size, uint32_t *mtime)
{
    *size = *mtime = 0;
    DIR *dir = opendir("/" PHOTOS_DIR);
    if (!dir)
        return;
    struct dirent *entry;
    while ((entry = readdir(dir)))
    {
        if (strcasecmp(entry->d_name, PHOTO_DB))
            continue;
        const struct dirinfo info = dir_get_info(dir, entry);
        *size = info.size;
        *mtime = info.mtime;
        break;
    }
    closedir(dir);
}

static void stamp_now(uint32_t stamp[4])
{
    stamp[0] = stamp[1] = 0;
#ifdef HAVE_TAGCACHE
    if (!itunesdb_stamp(&stamp[0], &stamp[1]))
        stamp[0] = stamp[1] = 0;
#endif
    photo_db_stamp(&stamp[2], &stamp[3]);
}

/* After a change made without RockWheel: the free space's count is owed until
   it is made (free_space_disk_changed()), as USE_FILE will soon have the
   changed disk's stamps */
static void changed_outside(const char *what)
{
    tells = false;
    health_note("disk changed without RockWheel: %s", what);
    free_space_disk_changed();
}

static void look(void)
{
    if (looked)
        return;
    looked = true;
    struct use_file f;
    uint32_t now[4];
    const int fd = open(USE_FILE, O_RDONLY);
    const bool kept = fd >= 0 && read(fd, &f, sizeof(f)) == sizeof(f)
                      && (f.magic == USE_MAGIC || f.magic == USE_OUTDATED);
    if (fd >= 0)
        close(fd);
    if (kept)
    {
        audio = f.audio;
        photos = f.photos;
        tells = true;
        stamp_now(now);
        have = f.magic == USE_MAGIC;
        if (memcmp(now, f.stamp, sizeof(now)))
        {
            have = false;
            changed_outside(memcmp(now, f.stamp, sizeof(now[0]) * 2)
                            ? "iTunesDB" : "the Photo Database");
        }
    }
    if (!have)
        owed = true;
}

/* Keeps the count for a later boot, or none if it can't be written whole. */
static void keep(void)
{
    struct use_file f = { have ? USE_MAGIC : USE_OUTDATED, 0, audio, photos,
                          { 0, 0, 0, 0 } };
    stamp_now(f.stamp);
    dirty = false;
    const int fd = open(USE_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0)
    {
        const bool whole = write(fd, &f, sizeof(f)) == sizeof(f);
        if (close(fd) != 0 || !whole)
            remove(USE_FILE); /* counted again at the next boot */
    }
}

void disk_use_usb_connected(void)
{
    look();
    have = tells = dirty = false;
    remove(USE_FILE);
}

void disk_use_usb_ended(void)
{
    look();
    have = checked.known = false;
    owed = true;
}

/* Says in the file kept that its count doesn't hold: its stamps and bytes
   stay, for the next boot to tell a change by them. */
void disk_use_outdated(void)
{
    uint32_t magic;
    const int fd = open(USE_FILE, O_RDWR);
    if (fd < 0)
        return;
    bool said = read(fd, &magic, sizeof(magic)) == sizeof(magic);
    if (said && magic == USE_MAGIC)
    {
        magic = USE_OUTDATED;
        said = lseek(fd, 0, SEEK_SET) == 0
               && write(fd, &magic, sizeof(magic)) == sizeof(magic);
    }
    if (close(fd) != 0 || !said)
        remove(USE_FILE);
}

void disk_use_library_changed(void)
{
    look();
    have = false;
    owed = true;
    disk_use_outdated();
}

void disk_use_songs(bool known, uint64_t bytes)
{
    checked.known = known;
    checked.bytes = bytes;
}

bool disk_use_due(void)
{
    look();
    return owed;
}

/* Lets the other threads run a moment, and asks the caller's go_on, every
   twentieth of a second. */
static void now_and_then(void)
{
    if (!TIME_AFTER(current_tick, next_look))
        return;
    yield();
    if (show_files)
        show_files(files);
    if (keep_going && !keep_going())
        stopped = true;
    next_look = current_tick + HZ / 20;
}

/* What the database's scan passes over, files and folders: "." and "..",
   the Mac's own names, and RockWheel's own folder at the root */
static bool passed_over(int depth, const char *name)
{
    return is_dotdir_name(name) || is_macos_name(name)
           || (depth == 0 && !strcasecmp(name, ROCKBOX_DIR + 1));
}

/* Windows's Recycle Bin at the root, as the database's scan has it:
   $RECYCLE.BIN, or RECYCLED in capitals */
static bool windows_bin(const char *name)
{
    return !strcasecmp(name, "$RECYCLE.BIN") || !strcmp(name, "RECYCLED");
}

/* what a name is by its extension; MP4 is audio, but not in Finder's folder */
enum kind { NOT_AUDIO, AUDIO, MP4 };

static enum kind kind_of(const char *name, const char *ext)
{
    static const char *const not_audio[] = { "wmv", "asf", "rm", "rmvb", "iso" };
    if (probe_file_format(name) == AFMT_UNKNOWN)
        return NOT_AUDIO;
    for (size_t i = 0; i < ARRAYLEN(not_audio); i++)
    {
        if (!strcasecmp(ext, not_audio[i]))
            return NOT_AUDIO;
    }
    return strcasecmp(ext, "mp4") ? AUDIO : MP4;
}

/* Whether the name is an audio file's: one Rockbox plays, except types that are
   as often a video or a disk image. An .mp4 is a video in Finder's folder, as
   Finder copies AAC music as .m4a, .m4b or .m4p, and music elsewhere; so one
   of sound alone in Finder's folder counts as Other. The kinds of the last few
   extensions are kept, as probe_file_format() compares a name with every one
   Rockbox plays. */
static bool audio_name(const char *name, bool finder)
{
    static struct { char ext[8]; enum kind kind; } last[4];
    static unsigned int next;
    const char *ext = strrchr(name, '.');
    if (!ext || !*++ext)
        return false;
    enum kind kind;
    size_t i = 0;
    while (i < ARRAYLEN(last) && strcmp(last[i].ext, ext))
        i++;
    if (i < ARRAYLEN(last))
        kind = last[i].kind;
    else
    {
        kind = kind_of(name, ext);
        if (strlen(ext) < sizeof(last[0].ext))
        {
            strcpy(last[next].ext, ext);
            last[next].kind = kind;
            next = (next + 1) % ARRAYLEN(last);
        }
    }
    return kind == AUDIO || (kind == MP4 && !finder);
}

/* Returns a folder's place, by its name and that of the one it's in. */
static enum place place_of(enum place outer, int depth, const char *name)
{
    if (depth == 0 && !strcasecmp(name, PHOTOS_DIR))
        return IN_PHOTOS;
    if (depth == 0 && !strcasecmp(name, "iPod_Control"))
        return IN_IPOD_CONTROL;
    if (depth == 1 && outer == IN_IPOD_CONTROL && !strcasecmp(name, "Music"))
        return IN_FINDER;
    return outer;
}

/* Walks the folder at path, depth folders down from the root, and returns its
   audio. Of names that begin with a dot only the Mac's own are left out
   (passed_over()); in iPod_Control only Finder's Music has audio. */
static struct audio_sum walk(int depth, enum place place)
{
    struct audio_sum sum = { 0, 0 };
    DIR *dir = opendir(path);
    if (!dir)
    {
        unopened++;
        return sum;
    }
    const size_t len = strlen(path);
    cluster[depth] = dir_get_info(dir, NULL).firstcluster;
    uint64_t own = 0; /* its own files' */
    bool ignore = false, unignore = false;
    struct dirent *entry;
    while (!stopped && (entry = readdir(dir)) != NULL)
    {
        const char *name = entry->d_name;
        const struct dirinfo info = dir_get_info(dir, entry);
        now_and_then();
        /* as the database's scan does, and another volume's mount point */
        if (passed_over(depth, name)
            || (info.attribute & (ATTR_VOLUME | ATTR_VOLUME_ID | ATTR_LINK)))
            continue;
        if (info.attribute & ATTR_DIRECTORY)
        {
            const size_t name_len = strlen(name);
            if (depth >= MAX_DEPTH || len + 1 + name_len >= sizeof(path)
                || (depth == 0 && windows_bin(name)))
                continue;
            /* a damaged FAT can link a folder back to one it is in: its
               files would be counted again, as many times as it's deep */
            bool loop = false;
            for (int i = 0; info.firstcluster && i <= depth; i++)
                loop |= cluster[i] == info.firstcluster;
            if (loop)
            {
                loops++;
                continue;
            }
            if (len > 1)
                path[len] = '/';
            memcpy(path + len + (len > 1), name, name_len + 1);
            const struct audio_sum in = walk(depth + 1,
                                             place_of(place, depth, name));
            sum.counted += in.counted;
            sum.ignored += in.ignored;
            path[len] = '\0';
            continue;
        }
        files++;
        if (place == IN_PHOTOS)
            walk_photos += info.size;
        else if (!strcasecmp(name, "database.ignore"))
            ignore = true;
        else if (!strcasecmp(name, "database.unignore"))
            unignore = true;
        else if (place != IN_IPOD_CONTROL
                 && audio_name(name, place == IN_FINDER))
            own += info.size;
    }
    closedir(dir);
    sum.counted += own;
    /* database.ignore leaves out the files of this folder and those below it, a
       database.unignore takes them in again; heeded where the database's scan
       heeds them, so not in Finder's folders below /iPod_Control/Music */
    if (ignore != unignore && (place == ANYWHERE || place == IN_IPOD_CONTROL
                               || (place == IN_FINDER && depth == 2)))
    {
        if (ignore)
            sum.counted = sum.ignored;
        else
            sum.ignored = sum.counted;
    }
    return sum;
}

/* Whether a database.ignore leaves Finder's songs out: the library check,
   which goes by iTunesDB for them, looks for none there. */
static bool finder_ignored(void)
{
    return file_exists("/iPod_Control/database.ignore")
           || file_exists("/iPod_Control/Music/database.ignore");
}

void disk_use_look(void)
{
    look();
    if (tells && checked.known && checked.bytes != audio && !finder_ignored())
        changed_outside("the songs' bytes by the library check");
}

bool disk_use_count(void (*progress)(unsigned long files), bool (*go_on)(void))
{
    disk_use_look();
    bool songs = checked.known;
    checked.known = false;
    if (!owed && !(songs && checked.bytes != audio))
        return true;
    if (go_on && !go_on())
        return false;

    const long start = current_tick;
    songs = songs && !finder_ignored();
    if (!owed)
    {
        if (!songs)
            return true; /* the same but for Finder's, which don't count */
        disk_use_library_changed();
    }
    show_files = progress;
    keep_going = go_on;
    stopped = false;
    next_look = current_tick + HZ / 20;
    files = unopened = loops = 0;
    walk_photos = 0;
    uint64_t walk_audio = checked.bytes;
    cpu_boost(true);
    if (songs)
    {
        cluster[0] = 0;
        strcpy(path, "/" PHOTOS_DIR);
        if (dir_exists(path))
            walk(1, IN_PHOTOS);
    }
    else
    {
        strcpy(path, "/");
        walk_audio = walk(0, ANYWHERE).counted;
    }
    cpu_boost(false);
    if (stopped)
        return false; /* owed still, from the start the next time */

    /* before the file says the songs as they are now */
    if (tells && walk_audio != audio)
        changed_outside("the songs' bytes");
    owed = false;
    audio = walk_audio;
    photos = walk_photos;
    have = tells = true;
    keep();
    /* in units of 1000, as About's */
    health_note("disk use counted: audio %lu MB%s, photos %lu MB, %lu files"
                " in %ld ms, %lu folders not opened, %lu loops",
                (unsigned long)(audio / 1000000),
                songs ? " by the library check" : "",
                (unsigned long)(photos / 1000000), files,
                (current_tick - start) * 1000 / HZ, unopened, loops);
    return true;
}

/* the folder disk_use_counts() was last asked about, as the check asks for a
   folder's files one after another */
static struct {
    char path[MAX_PATH];
    size_t len;
    bool known;
    bool top;       /* the root */
    bool audio;     /* audio is counted in it */
    bool finder;
} folder;

/* Finds what the walk makes of the folder of these len bytes, by each name on
   the way to it. */
static void folder_look(const char *path, size_t len)
{
    memcpy(folder.path, path, len);
    folder.path[len] = '\0';
    folder.len = len;
    folder.known = true;
    folder.audio = false;
    const char *p = folder.path;
#ifdef HAVE_MULTIVOLUME
    /* the first volume's, by its name or without: the walk enters no other */
    const int volume = path_strip_volume(folder.path, &p, false);
    if (volume > 0 && volume != ROOT_VOLUME)
        return;
#endif
    enum place place = ANYWHERE;
    int depth = 0;
    while (*p == '/')
    {
        const char *start = ++p;
        while (*p && *p != '/')
            p++;
        char name[MAX_PATH];
        strmemccpy(name, start, p - start + 1);
        if (passed_over(depth, name) || depth >= MAX_DEPTH
            || (depth == 0 && windows_bin(name)))
            return;
        place = place_of(place, depth++, name);
    }
    folder.top = depth == 0;
    folder.finder = place == IN_FINDER;
    folder.audio = place == ANYWHERE || place == IN_FINDER;
}

bool disk_use_counts(const char *path)
{
    const char *slash = strrchr(path, '/');
    const size_t len = slash ? (size_t)(slash - path) : 0;
    if (!slash || len >= sizeof(folder.path))
        return false;
    if (!folder.known || len != folder.len || memcmp(path, folder.path, len))
        folder_look(path, len);
    return folder.audio && !passed_over(folder.top ? 0 : 1, slash + 1)
           && audio_name(slash + 1, folder.finder);
}

void disk_use_removing(const char *path)
{
    removing = 0;
    if (!disk_use_counts(path))
        return;
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return;
    const off_t bytes = ffilesize(fd);
    close(fd);
    if (bytes > 0)
        removing = bytes;
}

void disk_use_removed(void)
{
    look();
    checked.known = false;
    if ((have || tells) && removing)
    {
        audio -= MIN(audio, removing);
        dirty = true;
    }
    removing = 0;
}

void disk_use_flush(void)
{
    if (dirty)
        keep();
}

bool disk_use_get(uint64_t *audio_bytes, uint64_t *photo_bytes)
{
    look();
    if (!have)
        return false;
    *audio_bytes = audio;
    *photo_bytes = photos;
    return true;
}
