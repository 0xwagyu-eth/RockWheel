/***************************************************************************
 * Merges a long time-to-sample table as it is read.
 *
 * Some files have an entry for nearly every picture, as their times were
 * rounded: 3753, 3754, 3754, 3753... Here pictures share an entry while
 * their times stay within a tolerance of the file's own; the error isn't
 * added up, as each entry begins with what the ones before it have left.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#ifndef H264_PLAYER_STTS_MERGE_H
#define H264_PLAYER_STTS_MERGE_H

#include <stdint.h>

struct stts_merge
{
    int32_t tolerance;      /* in the file's ticks */
    int32_t error;          /* the file's time less ours, after the last */
    uint32_t count, delta;  /* the entry being made */
    uint64_t ticks;         /* the file's own, of the pictures in it */
};

/* The next count pictures, delta each: true if that ends an entry, which is
 * then in *out_count and *out_delta. To be called again until *count is 0. */
static inline bool stts_merge_next(struct stts_merge *m, uint32_t *count,
                                   uint32_t delta, uint32_t *out_count,
                                   uint32_t *out_delta)
{
    while (*count > 0)
    {
        int64_t step = (int64_t)delta - m->delta, error = m->error + step;
        uint32_t next = delta;

        if (m->count > 0 && error <= m->tolerance && error >= -m->tolerance)
        {
            m->error = (int32_t)error;
            m->ticks += delta;
            m->count++;
            --*count;
            continue;
        }
        if (m->count > 0)
        {
            /* drifted away: on by the mean, and back; else the rate is new */
            if (step <= m->tolerance && step >= -m->tolerance &&
                m->count >= 8)
                next = (uint32_t)((m->ticks + m->count / 2) / m->count) +
                    (m->error > 0 ? 1 : -1);
            *out_count = m->count;
            *out_delta = m->delta;
            m->count = 0;
        }
        else
        {
            m->delta = delta;
            m->ticks = delta;
            m->count = 1;
            --*count;
            continue;
        }
        m->delta = next;
        m->ticks = delta;
        m->count = 1;
        m->error += (int32_t)((int64_t)delta - next);
        --*count;
        return true;
    }
    return false;
}

#endif /* H264_PLAYER_STTS_MERGE_H */
