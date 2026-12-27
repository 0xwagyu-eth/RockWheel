/***************************************************************************
 * A test of the video decoder chip: pictures made on a computer, each with
 * what the chip is to be given and the checksums of the right result.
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
#include "chip_test.h"

#if defined(IPOD_6G) && !defined(SIMULATOR)

#define LOG_FILE    ROCKBOX_DIR "/chip-test.txt"
#define FRAMES      18              /* the last for a copy of a reference */
#define MAX_W       544
#define MAX_H       368
#define PAD         32
#define FRAME_SIZE  ((MAX_W + 2 * PAD) * (MAX_H + 2 * PAD) * 3 / 2)

struct record
{
    int32_t size, bit, type, qp, chroma_qp, idc, alpha, beta;
    int32_t width, height, stride, refs, out, padded;
    int32_t slot[16];
    uint32_t unused;
    uint32_t sum[3];
};

static uint8_t *frames[FRAMES];
static struct record rec;
static char title[64];
static int shown;

static void planes_of(int i, uint8_t *p[3])
{
    int s = rec.stride, rows = rec.height * 16, pad = rec.padded ? PAD : 0;
    int all = rows + 2 * pad;
    p[0] = frames[i] + pad * s + pad;
    p[1] = frames[i] + s * all + pad / 2 * (s / 2) + pad / 2;
    p[2] = frames[i] + s * all + s / 2 * (all / 2) +
           pad / 2 * (s / 2) + pad / 2;
}

static uint32_t sum_of(const uint8_t *p, int w, int h, int stride)
{
    uint32_t c = 0xffffffff;
    while (h-- > 0)
    {
        c = rb->crc_32(p, w, c);
        p += stride;
    }
    return c;
}

static void save_wrong(int test, int picture, uint8_t *p[3])
{
    char name[MAX_PATH];
    int fd, i, y;
    rb->snprintf(name, sizeof(name), ROCKBOX_DIR "/chip-test-%d-%d.yuv",
                 test, picture);
    fd = rb->creat(name, 0666);
    if (fd < 0)
        return;
    for (i = 0; i < 3; i++)
        for (y = 0; y < rec.height * (i ? 8 : 16); y++)
            rb->write(fd, p[i] + y * (rec.stride >> (i > 0)),
                      rec.width * (i ? 8 : 16));
    rb->close(fd);
}

static void show(const char *line)
{
    if (shown == 12)
    {
        rb->lcd_clear_display();
        shown = 0;
    }
    rb->lcd_putsxy(4, 24 + 16 * shown++, line);
    rb->lcd_update();
}

int chip_test_run(const char *path, void *memory, size_t size)
{
    const struct hw_video_decoder_api *hw = rb->get_hw_decoder(VIDEO_H264);
    struct hw_video_decoder *chip = NULL;
    uint8_t *data, *at = memory;
    size_t need = hw->buf_size(MAX_W, MAX_H);
    int fd, log, i, k, test = 0, picture = 0, right = 0, first = -1;
    uint32_t us = 0, worst = 0, start_us = 0;
    char tag[8], line[120];
    int result = 0;

    /* pictures from the start of lines, both in memory and in the cache */
    at = (uint8_t *)(((uintptr_t)at + 4095) & ~4095);
    if (size < 4096 + (FRAME_SIZE + 4096) * FRAMES + 262144 + 64 + need)
    {
        rb->splash(HZ * 3, "Not enough memory");
        return -1;
    }
    for (i = 0; i < FRAMES; i++, at += (FRAME_SIZE + 4095) & ~4095)
        frames[i] = at;
    data = at;
    at += 262144 + 64;

    fd = rb->open(path, O_RDONLY);
    if (fd < 0 || rb->read(fd, tag, 8) != 8 || rb->memcmp(tag, "CHIPTST2", 8))
    {
        rb->splash(HZ * 3, "Not a chip test");
        if (fd >= 0)
            rb->close(fd);
        return -1;
    }
    log = rb->open(LOG_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    rb->lcd_clear_display();
    shown = 0;
    rb->lcd_putsxy(4, 4, "Testing the video chip...");
    rb->lcd_update();
    rb->cpu_boost(true);
    chip = hw->open(at, need, MAX_W, MAX_H);

    while (chip && rb->read(fd, tag, 4) == 4)
    {
        struct hw_h264_picture p;
        uint8_t *planes[3];
        long t;
        int status, bad = 0;

        if (rb->memcmp(tag, "PICT", 4))
        {
            /* the end of a test */
            if (picture)
            {
                rb->snprintf(line, sizeof(line), "%s: %d of %d right",
                             title, right, picture);
                show(line);
                rb->fdprintf(log, "%s, first wrong %d; chip %lu us a picture, "
                             "worst %lu; starting it %lu us\n", line, first,
                             (unsigned long)(us / picture),
                             (unsigned long)worst,
                             (unsigned long)(start_us / picture));
                /* kept, should the next one hang */
                rb->close(log);
                log = rb->open(LOG_FILE, O_WRONLY | O_APPEND);
            }
            if (rb->memcmp(tag, "TEST", 4) || rb->read(fd, title, 60) != 60)
                break;
            test++;
            picture = right = 0;
            us = worst = start_us = 0;
            first = -1;
            continue;
        }
        if (rb->read(fd, &rec, sizeof(rec)) != sizeof(rec) || rec.size <= 0 ||
            rec.size > 262144 || rec.refs < 0 || rec.refs > 16 ||
            rec.out < 0 || rec.out >= FRAMES - 1 || rec.width < 1 ||
            rec.stride > MAX_W || rec.width * 16 > rec.stride ||
            rec.height < 1 || rec.height * 16 > MAX_H ||
            rb->read(fd, data, (rec.size + 3) & ~3) != ((rec.size + 3) & ~3))
        {
            show("The test's file is damaged");
            result = -1;
            break;
        }

        rb->memset(&p, 0, sizeof(p));
        p.data = data;
        p.size = rec.size;
        p.bit_offset = rec.bit;
        p.type = rec.type;
        p.qp = rec.qp;
        p.chroma_qp_offset = rec.chroma_qp;
        p.deblock_idc = rec.idc;
        p.alpha_div2 = rec.alpha;
        p.beta_div2 = rec.beta;
        p.width_mbs = rec.width;
        p.height_mbs = rec.height;
        p.stride = rec.stride;
        p.num_refs = rec.refs;
        for (i = 0; i < rec.refs; i++)
        {
            int slot = rec.slot[i];
            if (slot >= 100)
            {
                rb->memcpy(frames[FRAMES - 1], frames[(slot - 100) %
                           (FRAMES - 1)], FRAME_SIZE);
                slot = FRAMES - 1;
            }
            planes_of(slot % FRAMES, planes);
            for (k = 0; k < 3; k++)
                p.ref[i][k] = planes[k];
        }
        /* what a picture that isn't written at all looks like */
        rb->memset(frames[rec.out], 0x55, FRAME_SIZE);
        planes_of(rec.out, planes);
        for (k = 0; k < 3; k++)
            p.out[k] = planes[k];
        rb->commit_discard_dcache();

        t = USEC_TIMER;
        status = hw->submit(chip, &p);
        start_us += USEC_TIMER - t;
        if (status == 0)
            status = hw->wait(chip, HZ / 2, true);
        t = USEC_TIMER - t;
        rb->commit_discard_dcache();
        us += t;
        if ((uint32_t)t > worst)
            worst = t;

        for (k = 0; k < 3; k++)
            if (sum_of(planes[k], rec.width * (k ? 8 : 16),
                       rec.height * (k ? 8 : 16),
                       rec.stride >> (k > 0)) != rec.sum[k])
                bad |= 1 << k;
        if (status == 0 && !bad)
            right++;
        else if (first < 0)
        {
            first = picture;
            rb->fdprintf(log, "test %d picture %d: status %d, wrong planes "
                         "%d, type %d, %d references\n", test, picture,
                         status, bad, (int)rec.type, (int)rec.refs);
            save_wrong(test, picture, planes);
        }
        picture++;
        rb->reset_poweroff_timer();
        rb->hang_ui_alive();
        rb->yield();
        if (rb->button_get(false) == BUTTON_MENU)
        {
            show("Stopped");
            break;
        }
    }
    if (!chip)
        show("The chip can't be opened");
    else
        hw->close(chip);
    rb->cpu_boost(false);
    rb->close(fd);
    if (log >= 0)
        rb->close(log);
    if (rb->usb_inserted())
    {
        /* run by the computer, which waits for the disk */
        show("Done.");
        rb->sleep(HZ * 2);
        return result;
    }
    show("Done. Press a button.");
    rb->button_clear_queue();
    /* a cable put in is handled too */
    while (true)
    {
        int button = rb->button_get(true);
        if (rb->default_event_handler(button) == SYS_USB_CONNECTED)
            return 1;
        if (button != BUTTON_NONE && !(button & (BUTTON_REL | SYS_EVENT)))
            break;
    }
    return result;
}

#endif
