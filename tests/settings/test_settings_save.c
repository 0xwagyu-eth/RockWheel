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

/* config.cfg's and .resume.cfg's saves (settings_save_file()) and the boot's
   recovery of them (settings_file_recover()), taken out of apps/settings.c
   as they are (make_src.py), with file_write.c, on simfs.c's disk. Each file
   operation of a save, or of the boot's recovery, in turn fails (EIO, a full
   disk) or has the power cut before it or inside it, as tests/fw does: a
   rename cut inside leaves the file under neither name (fat.c frees the old
   one first), a write cut inside leaves half. After a cut nothing more
   reaches the disk, and the next boot's recovery runs. Then the name has the
   new save or the last whole one before it, whole: never the boot's file
   once a later save was whole, never none once there was one, and nothing
   beside it. An earlier firmware's .new, whole or cut at every length, is
   raised or removed by the boot before anything else. After a failure the
   name has the one before, a full disk is told (library_write_failed()), and
   the next save, before any boot, is whole with nothing beside it.
   At boot each read fails in turn, once or from there on: once, the settings
   are loaded all the same; from there on, nothing is taken for a first start,
   and a save before the next boot leaves a config.cfg that can be read again
   to that boot, but isn't refused over one that can't. A sector bad for good
   keeps none of it from ending. */

#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <errno.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include "file.h"
#include "rbpaths.h"
#include "misc.h"
#include "kernel.h"
#include "settings.h"
#include "health_log.h"
#include "file_write.h"
#include "stubs.h"
#include "check.h"

/* simfs.c's own, which these wrap (the Makefile renames them) */
int simfs_sim_open(const char *name, int oflag, ...);
ssize_t simfs_sim_write(int fildes, const void *buf, size_t nbyte);
int simfs_sim_close(int fildes);
int simfs_sim_rename(const char *old, const char *new);
int simfs_sim_remove(const char *path);
off_t simfs_sim_lseek(int fildes, off_t offset, int whence);

enum fault { NONE, FAIL_EIO, FAIL_NOSPC, CUT_BEFORE, CUT_INSIDE };
static const char *const fault_names[] = {
    "none", "fails (EIO)", "fails (ENOSPC)", "cut before", "cut inside"
};

static struct {
    enum fault fault;
    long at;            /* the operation it hits, from 1; 0 for none */
    long ops;           /* operations so far */
    bool cut;           /* the power went: nothing more reaches the disk */
    int open_fds[64];
    int nopen;
} disk;

static void fd_opened(int fd)
{
    if (fd >= 0 && disk.nopen < (int)ARRAYLEN(disk.open_fds))
        disk.open_fds[disk.nopen++] = fd;
}

static void fd_closed(int fd)
{
    for (int i = 0; i < disk.nopen; i++)
        if (disk.open_fds[i] == fd)
        {
            disk.open_fds[i] = disk.open_fds[--disk.nopen];
            return;
        }
}

/* The operation's turn: true if it does nothing, errno then set; *inside
   if the power goes as it is done. */
static bool op_fails(bool *inside)
{
    *inside = false;
    if (disk.cut)
    {
        errno = EIO;
        return true;
    }
    disk.ops++;
    if (disk.ops != disk.at)
        return false;
    switch (disk.fault)
    {
    case FAIL_EIO:
        errno = EIO;
        return true;
    case FAIL_NOSPC:
        errno = ENOSPC;
        return true;
    case CUT_BEFORE:
        disk.cut = true;
        errno = EIO;
        return true;
    case CUT_INSIDE:
        *inside = true;
        return false;
    default:
        return false;
    }
}

/* the power gone inside an operation: its caller sees it fail */
static int cut_now(void)
{
    disk.cut = true;
    errno = EIO;
    return -1;
}

int sim_open(const char *name, int oflag, ...)
{
    int mode = 0666;
    if (oflag & O_CREAT)
    {
        va_list ap;
        va_start(ap, oflag);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    bool inside;
    if (op_fails(&inside))
        return -1;
    const int fd = simfs_sim_open(name, oflag, mode);
    fd_opened(fd);
    return inside ? cut_now() : fd;
}

ssize_t sim_write(int fildes, const void *buf, size_t nbyte)
{
    bool inside;
    const bool fails = op_fails(&inside);
    if (fails && !disk.cut && errno == ENOSPC && nbyte > 1)
        return simfs_sim_write(fildes, buf, nbyte / 2); /* what fitted */
    if (fails)
        return -1;
    if (inside)
    {
        if (nbyte > 1)
            simfs_sim_write(fildes, buf, nbyte / 2);
        return cut_now();
    }
    return simfs_sim_write(fildes, buf, nbyte);
}

int sim_close(int fildes)
{
    bool inside;
    const bool fails = op_fails(&inside);
    if (disk.cut && !inside)
        return -1; /* left open, as the power found it */
    fd_closed(fildes);
    const int rc = simfs_sim_close(fildes);
    if (inside)
        return cut_now();
    return fails ? -1 : rc;
}

off_t sim_lseek(int fildes, off_t offset, int whence)
{
    bool inside;
    if (op_fails(&inside))
        return -1;
    const off_t at = simfs_sim_lseek(fildes, offset, whence);
    return inside ? cut_now() : at;
}

int sim_rename(const char *old, const char *new)
{
    bool inside;
    if (op_fails(&inside))
        return -1;
    if (inside)
    {
        /* fat.c frees the old name first, so the file has neither */
        simfs_sim_remove(old);
        return cut_now();
    }
    return simfs_sim_rename(old, new);
}

int sim_remove(const char *path)
{
    bool inside;
    if (op_fails(&inside))
        return -1;
    const int rc = simfs_sim_remove(path);
    return inside ? cut_now() : rc;
}

/* the save being written, which settings_write_config() writes */
struct save {
    int id;             /* 0 for none */
    int lines;
    bool header;        /* config.cfg's first line */
};
static const struct save *saving;

static bool settings_write_config(struct fw *w, int options);

/* what the last settings_load_config() read of the file */
static char loaded[65536];
static size_t loaded_len;

/* As apps/settings.c's at boot, for what it returns */
bool settings_load_config(const char *file, bool apply)
{
    (void)apply;
    loaded_len = 0;
    const int fd = open(file, O_RDONLY);
    if (fd < 0)
        return false;
    ssize_t n;
    while ((n = read(fd, loaded + loaded_len, 300)) > 0)
        loaded_len += n;
    close(fd);
    return n == 0;
}

#include SETTINGS_SRC

/* As apps/settings.c's: the header, then each line in four pieces. */
static bool settings_write_config(struct fw *w, int options)
{
    (void)options;
    char value[MAX_PATH];
    bool ok = true;
    if (saving->header)
    {
        const int len = snprintf(value, sizeof(value), "# .cfg file created "
                                 "by rockbox test - http://www.rockbox.org"
                                 "\r\n\r\n");
        ok = fw_put(w, value, len);
    }
    for (int i = 0; ok && i < saving->lines; i++)
    {
        char name[32];
        snprintf(name, sizeof(name), "setting %d", i);
        snprintf(value, sizeof(value), "value %d of save %d",
                 i * 7 + saving->id, saving->id);
        ok = fw_put(w, name, strlen(name)) && fw_put(w, ": ", 2)
             && fw_put(w, value, strlen(value)) && fw_put(w, "\r\n", 2);
    }
    return ok;
}

static size_t save_text(const struct save *s, char *buf, size_t size)
{
    size_t n = 0;
    if (s->header)
        n += snprintf(buf, size, "# .cfg file created by rockbox test - "
                      "http://www.rockbox.org\r\n\r\n");
    for (int i = 0; i < s->lines; i++)
        n += snprintf(buf + n, size - n, "setting %d: value %d of save %d\r\n",
                      i, i * 7 + s->id, s->id);
    return n;
}

static void host_put(const char *path, const void *data, size_t n)
{
    char p[MAX_PATH * 2];
    FILE *f = fopen(simfs_path(path, p, sizeof(p)), "wb");
    if (!f || fwrite(data, 1, n, f) != n)
    {
        perror(p);
        exit(2);
    }
    fclose(f);
}

static long host_get(const char *path, char *buf, size_t size)
{
    char p[MAX_PATH * 2];
    FILE *f = fopen(simfs_path(path, p, sizeof(p)), "rb");
    if (!f)
        return -1;
    const size_t n = fread(buf, 1, size, f);
    fclose(f);
    return (long)n;
}

static bool host_exists(const char *path)
{
    char p[MAX_PATH * 2];
    struct stat st;
    return !stat(simfs_path(path, p, sizeof(p)), &st);
}

static void host_remove(const char *path)
{
    char p[MAX_PATH * 2];
    unlink(simfs_path(path, p, sizeof(p)));
}

static void leftover(const char *file, const char *suffix, char *buf)
{
    snprintf(buf, MAX_PATH, "%s%s", file, suffix);
}

static int leftovers(const char *file)
{
    char name[MAX_PATH];
    int n = 0;
    static const char *const suffixes[] = { ".tmp", ".new", ".old" };
    for (int i = 0; i < 3; i++)
    {
        leftover(file, suffixes[i], name);
        n += host_exists(name);
    }
    return n;
}

static void clear(const char *file)
{
    char name[MAX_PATH];
    host_remove(file);
    static const char *const suffixes[] = { ".tmp", ".new", ".old" };
    for (int i = 0; i < 3; i++)
    {
        leftover(file, suffixes[i], name);
        host_remove(name);
    }
}

/* Which of the saves the name has: its index, -1 for none, -2 for anything
   else (a part, a mix) */
static int under_name(const char *file, const struct save *const *saves,
                      int n)
{
    static char got[65536], want[65536];
    const long len = host_get(file, got, sizeof(got));
    if (len < 0)
        return -1;
    for (int i = 0; i < n; i++)
    {
        const size_t w = save_text(saves[i], want, sizeof(want));
        if ((size_t)len == w && !memcmp(got, want, w))
            return i;
    }
    return -2;
}

static void put_save(const char *path, const struct save *s, long cut)
{
    static char text[65536];
    size_t n = save_text(s, text, sizeof(text));
    if (cut >= 0 && (size_t)cut < n)
        n = cut;
    host_put(path, text, n);
}

static void arm(enum fault fault, long at)
{
    disk.fault = fault;
    disk.at = at;
    disk.ops = 0;
    disk.cut = false;
    stubs.write_failed = 0;
}

/* The next boot: what the power left open is gone, then settings_load()'s
   recovery of the file, with no fault unless one is armed for it. */
static void boot(const char *file, const char *new)
{
    for (int i = 0; i < disk.nopen; i++)
        simfs_sim_close(disk.open_fds[i]);
    disk.nopen = 0;
    settings_file_recover(file, new);
}

static bool save(const char *file, const struct save *s)
{
    saving = s;
    return settings_save_file(file, FW_KEEP, 0);
}

/* the saves, each file's in the order under_name() numbers them */
static const struct save boot_save = { 1, 33, true },
                         earlier_new = { 2, 40, true },
                         session_save = { 3, 47, true },
                         this_save = { 4, 120, true },
                         small_save = { 5, 4, true },
                         resume_boot = { 11, 14, false },
                         resume_session = { 13, 15, false },
                         resume_this = { 14, 16, false };
static const struct save *const config_saves[] = {
    &boot_save, &earlier_new, &session_save, &this_save, &small_save
};
static const struct save *const resume_saves[] = {
    &resume_boot, &resume_session, &resume_this
};

static bool is_config(const char *file)
{
    return !strcmp(file, CONFIGFILE);
}

static const struct save *const *saves_of(const char *file, int *n)
{
    *n = is_config(file) ? (int)ARRAYLEN(config_saves)
                         : (int)ARRAYLEN(resume_saves);
    return is_config(file) ? config_saves : resume_saves;
}

/* s's number in under_name()'s list, -1 for none */
static int index_of(const char *file, const struct save *s)
{
    int n;
    const struct save *const *saves = saves_of(file, &n);
    for (int i = 0; i < n; i++)
        if (saves[i] == s)
            return i;
    return -1;
}

static const struct save *boot_of(const char *file)
{
    return is_config(file) ? &boot_save : &resume_boot;
}

static const struct save *session_of(const char *file)
{
    return is_config(file) ? &session_save : &resume_session;
}

/* A state of the disk before the save, and the save the name then has,
   NULL for none */
struct state {
    const char *name;
    const struct save *(*setup)(const char *file, const char *new);
};

/* nothing: a first start */
static const struct save *setup_none(const char *file, const char *new)
{
    (void)file; (void)new;
    return NULL;
}

/* the file as the boot read it */
static const struct save *setup_boot(const char *file, const char *new)
{
    (void)new;
    put_save(file, boot_of(file), -1);
    return boot_of(file);
}

/* the boot's file, then a whole save before this one */
static const struct save *setup_session(const char *file, const char *new)
{
    (void)new;
    put_save(file, boot_of(file), -1);
    arm(NONE, 0);
    CHECK(save(file, session_of(file)));
    CHECK_EQ(leftovers(file), 0);
    return session_of(file);
}

/* an earlier firmware's whole .new beside the boot's file, raised by this
   firmware's first boot */
static const struct save *setup_earlier_new(const char *file,
                                            const char *new)
{
    put_save(file, &boot_save, -1);
    put_save(new, &earlier_new, -1);
    arm(NONE, 0);
    boot(file, new);
    return &earlier_new;
}

static const struct state states[] = {
    { "first start", setup_none },
    { "the boot's file", setup_boot },
    { "a whole save after the boot", setup_session },
    { "an earlier firmware's .new raised", setup_earlier_new },
};

static long runs, cut_runs, fail_runs, kept_before, raised_new, retries;

/* The save of s over state st with fault at operation at; ops_out, if not
   NULL, gets how many operations the save took. */
static void run(const char *file, const char *new, const struct state *st,
                const struct save *s, enum fault fault, long at,
                long *ops_out)
{
    char what[256];
    snprintf(what, sizeof(what), "%s, %s, save %d, op %ld %s",
             strrchr(file, '/') + 1, st->name, s->id, at, fault_names[fault]);
    check_case = what;
    clear(file);
    arm(NONE, 0);
    int n;
    const struct save *const *saves = saves_of(file, &n);
    const int before = index_of(file, st->setup(file, new));
    CHECK_EQ(under_name(file, saves, n), before);
    const int mine = index_of(file, s);

    arm(fault, at);
    const bool said = save(file, s);
    runs++;
    if (ops_out)
        *ops_out = disk.ops;
    const bool cut = disk.cut;
    if (cut)
        cut_runs++;
    else
    {
        fail_runs += fault != NONE;
        /* what it said is so, and the one before stays otherwise */
        CHECK_EQ(under_name(file, saves, n), said ? mine : before);
        if (fault == NONE)
        {
            CHECK(said);
            CHECK_EQ(stubs.write_failed, 0);
            CHECK_EQ(leftovers(file), 0);
        }
        else if (!said)
        {
            if (fault == FAIL_NOSPC)
                CHECK(stubs.write_failed > 0);
            /* tried again before any boot, as by the next settings_save() */
            arm(NONE, 0);
            CHECK(save(file, s));
            CHECK_EQ(under_name(file, saves, n), mine);
            CHECK_EQ(leftovers(file), 0);
            retries++;
        }
    }
    arm(NONE, 0);
    boot(file, new);
    const int after = under_name(file, saves, n);
    /* never a part, nothing beside it */
    CHECK(after >= -1);
    CHECK_EQ(leftovers(file), 0);
    if (said)
        CHECK_EQ(after, mine);
    /* the new one or the last whole one; none only if there was none */
    CHECK(after == mine || after == before);
    if (before >= 0)
        CHECK(after >= 0);
    if (cut && after == before)
        kept_before++;
    if (cut && after == mine)
        raised_new++;
    check_case = NULL;
}

static void each_cut(const char *file, const char *new, const struct state *st,
                     const struct save *s)
{
    long ops = 0;
    run(file, new, st, s, NONE, 0, &ops);
    for (long at = 1; at <= ops + 1; at++)
        for (enum fault f = FAIL_EIO; f <= CUT_INSIDE; f++)
            run(file, new, st, s, f, at, NULL);
}

/* This firmware's first boot over an earlier firmware's .new cut at length
   cut: whole by the boot's rule (not empty, its last byte a line break), it
   is raised, as that firmware's boot would have; else the boot's file stays.
   Then a save of this firmware's, cut at every operation, over it. */
static void earlier_cut(long cut, bool saves_too)
{
    static char text[65536];
    const size_t len = save_text(&earlier_new, text, sizeof(text));
    const bool whole = cut > 0 && text[cut - 1] == '\n';
    int n;
    const struct save *const *saves = saves_of(CONFIGFILE, &n);
    char what[128];
    snprintf(what, sizeof(what), "an earlier .new cut at %ld of %zu", cut,
             len);
    check_case = what;
    clear(CONFIGFILE);
    put_save(CONFIGFILE, &boot_save, -1);
    put_save(CONFIGFILE_NEW, &earlier_new, cut);
    arm(NONE, 0);
    boot(CONFIGFILE, CONFIGFILE_NEW);
    CHECK_EQ(leftovers(CONFIGFILE), 0);
    if (!whole)
        CHECK_EQ(under_name(CONFIGFILE, saves, n), 0);
    else if ((size_t)cut == len)
        CHECK_EQ(under_name(CONFIGFILE, saves, n), 1);
    else
    {
        /* a cut at a line end, which no size the disk wrote can tell */
        char got[65536];
        CHECK_EQ(host_get(CONFIGFILE, got, sizeof(got)), cut);
        CHECK(!memcmp(got, text, cut));
    }
    runs++;
    check_case = NULL;
    if (!saves_too)
        return;
    /* a save over what that boot left: the new one or that, never none */
    long ops = 0;
    for (long at = 0; at <= ops + 1; at++)
        for (enum fault f = at ? FAIL_EIO : NONE; f <= (at ? CUT_INSIDE : NONE);
             f++)
        {
            snprintf(what, sizeof(what), "an earlier .new cut at %ld, then "
                     "save 4, op %ld %s", cut, at, fault_names[f]);
            check_case = what;
            clear(CONFIGFILE);
            put_save(CONFIGFILE, &boot_save, -1);
            put_save(CONFIGFILE_NEW, &earlier_new, cut);
            arm(NONE, 0);
            boot(CONFIGFILE, CONFIGFILE_NEW);
            static char was[65536];
            const long was_len = host_get(CONFIGFILE, was, sizeof(was));
            arm(f, at);
            const bool said = save(CONFIGFILE, &this_save);
            if (!at)
                ops = disk.ops;
            disk.fault = NONE;
            disk.cut = false;
            boot(CONFIGFILE, CONFIGFILE_NEW);
            static char got[65536];
            const long got_len = host_get(CONFIGFILE, got, sizeof(got));
            const bool is_new = under_name(CONFIGFILE, saves, n) == 3;
            CHECK(is_new || (got_len == was_len && !memcmp(got, was, was_len)));
            if (said)
                CHECK(is_new);
            CHECK(got_len > 0);
            CHECK_EQ(leftovers(CONFIGFILE), 0);
            runs++;
            check_case = NULL;
        }
}

/* The first boot's raise of an earlier firmware's whole .new, cut at each of
   its operations, then the boot after: the .new or the boot's file, whole,
   never none, nothing beside it. Without a fault the .new. */
static void boot_cuts(void)
{
    int n;
    const struct save *const *saves = saves_of(CONFIGFILE, &n);
    long ops = 0;
    for (long at = 0; at <= ops + 1; at++)
        for (enum fault f = at ? FAIL_EIO : NONE; f <= (at ? CUT_INSIDE : NONE);
             f++)
        {
            char what[128];
            snprintf(what, sizeof(what), "the first boot's raise, op %ld %s",
                     at, fault_names[f]);
            check_case = what;
            clear(CONFIGFILE);
            put_save(CONFIGFILE, &boot_save, -1);
            put_save(CONFIGFILE_NEW, &earlier_new, -1);
            arm(f, at);
            boot(CONFIGFILE, CONFIGFILE_NEW);
            if (!at)
                ops = disk.ops;
            const bool cut = disk.cut;
            arm(NONE, 0);
            boot(CONFIGFILE, CONFIGFILE_NEW);
            const int after = under_name(CONFIGFILE, saves, n);
            CHECK(after == 0 || after == 1);
            if (!at)
                CHECK_EQ(after, 1);
            CHECK_EQ(leftovers(CONFIGFILE), 0);
            runs++;
            cut_runs += cut;
            check_case = NULL;
        }
}

/* An empty file, as a computer or an older firmware's cut may leave, with a
   .old beside it: the .old is taken; with none, a first start. */
static void empty_file(void)
{
    int n;
    const struct save *const *saves = saves_of(CONFIGFILE, &n);
    check_case = "an empty config.cfg";
    clear(CONFIGFILE);
    host_put(CONFIGFILE, "", 0);
    char old[MAX_PATH];
    leftover(CONFIGFILE, ".old", old);
    put_save(old, &boot_save, -1);
    arm(NONE, 0);
    boot(CONFIGFILE, CONFIGFILE_NEW);
    CHECK_EQ(under_name(CONFIGFILE, saves, n), 0);
    CHECK_EQ(leftovers(CONFIGFILE), 0);
    clear(CONFIGFILE);
    host_put(CONFIGFILE, "", 0);
    boot(CONFIGFILE, CONFIGFILE_NEW);
    CHECK(!host_exists(CONFIGFILE));
    check_case = NULL;
}

/* What a boot can find: which of ".new", the file and ".old" are there and
   how much of each, -1 for all of it */
static const struct found {
    const char *name;
    bool new, file, old;
    long new_cut, file_cut;
} founds[] = {
    { "the file", false, true, false, -1, -1 },
    { "a whole .new and the file", true, true, false, -1, -1 },
    { "a cut .new and the file", true, true, false, 300, -1 },
    { "a whole .new alone", true, false, false, -1, -1 },
    { "the .old alone", false, false, true, -1, -1 },
    { "a whole .new and the .old", true, false, true, -1, -1 },
    { "a cut .new and the .old", true, false, true, 300, -1 },
    { "the file and the .old", false, true, true, -1, -1 },
    { "an empty file and the .old", false, true, true, -1, 0 },
    { "none", false, false, false, -1, -1 },
};

static void put_found(const struct found *f)
{
    char old[MAX_PATH];
    leftover(CONFIGFILE, ".old", old);
    clear(CONFIGFILE);
    if (f->new)
        put_save(CONFIGFILE_NEW, &earlier_new, f->new_cut);
    if (f->file)
        put_save(CONFIGFILE, &boot_save, f->file_cut);
    if (f->old)
        put_save(old, &session_save, -1);
}

/* settings_load()'s of config.cfg; true for a first start */
static bool load(void)
{
    loaded_len = 0;
    config_unread = !settings_load_file(CONFIGFILE, CONFIGFILE_NEW);
    return file_gone(CONFIGFILE);
}

static bool loaded_is(const struct save *s)
{
    static char text[65536];
    const size_t n = s ? save_text(s, text, sizeof(text)) : 0;
    return n == loaded_len && !memcmp(text, loaded, n);
}

static long unread_runs, unread_boots;

static void fail_reads(long at, long how_many)
{
    stubs.disk_reads = 0;
    stubs.fail_at = at;
    stubs.fail_for = how_many;
}

/* The save after a boot that couldn't read config.cfg, with a disk that
   answers again, or that still can't read the file; then the next boot. */
static void save_after_unread(const struct save *want, bool answers)
{
    if (answers)
        fail_reads(0, 0);
    else
        fail_reads(1, 0);
    const bool there = want != NULL;
    const bool said = save(CONFIGFILE, &this_save);
    CHECK_EQ(said, !(there && answers));
    if (said)
        CHECK(!config_unread);
    /* a change after it is kept like any other */
    if (said)
        CHECK(save(CONFIGFILE, &small_save));
    fail_reads(0, 0);
    CHECK_EQ(load(), false);
    CHECK(!config_unread);
    CHECK(loaded_is(said ? &small_save : want));
    CHECK_EQ(leftovers(CONFIGFILE), 0);
}

static void unread_at_boot(void)
{
    arm(NONE, 0);
    for (size_t i = 0; i < ARRAYLEN(founds); i++)
    {
        const struct found *f = &founds[i];
        /* the newest whole one, as fw_recover() has it */
        const struct save *want = f->new && f->new_cut < 0 ? &earlier_new
                                  : f->file && f->file_cut < 0 ? &boot_save
                                  : f->old ? &session_save : NULL;
        char what[128];
        snprintf(what, sizeof(what), "boot, %s", f->name);
        check_case = what;
        put_found(f);
        fail_reads(0, 0);
        CHECK_EQ(load(), !want);
        CHECK(loaded_is(want) && !config_unread);
        const long reads = stubs.disk_reads;
        for (int once = 0; once < 2; once++)
        for (int answers = 0; answers < 2; answers++)
        for (long at = 1; at <= reads; at++)
        {
            snprintf(what, sizeof(what), "boot, %s, read %ld fails%s%s",
                     f->name, at, once ? " once" : "",
                     answers ? ", then the disk answers" : "");
            check_case = what;
            put_found(f);
            fail_reads(at, once);
            const bool first = load();
            unread_runs++;
            if (once)
            {
                CHECK(loaded_is(want));
                CHECK(!config_unread);
            }
            if (first)
                CHECK(!want);
            if (!config_unread)
                CHECK(loaded_is(want));
            else
            {
                unread_boots++;
                save_after_unread(want, answers);
            }
            fail_reads(0, 0);
        }
    }
    check_case = NULL;
}

/* A sector bad for good. In .new: the file is read, and the .new stays until
   the next save. In config.cfg: no first start, and the next save, which
   isn't refused, has it whole again. */
static void bad_at_boot(void)
{
    static const struct found both = { "", true, true, false, -1, -1 };
    char p[MAX_PATH * 2];
    struct stat st;
    arm(NONE, 0);
    check_case = "a bad .new";
    put_found(&both);
    CHECK(!stat(simfs_path(CONFIGFILE_NEW, p, sizeof(p)), &st));
    stubs.bad_file = st.st_ino;
    for (int boots = 0; boots < 3; boots++)
    {
        CHECK_EQ(load(), false);
        CHECK(loaded_is(&boot_save) && config_unread);
        CHECK(!stat(p, &st) && st.st_ino == stubs.bad_file);
    }
    CHECK(save(CONFIGFILE, &small_save));
    CHECK_EQ(load(), false);
    CHECK(loaded_is(&small_save) && !config_unread);
    CHECK_EQ(leftovers(CONFIGFILE), 0);
    check_case = "a bad config.cfg";
    clear(CONFIGFILE);
    put_save(CONFIGFILE, &boot_save, -1);
    CHECK(!stat(simfs_path(CONFIGFILE, p, sizeof(p)), &st));
    stubs.bad_file = st.st_ino;
    for (int boots = 0; boots < 3; boots++)
    {
        CHECK_EQ(load(), false);
        CHECK(config_unread);
    }
    CHECK(save(CONFIGFILE, &small_save));
    CHECK_EQ(load(), false);
    CHECK(loaded_is(&small_save) && !config_unread);
    CHECK_EQ(leftovers(CONFIGFILE), 0);
    stubs.bad_file = 0;
    check_case = NULL;
}

/* Save Settings' copy (FW_CACHE): whole once it says so; a failure or a cut
   leaves no part under the name, after a failure the file before or, if it
   went before the rename failed, none. */
static void save_copy(void)
{
    static const char path[] = ROCKBOX_DIR "/config01.cfg";
    static const struct save *const saves[] = { &boot_save, &this_save };
    long ops = 0;
    for (long at = 0; at <= ops + 1; at++)
        for (enum fault f = at ? FAIL_EIO : NONE; f <= (at ? CUT_INSIDE : NONE);
             f++)
        {
            char what[128];
            snprintf(what, sizeof(what), "Save Settings' copy, op %ld %s", at,
                     fault_names[f]);
            check_case = what;
            clear(path);
            put_save(path, &boot_save, -1);
            arm(f, at);
            saving = &this_save;
            const bool said = settings_save_file(path, FW_CACHE, 0);
            if (!at)
                ops = disk.ops;
            const bool cut = disk.cut;
            disk.fault = NONE;
            disk.cut = false;
            for (int i = 0; i < disk.nopen; i++)
                simfs_sim_close(disk.open_fds[i]);
            disk.nopen = 0;
            const int after = under_name(path, saves, 2);
            CHECK(after >= -1);
            if (said)
                CHECK_EQ(after, 1);
            else if (!cut)
                CHECK(after == 0 || after == -1);
            if (!cut)
                CHECK_EQ(leftovers(path), 0);
            runs++;
            check_case = NULL;
        }
    clear(path);
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        fprintf(stderr, "usage: %s <empty folder>\n", argv[0]);
        return 2;
    }
    check_time_limit(600);
    char p[MAX_PATH * 2];
    mkdir(argv[1], 0777);
    simfs_root(argv[1]);
    mkdir(simfs_path(ROCKBOX_DIR, p, sizeof(p)), 0777);

    for (size_t i = 0; i < ARRAYLEN(states); i++)
    {
        each_cut(CONFIGFILE, CONFIGFILE_NEW, &states[i], &this_save);
        each_cut(CONFIGFILE, CONFIGFILE_NEW, &states[i], &small_save);
        if (states[i].setup != setup_earlier_new)
            each_cut(RESUMEFILE, RESUMEFILE_NEW, &states[i], &resume_this);
    }
    static char text[65536];
    const long len = save_text(&earlier_new, text, sizeof(text));
    for (long cut = 0; cut <= len; cut++)
        earlier_cut(cut, cut == 0 || cut == 300 || cut == len
                         || (cut > 64 && text[cut - 1] == '\n' && cut < 200));
    boot_cuts();
    empty_file();
    save_copy();
    bad_at_boot();
    unread_at_boot();

    printf("settings: %ld runs: %ld with a failure (%ld saved again), %ld "
           "cut; after the boot the one before %ld times, the new one %ld\n",
           runs, fail_runs, retries, cut_runs, kept_before, raised_new);
    printf("settings: %ld boots with a read that failed, %ld of them without "
           "the settings\n", unread_runs, unread_boots);
    clear(CONFIGFILE);
    clear(RESUMEFILE);
    rmdir(simfs_path(ROCKBOX_DIR, p, sizeof(p)));
    rmdir(argv[1]);
    return check_done("settings");
}
