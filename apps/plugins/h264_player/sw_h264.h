/***************************************************************************
 * Software H.264 decoder: Main profile, progressive, CABAC, one slice a
 * picture. It takes what the hardware decoder of the S5L8702 (Baseline)
 * can't.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/
#ifndef SW_H264_H
#define SW_H264_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

struct swh264;
struct pic;

struct swh264_frame
{
    const uint8_t *y, *cb, *cr;
    int width, height;          /* cropped */
    int stride;                 /* of y; that of cb and cr is half */
    uint32_t tag;               /* as given to swh264_decode() */
    int order;                  /* place in display order after the last IDR */
    struct pic *pic;            /* for swh264_hold() */
};

/* what swh264_decode() may leave out when late */
#define SWH264_SKIP_NONREF      1   /* don't decode B pictures none refer to */
/* Those for less, as no error spreads: not deblocked, or with the chip, what
 * moves is of the nearer of its two references, where the average is work. */
#define SWH264_FAST_NONREF      2

/* A picture for the video chip: one CAVLC slice, P or I, of all of it, with
 * emulation prevention, from the slice data on. */
struct swh264_picture
{
    const uint8_t *data;
    int size;
    bool intra;
    int qp, chroma_qp_offset;
    int deblock_idc, alpha_div2, beta_div2;
    int width_mbs, height_mbs, stride;
    int num_refs;
    const uint8_t *ref[16][3];
    uint8_t *out[3];
};
/* start() has the chip begin on one, while the CPU goes on, and finish()
 * waits for its end; both 0 if all went well. start() has the caches written
 * back and emptied: the CPU has made parts of a reference, and reads what the
 * chip wrote after finish(). */
struct swh264_chip
{
    int (*start)(void *arg, const struct swh264_picture *picture);
    int (*finish)(void *arg);
    void *arg;
};

/* True for an avcC this decodes. Gives the size of memory swh264_open()
 * needs. chip: NULL to do everything on the CPU; else kept, not copied. */
bool swh264_probe(const uint8_t *avcc, int len, const struct swh264_chip *chip,
                  size_t *size);
struct swh264 *swh264_open(void *buf, size_t size, const uint8_t *avcc,
                           int len, const struct swh264_chip *chip);
/* Called after each row of macroblocks, some ms apart: decoding a picture may
 * take longer than one is shown. */
void swh264_set_row_callback(struct swh264 *d, void (*fn)(void *), void *arg);
/* forget all pictures, as before a keyframe that is seeked to */
void swh264_reset(struct swh264 *d);
/* Decode a picture of length-prefixed NAL units. 1: decoded, 0: skipped,
 * -1: damaged (goes on with the next). */
int swh264_decode(struct swh264 *d, const uint8_t *sample, int len,
                  uint32_t tag, int flags);
/* The next picture in display order, if known: valid until the next call.
 * flush: no more come. */
bool swh264_get_frame(struct swh264 *d, bool flush,
                      struct swh264_frame *frame);

/* To keep pictures as they are, not copies: one that is held stays valid till
 * it's let go, also over swh264_reset(). The decoder needs its own for the
 * others, so no more may be held at a time than were added: count, each of
 * swh264_extra_size() bytes, in buf, aligned to 32. */
#define SWH264_MAX_EXTRA        96
size_t swh264_extra_size(const struct swh264 *d);
void swh264_add_extra(struct swh264 *d, void *buf, int count);
void swh264_hold(const struct swh264_frame *f, bool held);

/* The time by stage, for the speed test: us of a timer that counts them. */
enum { SWH264_REST, SWH264_PREDICT, SWH264_DEBLOCK, SWH264_EDGES,
       SWH264_WAIT, SWH264_STAGES };
struct swh264_times
{
    const volatile uint32_t *timer;
    uint32_t last, us[SWH264_STAGES];
    int stage;
};
/* NULL: not taken */
void swh264_set_times(struct swh264 *d, struct swh264_times *t);

#endif /* SW_H264_H */
