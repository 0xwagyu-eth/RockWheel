/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2025-2026 David Cormier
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
#ifndef HW_H264_H
#define HW_H264_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

struct vpu_h264;

#define HW_H264_MAX_REFS    16
#define HW_H264_BUSY        1

/* One CAVLC slice of a whole picture, I or P. The planes are 32-byte aligned
 * and the caller's to keep coherent: references written back, no dirty line
 * over the output, none of it cached when it is read. */
struct hw_h264_picture
{
    const uint8_t *data;        /* the NAL unit from the byte the slice data
                                   begin in, emulation prevention and all */
    int size, bit_offset;
    int type;                   /* 0 P, 2 I */
    int qp, chroma_qp_offset;
    int deblock_idc, alpha_div2, beta_div2;
    int width_mbs, height_mbs, stride;
    int num_refs;               /* ref_idx is below it */
    uint8_t *out[3];
    const uint8_t *ref[HW_H264_MAX_REFS][3];
};

/* The container, audio, synchronization, and UI layers live in the plugin.
 * Only the target hardware decoder is exported by core. */
struct hw_h264_api
{
    size_t (*buf_size)(int max_w, int max_h);
    struct vpu_h264 *(*open)(void *buf, size_t buf_size,
                             int max_w, int max_h);
    int (*configure)(struct vpu_h264 *decoder,
                     const uint8_t *avcc, int avcc_len);
    int (*decode_sample)(struct vpu_h264 *decoder, const uint8_t *sample,
                         int sample_len, int nalu_len_size);
    void (*get_frame)(const struct vpu_h264 *decoder,
                      const uint8_t **y, const uint8_t **cb,
                      const uint8_t **cr, int *w, int *h, int *stride);
    void (*close)(struct vpu_h264 *decoder);
    /* A picture at a time with everything given, for a player that parses
     * the stream and keeps the pictures itself: starts, and the CPU may work
     * on. No other call of the decoder's till wait() has ended it. 0, or -1
     * for values the decoder can't take. */
    int (*submit)(struct vpu_h264 *decoder,
                  const struct hw_h264_picture *picture);
    /* 0: done; HW_H264_BUSY: not in those ticks, wait again; less than 0:
     * an error, or given up (stop). */
    int (*wait)(struct vpu_h264 *decoder, int ticks, bool stop);
};

extern const struct hw_h264_api target_hw_h264_api;

#endif /* HW_H264_H */
