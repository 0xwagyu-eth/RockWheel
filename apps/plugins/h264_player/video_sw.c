/***************************************************************************
 * The Main profile, by the software decoder (sw_h264.c), of the iPod classic,
 * whose video chip takes the Baseline profile alone. Part of video_playback.c,
 * which includes it: the start, the keys, the sound, the clock and the place
 * are that file's, the same for both.
 *
 * Pictures are decoded ahead into a queue, so those that take long are made up
 * for by those that don't. They stay where they were decoded, for the display
 * compositor to show from there: the CPU neither scales nor copies them. Only
 * when it can't, as with the video output on, are they drawn by the CPU, as
 * they are shown. With too little memory for a queue of those, it is of
 * pictures already of the screen's size and format, by the CPU. The queue is
 * shown from the decoder's row callback as well, on time while a picture is
 * decoded. When it runs low the pictures no other refers to go without
 * deblocking, and when late without decoding.
 *
 * In the simulator, which has no such chip, the CPU does everything.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/

#include "rbpaths.h"
#include "sw_h264.h"
#include "sw_rgb.h"

#define SW_FRAME_BYTES      (SCREEN_W * SCREEN_H * 2)
#define SW_QUEUE_MAX        96
#define SW_QUEUE_MIN        4
#define SW_HELD_MIN         32      /* as they were decoded; else drawn ones */
#define SW_KEEP_FREE        (256 * 1024)
#define SW_SCREEN_US        23800   /* a picture's way to the screen */
/* Queued before the clock runs: at the start, and after a seek, when the sound
 * is waited for */
#define SW_WAIT_START       24
#define SW_WAIT_SEEK        8
#define SW_FAILURES         300     /* pictures damaged in a row: given up */
/* A number of seconds in it: the next video plays for that long, with two
 * skips forward and one back, to test without a hand on the iPod. */
#define SW_TEST_FILE        ROCKBOX_DIR "/h264-test-seconds.txt"
#define SW_LOG_FILE         ROCKBOX_DIR "/h264-stats.txt"

#ifdef SIMULATOR
#define SW_TIMER            ((uint32_t)*rb->current_tick * (1000000 / HZ))
#else
#define SW_TIMER            USEC_TIMER
#endif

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

static struct sw_player
{
    struct swh264 *decoder;
    bool held;                  /* the queue is of the decoder's pictures */
    struct swh264_frame queue[SW_QUEUE_MAX], on_screen;
    uint8_t *frames;            /* or of these */
    uint32_t pts[SW_QUEUE_MAX], samples[SW_QUEUE_MAX];
    int size, head, count;
    uint32_t window_at, window_len;     /* of the file, in the read cache's
                                         * buffer */
    uint32_t first;             /* the key picture of the group decoded */
    uint32_t timed;             /* the sample timing is of */
    struct video_timing timing;
    size_t room;                /* that the copies and the queue have */
    uint8_t *copies;            /* two, for the overlay */
    int copy;
    uint32_t sent_us;           /* the last picture, to the screen */
    int owed;                   /* pictures to leave out, in 256ths */
    bool waits;                 /* the clock, for this many pictures and the
                                 * sound: */
    int wanted;
    bool filling;               /* the queue, after a seek */
    bool all;                   /* the last picture is in it */
    uint8_t *last;              /* the queue's picture on the screen */
    uint32_t aside_us;          /* taken in the row callback */
    bool logged;
    long test_ticks, test_start;
    int test_step;
    struct sw_stats stats;
} sw;

/* ---- the video chip, for the decoder ---- */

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
    return play.vdec->submit(play.decoder, &p);
}

static int sw_chip_finish(void *arg)
{
    (void)arg;
    return play.vdec->wait(play.decoder, HZ / 2, true);
}

static const struct swh264_chip sw_chip_calls =
    { sw_chip_start, sw_chip_finish, NULL };

/* NULL without one that takes a picture at a time */
static const struct swh264_chip *sw_chip(const struct video_play *p)
{
    return p->vdec->submit && p->vdec->wait ? &sw_chip_calls : NULL;
}

/* ---- to the screen ---- */

/* a screen of RGB565, sent from where it is */
static void sw_send(uint8_t *screen)
{
#ifdef SIMULATOR
    rb->lcd_bitmap((const fb_data *)(void *)screen, 0, 0, SCREEN_W, SCREEN_H);
    rb->lcd_update();
#else
    unsigned char *const planes[3] = { screen, NULL, NULL };
    rb->lcd_blit_yuv(planes, 0, 0, SCREEN_W, 0, 0, SCREEN_W, SCREEN_H);
#endif
}

/* The one of the two copies that's not on its way to the screen */
static uint8_t *sw_copy(void)
{
    return sw.copies + (sw.copy ^ 1) * SW_FRAME_BYTES;
}

/* the strip as it is now into the foot of a screen; its rows, 0 for none */
static int sw_strip(const struct video_play *p, uint8_t *screen)
{
    const struct video_view view = video_view(p);
    int rows = 0;
    const fb_data *strip = video_ui_strip(&view, &rows);

    if (strip == NULL)
        return 0;
    rb->memcpy(screen + (SCREEN_H - rows) * SCREEN_W * 2, strip,
               rows * SCREEN_W * 2);
    return rows;
}

/* The decoder's picture to the screen. False if the one before is still on its
 * way there, which it doesn't wait for. */
static bool sw_show(struct video_play *p, const struct swh264_frame *f)
{
    uint8_t *const screen = sw_copy();
    int rows = sw_strip(p, screen);
    bool composed = false;

#ifdef HAVE_HW_VIDEO_DISPLAY
    const struct hw_video_frame frame = {
        .plane = { f->y, f->cb, f->cr },
        .stride = { f->stride, f->stride / 2, f->stride / 2 },
        .width = f->width & ~1, .height = f->height & ~1,
        .format = HW_VIDEO_I420,
    };
    const int result = video_present(p, &frame, rows == 0 ? NULL :
        (const fb_data *)(void *)(screen +
                                  (SCREEN_H - rows) * SCREEN_W * 2), rows);
    if (result == HW_VIDEO_DISPLAY_BUSY)
    {
        sw.stats.busy++;
        return false;
    }
    composed = result == HW_VIDEO_DISPLAY_OK;
    if (!composed)
        rb->hw_video_display->finish();
#endif
    if (composed)
        sw.stats.composed++;
    else
    {
        sw_rgb_frame((uint16_t *)(void *)screen, f);
        rows = sw_strip(p, screen);
        sw_send(screen);
    }
    if (!composed || rows)
        sw.copy ^= 1;
    sw.sent_us = SW_TIMER;
    p->drawn_tick = *rb->current_tick;
    return true;
}

/* one drawn already */
static void sw_blit(struct video_play *p, uint8_t *frame)
{
    const struct video_view view = video_view(p);
    int rows;

    if (video_ui_strip(&view, &rows) != NULL)
    {
        /* over a copy, as the picture is wanted again without; of two, as
           the one before may still be on its way to the screen */
        uint8_t *const screen = sw_copy();
        rb->memcpy(screen, frame, SW_FRAME_BYTES);
        sw_strip(p, screen);
        sw.copy ^= 1;
        frame = screen;
    }
    sw_send(frame);
    sw.sent_us = SW_TIMER;
    p->drawn_tick = *rb->current_tick;
}

/* the first of the queue off it, not shown */
static void sw_drop(void)
{
    if (sw.held)
        swh264_hold(&sw.queue[sw.head], false);
    sw.head = (sw.head + 1) % sw.size;
    sw.count--;
}

/* The one before is let go of only now: it was read till this one was
 * started. */
static void sw_on_screen(const struct swh264_frame *f)
{
    if (sw.on_screen.pic)
        swh264_hold(&sw.on_screen, false);
    sw.on_screen = *f;
}

/* The picture on the screen again, with the strip as it is now: video_show()'s */
static void sw_redraw(struct video_play *p)
{
    if (!sw.held)
    {
        if (sw.last)
            sw_blit(p, sw.last);
        return;
    }
    if (!sw.on_screen.pic)
        return;
#ifdef HAVE_HW_VIDEO_DISPLAY
    rb->hw_video_display->finish();
#endif
    sw_show(p, &sw.on_screen);
}

/* What is due to the screen: by the clock, but the first after the start or a
 * seek at once. The slot shown last stays out of the queue. */
static void sw_show_due(struct video_play *p)
{
    const bool first = !p->have_frame;
    uint32_t now, t, before;

    if (sw.count == 0 || (!first && (p->paused || sw.waits)))
        return;
    now = video_clock_ms(p) + 2;
    if (!first && sw.pts[sw.head] > now)
        return;
    /* the one before is still on its way: sending would wait for it, where
       the next can be decoded meanwhile */
    if (SW_TIMER - sw.sent_us < SW_SCREEN_US)
        return;
    /* one a little late is shown still: the ones after it can come sooner
       after another than they are due, and make up for it */
    while (!first && sw.count > 2 && sw.pts[(sw.head + 2) % sw.size] <= now)
    {
        sw_drop();
        sw.stats.dropped++;
    }
    t = SW_TIMER;
    before = p->displayed_ms;
    p->displayed_ms = sw.pts[sw.head];
    if (sw.held)
    {
        if (!sw_show(p, &sw.queue[sw.head]))
        {
            p->displayed_ms = before;
            return;
        }
        sw_on_screen(&sw.queue[sw.head]);
    }
    else
    {
        sw.last = sw.frames + sw.head * SW_FRAME_BYTES;
        sw_blit(p, sw.last);
    }
    if (!first)
    {
        const uint32_t gap = p->displayed_ms - before;
        sw.stats.gap_ms = MAX(sw.stats.gap_ms, gap);
        sw.stats.gaps += gap > 70;
    }
    p->last_sample = p->good_sample = sw.samples[sw.head];
    p->have_frame = p->have_picture = true;
    sw.head = (sw.head + 1) % sw.size;
    sw.count--;
    sw.stats.shown++;
    t = SW_TIMER - t;
    sw.stats.blit_us += t;
    sw.stats.blit_max_us = MAX(sw.stats.blit_max_us, t);
    sw.stats.slow_blits += t > 3000;
}

static void sw_row(void *arg)
{
    const uint32_t t = SW_TIMER;

    sw_show_due(arg);
    rb->yield();
    rb->hang_ui_alive();
    sw.aside_us += SW_TIMER - t;
}

/* ---- decoding ---- */

/* the sample in the window of the file; NULL if it can't be read */
static const uint8_t *sw_read(struct video_play *p, uint32_t sample,
                              uint32_t *size)
{
    uint32_t offset;

    if (mp4v_get_sample_cached(&p->demux, &p->cursor, sample, &offset,
                               size) < 0 ||
        *size == 0 || *size > VIDEO_READ_BUFFER / 2)
        return NULL;
    if (offset < sw.window_at ||
        offset + *size > sw.window_at + sw.window_len)
    {
        const uint32_t t = SW_TIMER;
        sw.window_at = offset & ~511u;
        sw.window_len = 0;
        if (rb->lseek(p->fd, sw.window_at, SEEK_SET) < 0)
            return NULL;
        /* in parts: each lets the audio have its turn */
        while (sw.window_len < VIDEO_READ_BUFFER)
        {
            const ssize_t got = rb->read(p->fd,
                                         p->cache.buffer + sw.window_len,
                                         64 * 1024);
            if (got <= 0)
                break;
            sw.window_len += got;
            sw_show_due(p);
            rb->yield();
        }
        sw.stats.read_us += SW_TIMER - t;
        if (offset + *size > sw.window_at + sw.window_len)
        {
            sw.window_len = 0;
            return NULL;
        }
    }
    return p->cache.buffer + (offset - sw.window_at);
}

/* The time of the sample shown in that place. They are asked for in turn, and
 * a file may have as many runs as pictures. */
static uint32_t sw_pts_ms(const struct video_play *p, uint32_t sample)
{
    if (sample < sw.timed)
    {
        video_timing_for_sample(&p->demux, sample, &sw.timing);
        sw.timed = sample;
    }
    for (; sw.timed < sample; sw.timed++)
        video_timing_advance(&p->demux, &sw.timing);
    return video_pts_ms(&p->demux, &sw.timing);
}

/* decode sample, of the group whose keyframe is sw.first, for the queue */
static int sw_decode(struct video_play *p, uint32_t sample, int flags)
{
    uint32_t size, t;
    const uint8_t *data = sw_read(p, sample, &size);
    int result;

    if (!data)
    {
        sw.stats.damaged++;
        return -1;
    }
    sw.aside_us = 0;
    t = SW_TIMER;
    result = swh264_decode(sw.decoder, data, size, sw.first, flags);
    t = SW_TIMER - t - sw.aside_us;
    sw.stats.decode_us += t;
    sw.stats.other_us += sw.aside_us;
    if (t > sw.stats.decode_max_us)
        sw.stats.decode_max_us = t;
    if (result > 0)
        sw.stats.decoded++;
    else if (result == 0)
        sw.stats.skipped++;
    else
        sw.stats.damaged++;
    if (flags & SWH264_FAST_NONREF)
        sw.stats.fast++;
    return result;
}

/* Whether to do without the next picture, if no other needs it. The emptier
 * the queue the more are left out, evenly between the others: as many as it
 * takes to keep up and no more, where the queue then stays as it is. It may
 * be short at the start, before it has filled once. */
static bool sw_leave_out(const struct video_play *p)
{
    int most = sw.filling ? sw.size / 5 : sw.size / 2;
    int least = sw.filling ? 2 : sw.size / 8;

    if (!sw.filling)
        sw.stats.least = MIN(sw.stats.least, sw.count);
    if (sw.count >= sw.size * 3 / 4)
        sw.filling = false;
    if (p->paused || sw.waits || sw.count >= most)
        sw.owed = 0;
    else
        sw.owed += (most - sw.count) * 256 / MAX(most - least, 1);
    if (sw.owed > 512)
        sw.owed = 512;
    return sw.owed >= 256;
}

static void sw_collect(struct video_play *p, bool flush)
{
    struct swh264_frame f;

    /* one slot is on the screen, for the overlay */
    while (sw.count < sw.size - 1 && swh264_get_frame(sw.decoder, flush, &f))
    {
        uint32_t t, sample;
        int slot;
        sw_show_due(p);
        slot = (sw.head + sw.count) % sw.size;
        t = SW_TIMER;
        if (sw.held)
        {
            swh264_hold(&f, true);
            sw.queue[slot] = f;
        }
        else
            sw_rgb_frame((uint16_t *)(void *)(sw.frames +
                                              slot * SW_FRAME_BYTES), &f);
        sample = f.tag + MAX(f.order, 0);
        sample = MIN(sample, p->demux.num_samples - 1);
        sw.samples[slot] = sample;
        sw.pts[slot] = sw_pts_ms(p, sample);
        sw.count++;
        sw.stats.scale_us += SW_TIMER - t;
    }
    sw.all = flush && sw.count < sw.size - 1;
}

/* ---- the figures ---- */

static void sw_log(const struct video_play *p, const char *title)
{
    const struct sw_stats *s = &sw.stats;
    uint32_t n = MAX(s->decoded, 1), m = MAX(s->shown, 1);
    uint32_t wall = (s->end_us - s->start_us) / 1000;
    int fd = rb->open(SW_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0666);

    if (fd < 0)
        return;
    rb->fdprintf(fd, "%s: %dx%d, %lu ms, queue %d\n", title,
                 (int)p->demux.width, (int)p->demux.height,
                 (unsigned long)wall, sw.size);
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
                 (int)sw.held);
    rb->close(fd);
}

static void sw_log_played(const struct video_play *p)
{
    if (sw.logged || sw.stats.start_us == 0)
        return;
    sw.logged = true;
    sw.stats.end_us = SW_TIMER;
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

static void sw_bench(struct video_play *p)
{
    uint8_t *b = sw.frames;
    uint32_t n = 1000000, loop, line, column, bytes, words, multiple, copy;
    uint32_t busy_line, busy_words, cache, free_blit, late_blit;
    int fd;

    if (sw.room < 2 * SW_BENCH_BYTES + 2 * SW_FRAME_BYTES)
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
    sw_blit(p, b);
    busy_line = sw_bench_read(b, 32, SW_BENCH_BYTES / 2);
    sw_blit(p, b);
    busy_words = sw_bench_write(b, 1);
    /* a picture's way to the screen: the second waits for the first */
    rb->sleep(HZ / 10);
    free_blit = USEC_TIMER;
    sw_blit(p, b);
    free_blit = USEC_TIMER - free_blit;
    late_blit = USEC_TIMER;
    sw_blit(p, b);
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
static bool sw_is_speed_test(const struct video_play *p)
{
    return rb->strcasestr(p->path, "speedtest") != NULL;
}

static void sw_speed_test(struct video_play *p)
{
    static const char * const names[3] =
        { "timed", "checked", "with the screen" };
    static struct swh264_times times;
    uint32_t fps10[3];
    int pass, crcs, shots;

    rb->splash(0, "Measuring the memory...");
    sw_bench(p);                /* writes over the queue's memory */
    if (sw.held)
        swh264_add_extra(sw.decoder, sw.frames, sw.size);
    crcs = rb->open(ROCKBOX_DIR "/h264-check.txt",
                    O_WRONLY | O_CREAT | O_TRUNC, 0666);
    shots = rb->open(ROCKBOX_DIR "/h264-shots.rgb",
                     O_WRONLY | O_CREAT | O_TRUNC, 0666);

    for (pass = 0; pass < 3; pass++)
    {
        const uint32_t end = MIN(p->demux.num_samples, 300);
        uint32_t sample;

        rb->splashf(0, "Speed test %d of 3...", pass + 1);
        rb->memset(&sw.stats, 0, sizeof(sw.stats));
        swh264_reset(sw.decoder);
        sw.head = sw.count = 0;
        sw_read(p, 0, &sample);
        sw.stats.read_us = 0;
#ifdef CPU_ARM
        if (pass == 0)
        {
            rb->memset(&times, 0, sizeof(times));
            times.timer = &TECNT;
            times.last = USEC_TIMER;
            swh264_set_times(sw.decoder, &times);
        }
#endif
        sw.stats.start_us = SW_TIMER;
        for (sample = 0; sample < end; sample++)
        {
            struct swh264_frame f;
            rb->hang_ui_alive();    /* else it's taken for hung in 20 s */
            if (mp4v_is_keyframe(&p->demux, sample))
                sw.first = sample;
            sw_decode(p, sample, pass < 2 ? 0 : SWH264_FAST_NONREF);
            while (swh264_get_frame(sw.decoder, false, &f))
            {
                uint32_t t = SW_TIMER;
                uint8_t *frame;
                if (pass == 1 && crcs >= 0)
                    sw_check(crcs, &f);
                if (pass < 2)
                    continue;
                if (sw.held)
                {
#ifdef HAVE_HW_VIDEO_DISPLAY
                    rb->hw_video_display->finish();
#endif
                    swh264_hold(&f, true);
                    sw_show(p, &f);
                    sw_on_screen(&f);
                    sw.stats.shown++;
                    sw.stats.blit_us += SW_TIMER - t;
                    continue;
                }
                frame = sw.frames + (sw.stats.shown & 1) * SW_FRAME_BYTES;
                sw_rgb_frame((uint16_t *)(void *)frame, &f);
                sw.stats.scale_us += SW_TIMER - t;
                t = SW_TIMER;
                sw_blit(p, frame);
                sw.stats.shown++;
                sw.stats.blit_us += SW_TIMER - t;
                if (sw.stats.shown % 70 == 0 && shots >= 0)
                    rb->write(shots, frame, SW_FRAME_BYTES);
            }
        }
        sw.stats.end_us = SW_TIMER;
        swh264_set_times(sw.decoder, NULL);
        fps10[pass] = (uint32_t)((uint64_t)end * 10000000u /
            MAX(sw.stats.end_us - sw.stats.start_us - sw.stats.read_us, 1));
        sw_log(p, names[pass]);
        if (pass == 0)
            sw_log_times(&times, MAX(end, 1));
    }
    rb->close(crcs);
    rb->close(shots);
    sw.logged = true;
    rb->button_clear_queue();
    rb->splashf(rb->usb_inserted() ? HZ * 2 : HZ * 20,
                "Full %lu.%lu fps\nFast %lu.%lu fps\n"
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

/* ---- the player's ---- */

/* Whether the file is for this decoder; the memory it needs in decoder_size. */
static bool sw_takes(struct video_play *p)
{
    const struct mp4v_demux_res *demux = &p->demux;

    return demux->avc_profile == 77 &&
           swh264_probe(demux->codecdata, demux->codecdata_len, sw_chip(p),
                        &p->decoder_size);
}

/* Its part of the memory, all that the others left: the chip's, two copies
 * and the queue */
static bool sw_take_memory(struct video_play *p, struct video_pool *pool)
{
    const struct mp4v_demux_res *demux = &p->demux;
    size_t room;

    rb->memset(&sw, 0, sizeof(sw));
    p->chip_size = p->vdec->buf_size((demux->width + 15) & ~15,
                                     (demux->height + 15) & ~15);
    p->chip_buffer = video_pool_take(pool, p->chip_size, 4096);
    if (p->chip_buffer == NULL)
        return false;
    room = pool->end - pool->cursor;
    room = room > SW_KEEP_FREE ? room - SW_KEEP_FREE : 0;
    sw.room = room & ~(size_t)31;
    sw.copies = video_pool_take(pool, sw.room, 32);
    return sw.copies != NULL && room >= (SW_QUEUE_MIN + 2) * SW_FRAME_BYTES;
}

static bool sw_chip_open(struct video_play *p)
{
    const struct mp4v_demux_res *demux = &p->demux;

    p->decoder = p->vdec->open(p->chip_buffer, p->chip_size,
                               (demux->width + 15) & ~15,
                               (demux->height + 15) & ~15);
    return p->decoder != NULL;
}

/* Once the file's tables are read and it is open */
static bool sw_open(struct video_play *p)
{
    const struct mp4v_demux_res *demux = &p->demux;
    size_t room = sw.room - 2 * SW_FRAME_BYTES;

    sw_rgb_init();
    sw.decoder = swh264_open(p->decoder_buffer, p->decoder_size,
                             demux->codecdata, demux->codecdata_len,
                             sw_chip(p));
    if (sw.decoder == NULL)
        return false;
    /* two for the CPU to draw in, then the queue's */
    sw.frames = sw.copies + 2 * SW_FRAME_BYTES;
    sw.size = MIN(room / swh264_extra_size(sw.decoder), SW_QUEUE_MAX);
    sw.held = sw.size >= SW_HELD_MIN;
    if (!sw.held)
        sw.size = MIN(room / SW_FRAME_BYTES, SW_QUEUE_MAX);
    if (sw_is_speed_test(p))
        return sw_chip_open(p);
    if (sw.held)
        swh264_add_extra(sw.decoder, sw.frames, sw.size);
    swh264_set_row_callback(sw.decoder, sw_row, p);
    sw.wanted = SW_WAIT_START;
    sw.test_ticks = sw_test_seconds() * HZ;
    sw.test_start = *rb->current_tick;
    return true;
}

/* The chip is about to be closed: nothing is left on its way in it. */
static void sw_rest(void)
{
    if (sw.decoder)
        swh264_reset(sw.decoder);
}

/* video_restart()'s, the chip closed: the pictures anew from sample, a key
 * one. The clock stands until some are queued. */
static bool sw_restart(struct video_play *p, uint32_t sample)
{
    sw_rest();
    while (sw.count > 0)
        sw_drop();
    sw.head = 0;
    sw.first = sample;
    sw.all = false;
    sw.owed = 0;
    sw.waits = sw.filling = true;
    if (sw.stats.start_us == 0)
    {
        sw.stats.start_us = MAX(SW_TIMER, 1);
        sw.stats.least = sw.size;
    }
    else
        sw.wanted = SW_WAIT_SEEK;
    return sw_chip_open(p);
}

/* The clock stands while there is a wait for pictures and sound. */
static void sw_follow_clock(struct video_play *p)
{
    if (p->paused)
        return;
    if (sw.waits)
    {
        if (!p->audio_master)
        {
            video_clock_set(p, p->displayed_ms);
            p->pause_started = *rb->current_tick;
        }
        if (p->have_frame &&
            (sw.all || sw.count >= MIN(sw.size - 1, sw.wanted)) &&
            (!p->audio_master || video_audio_ready()))
        {
            sw.waits = false;
            if (p->have_audio)
                video_pcm_release();
        }
    }
    video_sound_over(p, video_clock_ms(p));
}

/* The test's skips; false once it is over */
static bool sw_test(struct video_play *p, bool *skipped)
{
    const long t = *rb->current_tick - sw.test_start;

    *skipped = false;
    if (sw.test_ticks <= 0)
        return true;
    if (t > sw.test_ticks)
        return false;
    if (t > sw.test_ticks * (sw.test_step + 1) / 4)
    {
        const bool back = ++sw.test_step == 3;
        const uint32_t at = p->displayed_ms;
        *skipped = true;
        return video_seek(p, back ? at - MIN(at, 10000) :
                             MIN(at + 10000, p->duration_ms));
    }
    return true;
}

/* One look at the keys, one picture on the way to the screen at most, and one
 * decoded; or a wait. */
static enum video_next sw_step(struct video_play *p)
{
    const uint32_t samples = p->demux.num_samples;
    const bool full = sw.all || sw.count >= sw.size - 1;
    const bool still = p->decoder == NULL ||
                       (p->paused && p->have_frame && full);
    const struct video_view view = video_view(p);
    struct video_request request;
    enum video_next next;
    bool moved;

    video_ui_read(&view, still ? HZ / 10 : TIMEOUT_NOBLOCK, video_close,
                  &request);
    next = video_act(p, &request, &moved);
    if (next != VIDEO_GO_ON || moved)
        return next;
    video_housekeep(p, request.key);
    if (p->decoder == NULL)
        return VIDEO_GO_ON;     /* since a sleep, till it plays on */
    if (!sw_test(p, &moved))
        return VIDEO_LEFT;
    if (moved)
        return VIDEO_GO_ON;
    sw_follow_clock(p);
    sw_show_due(p);
    if (sw.count < sw.size - 1 && p->sample < samples)
    {
        int flags = 0, result;
        uint32_t offset, size;

        /* a file cut short ends where it is cut */
        if (mp4v_get_sample_cached(&p->demux, &p->cursor, p->sample,
                                   &offset, &size) < 0)
        {
            p->sample = samples;
            return VIDEO_GO_ON;
        }
        /* behind: first those that cost less, then fewer */
        if (!sw.waits &&
            sw.count < (sw.filling ? sw.size / 2 : sw.size * 3 / 4))
            flags |= SWH264_FAST_NONREF;
        if (sw_leave_out(p))
            flags |= SWH264_SKIP_NONREF;
        if (mp4v_is_keyframe(&p->demux, p->sample))
            sw.first = p->sample;
        result = sw_decode(p, p->sample++, flags);
        if (result == 0)
            sw.owed -= 256;
        if (result >= 0)
            p->failures = 0;
        else if (++p->failures > SW_FAILURES)
            return VIDEO_FAILED;
        sw_collect(p, p->sample == samples);
    }
    else if (!sw.all && p->sample >= samples && sw.count < sw.size - 1)
        sw_collect(p, true);
    else if (sw.all && sw.count == 0)
    {
        if (!p->have_frame)
            return p->have_picture ? VIDEO_ENDED : VIDEO_FAILED;
        /* the last one stays for its time */
        if (!p->paused && !sw.waits && video_clock_ms(p) >= p->duration_ms)
            return VIDEO_ENDED;
        rb->sleep(1);
    }
    else
        rb->sleep(1);
    rb->yield();
    return VIDEO_GO_ON;
}
