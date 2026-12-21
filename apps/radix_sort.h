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
#ifndef _RADIX_SORT_H_
#define _RADIX_SORT_H_

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* In-place sorts by a 64-bit key, for the import's tables of path hashes:
   an American flag sort by the key's bytes from the highest, runs of
   RADIX_SMALL or fewer by insertion. A byte that all of a run's keys have,
   as the high bytes of an entry's number, is passed over without taking a
   level. Only keys alike in every byte the RADIX_DEPTH levels looked at,
   as many equal ones, end in a long run sorted by insertion, which costs as
   many steps as the run is out of order. */
#define RADIX_SMALL 24
#define RADIX_DEPTH 3

/* RADIX_SORT(NAME, TYPE, KEY, YIELD) makes NAME(TYPE *a, size_t n) and
   NAME_distinct(const TYPE *a, size_t n); KEY(e) is element e's key, and
   YIELD() runs after each of the first level's runs, as in qsort_yielding().
   Each level takes 2 KB of stack. Equal keys end in no particular order: a
   caller that depends on it asks NAME_distinct() and, on false, sorts the
   table again by qsort() from its original order. */
#define RADIX_SORT(NAME, TYPE, KEY, YIELD)                                  \
static void __attribute__((unused)) NAME##_insert(TYPE *a, size_t n)        \
{                                                                           \
    for (size_t i = 1; i < n; i++)                                          \
    {                                                                       \
        TYPE v = a[i];                                                      \
        const uint64_t k = KEY(v);                                          \
        size_t j = i;                                                       \
        while (j > 0 && KEY(a[j - 1]) > k)                                  \
        {                                                                   \
            a[j] = a[j - 1];                                                \
            j--;                                                            \
        }                                                                   \
        a[j] = v;                                                           \
    }                                                                       \
}                                                                           \
static void __attribute__((unused))                                         \
NAME##_level(TYPE *a, size_t n, int shift, int depth)                       \
{                                                                           \
    uint32_t head[256], tail[256];                                          \
    for (;;)                                                                \
    {                                                                       \
        memset(tail, 0, sizeof(tail));                                      \
        for (size_t i = 0; i < n; i++)                                      \
            tail[(KEY(a[i]) >> shift) & 0xff]++;                            \
        /* a byte they all have: the next, this level not spent on it, */ \
        /* as for the high bytes of an entry's number */                  \
        if (shift == 0 || tail[(KEY(a[0]) >> shift) & 0xff] != n)          \
            break;                                                          \
        shift -= 8;                                                         \
    }                                                                       \
    uint32_t at = 0;                                                        \
    for (int b = 0; b < 256; b++)                                           \
    {                                                                       \
        head[b] = at;                                                       \
        at += tail[b];                                                      \
        tail[b] = at;                                                       \
    }                                                                       \
    for (int b = 0; b < 256; b++)                                           \
    {                                                                       \
        while (head[b] < tail[b])                                           \
        {                                                                   \
            TYPE v = a[head[b]];                                            \
            int d = (KEY(v) >> shift) & 0xff;                               \
            while (d != b)                                                  \
            {                                                               \
                TYPE w = a[head[d]];                                        \
                a[head[d]++] = v;                                           \
                v = w;                                                      \
                d = (KEY(v) >> shift) & 0xff;                               \
            }                                                               \
            a[head[b]++] = v;                                               \
        }                                                                   \
    }                                                                       \
    uint32_t start = 0;                                                     \
    for (int b = 0; b < 256; b++)                                           \
    {                                                                       \
        const size_t len = tail[b] - start;                                 \
        if (len > RADIX_SMALL && shift > 0 && depth + 1 < RADIX_DEPTH)     \
            NAME##_level(a + start, len, shift - 8, depth + 1);             \
        else if (len > 1)                                                   \
            NAME##_insert(a + start, len);                                  \
        start = tail[b];                                                    \
        if (depth == 0)                                                     \
            YIELD();                                                        \
    }                                                                       \
}                                                                           \
static inline void NAME(TYPE *a, size_t n)                                  \
{                                                                           \
    if (n > RADIX_SMALL)                                                    \
        NAME##_level(a, n, 56, 0);                                          \
    else if (n > 1)                                                         \
        NAME##_insert(a, n);                                                \
}                                                                           \
static inline bool NAME##_distinct(const TYPE *a, size_t n)                 \
{                                                                           \
    for (size_t i = 1; i < n; i++)                                          \
    {                                                                       \
        if (KEY(a[i - 1]) == KEY(a[i]))                                     \
            return false;                                                   \
    }                                                                       \
    return true;                                                            \
}

#endif /* _RADIX_SORT_H_ */
