/* Settings > Appearance > Boot Logo.
 *
 * The logo is drawn before the disk is up, so the choice can't be read from
 * config.cfg in time: a copy of it is kept in rockbox.ipod itself, in
 * boot_logo_choice below, and changed there. The value has its complement
 * beside it: the two always add up to 255, so the file's checksum, a sum of
 * its bytes, stays right whatever the logo is and the header is never
 * written. Aligned as they are, both bytes are in one sector: a write cut
 * short leaves the old logo or the new one, never a file that won't start.
 *
 * The glint is a beam of light that slides across the logo while Rockbox
 * loads. A small thread redraws only the logo's rectangle, straight into the
 * framebuffer. Before each frame it checks that the rectangle still holds
 * exactly what it drew last: once anything else has drawn there (a splash,
 * the USB screen, a disk error) it leaves without drawing again. Threads only
 * switch when one blocks or sleeps, and nothing between that check and the
 * writes does, so it never paints over anyone else's pixels. */

#include "boot_logo.h"

#ifdef BOOT_LOGO_CHOICE
#include <stdbool.h>
#include <string.h>
#include "system.h"
#include "kernel.h"
#include "thread.h"
#include "lcd.h"
#include "file.h"
#include "settings.h"
#include "bitmaps/bootlogo.h"
#include "bitmaps/bootlogo_silver.h"
#include "bitmaps/bootlogo_red.h"
#ifdef SIMULATOR
#include <stdlib.h>
#endif

/* The copy in rockbox.ipod. Volatile, so that the bytes the file holds are
   read and not the ones compiled; the only place with the whole mark, which
   is how it's found in the file. */
#define MARK_LEN   16
#define MARK_ALIGN 32
#define FILE_HEAD  8            /* scramble -add's: checksum and model */
struct boot_logo_choice {
    char mark[MARK_LEN];
    unsigned char logo;
    unsigned char rest;         /* 255 - logo */
};
static const volatile struct boot_logo_choice boot_logo_choice
    __attribute__((used, aligned(MARK_ALIGN))) =
    { "RockWheel:logo", BOOT_LOGO_DEFAULT, 255 - BOOT_LOGO_DEFAULT };

static int valid_logo(int logo, int rest)
{
    return logo < BOOT_LOGO_COUNT && logo + rest == 255 ? logo
                                                        : BOOT_LOGO_DEFAULT;
}

static int logo_shown(void)
{
#ifdef SIMULATOR
    /* no rockbox.ipod to read it from: RBSIM_BOOT_LOGO=0, 1 or 2 */
    const char *env = getenv("RBSIM_BOOT_LOGO");
    if (env)
        return valid_logo(atoi(env), 255 - atoi(env));
#endif
    return valid_logo(boot_logo_choice.logo, boot_logo_choice.rest);
}

const struct bitmap *boot_logo_bitmap(void)
{
    switch (logo_shown())
    {
        case BOOT_LOGO_WHEEL: return &bm_bootlogo;
        case BOOT_LOGO_RED:   return &bm_bootlogo_red;
        default:              return &bm_bootlogo_silver;
    }
}

/** The copy in rockbox.ipod **/

#ifdef BOOTFILE
/* The logo in the firmware file the bootloader starts, changed to the one
   given: false if that failed or the file has no such choice */
static bool logo_to_file(int logo)
{
    /* in the bootloader's order */
    static const char *const files[] = { BOOTDIR "/" BOOTFILE, "/" BOOTFILE };
    static unsigned char buf[4096] MEM_ALIGN_ATTR;
    int fd = -1;
    for (unsigned i = 0; i < ARRAYLEN(files) && fd < 0; i++)
        fd = open(files[i], O_RDWR);
    if (fd < 0)
        return false;

    char mark[MARK_LEN];
    for (int i = 0; i < MARK_LEN; i++)
        mark[i] = boot_logo_choice.mark[i];

    bool done = false;
    off_t base = FILE_HEAD;
    ssize_t n;
    if (lseek(fd, base, SEEK_SET) != base)
        goto out;
    /* the image starts aligned after the header, so the mark is at a multiple
       of MARK_ALIGN in it and never across two reads */
    while ((n = read(fd, buf, sizeof(buf))) > 0)
    {
        for (int k = 0; k + (int)sizeof(struct boot_logo_choice) <= n;
             k += MARK_ALIGN)
        {
            unsigned char *at = buf + k;
            if (memcmp(at, mark, MARK_LEN)
                || at[MARK_LEN] + at[MARK_LEN + 1] != 255)
                continue;
            if (at[MARK_LEN] == logo)
                done = true;
            else
            {
                const unsigned char pair[2] = { logo, 255 - logo };
                const off_t to = base + k + MARK_LEN;
                done = lseek(fd, to, SEEK_SET) == to
                    && write(fd, pair, sizeof(pair)) == (ssize_t)sizeof(pair);
            }
            goto out;
        }
        base += n;
    }
out:
    if (close(fd) < 0)
        done = false;
    return done;
}
#endif /* BOOTFILE */

/* the logo rockbox.ipod has now, -1 before the first look */
static int logo_in_file = -1;

void boot_logo_changed(int logo)
{
    if (logo_in_file < 0)
        logo_in_file = valid_logo(boot_logo_choice.logo, boot_logo_choice.rest);
    if (logo < 0 || logo >= BOOT_LOGO_COUNT || logo == logo_in_file)
        return;
#ifdef BOOTFILE
    /* one that fails is tried again at the next start (boot_logo_end()) */
    if (logo_to_file(logo))
        logo_in_file = logo;
#endif
}

/** The glint **/

/* Both pineapples are drawn in the same box */
#define LOGO_W BMPWIDTH_bootlogo_silver
#define LOGO_H BMPHEIGHT_bootlogo_silver
#if BMPWIDTH_bootlogo_red != LOGO_W || BMPHEIGHT_bootlogo_red != LOGO_H
#error "the boot logos with a glint must be the same size"
#endif

/* The beam in 1/16 pixel. It leans right: each row up moves it 9/16 of a
   pixel along. BEAM_W is its half width. */
#define SUB      16
#define SLANT    9
#define BEAM_W   (9 * SUB)
#define P_FIRST  (-30 * SUB)
#define P_LAST   (LOGO_W * SUB + LOGO_H * SLANT + 30 * SUB)
#define NO_BEAM  0x7fffffff

#define DELAY    (HZ * 2 / 5)   /* the plain logo first */
#define PERIOD   (HZ * 8 / 5)   /* one sweep and the gap after it */
#define MAX_TIME (HZ * 30)      /* a long start's logo rests after this */
#define FRAME    (HZ / 30)

extern struct frame_buffer_t lcd_framebuffer_default;

static long glint_stack[DEFAULT_STACK_SIZE / sizeof(long)];
static volatile bool glint_running, glint_over;
static int glint_x, glint_y;
static const fb_data *glint_logo;

/* The logo's pixel (x, y) with the beam at p: brighter ones catch more light,
   and the black around the fruit none */
static fb_data glint_pixel(int x, int y, int p)
{
    fb_data px = glint_logo[y * LOGO_W + x];
    if (p == NO_BEAM)
        return px;

    int d = x * SUB + (LOGO_H - y) * SLANT - p;
    if (d < 0)
        d = -d;
    if (d >= BEAM_W)
        return px;

    int r = FB_UNPACK_RED(px), g = FB_UNPACK_GREEN(px), b = FB_UNPACK_BLUE(px);
    if (r <= 6 && g <= 6 && b <= 6)
        return px;

    int h = BEAM_W - d;                         /* 0 .. 144 */
    int weight = 90 + (r + g + b) * 166 / 765;  /* 0.35 .. 1.0 of 256 */
    int add = h * h * weight / 31227;           /* up to 170 */
    r = MIN(r + add, 255);
    g = MIN(g + add, 255);
    b = MIN(b + add, 255);
    return FB_RGBPACK(r, g, b);
}

static inline fb_data *fb_row(int y)
{
    return FBADDRBUF((&lcd_framebuffer_default), glint_x, glint_y + y);
}

/* the screen still shows the frame drawn with the beam at p */
static bool still_ours(int p)
{
    for (int y = 0; y < LOGO_H; y++)
    {
        const fb_data *row = fb_row(y);
        for (int x = 0; x < LOGO_W; x++)
            if (row[x] != glint_pixel(x, y, p))
                return false;
    }
    return true;
}

static void glint_draw(int p)
{
    for (int y = 0; y < LOGO_H; y++)
    {
        fb_data *row = fb_row(y);
        for (int x = 0; x < LOGO_W; x++)
            row[x] = glint_pixel(x, y, p);
    }
    lcd_update_rect(glint_x, glint_y, LOGO_W, LOGO_H);
}

static int beam_at(long t)
{
    if (t < DELAY || t >= MAX_TIME)
        return NO_BEAM;
    long s = (t - DELAY) % PERIOD;
    int p = P_FIRST + (int)(s * (P_LAST - P_FIRST) / PERIOD);
    /* between sweeps the beam is off the logo: nothing to redraw */
    if (p <= SLANT - BEAM_W
        || p >= (LOGO_W - 1) * SUB + LOGO_H * SLANT + BEAM_W)
        return NO_BEAM;
    return p;
}

static void glint_thread(void)
{
    const long start = current_tick;
    int shown = NO_BEAM;

    while (!glint_over)
    {
        const long t = current_tick - start;
        const int p = beam_at(t);
        if (p != shown)
        {
            if (!still_ours(shown))
                break;
            glint_draw(p);
            shown = p;
        }
        if (t >= MAX_TIME)
            break;
        sleep(FRAME);
    }
    glint_running = false;
}

void boot_logo_glint(int x, int y)
{
    const struct bitmap *bm = boot_logo_bitmap();
    /* the ring is as RockWheel's own start and its bootloader draw it */
    if (glint_running || glint_over || bm == &bm_bootlogo)
        return;
    glint_logo = (const fb_data *)bm->data;
    glint_x = x;
    glint_y = y;
    glint_running = true;
    if (!create_thread(glint_thread, glint_stack, sizeof(glint_stack), 0,
                       "boot glint" IF_PRIO(, PRIORITY_SYSTEM) IF_COP(, CPU)))
        glint_running = false;
}

void boot_logo_end(void)
{
    glint_over = true;
    boot_logo_changed(global_settings.boot_logo);
}
#endif /* BOOT_LOGO_CHOICE */
