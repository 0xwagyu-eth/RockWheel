/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2006 Thom Johansen
 * Copyright (C) 2010 Bertrik Sikken
 * Copyright (C) 2012 Michael Sevakis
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
#include "rbcodecconfig.h"
#include "fixedpoint.h"
#include "dsp_misc.h"
#include "dsp_proc_entry.h"
#include "crossfeed.h"

/**
 * Stereo crossfeed: a little of each channel, low-passed, in the other, as
 * from speakers in front of the listener; hard-panned old stereo is then
 * less split between the ears on headphones.
 *
 * Jan Meier's passive circuit, as Rockbox's "meier" ran it, and bs2b's: with
 * D = L - R and a one-pole low-pass LP,
 *     L' = L - g*LP(D),  R' = R + g*LP(D).
 * What a channel loses the other gains, so the two paths add up to 1 at every
 * frequency: centred sound (L = R, D = 0) passes unchanged, with no comb. The
 * low-pass delays the fed sound by 1/wp at low frequencies, and the direct
 * path's shelf leads by a little more: the ears' delay for speakers at +-30
 * degrees, 1/(wp - k2) here, 0.32-0.36 ms.
 *
 * The low-pass is the bilinear transform of the analog one, without
 * prewarping (wp/fs is small): its gain falls to 0 at Nyquist, so that a
 * full-scale sine comes out no louder than it went in, panned or not.
 * Rockbox's forward-Euler form went up to 0.4 dB over at high frequencies.
 * With K = wp/(2*fs):
 *     LP(z) = K/(1+K) * (1 + z^-1) / (1 - (1-K)/(1+K) z^-1)
 * and g*K/(1+K) = k2/(2*fs + wp).
 */

/* Each level's circuit, in rad/s: wp = 1/(R*C) of the low-pass, k2 = g*wp
   the feed. Feed level is the direct over the fed sound at low frequencies,
   20*log10((wp - k2)/k2). */
static const struct
{
    int wp, k2;
} crossfeed_levels[CROSSFEED_NUM_TYPES] =
{
    [CROSSFEED_TYPE_LIGHT]  = { 4128, 1000 }, /* Meier's: 657 Hz, 9.9 dB */
    [CROSSFEED_TYPE_MEDIUM] = { 4398, 1358 }, /* 700 Hz, 7.0 dB */
    [CROSSFEED_TYPE_STRONG] = { 4398, 1642 }, /* 700 Hz, 4.5 dB, bs2b's default */
};

static struct crossfeed_state
{
    int32_t b;      /* g*K/(1+K), s0.31 */
    int32_t a;      /* (1-K)/(1+K), s0.31 */
    int32_t y;      /* g*LP(D) last out, as the samples */
    int64_t bd1;    /* b * D[n-1], s.31 more fraction bits than the samples */
} crossfeed_state IBSS_ATTR;

static int crossfeed_type = CROSSFEED_TYPE_NONE;

/* Discard the sample histories */
static void crossfeed_flush(struct dsp_proc_entry *this)
{
    struct crossfeed_state *state = (void *)this->data;
    state->y = 0;
    state->bd1 = 0;
}

static void crossfeed_update_filter(struct crossfeed_state *state,
                                    unsigned int fout)
{
    const int wp = crossfeed_levels[crossfeed_type].wp;
    const long den = 2 * (long)fout + wp;
    state->b = fp_div(crossfeed_levels[crossfeed_type].k2, den, 31);
    state->a = fp_div(2 * (long)fout - wp, den, 31);
}

/** DSP interface **/

/* Set the level of crossfeed: CROSSFEED_TYPE_NONE for none */
void dsp_set_crossfeed_type(int type)
{
    if (type < CROSSFEED_TYPE_NONE || type >= CROSSFEED_NUM_TYPES)
        type = CROSSFEED_TYPE_NONE;

    if (type == crossfeed_type)
        return; /* No change */

    crossfeed_type = type;

    /* Already enabled, this sends DSP_PROC_INIT again: the new level's
       coefficients */
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    dsp_proc_enable(dsp, DSP_PROC_CROSSFEED, type != CROSSFEED_TYPE_NONE);
}

/* Apply the crossfeed to the buffer in place */
static void crossfeed_process(struct dsp_proc_entry *this,
                              struct dsp_buffer **buf_p)
{
    struct crossfeed_state *state = (void *)this->data;
    struct dsp_buffer *buf = *buf_p;
    int32_t *left = buf->p32[0];
    int32_t *right = buf->p32[1];
    const int32_t b = state->b;
    const int32_t a = state->a;
    int32_t y = state->y;
    int64_t bd1 = state->bd1;
    int count = buf->remcount;

    for (int i = 0; i < count; i++)
    {
        /* b*(D[n] + D[n-1]) as two 64-bit products: the sum of two
           differences could overflow 32 bits on loud input */
        int64_t bd = (int64_t)b * (left[i] - right[i]);
        /* rounded: after the sound, y settles within a few LSBs of 0, far
           below what the output keeps */
        y = (int32_t)((bd + bd1 + (int64_t)a * y + (1 << 30)) >> 31);
        bd1 = bd;
        left[i] -= y;
        right[i] += y;
    }

    state->y = y;
    state->bd1 = bd1;
}

/* Crossfeed boot/format change function */
static intptr_t crossfeed_new_format(struct dsp_proc_entry *this,
                                     struct dsp_config *dsp,
                                     struct sample_format *format)
{
    DSP_PRINT_FORMAT(DSP_PROC_CROSSFEED, *format);

    bool was_active = dsp_proc_active(dsp, DSP_PROC_CROSSFEED);
    bool active = format->num_channels >= 2;
    dsp_proc_activate(dsp, DSP_PROC_CROSSFEED, active);

    if (active)
    {
        if (!was_active)
            crossfeed_flush(this); /* Going online */

        return PROC_NEW_FORMAT_OK;
    }

    /* Can't do this. Sleep until next change */
    DEBUGF("  DSP_PROC_CROSSFEED- deactivated\n");
    return PROC_NEW_FORMAT_DEACTIVATED;
}

/* DSP message hook */
static intptr_t crossfeed_configure(struct dsp_proc_entry *this,
                                    struct dsp_config *dsp,
                                    unsigned int setting,
                                    intptr_t value)
{
    intptr_t retval = 0;

    switch (setting)
    {
    case DSP_PROC_INIT:
        if (value == 0)
        {
            /* Coming online */
            this->data = (intptr_t)&crossfeed_state;
            this->process = crossfeed_process;
            crossfeed_flush(this);
        }
        /* Fallthrough */

    case DSP_SET_OUT_FREQUENCY:
        crossfeed_update_filter((void *)this->data,
                                dsp_get_output_frequency(dsp));
        break;

    case DSP_FLUSH:
        crossfeed_flush(this);
        break;

    case DSP_PROC_NEW_FORMAT:
        retval = crossfeed_new_format(this, dsp,
                                      (struct sample_format *)value);
        break;
    }

    return retval;
}

/* Database entry */
DSP_PROC_DB_ENTRY(
    CROSSFEED,
    crossfeed_configure);
