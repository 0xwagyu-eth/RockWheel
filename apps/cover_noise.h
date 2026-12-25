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
#ifndef _COVER_NOISE_H_
#define _COVER_NOISE_H_

#include <stdint.h>
#include <stdbool.h>

/* Whether an RGB565 cover is a picture or bytes that aren't one, as a frame
   whose clusters held another file's data when it was read. Three tests,
   each of a kind of such bytes: colour (cover_noise_score()) for compressed
   data, as of music files, and text; records (cover_noise_records()) for
   iTunesDB's and ArtworkDB's; stride (cover_noise_stride()) for another
   artwork file's pixels, a picture at another width. None tells apart the
   database's own files (.tcd), Spotlight's store (mostly zeros, 0 to 30 by
   colour) or a picture of the frame's own width: such frames are shown. */

#define COVER_NOISE_BAND   4
#define COVER_NOISE_XSTEP  4

/* Thresholds by what the picture is, from Finder's frames on an iPod Video
   and photo and a computer's covers against frames of other files' bytes
   (tests/noise): real covers scored up to 18 at 200 or 240 px, 25 at 100 px
   and 20 as slides; noise 47 and up for text, 58 for MP3, AAC or random
   bytes, 50 with 4 KB of those overwritten (a part of zeros as little as 4),
   37 and 27 as slides of 200 and 100 px frames. A frame of zeros scores 0:
   itunesdb.c tells those apart. */
#define COVER_NOISE_FRAME  30   /* a frame of more than 100x100 */
#define COVER_NOISE_SMALL  36   /* a frame of 100x100 or less */
#define COVER_NOISE_SLIDE  26   /* a slide of Cover Flow's */

/* The colour test's score, width by height pixels, the pixel at (x, y) at
   pixels[x * xstride + y * ystride], so that a slide, stored column after
   column, is read the right way up. Stops at the first band of stop or more
   (0: never), and returns that band's. */
int cover_noise_score(const uint16_t *pixels, int width, int height,
                      int xstride, int ystride, int stop);

/* Counts the record tags of the iPod's own database files, iTunesDB's and
   ArtworkDB's, in a picture, at most stop of them (0: all): "mh" and two
   lower case letters, as mhit or mhod, at an even byte, its header's length
   after it (12 to 1024 bytes, a multiple of 4). Such bytes have one every
   few dozen bytes, and score 10 to 30 by colour. */
int cover_noise_records(const uint16_t *pixels, int width, int height,
                        int pitch, int stop);
/* That many tags or more is records, not a picture: one could be chance.
   Frames of iTunesDB's records each had 2 or more; no real frame had any. */
#define COVER_NOISE_RECORDS 2

/* Noise by the threshold for a frame of that size, or records. */
bool cover_noise_frame(const uint16_t *pixels, int width, int height,
                       int pitch);

/* The stride test: count pixels stored one after another, width a row.
   Another artwork file's pixels are rows of another format's width: the
   pixel above is far, the one a lag of that width before close. Returns
   the mean |dl| of luma to the pixel a row before against the least at the
   lags (each above 0), in hundredths, that first mean in *own, from every
   COVER_NOISE_STRIDE_STEP'th pixel; 0 for no lag or too few pixels. */
int cover_noise_stride(const uint16_t *pixels, int count, int width,
                       const int *lags, int nlags, int *own);
#define COVER_NOISE_STRIDE_STEP 8
#define COVER_NOISE_LAGS_MAX    8
/* Another file's pixels at that ratio and a mean of that much or more: real
   frames with a mean of 5 or more reached 0.94 (1.34 at 100 px), fainter
   ones up to 1.51; other frames' pixels read 1.48 over a 200 px frame, 1.92
   in 140 px frames but for a run's first and last, and 2.52 in 56 px ones
   (tests/noise). */
#define COVER_NOISE_STRIDE       120 /* frames of more than 100x100 */
#define COVER_NOISE_STRIDE_SMALL 200 /* of 100x100 or less */
#define COVER_NOISE_STRIDE_OWN   5

/* Noise by stride (as cover_noise_stride()), for a frame of that size. */
bool cover_noise_stride_frame(const uint16_t *pixels, int width, int height,
                              const int *lags, int nlags);

#endif /* _COVER_NOISE_H_ */
