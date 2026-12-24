/* What one read that fails does to the files: each operation on a FAT32
   volume in memory, with its nth read failing, for every n it has. Whichever
   it is, a FAT's sector or a folder's, no other file may change, no error may
   pass for "no such file" or a full disk, and a success must be one. What an
   operation that failed leaves must be the state before it, the one after it
   or one that a power cut inside it leaves too: those come from the same
   operation cut after each of its writes. All of it is read from the volume
   by this file's own reader. Then the file system's view must be the
   volume's, with the folder cache and without, and the next operations in the
   same folder must leave the others as they were.

   test_badread [CASE]   each case runs in a process of its own */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include "file.h"
#include "dir.h"
#include "fat.h"
#include "file_map.h"
#include "disk_cache.h"
#include "pathfuncs.h"
#include "fileobj_mgr.h"
#include "rb_namespace.h"
#include "file_internal.h"
#include "dircache.h"
#include "core_alloc.h"
#include "thread.h"
#include "kernel.h"
#include "audio.h"
#include "posix.h"

/** What dircache.c takes from the rest of the firmware **/

int locks_held;
static void *core_block;

int core_alloc_ex(size_t size, struct buflib_callbacks *ops)
{
    (void)ops;
    core_block = malloc(size);
    return core_block ? 1 : -1;
}

int core_free(int handle)
{
    if (handle > 0)
    {
        free(core_block);
        core_block = NULL;
    }
    return 0;
}

void *core_get_data(int handle) { return handle > 0 ? core_block : NULL; }
void core_pin(int handle) { (void)handle; }
void core_unpin(int handle) { (void)handle; }

bool core_shrink(int handle, void *new_start, size_t new_size)
{
    (void)handle; (void)new_start; (void)new_size;
    return true;
}

size_t audio_buffer_available(void) { return 8 * 1024 * 1024; }

bool volume_ismounted(IF_MV_NONVOID(int volume))
{
    return fat_ismounted(IF_MV(volume));
}

void queue_init(struct event_queue *q, bool register_queue)
{
    (void)register_queue;
    q->count = 0;
}

void queue_post(struct event_queue *q, long id, intptr_t data)
{
    if (q->count < (int)(sizeof q->events / sizeof q->events[0]))
        q->events[q->count++] = (struct queue_event){ id, data };
}

void queue_wait_w_tmo(struct event_queue *q, struct queue_event *ev, int ticks)
{
    (void)ticks;
    if (!q->count)
    {
        *ev = (struct queue_event){ SYS_TIMEOUT, 0 };
        return;
    }
    *ev = q->events[0];
    memmove(q->events, q->events + 1, --q->count * sizeof q->events[0]);
}

bool queue_peek_ex(struct event_queue *q, struct queue_event *ev,
                   unsigned int flags, long id)
{
    (void)ev; (void)flags;
    for (int i = 0; i < q->count; i++)
        if (q->events[i].id == id)
            return true;
    return false;
}

static void (*thread_due)(void);

unsigned int create_thread(void (*function)(void), void *stack,
                           size_t stack_size, unsigned int flags,
                           const char *name)
{
    (void)stack; (void)stack_size; (void)flags; (void)name;
    thread_due = function;
    return 1;
}

void thread_wait(unsigned int id)
{
    (void)id;
    void (*run)(void) = thread_due;
    thread_due = NULL;
    if (run)
        run();
}

void sleep(unsigned int ticks)
{
    current_tick += ticks;
    thread_wait(1);
}

void yield(void) { }

/** The volume, in memory **/

#define CLUSTERS 66000ul
#define SPC      2                              /* 1 KB of 512 bytes */
#define CLUSTER  (SPC * 512)
#define SLOTS    (CLUSTER / 32)                 /* a cluster's entries */
#define RSVD     32
#define PER      128                            /* entries in a FAT sector */
#define FATSZ    ((CLUSTERS + 2 + PER - 1) / PER)               /* 516 */
#define DATA_LBA (RSVD + 2ul * FATSZ)
#define TOTAL    (DATA_LBA + CLUSTERS * SPC)
#define END      0x0fffffffu
#define BAD      0x0ffffff7u

static uint8_t *disk, *made;                    /* as it is, as built */

/* its writes since it was built, to take back and to cut */
static struct { uint32_t sector, count; uint8_t *was, *is; } *log_;
static int writes, writes_room;

/* the read that fails: the nth from here (< 0: none), and with it, for the
   rest of the operation, nothing, its sectors again or every other read */
enum { ONCE, SECTOR, DEAD, KINDS };
static const char *const kind_name[KINDS] = { "once", "that sector", "all on" };
static long fail_in = -1;
static int fail_kind;
static uint64_t failed_first, failed_end;       /* ...the sectors */
static bool failing;
static long reads, reads_failed;
static bool failed_fat;                         /* the FAT's */

int storage_read_sectors(sector_t start, int count, void *buf)
{
    reads++;
    bool fail = start + count > TOTAL;
    if (failing)
        fail |= fail_kind == DEAD || (fail_kind == SECTOR
                && start < failed_end && start + count > failed_first);
    if (fail_in >= 0 && fail_in-- == 0)
    {
        fail = failing = true;
        failed_first = start;
        failed_end = start + count;
        failed_fat = start >= RSVD && start < DATA_LBA;
    }
    if (fail)
    {
        reads_failed++;
        memset(buf, 0xb5, (size_t)count * 512); /* it leaves anything there */
        return -4;
    }
    memcpy(buf, disk + start * 512, (size_t)count * 512);
    return 0;
}

int storage_write_sectors(sector_t start, int count, const void *buf)
{
    if (start < RSVD ? start != 1 : start + count > TOTAL)
        panicf("a write to sector %lu", (unsigned long)start);
    if (writes == writes_room)
    {
        writes_room = writes_room ? writes_room * 2 : 256;
        log_ = realloc(log_, writes_room * sizeof *log_);
    }
    const size_t n = (size_t)count * 512;
    log_[writes].sector = start;
    log_[writes].count = count;
    log_[writes].was = malloc(2 * n);
    log_[writes].is = log_[writes].was + n;
    memcpy(log_[writes].was, disk + start * 512, n);
    memcpy(log_[writes].is, buf, n);
    writes++;
    memcpy(disk + start * 512, buf, n);
    return 0;
}

static void take_back(void)
{
    while (writes)
    {
        writes--;
        memcpy(disk + log_[writes].sector * 512ul, log_[writes].was,
               log_[writes].count * 512ul);
        free(log_[writes].was);
    }
}

/** What it holds **/

static void put16(uint8_t *p, unsigned int v) { p[0] = v; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}
static unsigned int get16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t get32(const uint8_t *p)
{
    return get16(p) | (uint32_t)get16(p + 2) << 16;
}

static uint32_t fat_at(unsigned long c)
{
    return get32(disk + RSVD * 512 + c * 4) & 0x0fffffff;
}

static void set_fat(unsigned long c, uint32_t v)
{
    put32(disk + RSVD * 512 + c * 4, v);
    put32(disk + (RSVD + FATSZ) * 512 + c * 4, v);
}

static uint8_t *cluster_at(unsigned long c)
{
    return disk + (DATA_LBA + (c - 2) * SPC) * 512;
}

/* the clusters in use, each in another sector of the FAT than the one before;
   above them TAKEN sectors of it are full, so that the search for a free
   cluster puts all else out of the cache */
#define USED_SECTORS 100
#define TAKEN        380
static unsigned long taken;

static unsigned long take(void)
{
    const unsigned long range = USED_SECTORS * PER - 2;
    const unsigned long c = 2 + taken++ * 131 % range;
    if (taken > range || fat_at(c))
        panicf("no more clusters for the volume");
    set_fat(c, END);
    return c;
}

static uint8_t byte_of(int file, int at)
{
    return (at * 7 + at / 251 + file * 31) & 0xff;
}

static unsigned long make_chain(int file, int size)
{
    unsigned long first = 0, last = 0;
    for (int at = 0; at < size; at += CLUSTER)
    {
        const unsigned long c = take();
        if (last)
            set_fat(last, c);
        else
            first = c;
        for (int i = 0; i < CLUSTER; i++)
            cluster_at(c)[i] = at + i < size ? byte_of(file, at + i) : 0xee;
        last = c;
    }
    return first;
}

struct folder
{
    uint8_t slot[2048][32];
    int n;
    unsigned long first;
    char path[80];
};

static const uint8_t name_at[13] =
    { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

static uint8_t checksum(const uint8_t *dos)
{
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++)
        sum = (sum << 7) + (sum >> 1) + dos[i];
    return sum;
}

static void put_short(uint8_t *p, const char *dos, int attr, unsigned long c,
                      uint32_t size)
{
    memcpy(p, dos, 11);
    p[11] = attr;
    put16(p + 24, (2026 - 1980) << 9 | 12 << 5 | 1);
    put16(p + 20, c >> 16);
    put16(p + 26, c);
    put32(p + 28, size);
}

static void add(struct folder *f, const char *name, int attr, unsigned long c,
                uint32_t size)
{
    static int number;
    char dos[12];
    snprintf(dos, sizeof dos, "N%07dX  ", number++);
    const uint8_t sum = checksum((const uint8_t *)dos);
    const int len = strlen(name), longs = (len + 12) / 13;
    for (int ord = longs; ord > 0; ord--)
    {
        uint8_t *p = f->slot[f->n++];
        p[0] = ord | (ord == longs ? 0x40 : 0);
        p[11] = 0x0f;
        p[13] = sum;
        for (int i = 0; i < 13; i++)
        {
            const int k = (ord - 1) * 13 + i;
            put16(p + name_at[i], k < len ? (uint8_t)name[k]
                                          : k == len ? 0 : 0xffff);
        }
    }
    put_short(f->slot[f->n++], dos, attr, c, size);
}

/* what is on the volume, by the builder and by the reader */
struct file
{
    char path[320];
    unsigned int key;           /* of the path, 0 until looked for */
    bool dir;
    int size;                   /* the entry's */
    int bytes;                  /* its chain's, up to the size */
    int over;                   /* its chain's clusters past the size */
    int number;                 /* the builder's: its bytes are byte_of()'s */
    unsigned long up;           /* a folder's '..' */
    unsigned long first;
    uint8_t *data;
};
#define FILES 600
static struct file built[FILES], found[FILES];
static int builts, founds;

static void begin(struct folder *f, const struct folder *parent,
                  const char *name)
{
    memset(f, 0, sizeof *f);
    f->first = take();
    if (!parent)
        return;
    snprintf(f->path, sizeof f->path, "%s/%s", parent->path, name);
    put_short(f->slot[f->n++], ".          ", 0x10, f->first, 0);
    put_short(f->slot[f->n++], "..         ", 0x10,
              parent->path[0] ? parent->first : 0, 0);
}

static void add_file(struct folder *f, const char *name, int size)
{
    const int number = builts++;
    struct file *b = &built[number];
    memset(b, 0, sizeof *b);
    snprintf(b->path, sizeof b->path, "%s/%s", f->path, name);
    b->size = b->bytes = size;
    b->number = number;
    add(f, name, 0x20, make_chain(number, size), size);
}

/* full: its last cluster has no room for a name of more than two entries.
   spare: one more cluster in its chain, after its end mark, with entries of
   another life in it */
static void end(struct folder *f, struct folder *parent, bool full, bool spare)
{
    char pad[16];
    for (int i = 0; full && f->n % SLOTS && f->n % SLOTS < SLOTS - 2; i++)
    {
        snprintf(pad, sizeof pad, "%d.pad", i);
        add_file(f, pad, 0);
    }
    while (full && f->n % SLOTS)
        put_short(f->slot[f->n++], "\xe5LD     MP3", 0x20, 0, 0);
    int clusters = (f->n + SLOTS - 1) / SLOTS;
    unsigned long c = f->first;
    for (int i = 0; i < clusters + spare; i++)
    {
        memset(cluster_at(c), 0, CLUSTER);
        if (i < clusters)
            memcpy(cluster_at(c), f->slot[i * SLOTS], CLUSTER);
        else
            for (int k = 0; k < SLOTS; k++)
                put_short(cluster_at(c) + k * 32, "GHOST   MP3", 0x20, 3, 999);
        if (i + 1 < clusters + spare)
        {
            const unsigned long next = take();
            set_fat(c, next);
            c = next;
        }
    }
    if (!parent)
        return;
    struct file *b = &built[builts++];
    memset(b, 0, sizeof *b);
    strcpy(b->path, f->path);
    b->dir = true;
    b->first = f->first;
    add(parent, strrchr(f->path, '/') + 1, 0x10, f->first, 0);
}

#define LONG_FILE "/Full/long.bin"
#define LONG_SIZE (40 * CLUSTER + 300)
#define BIG_SIZE  (70 * CLUSTER + 100)          /* over O_TRUNC_THRESH */

/* the next cluster but those of the full sectors */
static unsigned long after(unsigned long c)
{
    return ++c == USED_SECTORS * PER ? (USED_SECTORS + TAKEN) * PER : c;
}

static unsigned long count_free(void)
{
    unsigned long n = 0;
    for (unsigned long c = 2; c < CLUSTERS + 2; c = after(c))
        n += !fat_at(c);
    return n;
}

static void put_fsinfo(uint32_t free, uint32_t next)
{
    uint8_t *s = disk + 512;
    put32(s, 0x41615252u);
    put32(s + 484, 0x61417272u);
    put32(s + 488, free);
    put32(s + 492, next);
    put32(s + 508, 0xaa550000u);
}

static void build(void)
{
    static struct folder root, early, full, room, sub, other;
    char name[80];

    disk = calloc(TOTAL, 512);
    uint8_t *s = disk;
    memcpy(s, "\xeb\x58\x90MSWIN4.1", 11);
    put16(s + 11, 512);
    s[13] = SPC;
    put16(s + 14, RSVD);
    s[16] = 2;
    s[21] = 0xf8;
    put32(s + 32, TOTAL);
    put32(s + 36, FATSZ);
    put32(s + 44, 2);
    put16(s + 48, 1);
    put16(s + 50, 6);
    s[66] = 0x29;
    memcpy(s + 71, "BADREAD    FAT32   ", 19);
    s[510] = 0x55; s[511] = 0xaa;
    set_fat(0, 0x0ffffff8);
    set_fat(1, END);

    begin(&root, NULL, NULL);
    /* one whose last cluster the FAT names in a sector that the search for a
       free one puts out of the cache */
    begin(&early, &root, "Early");
    for (int i = 0; i < 15; i++)
    {
        snprintf(name, sizeof name, "%d.mp3", i);
        add_file(&early, name, 0);
    }
    end(&early, &root, true, false);

    /* one that with its part of the FAT is more than the cache holds */
    begin(&full, &root, "Full");
    add_file(&full, "long.bin", LONG_SIZE);
    add_file(&full, "big.bin", BIG_SIZE);
    for (int i = 0; i < 150; i++)
    {
        snprintf(name, sizeof name, "%02d A song whose name takes a few "
                 "entries of its folder.mp3", i);
        add_file(&full, name, i % 9 ? 300 * (i % 60) : 0);
    }
    end(&full, &root, true, false);

    begin(&room, &root, "Room");
    for (int i = 0; i < 30; i++)
    {
        snprintf(name, sizeof name, "%02d Another song of some length.mp3", i);
        add_file(&room, name, 700 + i);
    }
    begin(&sub, &room, "Moved folder");
    add_file(&sub, "inside.mp3", 3000);
    end(&sub, &room, false, false);
    while (room.n % SLOTS != SLOTS - 3)         /* less than a new name takes */
        put_short(room.slot[room.n++], "\xe5LD     MP3", 0x20, 0, 0);
    add(&room, "last.mp3", 0x20, 0, 0);
    built[builts++] = (struct file){ .path = "/Room/last.mp3" };
    end(&room, &root, false, true);

    begin(&other, &root, "Other");
    add_file(&other, "one.mp3", 2500);
    begin(&sub, &other, "Empty");
    for (int i = 0; i < 100; i++)
        put_short(sub.slot[sub.n++], "\xe5LD     MP3", 0x20, 0, 0);
    end(&sub, &other, false, false);
    /* one whose place a longer name takes: from the sector before it on, or
       with one more before it from a sector's start on */
    for (int more = 0; more < 2; more++)
    {
        begin(&sub, &other, more ? "Changed 2" : "Changed");
        for (int i = 0; i < 6 + more; i++)
        {
            snprintf(name, sizeof name, "%d.mp3", i);
            add_file(&sub, name, 900);
        }
        for (int i = 0; i < 2; i++)
            put_short(sub.slot[sub.n++], "\xe5LD     MP3", 0x20, 0, 0);
        add_file(&sub, "between.mp3", 900);
        for (int i = 0; i < 4; i++)
            put_short(sub.slot[sub.n++], "\xe5LD     MP3", 0x20, 0, 0);
        add_file(&sub, "last.mp3", 900);
        end(&sub, &other, false, false);
    }
    end(&other, &root, false, false);
    end(&root, NULL, false, false);

    for (unsigned long c = 2; c < (USED_SECTORS + TAKEN) * PER; c++)
        if (!fat_at(c))
            set_fat(c, BAD);
    put_fsinfo(count_free(), 3);

    for (int i = 0; i < builts; i++)
    {
        built[i].data = malloc(built[i].size + 1);
        for (int k = 0; k < built[i].size; k++)
            built[i].data[k] = byte_of(built[i].number, k);
    }
    made = malloc(TOTAL * 512);
    memcpy(made, disk, TOTAL * 512);
}

/** Its own reader **/

static int failures;
static const char *doing = "";
static char trouble[300];       /* the first thing wrong with the volume */

static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (failures++ < 12)
    {
        printf("  FAILED %s: ", doing);
        vprintf(fmt, ap);
        printf("\n");
    }
    va_end(ap);
}

static void wrong(const char *fmt, ...)
{
    if (trouble[0])
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(trouble, sizeof trouble, fmt, ap);
    va_end(ap);
}

static uint8_t owned[CLUSTERS + 2];

/* a chain's clusters, each its own */
static int follow(unsigned long c, unsigned long *out, const char *whose)
{
    int n = 0;
    for (; c >= 2 && c < CLUSTERS + 2 && n < 1000; c = fat_at(c))
    {
        if (owned[c])
        {
            wrong("a cluster of %s is another's too", whose);
            return n;
        }
        if (!fat_at(c))
        {
            wrong("a cluster of %s is free", whose);
            return n;
        }
        owned[c] = 1;
        out[n++] = c;
    }
    if (n && c < 0x0ffffff8u)
        wrong("the chain of %s ends with %lx", whose, c);
    return n;
}

static void read_folder(unsigned long first, const char *path, int depth)
{
    unsigned long c[1000];
    const int n = follow(first, c, *path ? path : "/");
    uint8_t part[21][26], sum = 0;
    int want = 0, next = 0;
    for (int i = 0; i < n * SLOTS; i++)
    {
        const uint8_t *e = cluster_at(c[i / SLOTS]) + i % SLOTS * 32;
        if (!e[0])
            break;
        if (e[0] == 0xe5)
        {
            want = 0;
            continue;
        }
        if ((e[11] & 0x3f) == 0x0f)
        {
            const int ord = e[0] & 0x3f;
            if (e[0] & 0x40 && ord >= 1 && ord <= 20)
            {
                want = ord;
                sum = e[13];
            }
            else if (!want || ord != next - 1 || ord < 1 || e[13] != sum)
                want = 0;
            next = ord;
            for (int k = 0; want && k < 13; k++)
                memcpy(part[ord] + 2 * k, e + name_at[k], 2);
            continue;
        }
        char name[280];
        int len = 0;
        if (want && next == 1 && checksum(e) == sum)
        {
            for (int k = 0; k < want * 13; k++)
            {
                const unsigned int u = get16(part[1 + k / 13] + 2 * (k % 13));
                if (!u)
                    break;
                name[len++] = u;
            }
        }
        else
        {
            for (int k = 0; k < 11; k++)
            {
                if (k == 8 && e[8] != ' ')
                    name[len++] = '.';
                if (e[k] != ' ')
                    name[len++] = e[k];
            }
        }
        name[len] = '\0';
        want = 0;
        const unsigned long start =
            get16(e + 26) | (unsigned long)get16(e + 20) << 16;
        if (!strcmp(name, ".") || !strcmp(name, ".."))
        {
            if (name[1])
                for (int k = 0; k < founds; k++)
                    if (found[k].dir && !strcmp(found[k].path, path))
                        found[k].up = start;
            continue;
        }
        if (founds == FILES)
        {
            wrong("too many files");
            return;
        }
        struct file *f = &found[founds++];
        snprintf(f->path, sizeof f->path, "%s/%.260s", path, name);
        f->dir = e[11] & 0x10;
        f->size = get32(e + 28);
        f->bytes = f->over = 0;
        f->key = 0;
        f->up = ~0ul;
        f->first = start;
        f->data = NULL;
        if (f->dir)
        {
            if (depth < 8)
                read_folder(start, f->path, depth + 1);
            continue;
        }
        unsigned long chain[1000];
        const int clusters = start ? follow(start, chain, f->path) : 0;
        f->data = malloc(clusters * CLUSTER + 1);
        for (int k = 0; k < clusters; k++)
            memcpy(f->data + k * CLUSTER, cluster_at(chain[k]), CLUSTER);
        f->bytes = MIN(clusters * CLUSTER, f->size);
        f->over = MAX(clusters - (f->size + CLUSTER - 1) / CLUSTER, 0);
    }
}

static long lost;               /* clusters taken by none */

static void read_volume(void)
{
    while (founds)
        free(found[--founds].data);
    memset(owned, 0, sizeof owned);
    trouble[0] = '\0';
    read_folder(2, "", 0);
    lost = 0;
    for (unsigned long c = 2; c < CLUSTERS + 2; c = after(c))
        lost += fat_at(c) && fat_at(c) != BAD && !owned[c];
    if (memcmp(disk, made, 512) || memcmp(disk + 1024, made + 1024, 30 * 512))
        wrong("the reserved sectors changed");
    if (memcmp(disk + (RSVD + USED_SECTORS) * 512,
               made + (RSVD + USED_SECTORS) * 512, TAKEN * 512))
        wrong("bad clusters changed");
    if (memcmp(disk + RSVD * 512, disk + (RSVD + FATSZ) * 512, FATSZ * 512))
        wrong("the FAT's copies differ");
}

static unsigned int key_of(const char *path)
{
    unsigned int key = 1;
    while (*path)
        key = key * 31 + (*path++ | 0x20);
    return key | 1;
}

static struct file *find_in(struct file *in, int n, const char *path, int *times)
{
    const unsigned int key = key_of(path);
    struct file *f = NULL;
    *times = 0;
    for (int i = 0; i < n; i++)
    {
        if (!in[i].key)
            in[i].key = key_of(in[i].path);
        if (in[i].key == key && !strcasecmp(in[i].path, path))
        {
            f = &in[i];
            ++*times;
        }
    }
    return f;
}

static struct file *find_built(const char *path)
{
    int n;
    return find_in(built, builts, path, &n);
}

/** The operations **/

static const char *state(void);

#define NEW_NAME "A name so long that its run of entries has no room in the " \
    "folder as it is, and one more cluster or two are added to it for the " \
    "file, wherever that is.mp3"

#define OVER_NAME "A name over the place of the one between and the free " \
    "entries before it and after.mp3"

/* a: the file it's done to, b: its other name; the new bytes at at, size the
   file's after it */
static struct op
{
    const char *name;
    int (*run)(void);
    const char *a, *b;
    int at, count, size;
} *op;

static uint8_t new_bytes[BIG_SIZE];

static int put(const char *path, int flags, int at, int count)
{
    int fd = open(path, flags, 0666);
    if (fd < 0)
        return -1;
    int rc = lseek(fd, at, SEEK_SET) == at ? 0 : -1;
    for (int done = 0; rc == 0 && done < count; )
    {
        const int n = MIN(700, count - done);
        rc = write(fd, new_bytes + at + done, n) == n ? 0 : -1;
        done += n;
    }
    const int err = errno;
    if (close(fd) < 0)
        return -1;
    errno = err;
    return rc;
}

static int run_create(void)
{
    return put(op->a, O_RDWR | O_CREAT, op->at, op->count);
}

static int run_mkdir(void) { return mkdir(op->a); }
static int run_rmdir(void) { return rmdir(op->a); }
static int run_remove(void) { return remove(op->a); }
static int run_rename(void) { return rename(op->a, op->b); }
static int run_write(void) { return put(op->a, O_RDWR, op->at, op->count); }

/* a read of what is before what it writes, on the same descriptor: where that
   fails the write is right all the same */
static int run_go_on(void)
{
    char buf[1341];
    int fd = open(op->a, O_RDWR);
    if (fd < 0)
        return -1;
    const bool read_all = lseek(fd, 300, SEEK_SET) == 300
                          && read(fd, buf, sizeof buf) == sizeof buf;
    const int err = errno;
    if (!read_all)
    {
        fail_in = -1;
        failing = false;
    }
    int rc = lseek(fd, op->at, SEEK_SET) == op->at
             && write(fd, new_bytes + op->at, op->count) == op->count ? 0 : -1;
    if (close(fd) < 0)
        rc = -1;
    if (!read_all && rc == 0)
    {
        read_volume();
        if (strcmp(state(), " new"))
            say("written after the read that failed: %s", state());
        errno = err;
        rc = -1;
    }
    return rc;
}

static int run_rewrite(void)
{
    return put(op->a, O_WRONLY | O_CREAT | O_TRUNC, 0, op->count);
}

/* the second half of what it writes after an fsync() */
static int run_fsync(void)
{
    int fd = open(op->a, O_RDWR);
    if (fd < 0)
        return -1;
    const int half = op->count / 2;
    int rc = lseek(fd, op->at, SEEK_SET) == op->at
        && write(fd, new_bytes + op->at, half) == half && fsync(fd) == 0
        && write(fd, new_bytes + op->at + half, op->count - half)
           == op->count - half ? 0 : -1;
    const int err = errno;
    if (close(fd) < 0)
        return -1;
    errno = err;
    return rc;
}

static int run_truncate(void)
{
    int fd = open(op->a, O_RDWR);
    if (fd < 0)
        return -1;
    int rc = ftruncate(fd, op->size);
    const int err = errno;
    if (close(fd) < 0)
        return -1;
    errno = err;
    return rc;
}

static int run_modtime(void) { return modtime(op->a, 1700000000); }

/* those that only read say themselves what they got */
static int run_read(void)
{
    const struct file *b = find_built(op->a);
    static uint8_t buf[BIG_SIZE];
    int fd = open(op->a, O_RDONLY);
    if (fd < 0)
        return -1;
    int at = 0, n;
    while ((n = read(fd, buf + at, 1500)) > 0)
        at += n;
    int err = errno;
    if (memcmp(buf, b->data, at))
        say("other bytes read");
    if (n == 0 && at != b->size)
        say("the end after %d bytes of %d", at, b->size);
    /* and from here and there */
    static const int to[] = { 37 * CLUSTER, 100, 20 * CLUSTER + 600 };
    for (size_t i = 0; i < sizeof to / sizeof to[0]; i++)
    {
        const int got = lseek(fd, to[i], SEEK_SET) == to[i]
                        ? read(fd, buf, 900) : -1;
        if (got >= 0 && (got != 900 || memcmp(buf, b->data + to[i], 900)))
            say("%d bytes read at %d, or others", got, to[i]);
        if (got < 0)
        {
            n = -1;
            err = errno;
        }
    }
    close(fd);
    errno = err;
    return n;
}

static int listed(const char *path, bool whole)
{
    DIR *d = opendir(*path ? path : "/");
    if (!d)
        return -1;
    int n = 0, all = 0;
    struct dirent *e;
    while (errno = 0, (e = readdir(d)))
    {
        char at[600];
        int times;
        if (is_dotdir_name(e->d_name))
            continue;
        n++;
        snprintf(at, sizeof at, "%s/%s", path, e->d_name);
        struct file *f = find_in(found, founds, at, &times);
        const struct dirinfo info = dir_get_info(d, e);
        if (!f)
            say("listed, not on the volume: %s", at);
        else if (times == 1 && !f->dir && info.size != f->size)
            say("%s listed with %ld bytes, not %d", at, (long)info.size,
                f->size);
    }
    const int err = errno;
    closedir(d);
    const size_t len = strlen(path);
    for (int i = 0; i < founds; i++)
        all += !strncasecmp(found[i].path, path, len)
               && found[i].path[len] == '/'
               && !strchr(found[i].path + len + 1, '/');
    if (n != all && !err)
        say("%s ends after %d of its %d files", *path ? path : "/", n, all);
    if (err && whole)
        say("%s not listed to its end, errno %d", *path ? path : "/", err);
    errno = err;
    return err ? -1 : 0;
}

static int run_list(void) { return listed(op->a, false); }

/* a file removed that a listing has come to, and one with a longer name made
   over its place: the listing goes on in the middle of that name */
static int run_list_changed(void)
{
    char path[40];
    snprintf(path, sizeof path, "%.*s", (int)(strrchr(op->a, '/') - op->a),
             op->a);
    DIR *d = opendir(path);
    if (!d)
        return -1;
    struct dirent *e;
    while (errno = 0, (e = readdir(d)) && strcmp(e->d_name, "between.mp3"))
        ;
    int err = errno;
    if (e)
    {
        const long then = fail_in;
        const bool now = failing;
        fail_in = -1;
        failing = false;
        if (remove(op->a) < 0 || put(op->b, O_WRONLY | O_CREAT, 0, 0) < 0)
            say("not changed, errno %d", errno);
        dc_discard_all(IF_MV(0));
        fail_in = then;
        failing = now;
        int n = 0;
        while (errno = 0, (e = readdir(d)) || errno)
        {
            if (e && strcmp(e->d_name, n++ ? "last.mp3"
                                           : strrchr(op->b, '/') + 1))
                say("listed: %s", e->d_name);
            if (e)
                continue;
            /* it goes on after the read that failed: none is missed or
               comes again */
            err = errno;
            fail_in = -1;
            failing = false;
        }
        if (n != 2)
            say("%d listed after the change", n);
    }
    closedir(d);
    errno = err;
    return err ? -1 : 0;
}

static int run_look(void)
{
    /* one there, one not */
    int fd = open(op->a, O_RDONLY);
    int rc = 0, err = 0;
    if (fd < 0)
    {
        rc = -1;
        err = errno;
        if (err == ENOENT)
            say("no such file, it says of %s", op->a);
    }
    else
        close(fd);
    fd = open(op->b, O_RDONLY);
    if (fd >= 0)
    {
        say("opened %s", op->b);
        close(fd);
    }
    else if (errno != ENOENT)
    {
        rc = -1;
        err = errno;
    }
    errno = err;
    return rc;
}

/* the folder cache made, then each file looked for with no failure any more */
static int run_cache(void)
{
    dircache_suspend();
    dc_discard_all(IF_MV(0));
    dircache_resume();
    dircache_wait();
    fail_in = -1;
    failing = false;
    for (int i = 0; i < builts; i++)
    {
        int fd = built[i].dir ? 0 : open(built[i].path, O_RDONLY);
        if (fd < 0)
            say("%s not opened, errno %d", built[i].path, errno);
        else if (!built[i].dir)
            close(fd);
    }
    return 0;
}

/* one link of the FAT, in both its copies */
static void link_by_hand(unsigned long c, uint32_t v)
{
    uint8_t s[512];
    for (int copy = 0; copy < 2; copy++)
    {
        const uint32_t sector = RSVD + copy * FATSZ + c / PER;
        memcpy(s, disk + sector * 512ul, 512);
        put32(s + c % PER * 4, v);
        storage_write_sectors(sector, 1, s);
    }
    dc_discard_all(IF_MV(0));
}

/* how many times the cache has a file of that name */
static int times_cached(const char *name)
{
    struct dircache_tree tree;
    struct dircache_tree_info info;
    char at[MAX_PATH];
    int n = 0;
    if (dircache_tree_start(&tree, "/") <= 0)
        return 0;
    while (dircache_tree_next(&tree, at, sizeof at, &info) > 0)
    {
        n += !strcmp(at, name);
        if (info.attr & ATTR_DIRECTORY)
            dircache_tree_enter(&tree);
    }
    return n;
}

/* the folder cache made with a folder in it that goes round: it has none of
   its files twice, one of which would stay when the file is removed */
static int run_ring(void)
{
    unsigned long c = find_built("/Full")->first, to = 0;
    for (int n = 0; fat_at(c) < 0x0ffffff8u; n++, c = fat_at(c))
        if (n == 5)
            to = c;
    dircache_suspend();
    link_by_hand(c, to);
    dircache_resume();
    dircache_wait();
    fail_in = -1;
    failing = false;
    const int times = times_cached(strrchr(op->a, '/') + 1);
    if (times > 1)
        say("in the cache %d times", times);
    link_by_hand(c, END);
    if (remove(op->a) < 0)
        say("not removed, errno %d", errno);
    int fd = open(op->a, O_RDONLY);
    if (fd >= 0)
        say("it is still there");
    else if (errno != ENOENT)
        say("errno %d of one that isn't there", errno);
    return 0;
}

/* a folder whose last link is no cluster, 1 or one past the volume, takes no
   more files: where the first is said to be are the FAT's last sectors. One
   full to its end, and one with its end mark before the link. */
static int run_bad_link(void)
{
    static const uint32_t to[] = { 1, CLUSTERS + 2 };
    int rc = 0;
    for (int i = 0; i < 4; i++)
    {
        const bool marked = i & 1;
        unsigned long c = find_built(marked ? "/Room" : "/Full")->first;
        while (fat_at(c) < 0x0ffffff8u
               && !(marked && fat_at(fat_at(c)) >= 0x0ffffff8u))
            c = fat_at(c);
        const uint32_t was = fat_at(c);
        const long then = fail_in;
        link_by_hand(c, to[i / 2]);
        const int had = writes;
        if (put(marked ? op->b : op->a, O_WRONLY | O_CREAT, 0, 0) >= 0)
            say("made after a link to %u", to[i / 2]);
        else if (errno != EIO)
            say("errno %d of a link to %u", errno, to[i / 2]);
        if (writes != had)
            say("%d writes after a link to %u", writes - had, to[i / 2]);
        rc |= then >= 0 && fail_in < 0;
        link_by_hand(c, was);
    }
    errno = EIO;
    return -rc;
}

static int run_map(void)
{
    struct file_map map;
    struct file_map_run runs[LONG_SIZE / CLUSTER];
    const struct file *b = find_built(op->a);
    int fd = open(op->a, O_RDONLY);
    if (fd < 0)
        return -1;
    const int rc = file_map(fd, CLUSTER, 30 * CLUSTER, &map, runs,
                            LONG_SIZE / CLUSTER);
    const int err = errno;
    for (int i = 0, at = CLUSTER; i < rc; at += runs[i++].count * 512)
        if (memcmp(disk + runs[i].sector * 512, b->data + at,
                   runs[i].count * 512))
            say("the map's run %d is elsewhere", i);
    close(fd);
    errno = err;
    return rc < 0 ? -1 : 0;
}

/* the free clusters counted, of an FSInfo that knows them or doesn't */
static int run_count(void)
{
    const uint32_t known = get32(disk + 512 + 488);
    fat_recalc_free(IF_MV(0));
    dc_lock_cache();
    dc_commit_all(IF_MV(0));
    dc_unlock_cache();
    const uint32_t kept = get32(disk + 512 + 488);
    if (kept != count_free() && (kept != known || !reads_failed))
        say("%u free clusters written, there are %lu", kept, count_free());
    sector_t kb = 0;
    fat_size(IF_MV(0,) NULL, &kb);
    if (kb != count_free() * SPC / 2)
        say("%lu KB free of %lu", (unsigned long)kb, count_free() * SPC / 2);
    if (reads_failed)
        errno = EIO;
    return reads_failed ? -1 : 0;
}

static int run_count_unknown(void)
{
    volume_onunmount_internal(IF_MV(0));
    fat_unmount(IF_MV(0));
    put_fsinfo(0xffffffffu, 0xffffffffu);
    memcpy(made + 512, disk + 512, 512);
    if (fat_mount(IF_MV(0,) IF_MD(0,) 0) < 0)
    {
        /* its boot sector or FSInfo: as at any other mount */
        fail_in = -1;
        failing = false;
        if (fat_mount(IF_MV(0,) IF_MD(0,) 0) < 0)
            say("not mounted again");
        volume_onmount_internal(IF_MV(0));
        errno = EIO;
        return -1;
    }
    volume_onmount_internal(IF_MV(0));
    /* what is taken and freed on a count that isn't whole isn't written
       as one; the next whole count is */
    const long failed = reads_failed;
    fail_in = -1;
    failing = false;
    if (put(op->a, O_WRONLY | O_CREAT | O_TRUNC, 0, op->count) < 0)
        say("not written after a count");
    const uint32_t kept = get32(disk + 512 + 488);
    if (kept != count_free() && (kept != 0xffffffffu || !failed))
        say("%u free clusters written, there are %lu", kept, count_free());
    static uint8_t buf[256 * 512];
    int rc;
    while ((rc = fat_recount_free(IF_MV(0,) buf, sizeof buf, NULL)) > 0)
        ;
    if (rc < 0 || get32(disk + 512 + 488) != count_free())
        say("the whole count isn't written: %d", rc);
    errno = EIO;
    return failed ? -1 : 0;
}

static struct op ops[] =
{
    { "create", run_create, "/Full/" NEW_NAME, NULL, 0, 2600, 2600 },
    { "create-early", run_create, "/Early/" NEW_NAME, NULL, 0, 2600, 2600 },
    { "create-room", run_create, "/Room/" NEW_NAME, NULL, 0, 2600, 2600 },
    { "create-empty", run_create, "/Room/" NEW_NAME, NULL, 0, 0, 0 },
    { "mkdir", run_mkdir, "/Full/" NEW_NAME, NULL, 0, 0, 0 },
    { "rmdir", run_rmdir, "/Other/Empty", NULL, 0, 0, 0 },
    { "remove", run_remove, LONG_FILE, NULL, 0, 0, 0 },
    { "remove-song", run_remove, "/Full/44 A song whose name takes a few "
      "entries of its folder.mp3", NULL, 0, 0, 0 },
    { "rename", run_rename, LONG_FILE, "/Full/" NEW_NAME, 0, 0, LONG_SIZE },
    { "rename-case", run_rename, "/Room/07 Another song of some length.mp3",
      "/Room/07 ANOTHER song of some length.mp3", 0, 0, 707 },
    { "rename-room", run_rename, "/Room/07 Another song of some length.mp3",
      "/Room/" NEW_NAME, 0, 0, 707 },
    { "move", run_rename, "/Room/07 Another song of some length.mp3",
      "/Full/" NEW_NAME, 0, 0, 707 },
    { "move-folder", run_rename, "/Room/Moved folder", "/Full/" NEW_NAME,
      0, 0, 0 },
    { "rename-over", run_rename, "/Room/07 Another song of some length.mp3",
      "/Room/09 Another song of some length.mp3", 0, 0, 707 },
    { "rename-over-big", run_rename, "/Full/140 A song whose name takes a few "
      "entries of its folder.mp3", "/Full/10 A song whose name takes a few "
      "entries of its folder.mp3", 0, 0, 300 * 20 },
    { "move-over", run_rename, "/Room/07 Another song of some length.mp3",
      LONG_FILE, 0, 0, 707 },
    { "write", run_write, LONG_FILE, NULL, 18 * CLUSTER + 100, 9000,
      LONG_SIZE },
    { "write-on", run_go_on, LONG_FILE, NULL, 1863, 586, LONG_SIZE },
    { "extend", run_write, LONG_FILE, NULL, LONG_SIZE, 5000,
      LONG_SIZE + 5000 },
    { "extend-empty", run_write, "/Room/last.mp3", NULL, 0, 3333, 3333 },
    { "extend-tail", run_write, "/Room/last.mp3", NULL, 0, 300, 300 },
    { "fsync", run_fsync, LONG_FILE, NULL, LONG_SIZE - 200, 5000,
      LONG_SIZE + 4800 },
    { "truncate", run_truncate, LONG_FILE, NULL, 0, 0, 9 * CLUSTER + 77 },
    { "truncate-zero", run_truncate, LONG_FILE, NULL, 0, 0, 0 },
    { "truncate-big", run_truncate, "/Full/big.bin", NULL, 0, 0, 0 },
    { "rewrite", run_rewrite, LONG_FILE, NULL, 0, 3000, 3000 },
    { "rewrite-big", run_rewrite, "/Full/big.bin", NULL, 0, 3000, 3000 },
    { "modtime", run_modtime, "/Full/44 A song whose name takes a few "
      "entries of its folder.mp3", NULL, 0, 0, 300 * 44 },
    { "read", run_read, LONG_FILE, NULL, 0, 0, LONG_SIZE },
    { "map", run_map, LONG_FILE, NULL, 0, 0, LONG_SIZE },
    { "list", run_list, "/Full", NULL, 0, 0, 0 },
    { "list-room", run_list, "/Room", NULL, 0, 0, 0 },
    { "list-changed", run_list_changed, "/Other/Changed/between.mp3",
      "/Other/Changed/" OVER_NAME, 0, 0, 0 },
    { "list-changed-2", run_list_changed, "/Other/Changed 2/between.mp3",
      "/Other/Changed 2/" OVER_NAME, 0, 0, 0 },
    { "bad-link", run_bad_link, "/Full/" NEW_NAME, "/Room/" NEW_NAME,
      0, 0, 0 },
    { "look", run_look, "/Full/149 A song whose name takes a few entries of "
      "its folder.mp3", "/Full/none of the name.mp3", 0, 0, 300 * 29 },
    { "cache", run_cache, NULL, NULL, 0, 0, 0 },
    { "ring", run_ring, "/Full/35 A song whose name takes a few entries of "
      "its folder.mp3", NULL, 0, 0, 0 },
    { "count", run_count, NULL, NULL, 0, 0, 0 },
    { "count-unknown", run_count_unknown, "/Other/two.mp3", NULL, 0, 2500,
      2500 },
};
#define OPS ((int)(sizeof ops / sizeof ops[0]))

static bool changes(const struct op *o) /* the files, not only reads them */
{
    return o->run != run_read && o->run != run_map && o->run != run_list
        && o->run != run_look && o->run != run_cache && o->run != run_count
        && o->run != run_list_changed && o->run != run_ring
        && o->run != run_bad_link
        && o->run != run_count_unknown;
}

/** What it left **/

/* a file that is neither the old one, a, nor the new one: each byte the old
   one or the new one and no longer than either; as a write that stopped
   leaves it, new ones and then old ones; or a sector was not written that
   the write had in its hands, and the rest was */
static const char *partly(const struct file *f, const struct file *a)
{
    const int end = op->at + op->count;
    if (f->size > MAX(op->size, a ? a->size : 0))
        return "other bytes";
    int hole = -1;
    bool stopped = false, in_turn = true;
    for (int pass = 0; pass < 2; pass++)
    {
        for (int k = 0; k < f->size; k++)
        {
            const bool old = a && k < a->size && f->data[k] == a->data[k];
            const bool new = k >= op->at && k < end
                             && f->data[k] == new_bytes[k];
            if (!pass && !old && !new)
            {
                if (k < op->at || k >= end || (hole >= 0 && hole != k / 512))
                    return "other bytes";
                hole = k / 512;
            }
            else if (pass && k >= op->at && old != new && k / 512 != hole)
            {
                in_turn &= !(new && stopped);
                stopped |= old;
            }
        }
    }
    return !in_turn ? "part" : hole < 0 ? "new up to a point"
                                        : "new but for a sector";
}

/* the state of the op's own files, in words, of the volume just read; in
   trouble, what no state is. Lost clusters are told apart, in lost. */
static const char *state(void)
{
    static char s[300];
    int times;
    s[0] = '\0';
    size_t n = 0;
    for (int which = 0; which < 2; which++)
    {
        const char *path = which ? op->b : op->a;
        if (!path || (which && !strcasecmp(op->a, op->b)))
            continue;
        find_in(found, founds, path, &times);
        n += snprintf(s + n, sizeof s - n, "%s", which ? "; then " : "");
        if (!times)
            n += snprintf(s + n, sizeof s - n, "none");
        for (int i = 0; i < founds; i++)
        {
            const struct file *f = &found[i];
            if (f->key != key_of(path) || strcasecmp(f->path, path))
                continue;
            /* what it holds: the one of a or b as built, or the new bytes */
            const char *what = "other bytes";
            if (f->dir)
            {
                const char *slash = strrchr(f->path, '/');
                char parent[320];
                snprintf(parent, sizeof parent, "%.*s",
                         (int)(slash - f->path), f->path);
                int up;
                const struct file *p = find_in(found, founds, parent, &up);
                what = p && f->up == p->first ? "folder" : "folder of another";
            }
            else if (f->bytes < f->size)
                what = "shorter than its size";
            else
            {
                const struct file *a = find_built(op->a);
                const struct file *b = op->b ? find_built(op->b) : NULL;
                const int end = op->at + op->count;
                if (a && f->size == a->size
                    && !memcmp(f->data, a->data, f->size))
                    what = "a";
                else if (b && f->size == b->size
                         && !memcmp(f->data, b->data, f->size))
                    what = "b";
                else if (!op->b && f->size == op->size
                         && !memcmp(f->data + op->at, new_bytes + op->at,
                                    op->count)
                         && (!a || !op->at || !memcmp(f->data, a->data,
                                                      op->at))
                         && (!a || end >= op->size
                             || !memcmp(f->data + end, a->data + end,
                                        op->size - end)))
                    what = "new";
                else if (!op->b)
                    what = partly(f, a);
            }
            n += snprintf(s + n, sizeof s - n, " %s", what);
        }
    }
    /* the others as they were */
    for (int i = 0; i < builts; i++)
    {
        const struct file *b = &built[i];
        char path[400];
        snprintf(path, sizeof path, "%s", b->path);
        if (op->a && !strcasecmp(path, op->a))
            continue;
        if (op->b && !strcasecmp(path, op->b))
            continue;
        const size_t len = op->a ? strlen(op->a) : 0;
        bool inside = len && !strncmp(path, op->a, len) && path[len] == '/';
        const struct file *f = find_in(found, founds, path, &times);
        if (inside && !times && op->b) /* moved with its folder */
        {
            snprintf(path, sizeof path, "%s%s", op->b, b->path + len);
            f = find_in(found, founds, path, &times);
        }
        if (inside && !times && strstr(s, "none; then none"))
            continue; /* gone with it, which s says */
        if (times != 1)
            wrong("%s is there %d times", b->path, times);
        else if (!b->dir && (f->size != b->size || f->bytes != b->size
                             || memcmp(f->data, b->data, b->size)))
            wrong("%s has %d of %d bytes, or others", b->path, f->bytes,
                  f->size);
    }
    for (int i = 0; i < founds; i++)
    {
        const char *path = found[i].path;
        const size_t len = op->b ? strlen(op->b) : 0;
        if (!find_built(path) && (!op->a || strcasecmp(path, op->a))
            && (!op->b || (strcasecmp(path, op->b)
                           && !(!strncasecmp(path, op->b, len)
                                && path[len] == '/'))))
            wrong("%s is there", path);
    }
    return s;
}

static bool cached;

static void start(void)
{
    init_volume_names();
    filesystem_init();
    dircache_init(0);
    fat_init();
    if (fat_mount(IF_MV(0,) IF_MD(0,) 0) < 0)
        panicf("not mounted");
    volume_onmount_internal(IF_MV(0));
    if (cached)
    {
        dircache_enable();
        dircache_wait();
    }
    dc_discard_all(IF_MV(0)); /* what was read before the op is long gone */
    reads = reads_failed = 0;
}

static void stop(void)
{
    if (cached)
        dircache_disable();
    volume_onunmount_internal(IF_MV(0));
    fat_unmount(IF_MV(0));
}

static void list_all(void)
{
    listed("", true);
    for (int i = 0; i < founds; i++)
        if (found[i].dir)
            listed(found[i].path, true);
}

/* states the op cut after each of its writes leaves */
static char cut_state[64][300];
static int cut_states;
static long cut_lost;

/* ...or, for one that writes, the end of its writing at the failure */
static bool from_cut(const char *s)
{
    if (!op->b && op->count && (!strcmp(s, " new up to a point")
                                || !strcmp(s, " new but for a sector")))
        return true;
    for (int i = 0; i < cut_states; i++)
        if (!strcmp(cut_state[i], s))
            return true;
    return false;
}

static void cut_everywhere(char *last)
{
    cut_states = 0;
    cut_lost = 0;
    const int n = writes;
    for (int k = n; k >= 0; k--)
    {
        read_volume();
        const char *s = state();
        if (k == n)
        {
            strcpy(last, s);
            if (trouble[0] || lost)
                say("with no failure: %s, %ld clusters lost", trouble, lost);
        }
        if (!from_cut(s) && cut_states < 64)
            strcpy(cut_state[cut_states++], s);
        cut_lost = MAX(cut_lost, lost);
        if (k)
            memcpy(disk + log_[k - 1].sector * 512ul, log_[k - 1].was,
                   log_[k - 1].count * 512ul);
    }
    /* back to what the log says is there */
    for (int k = 0; k < n; k++)
        memcpy(disk + log_[k].sector * 512ul, log_[k].is,
               log_[k].count * 512ul);
    read_volume();
}

/* the folder's next new file, then the op's own file removed: the numbers the
   file system has kept are right. A file's clusters past its size are lost
   with it, as after a cut: only so many as the size takes are freed. */
static void go_on(void)
{
    long had = lost;
    char path[300];
    const char *at = op->b ? op->b : op->a;
    snprintf(path, sizeof path, "%.*s/one more file after it.mp3",
             (int)(strrchr(at, '/') - at), at);
    if (put(path, O_WRONLY | O_CREAT | O_TRUNC, 0, 1700) < 0)
        say("no file made after it, errno %d", errno);
    for (int which = 0; which < 2; which++)
    {
        const char *mine = which ? op->b : op->a;
        int times;
        struct file *f = mine ? find_in(found, founds, mine, &times) : NULL;
        if (!f || f->dir || (which && !strcasecmp(mine, op->a)))
            continue;
        had += f->over;
        for (; times; times--)
            if (remove(mine) < 0)
                say("%s not removed after it, errno %d", mine, errno);
    }
    if (remove(path) < 0)
        say("the file made after it not removed, errno %d", errno);
    read_volume();
    state();
    if (trouble[0])
        say("after the next operations: %s", trouble);
    if (lost > had)
        say("after the next operations: %ld more clusters lost", lost - had);
    if (get32(disk + 512 + 488) != count_free())
        say("%u free clusters in FSInfo, not %lu", get32(disk + 512 + 488),
            count_free());
    list_all();
}

static int run_op(int which)
{
    op = &ops[which / 2];
    cached = which & 1;
    static char what[400], last[300], s[300];
    doing = what;
    snprintf(what, sizeof what, "with no failure");

    /* the volume and an op that all goes well for, cut at each write */
    build();
    for (int i = 0; i < BIG_SIZE; i++)
        new_bytes[i] = 0x80 ^ byte_of(777, i);
    read_volume();
    const char *before = state();
    if (trouble[0] || lost)
        say("as built: %s", trouble);
    char first[300];
    strcpy(first, before);
    if ((op->run == run_cache || op->run == run_ring) && !cached)
        return 0;
    start();
    errno = 0;
    if (op->run() < 0)
        say("errno %d", errno);
    const long all = reads;
    if (changes(op))
        cut_everywhere(last);
    else
    {
        read_volume();
        strcpy(last, state());
    }
    list_all();
    stop();
    take_back();

    long runs = 0, errors = 0, most_lost = 0, of_fat = 0;
    char seen[16][300];
    int seens = 0;
    for (int kind = 0; kind < KINDS; kind++)
    {
        for (long k = 0; k < all; k++)
        {
            snprintf(what, sizeof what, "read %ld of %ld, %s", k, all,
                     kind_name[kind]);
            read_volume();
            state(); /* what is listed is compared with found[] */
            start();
            fail_kind = kind;
            fail_in = k;
            errno = 0;
            const int rc = op->run();
            const int err = errno;
            fail_in = -1;
            failing = false;
            if (!reads_failed)
            {
                stop();
                take_back();
                continue;
            }
            runs++;
            of_fat += failed_fat;
            errors += rc < 0;
            snprintf(what, sizeof what, "read %ld of %ld (%s, sector %lu), %s, "
                     "%s", k, all, failed_fat ? "the FAT" : "a folder or file",
                     (unsigned long)failed_first, kind_name[kind],
                     rc < 0 ? "an error" : "a success");
            if (rc < 0 && err != EIO)
                say("errno %d", err);
            read_volume();
            strcpy(s, state());
            if (trouble[0])
                say("%s", trouble);
            if (rc >= 0 && strcmp(s, last))
                say("it is: %s; not: %s", s, last);
            if (rc < 0 && strcmp(s, first) && strcmp(s, last) && !from_cut(s))
                say("it is: %s; as no cut leaves it", s);
            if (lost > cut_lost)
                say("%ld clusters lost, by a cut %ld at the most", lost,
                    cut_lost);
            /* a write to the end of a chain gives back the cluster that it
               couldn't link */
            if (lost && op->at && op->count)
                say("%ld clusters lost by a write", lost);
            most_lost = MAX(most_lost, lost);
            int i = 0;
            while (i < seens && strcmp(seen[i], s))
                i++;
            if (i == seens && seens < 16)
                strcpy(seen[seens++], s);
            list_all();
            if (changes(op))
                go_on();
            stop();
            take_back();
        }
    }
    printf("  %ld reads; %ld runs with one failing or more, %ld of them the "
           "FAT's, %ld errors\n", all, runs, of_fat, errors);
    if (changes(op))
    {
        printf("  left: before |%s|, after |%s|, by a cut", first, last);
        for (int i = 0; i < cut_states; i++)
            printf(" |%s|", cut_state[i]);
        printf(" and %ld clusters lost; by a failure", cut_lost);
        for (int i = 0; i < seens; i++)
            printf(" |%s|", seen[i]);
        printf(" and %ld\n", most_lost);
    }
    return failures;
}

int main(int argc, char **argv)
{
    int failed = 0, cases = 0;
    for (int i = 0; i < 2 * OPS; i++)
    {
        const char *name = ops[i / 2].name;
        if (argc > 1 && strcmp(argv[1], name))
            continue;
        printf("badread %s, %s the folder cache:\n", name,
               i & 1 ? "with" : "without");
        const int rc = posix_in_child(run_op, i);
        printf("badread %s: %s\n", name, rc > 100 ? "DIED" : rc ? "FAILED"
                                                                : "ok");
        cases++;
        failed += rc != 0;
    }
    printf("badread    %d cases, %d failed\n", cases, failed);
    return failed || !cases;
}
