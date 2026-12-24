/* tests/dircache: the tree's dircache.c over its FAT driver (tools/fstest's
   file system built with HAVE_DIRCACHE), on FAT32 images of a user's 1 TB
   iPod Classic: 62,544,005 clusters of 16 KB. Folders whose listing can't be
   read to its end stand between good ones: full to FAT's limit of 65536
   entries, longer, going round, linked out of the volume, or on sectors that
   fail. The rest of the volume must be cached whole, a folder cut short must
   not count as whole, and what the files' interface gives must be the same,
   the errors too, with the cache and without. Each case runs in a process of
   its own.

   test_dircache IMG [CASE]   the images go to IMG, one at a time */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "file.h"
#include "dir.h"
#include "fat.h"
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
#include "host.h"
#include "posix.h"

#define CLUSTERS 62544005ul
#define SPC      32                             /* 16 KB of 512 bytes */
#define RSVD     32
#define PER      128                            /* entries in a FAT sector */
#define FATSZ    ((CLUSTERS + 2 + PER - 1) / PER)       /* 488,626 */
#define DATA_LBA (RSVD + 2ul * FATSZ)
#define TOTAL    (DATA_LBA + CLUSTERS * SPC)
#define SLOTS    (SPC * 512 / 32)               /* a cluster's entries */
#define FULL     65536                          /* a FAT folder's at most */
#define END      0x0fffffffu

static const char *img_path;
static int failures;

#define CHECK(ok, ...) do { if (!(ok)) { failures++; \
    printf("  FAILED line %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

/** What dircache.c takes from the rest of the firmware **/

int locks_held;
static size_t audio_room = 50 * 1024 * 1024;
static void *core_block;
static int core_moves;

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
void core_pin(int handle) { (void)handle; core_moves++; }
void core_unpin(int handle) { (void)handle; core_moves--; }

bool core_shrink(int handle, void *new_start, size_t new_size)
{
    (void)handle; (void)new_start; (void)new_size;
    return true;
}

size_t audio_buffer_available(void) { return audio_room; }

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

/* what the test does under the scan, once, at its nth yield with no lock */
static void (*under_scan)(void);
static long under_scan_at;

void yield(void)
{
    if (!under_scan || locks_held || --under_scan_at > 0)
        return;
    void (*f)(void) = under_scan;
    under_scan = NULL;
    f();
}

/** The disk: the image, but for the sectors that fail **/

static struct { uint64_t first, end; int times; long ticks; } bad[8];
static int bad_count;
static long reads, reads_failed;

static bool mounted;

int storage_read_sectors(sector_t start, int count, void *buf)
{
    reads++;
    /* a number that is no cluster gives sector 0 with the host's 64-bit long
       (cluster2sec()), 2^32 with the iPods': past the end of the disk */
    if (mounted && start == 0)
    {
        reads_failed++;
        return -1;
    }
    for (int i = 0; i < bad_count; i++)
    {
        if (start + count <= bad[i].first || start >= bad[i].end
            || !bad[i].times)
            continue;
        if (bad[i].times > 0)
            bad[i].times--;
        reads_failed++;
        current_tick += bad[i].ticks;
        return -4;
    }
    const int rc = host_read(start, count, buf);
    reads_failed += rc < 0;
    return rc;
}

static uint64_t sector_of(unsigned long cluster)
{
    return DATA_LBA + (uint64_t)(cluster - 2) * SPC;
}

/* the count sectors from the nth of a cluster fail, times times (< 0: all),
   each after so many ticks */
static void fail_at(unsigned long cluster, int nth, int count, int times,
                    long ticks)
{
    bad[bad_count].first = sector_of(cluster) + nth;
    bad[bad_count].end = sector_of(cluster) + nth + count;
    bad[bad_count].times = times;
    bad[bad_count++].ticks = ticks;
}

/** The image **/

static int img_fd;
static unsigned long next_cluster, taken;

static void die(const char *what)
{
    fprintf(stderr, "test_dircache: %s: %s\n", what, strerror(errno));
    exit(2);
}

static void put16(uint8_t *p, unsigned int v) { p[0] = v; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static void put_at(uint64_t byte, const void *p, size_t n)
{
    if (posix_pwrite(img_fd, p, n, byte) != (long)n)
        die(img_path);
}

static void set_fat(unsigned long cluster, uint32_t v)
{
    uint8_t b[4];
    put32(b, v);
    put_at((uint64_t)RSVD * 512 + cluster * 4ull, b, 4);
    put_at((uint64_t)(RSVD + FATSZ) * 512 + cluster * 4ull, b, 4);
}

static unsigned long take(void)
{
    set_fat(next_cluster, END);
    taken++;
    return next_cluster++;
}

/* a folder being made: its entries, and its clusters once it is written */
struct folder
{
    uint8_t *slot;
    int n, room;
    unsigned long cluster[4 * FULL / SLOTS];
    int clusters;
};

static uint8_t *slots(struct folder *f, int n)
{
    if (f->n + n > f->room)
    {
        f->room = (f->n + n) * 2;
        f->slot = realloc(f->slot, (size_t)f->room * 32);
        if (!f->slot)
            die("realloc");
    }
    uint8_t *p = f->slot + (size_t)f->n * 32;
    memset(p, 0, (size_t)n * 32);
    f->n += n;
    return p;
}

static void put_short(uint8_t *p, const char name[11], int attr,
                      unsigned long cluster, uint32_t size)
{
    memcpy(p, name, 11);
    p[11] = attr;
    put16(p + 22, 12 << 11 | 30 << 5);              /* 12:30 */
    put16(p + 24, (2026 - 1980) << 9 | 12 << 5 | 1);
    put16(p + 20, cluster >> 16);
    put16(p + 26, cluster & 0xffff);
    put32(p + 28, size);
}

/* an entry as Windows writes it, its long name before its short one, which
   is numbered so that no two are the same */
static void add(struct folder *f, const char *name, int attr,
                unsigned long cluster, uint32_t size)
{
    static int number;
    char dos[12];
    const int len = strlen(name), longs = (len + 12) / 13;
    snprintf(dos, sizeof dos, "N%07dX  ", number++ % 10000000);
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++)
        sum = (sum << 7) + (sum >> 1) + dos[i];
    static const uint8_t at[13] =
        { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    uint8_t *p = slots(f, longs + 1);
    for (int ord = longs; ord > 0; ord--, p += 32)
    {
        p[0] = ord | (ord == longs ? 0x40 : 0);
        p[11] = 0x0f;
        p[13] = sum;
        for (int i = 0; i < 13; i++)
        {
            const int c = (ord - 1) * 13 + i;
            put16(p + at[i], c < len ? (unsigned char)name[c]
                                     : c == len ? 0 : 0xffff);
        }
    }
    put_short(p, dos, attr, cluster, size);
}

static void add_files(struct folder *f, const char *what, int n)
{
    char name[64];
    for (int i = 0; i < n; i++)
    {
        snprintf(name, sizeof name, "%s %05d - A song's name.mp3", what, i);
        add(f, name, 0x20, take(), 1000 + i);
    }
}

/* deleted entries, up to the slot'th */
static void deleted_to(struct folder *f, int slot)
{
    const int n = slot - f->n;
    uint8_t *p = slots(f, n);
    for (int i = 0; i < n; i++, p += 32)
        put_short(p, "\xe5OLD    MP3", 0x20, 0, 0);
}

static void begin(struct folder *f, const struct folder *parent)
{
    memset(f, 0, sizeof *f);
    f->cluster[f->clusters++] = take();
    if (!parent)
        return;
    const bool in_root = parent->cluster[0] == 2;
    put_short(slots(f, 1), ".          ", 0x10, f->cluster[0], 0);
    put_short(slots(f, 1), "..         ", 0x10,
              in_root ? 0 : parent->cluster[0], 0);
}

/* The folder written, into parent too with a name; its chain ends with last,
   as an end, the cluster it goes back to or a number that is none. */
static void end_with(struct folder *f, struct folder *parent, const char *name,
                     uint32_t last)
{
    while (f->clusters * SLOTS < f->n)
        f->cluster[f->clusters++] = take();
    deleted_to(f, f->n); /* none more: room for the copy below */
    for (int i = 0; i < f->clusters; i++)
    {
        static uint8_t zero[SLOTS * 32];
        const int left = f->n - i * SLOTS;
        uint8_t buf[SLOTS * 32];
        memcpy(buf, zero, sizeof buf);
        memcpy(buf, f->slot + (size_t)i * SLOTS * 32,
               (size_t)(left < SLOTS ? left : SLOTS) * 32);
        put_at(sector_of(f->cluster[i]) * 512, buf, sizeof buf);
        set_fat(f->cluster[i],
                i + 1 < f->clusters ? (uint32_t)f->cluster[i + 1] : last);
    }
    if (parent)
        add(parent, name, 0x10, f->cluster[0], 0);
    free(f->slot);
    f->slot = NULL;
}

static void end(struct folder *f, struct folder *parent, const char *name)
{
    end_with(f, parent, name, END);
}

static void image_begin(void)
{
    bad_count = 0;
    img_fd = posix_create(img_path, TOTAL * 512);
    if (img_fd < 0)
        die(img_path);
    uint8_t s[512] = { 0xeb, 0x58, 0x90 };
    memcpy(s + 3, "MSWIN4.1", 8);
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
    memcpy(s + 71, "DIRCACHE   ", 11);
    memcpy(s + 82, "FAT32   ", 8);
    s[510] = 0x55; s[511] = 0xaa;
    put_at(0, s, 512);
    set_fat(0, 0x0ffffff8);
    set_fat(1, END);
    next_cluster = 2;
    taken = 0;
}

static void image_end(void)
{
    uint8_t s[512] = { 0 };
    put32(s, 0x41615252u);
    put32(s + 484, 0x61417272u);
    put32(s + 488, CLUSTERS - taken);
    put32(s + 492, next_cluster);
    put32(s + 508, 0xaa550000u);
    put_at(512, s, 512);
    posix_close(img_fd);
}

/** The volume with and without the cache **/

static void mount_again(void)
{
    host_open(img_path);
    if (fat_mount(IF_MV(0,) IF_MD(0,) 0) < 0)
        die("fat_mount");
    volume_onmount_internal(IF_MV(0));
    mounted = true;
}

/* as the boot does, with the cache's size kept from the last one */
static void mount(size_t last_size)
{
    init_volume_names();
    filesystem_init();
    dircache_init(last_size);
    fat_init();
    mount_again();
}

static void unmount(void)
{
    mounted = false;
    volume_onunmount_internal(IF_MV(0));
    fat_unmount(IF_MV(0));
    host_close();
}

static struct dircache_info built(void)
{
    struct dircache_info info;
    dircache_wait();
    dircache_get_info(&info);
    CHECK(locks_held == 0, "%d locks held after the build", locks_held);
    CHECK(core_moves == 0, "the cache's memory left pinned %d", core_moves);
    return info;
}

static struct dircache_info enable(void)
{
    reads = reads_failed = 0;
    if (dircache_enable() < 0)
        die("dircache_enable");
    const struct dircache_info info = built();
    printf("  %u entries, %lu KB, without room %u, reads %ld, failed %ld\n",
           info.entry_count, (unsigned long)info.sizeused / 1024,
           info.full_count, reads, reads_failed);
    CHECK(info.status == DIRCACHE_READY, "status %s", info.statusdesc);
    return info;
}

/* a listing of the whole volume by the files' interface */
struct text { char *p; size_t n, room; };

static void text_add(struct text *t, const char *s)
{
    const size_t n = strlen(s);
    if (t->n + n + 1 > t->room)
    {
        t->room = (t->n + n + 1) * 2;
        t->p = realloc(t->p, t->room);
        if (!t->p)
            die("realloc");
    }
    memcpy(t->p + t->n, s, n + 1);
    t->n += n;
}

static char list_path[2048];

static void list(struct text *t, int depth)
{
    char line[2300];
    errno = 0;
    DIR *dir = opendir(depth ? list_path : "/");
    snprintf(line, sizeof line, "%s: opened %d errno %d\n", list_path, !!dir,
             dir ? 0 : errno);
    text_add(t, line);
    if (!dir)
        return;
    struct dirent *e;
    const size_t len = strlen(list_path);
    while (1)
    {
        errno = 0;
        if (!(e = readdir(dir)))
            break;
        const struct dirinfo i = dir_get_info(dir, e);
        snprintf(line, sizeof line, "%s/%s %x %ld %ld %lx\n", list_path,
                 e->d_name, i.attribute, (long)i.size, (long)i.mtime,
                 (unsigned long)i.firstcluster);
        text_add(t, line);
        if (!(i.attribute & ATTR_DIRECTORY) || is_dotdir_name(e->d_name)
            || depth >= 8)
            continue;
        snprintf(list_path + len, sizeof list_path - len, "/%s", e->d_name);
        list(t, depth + 1);
        list_path[len] = '\0';
    }
    snprintf(line, sizeof line, "%s: ended errno %d\n", list_path, errno);
    text_add(t, line);
    closedir(dir);
}

static struct text listing(void)
{
    struct text t = { 0 };
    list_path[0] = '\0';
    list(&t, 0);
    return t;
}

/* The same with the cache and, suspended after, without it: nothing hidden
   and nothing the disk doesn't have */
static void check_nothing_hidden(void)
{
    struct text with = listing();
    dircache_suspend();
    struct text without = listing();
    CHECK(with.n == without.n && !memcmp(with.p, without.p, with.n),
          "the listing with the cache (%zu bytes) isn't the disk's (%zu)",
          with.n, without.n);
    const char *dump = getenv("DIRCACHE_LISTINGS");
    if (dump)
    {
        printf("== with\n%s== without\n%s", with.p, without.p);
    }
    free(with.p);
    free(without.p);
}

/* 1 cached whole, 0 not, by the walk the library's fingerprint makes;
   -1 not there for sure */
static int whole(const char *path)
{
    struct dircache_tree tree;
    const int rc = dircache_tree_start(&tree, path);
    return rc == 1 ? 1 : rc == 0 ? -1 : 0;
}

/* what the cache alone says of a path: 3 there, 0 it can't tell, < 0 gone */
static int cached(const char *path)
{
    struct dircache_fileref ref;
    dircache_fileref_init(&ref);
    errno = 0;
    return dircache_search(DCS_CACHED_PATH | DCS_UPDATE_FILEREF, &ref, path);
}

/* The entries the volume's folders cached whole have, and those not whole
   met going into them all; the walk's order is the cache's */
static int tree_entries(int *cut)
{
    struct dircache_tree tree;
    struct dircache_tree_info info;
    char name[300], root[VOL_MAX_LEN + 1];
    int n = 0;
    *cut = 0;
    make_volume_root(0, root);
    if (dircache_tree_start(&tree, root) < 1)
    {
        ++*cut;
        return 0;
    }
    int rc;
    while ((rc = dircache_tree_next(&tree, name, sizeof name, &info)) > 0)
    {
        n++;
        if ((info.attr & ATTR_DIRECTORY) && !is_dotdir_name(name)
            && dircache_tree_enter(&tree) != 0)
            ++*cut;
    }
    CHECK(rc == 0, "the walk of the cache ended with %d", rc);
    return n;
}

/** The cases **/

/* The disk of the report: the folders before the one in question, 50 of
   Finder's with nothing in them, and the music after it. bad is made by the
   case, NULL for a disk without it. Folders of 8 albums of 12 songs. */
#define ARTISTS 40

static struct folder x;        /* the folder in question, once written */

static void make_disk(void (*bad)(struct folder *root))
{
    struct folder root, a, b, c;
    image_begin();
    begin(&root, NULL);
    begin(&a, &root);
    begin(&b, &a);
    for (int i = 0; i < 50; i++)
    {
        char name[8];
        snprintf(name, sizeof name, "F%02d", i);
        begin(&c, &b);
        end(&c, &b, name);
    }
    end(&b, &a, "Music");
    begin(&b, &a);
    add_files(&b, "itunes", 5);
    end(&b, &a, "iTunes");
    end(&a, &root, "iPod_Control");
    if (bad)
        bad(&root);
    /* the rest near the volume's end, where numbers are the largest */
    next_cluster = CLUSTERS - 200000;
    begin(&a, &root);
    for (int i = 0; i < ARTISTS; i++)
    {
        char name[40];
        begin(&b, &a);
        for (int k = 0; k < 2; k++)
        {
            begin(&c, &b);
            add_files(&c, "Album", 12);
            snprintf(name, sizeof name, "Album %d", k);
            end(&c, &b, name);
        }
        snprintf(name, sizeof name, "Artist number %d", i);
        end(&b, &a, name);
    }
    add_files(&a, "single", 3);
    end(&a, &root, "Songs");
    add_files(&root, "root", 2);
    end(&root, NULL, NULL);
    image_end();
}

#define LAST_SONG "/Songs/Artist number 39/Album 1/Album 00011 - A song's name.mp3"

/* The rest of the disk, whatever the folder in question: whole */
static void check_rest(void)
{
    CHECK(whole("/iPod_Control/Music/F49") == 1, "F49 isn't cached whole");
    CHECK(whole("/Songs") == 1, "/Songs isn't cached whole");
    CHECK(whole("/Songs/Artist number 39/Album 1") == 1,
          "the last album isn't cached whole");
    CHECK(cached(LAST_SONG) == 3, "the last song isn't in the cache");
    CHECK(cached("/Songs/not there.mp3") < 0 && errno == ENOENT,
          "a file that isn't there isn't known gone");
}

/* The folder in question, /Inbox, with a subfolder and a few songs first. */
enum kind
{
    X_NONE,
    X_PLAIN,            /* x_songs more in it */
    X_FULL,             /* to FAT's limit, as after 15000 songs were moved out */
    X_FULL_SONG,        /* the same with a song at its very end */
    X_EMPTIED,          /* longer, but emptied: macOS never makes one short */
    X_LONG,             /* longer than FAT allows, with songs past it */
    X_ROUND,            /* its third cluster goes on to its second */
    X_BAD_LINK,         /* on to a number that is no cluster */
    X_BAD_START,        /* its entry names none */
    X_BAD_SECTOR,       /* one in its second cluster fails, always */
    X_BAD_ONCE,         /* it fails once */
    X_SLOW,             /* and each such failure takes seconds */
};
static enum kind x_kind;
static int x_songs = 100;
static bool x_mended;                       /* nothing in it fails any more */
#define X_EARLY "/Inbox/early 00005 - A song's name.mp3"
#define X_LATE "/Inbox/late 00005 - A song's name.mp3"
#define X_LAST "/Inbox/The very last song of them all.mp3"

static void make_x(struct folder *root)
{
    struct folder sub;
    uint32_t last = END;
    begin(&x, root);
    begin(&sub, &x);
    add_files(&sub, "sub", 4);
    end(&sub, &x, "Sub");
    add_files(&x, "early", 6);
    switch (x_kind)
    {
    case X_NONE:
        return;
    case X_PLAIN:
        deleted_to(&x, 3 * SLOTS - 200);
        add_files(&x, "late", x_songs);
        break;
    case X_FULL:
        deleted_to(&x, FULL);
        break;
    case X_FULL_SONG:
        deleted_to(&x, FULL - 4);
        add(&x, strrchr(X_LAST, '/') + 1, 0x20, take(), 77);
        break;
    case X_EMPTIED:
        deleted_to(&x, 2 * FULL + 700);
        break;
    case X_BAD_SECTOR:
    case X_BAD_ONCE:
    case X_SLOW:
        deleted_to(&x, SLOTS);
        add_files(&x, "late", x_songs);
        end(&x, root, "Inbox");
        if (!x_mended)
            fail_at(x.cluster[1], 0, 1, x_kind == X_BAD_ONCE ? 1 : -1,
                    x_kind == X_SLOW ? 7 * HZ : 0);
        return;
    case X_LONG:
        deleted_to(&x, FULL - 2);
        add_files(&x, "late", 300);
        break;
    case X_ROUND:
        deleted_to(&x, 2 * SLOTS);
        add_files(&x, "late", 100);
        deleted_to(&x, 3 * SLOTS);
        while (x.clusters < 3)
            x.cluster[x.clusters++] = take();
        last = x.cluster[1];
        break;
    case X_BAD_LINK:
        deleted_to(&x, SLOTS);
        last = CLUSTERS + 1000;
        break;
    case X_BAD_START:
        end(&x, NULL, NULL);
        add(root, "Inbox", 0x10, CLUSTERS + 5000, 0);
        return;
    }
    end_with(&x, root, "Inbox", last);
}

static void make(enum kind kind)
{
    x_kind = kind;
    make_disk(kind == X_NONE ? NULL : make_x);
    mount(0);
}

/* the whole volume, a folder full to the limit among them */
static int run_whole(int kind)
{
    make(kind);
    enable();
    int cut;
    const int n = tree_entries(&cut);
    CHECK(n > 1000 && cut == 0, "%d entries, %d folders not whole", n, cut);
    check_rest();
    if (kind == X_FULL_SONG)
    {
        CHECK(cached(X_LAST) == 3, "the song at the limit isn't in the cache");
        CHECK(file_exists(X_LAST), "the song at the limit isn't found");
    }
    check_nothing_hidden();
    return failures;
}

/* the disk made again by the computer, over USB */
static void write_disk(void)
{
    unmount();
    make_disk(make_x);
    fat_disk_written(0, 0x7fffffff);
    mount_again();
}

/* a USB session in which the computer leaves so many songs in the folder */
static struct dircache_info usb_session(int songs)
{
    dircache_suspend();
    x_songs = songs;
    write_disk();
    if (dircache_resume() < 0)
        die("dircache_resume");
    const struct dircache_info info = built();
    printf("  %d songs: %u entries, without room %u, since boot %u\n", songs,
           info.entry_count, info.full_count, info.full_total);
    return info;
}

/* the folders the build couldn't read to their end, for the log */
static void check_noted(unsigned int count, const char *path, int error,
                        unsigned int entry, bool stopped)
{
    const struct dircache_cut *cut = dircache_get_cut();
    CHECK(cut->count == count, "%u folders noted, not %u", cut->count, count);
    if (!count)
        return;
    CHECK(!strcmp(cut->path, path), "%s noted, not %s", cut->path, path);
    CHECK(error ? cut->error == error : cut->error < 0
          && cut->error != FAT_DIR_TOO_LONG
          && cut->error != FAT_DIR_GOES_ROUND, "error %d noted", cut->error);
    CHECK(cut->entry == entry, "entry %u noted, not %u", cut->entry, entry);
    CHECK(cut->stopped == stopped, "stopped: %d", cut->stopped);
}

/* one folder that can't be read to its end */
static int run_cut(int kind)
{
    static const struct { int error; unsigned int entry; } noted[] =
    {
        [X_LONG]       = { FAT_DIR_TOO_LONG, FULL },
        [X_ROUND]      = { FAT_DIR_GOES_ROUND, 4 * SLOTS },
        [X_BAD_LINK]   = { 0, SLOTS },
        [X_BAD_START]  = { 0, 0 },
        [X_BAD_SECTOR] = { 0, SLOTS },
        [X_BAD_ONCE]   = { 0, SLOTS },
        [X_SLOW]       = { 0, SLOTS },
    };
    make(kind);
    enable();
    check_rest();
    check_noted(1, "/Inbox", noted[kind].error, noted[kind].entry, false);
    CHECK(whole("/Inbox") == 0, "a folder cut short counts as whole");
    CHECK(cached("/Inbox/not there.mp3") == 0,
          "a file not met in a folder cut short is taken for gone");
    /* what it has before the error is cached, but of one going round */
    const bool kept = kind != X_ROUND && kind != X_BAD_START;
    CHECK(cached(X_EARLY) == (kept ? 3 : 0), "%s: %d", X_EARLY,
          cached(X_EARLY));
    CHECK(whole("/Inbox/Sub") == kept, "its subfolder cached whole: %d",
          whole("/Inbox/Sub"));
    if (kind == X_BAD_ONCE)
    {
        CHECK(cached(X_LATE) == 0, "a song after the error is known");
        CHECK(file_exists(X_LATE), "a song after the error isn't found");
    }
    check_nothing_hidden();

    /* mended by the computer, it is one as any other */
    dircache_resume();
    built();
    x_mended = true;
    x_kind = X_PLAIN;
    usb_session(100);
    check_noted(0, NULL, 0, 0, false);
    CHECK(whole("/Inbox") == 1, "the folder mended isn't whole");
    check_rest();
    check_nothing_hidden();
    return failures;
}

/* the volume's root itself, whose second cluster fails: what is named in the
   first is cached all the same */
static void make_root(struct folder *root)
{
    deleted_to(root, SLOTS);
    root->cluster[root->clusters++] = take();
    fail_at(root->cluster[1], 0, 1, -1, 0);
}

static int run_root(int arg)
{
    (void)arg;
    make_disk(make_root);
    mount(0);
    enable();
    CHECK(whole("/iPod_Control/Music/F49") == 1, "F49 isn't cached whole");
    CHECK(whole("/") == 0, "a root cut short counts as whole");
    CHECK(cached("/Songs") == 0, "a folder not met is taken for gone");
    check_noted(1, "/", 0, SLOTS, false);
    check_nothing_hidden();
    return failures;
}

/* so many folders on sectors that take seconds to fail */
static int slow_folders;

static void make_slow(struct folder *root)
{
    for (int i = 0; i < slow_folders; i++)
    {
        struct folder f;
        char name[8];
        begin(&f, root);
        deleted_to(&f, SLOTS);
        add_files(&f, "late", 10);
        snprintf(name, sizeof name, "Bad %d", i);
        end(&f, root, name);
        fail_at(f.cluster[1], 0, 1, -1, 7 * HZ);
    }
}

/* three are passed over; the fourth ends the scan, as a disk that fails
   everywhere would take minutes for it */
static int run_slow(int arg)
{
    slow_folders = arg;
    make_disk(make_slow);
    mount(0);
    const long start = current_tick;
    enable();
    const bool stopped = arg > 3;
    CHECK(current_tick - start < 30 * HZ, "%ld s for the build",
          (current_tick - start) / HZ);
    check_noted(stopped ? 4 : arg, stopped ? "/Bad 3" : "/Bad 2", 0, SLOTS,
                stopped);
    if (!stopped)
        check_rest();
    else
        CHECK(whole("/Songs") == 0, "/Songs whole after the scan stopped");
    CHECK(cached("/not there.mp3") < 0, "the root isn't whole");
    check_nothing_hidden();
    return failures;
}

/** Files changed in a folder cut short or past the limit **/

static void put_file(const char *path, const char *text)
{
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    CHECK(fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text)
          && close(fd) == 0, "%s not written, errno %d", path, errno);
}

static void check_file(const char *path, const char *text)
{
    char buf[64] = "";
    const int fd = open(path, O_RDONLY);
    CHECK(fd >= 0 && read(fd, buf, sizeof buf - 1) == (ssize_t)strlen(text)
          && !strcmp(buf, text), "%s reads \"%s\"", path, buf);
    if (fd >= 0)
        close(fd);
}

static void change_files(void)
{
    /* those before the error can be renamed, removed and written over */
    CHECK(rename("/Inbox/early 00000 - A song's name.mp3",
                 "/Songs/moved out.mp3") == 0, "a song not moved out");
    CHECK(remove("/Inbox/early 00001 - A song's name.mp3") == 0,
          "a song not removed");
    put_file("/Inbox/early 00002 - A song's name.mp3", "written over");
    put_file("/Inbox/Sub/new.txt", "new in the subfolder");
    put_file("/Songs/new.txt", "new beside");
    CHECK(mkdir("/Songs/New folder") == 0, "no folder made");
    put_file("/Songs/New folder/in it.txt", "in it");
}

static void check_files(void)
{
    check_file("/Inbox/early 00002 - A song's name.mp3", "written over");
    check_file("/Inbox/Sub/new.txt", "new in the subfolder");
    check_file("/Songs/new.txt", "new beside");
    check_file("/Songs/New folder/in it.txt", "in it");
    CHECK(!file_exists("/Inbox/early 00001 - A song's name.mp3")
          && !file_exists("/Inbox/early 00000 - A song's name.mp3"),
          "a song gone is still there");
    CHECK(file_exists("/Songs/moved out.mp3"), "the song moved isn't there");
}

/* A name that isn't in the part read may be after the error, and FAT has no
   place for a new one in a folder past its limit: none is made, with the
   cache as without. */
static void check_not_made(void)
{
    errno = 0;
    const int fd = open("/Inbox/new.txt", O_WRONLY | O_CREAT, 0666);
    CHECK(fd < 0 && errno == EIO, "a file made in such a folder: %d", fd);
}

static int run_change(int kind)
{
    make(kind);
    enable();
    check_not_made();
    change_files();
    check_files();
    CHECK(whole("/Inbox") == (kind == X_EMPTIED), "the folder whole: %d",
          whole("/Inbox"));
    check_nothing_hidden();
    check_files();
    check_not_made();
    return failures;
}

/* the same under the build, at one stage of it after another */
static int run_under(int kind)
{
    make(kind);
    enable();
    int done = 0;
    for (long at = 1; !failures; at += at < 200 ? 7 : 113)
    {
        dircache_suspend();
        write_disk();
        under_scan = change_files;
        under_scan_at = at;
        dircache_resume();
        built();
        if (under_scan)
            break; /* past its end */
        done++;
        check_files();
        CHECK(whole("/Songs") == 1 && cached(LAST_SONG) == 3,
              "the rest isn't cached whole");
        CHECK(whole("/Inbox") == 0 && cached(X_EARLY) == 3,
              "%s: %d", X_EARLY, cached(X_EARLY));
        check_nothing_hidden();
        check_files();
        dircache_resume();
        built();
        if (failures)
            printf("  changed at the scan's yield %ld\n", at);
    }
    under_scan = NULL;
    printf("  changed at %d places\n", done);
    CHECK(done > 30, "changed at %d places only", done);
    return failures;
}

static void suspend_now(void)
{
    dircache_suspend();
}

/** The library check's fingerprint of these folders (apps/tagcache.c) **/

/* what the parts of tagcache.c taken below ask of the rest of it */
#define WALK_DEPTH_MAX 24
#define ITUNESDB_MUSIC_DIR "/iPod_Control/Music"
#define TAGCACHE_FILE_TEMP "database_tmp.tcd"
#define TAGCACHE_FILE_MASTER "database_idx.tcd"
#define TAGCACHE_FILE_CHANGELOG "database_changelog.txt"
#define TAGCACHE_STATEFILE "database_state.tcd"
enum { TAGCACHE_SUM_SKIP, TAGCACHE_SUM_TAKE, TAGCACHE_SUM_ENTER };
enum { AFMT_UNKNOWN, AFMT_MPA_L3 };

static int probe_file_format(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && !strcasecmp(dot, ".mp3") ? AFMT_MPA_L3 : AFMT_UNKNOWN;
}

static bool scan_enters(const char *path, bool outside)
{
#ifdef HAVE_MULTIVOLUME
    path_strip_volume(path, &path, false);
#endif
    return !outside || strcasecmp(path, "/iPod_Control");
}

static bool outside_image(const char *path) { (void)path; return false; }

static bool usb_stopped_pass, scan_cut_short, scan_failed, walk_too_deep,
            walk_loops;
static const bool outside_images_valid = true, synced_pass_done = true;
static int outside_unwalked;
static unsigned int check_failures, check_cut, fp_pending_cut;
static bool check_event_queue(void) { return false; }
static const char *fp_work_left(void) { return NULL; }

/* struct fp_sum to fp_files(), and check_incomplete() */
#include "fp_parts.inc"

/* the check's walk (check_dir()): the songs it reads, a listing's error a
   failure, and one of a folder cut short below the root */
static int check_walk(int depth)
{
    int songs = 0;
    DIR *dir = opendir(depth ? list_path : "/");
    const size_t len = strlen(list_path);
    struct dirent *e;
    if (!dir)
    {
        check_failures++;
        return 0;
    }
    while (1)
    {
        errno = 0;
        if (!(e = readdir(dir)))
            break;
        if (is_dotdir_name(e->d_name))
            continue;
        const struct dirinfo i = dir_get_info(dir, e);
        snprintf(list_path + len, sizeof list_path - len, "/%s", e->d_name);
        if (!(i.attribute & ATTR_DIRECTORY))
            songs += probe_file_format(e->d_name) != AFMT_UNKNOWN;
        else if (scan_enters(list_path, true))
            songs += check_walk(depth + 1);
        list_path[len] = '\0';
    }
    if (errno == EIO)
    {
        check_failures++;
        check_cut += depth > 0;
    }
    closedir(dir);
    return songs;
}

/* A check as after a boot: the fingerprint it would save, *saved, false with
   none to save. Both must have seen the same songs then. */
static bool check(uint64_t *saved)
{
    struct fp_sum outside, finder;
    fp_sum_init(&outside);
    fp_sum_init(&finder);
    const bool summed = fp_files(&outside, &finder);
    fp_pending_cut = outside.cut;
    check_failures = check_cut = 0;
    list_path[0] = '\0';
    const int songs = check_walk(0);
    const char *why = summed ? check_incomplete(true)
                    : outside.doubt ? outside.doubt : finder.doubt;
    printf("  %d songs, %u of %u failures folders cut short: %s\n", songs,
           check_cut, check_failures, why ? why : "saved");
    if (why)
        return false;
    CHECK(outside.songs == songs, "the fingerprint has %d songs, the check %d",
          outside.songs, songs);
    check_failures++;
    CHECK(check_incomplete(true), "saved with a file that failed");
    *saved = outside.h ^ finder.h;
    return true;
}

static int run_fingerprint(int kind)
{
    uint64_t first = 0, again = 0;
    make(kind);
    enable();
    /* not of a folder that goes round, nor one the check then read whole */
    const bool can = kind != X_ROUND && kind != X_BAD_ONCE;
    CHECK(check(&first) == can, "a fingerprint: %d", !can);

    /* the same after a USB session that changed nothing */
    x_songs = 100;
    if (kind != X_BAD_ONCE)
    {
        dircache_suspend();
        dircache_resume();
        built();
        CHECK(check(&again) == can && again == first,
              "another fingerprint of the same files");
    }
    if (!can)
        return failures;

    /* another once a song before the error is gone, or one elsewhere */
    remove(X_EARLY);
    CHECK(check(&again) && again != first, "a song gone isn't told");
    remove(LAST_SONG);
    first = again;
    CHECK(check(&again) && again != first, "a song gone elsewhere isn't told");

    /* and once the folder is mended, with the same songs before the error */
    dircache_suspend();
    write_disk();
    dircache_resume();
    built();
    CHECK(check(&first), "none of the disk as it was");
    x_mended = true;
    if (kind == X_LONG)
        x_kind = X_PLAIN;
    dircache_suspend();
    write_disk();
    dircache_resume();
    built();
    CHECK(check(&again) && (again != first || kind == X_EMPTIED),
          "the folder mended isn't told");
    return failures;
}

/* songs the computer adds, all of them where the build then can't read: the
   folder's other songs alone don't make it the one summed before */
static int run_new(int arg)
{
    uint64_t first = 0;
    struct fp_sum outside, finder;
    (void)arg;
    x_kind = X_BAD_ONCE;
    x_mended = true;
    x_songs = 0;
    make_disk(make_x);
    mount(0);
    enable();
    CHECK(check(&first), "no fingerprint of a good disk");
    x_mended = false;
    usb_session(100);
    check_noted(1, "/Inbox", 0, SLOTS, false);
    fp_sum_init(&outside);
    fp_sum_init(&finder);
    CHECK(!fp_files(&outside, &finder) || (outside.h ^ finder.h) != first,
          "the new songs aren't told");
    return failures;
}

/* one of Finder's folders cut short: its songs are looked for in the cache,
   which can't say for them all */
static int run_finder(int arg)
{
    uint64_t sum;
    (void)arg;
    make_disk(NULL);
    fail_at(54, 0, 1, -1, 0);
    mount(0);
    enable();
    CHECK(whole("/iPod_Control/Music/F49") == 0, "F49 isn't the one that fails");
    CHECK(!check(&sum), "a fingerprint without F49's songs");
    return failures;
}

/* the entries that found no room are those of the cache as it is: a copy
   larger than the reserve overflows the next build, and the one after it,
   whole, starts over */
static int run_room(int kind)
{
    make(kind);
    struct dircache_info info = enable();
    CHECK(info.full_count == 0 && info.full_total == 0, "none without room");
    info = usb_session(8000);
    CHECK(info.full_count > 0 && info.full_total == info.full_count,
          "8000 songs found room in the reserve");
    CHECK(whole("/Songs") == 0, "/Songs counts as whole with no room for it");
    const unsigned int once = info.full_total;

    info = usb_session(8000);
    CHECK(info.status == DIRCACHE_READY && info.full_count == 0,
          "%u without room after a build that had it", info.full_count);
    CHECK(info.full_total == once, "%u since boot, not %u", info.full_total,
          once);
    int cut;
    tree_entries(&cut);
    CHECK(cut == 0, "%d folders not whole", cut);
    check_rest();

    /* one stopped halfway is no cache, and the next starts from none */
    dircache_suspend();
    under_scan = suspend_now;
    under_scan_at = 500;
    dircache_resume();
    dircache_get_info(&info);
    CHECK(!under_scan && info.status == DIRCACHE_IDLE, "not stopped: %s",
          info.statusdesc);
    CHECK(info.full_count == 0, "%u without room, stopped", info.full_count);
    dircache_resume();
    info = built();
    CHECK(info.status == DIRCACHE_READY && info.full_count == 0,
          "%s, %u without room after the one stopped", info.statusdesc,
          info.full_count);
    check_rest();

    /* a later one that overflows counts again */
    info = usb_session(12000);
    CHECK(info.full_count > 0 && info.full_total > once,
          "4000 more songs found room in the reserve");
    CHECK(whole("/Songs") == 0, "/Songs counts as whole with no room for it");
    check_nothing_hidden();
    return failures;
}

/* a build cut short by a read that failed once has little to keep: the boot
   after it still makes room for all */
static int run_kept_size(int arg)
{
    (void)arg;
    x_kind = X_BAD_ONCE;
    x_mended = true;
    x_songs = 8000;
    make_disk(make_x);
    mount(0);
    enable();
    CHECK(whole("/Inbox") == 1, "/Inbox isn't whole");
    x_mended = false;
    struct dircache_info info = usb_session(8000);
    check_noted(1, "/Inbox", 0, SLOTS, false);

    dircache_disable();
    dircache_init(info.last_size);
    info = enable();
    CHECK(info.full_count == 0, "%u without room", info.full_count);
    CHECK(whole("/Inbox") == 1, "/Inbox isn't whole after the next boot");
    check_rest();
    return failures;
}

/** Cases **/

static const struct { const char *name; int (*run)(int); int arg; } cases[] =
{
    { "good",       run_whole, X_NONE },
    { "plain",      run_whole, X_PLAIN },
    { "room",       run_room,  X_PLAIN },
    { "kept-size",  run_kept_size, 0 },
    { "full",       run_whole, X_FULL },
    { "full-song",  run_whole, X_FULL_SONG },
    { "emptied",    run_whole, X_EMPTIED },
    { "long",       run_cut,   X_LONG },
    { "round",      run_cut,   X_ROUND },
    { "bad-link",   run_cut,   X_BAD_LINK },
    { "bad-start",  run_cut,   X_BAD_START },
    { "bad-sector", run_cut,   X_BAD_SECTOR },
    { "bad-once",   run_cut,   X_BAD_ONCE },
    { "slow",       run_cut,   X_SLOW },
    { "slow-3",     run_slow,  3 },
    { "slow-6",     run_slow,  6 },
    { "root",       run_root,  0 },
    { "fp-emptied",     run_fingerprint, X_EMPTIED },
    { "fp-long",        run_fingerprint, X_LONG },
    { "fp-round",       run_fingerprint, X_ROUND },
    { "fp-sector",      run_fingerprint, X_BAD_SECTOR },
    { "fp-once",        run_fingerprint, X_BAD_ONCE },
    { "fp-new",         run_new, 0 },
    { "fp-finder",      run_finder, 0 },
    { "change-emptied", run_change, X_EMPTIED },
    { "change-long",    run_change, X_LONG },
    { "change-sector",  run_change, X_BAD_SECTOR },
    { "under-long",     run_under,  X_LONG },
    { "under-sector",   run_under,  X_BAD_SECTOR },
};

int main(int argc, char **argv)
{
    if (argc < 2)
        return 2;
    img_path = argv[1];
    setenv("TZ", "UTC", 1); /* the files' times without the host's summer */
    int failed = 0;
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
    {
        if (argc > 2 && strcmp(argv[2], cases[i].name))
            continue;
        printf("dircache %s:\n", cases[i].name);
        const int rc = posix_in_child(cases[i].run, cases[i].arg);
        printf("dircache %s: %s\n", cases[i].name,
               rc == 0 ? "ok" : rc > 100 ? "DIED" : "FAILED");
        failed += rc != 0;
    }
    remove(img_path);
    return failed != 0;
}
