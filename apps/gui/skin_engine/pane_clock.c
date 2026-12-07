/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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
#include <string.h>
#include "config.h"
#include "system.h"
#include "lcd.h"
#include "timefuncs.h"
#include "fixedpoint.h"
#include "pane_clock.h"
#include "classic7g_clock.h"

#define LABEL "paneclock"
/* a pixel's coverage by 4 x 4 samples, at its sixteenths 2, 6, 10 and 14 */
#define SUB 4

static int drawn_minute = -1;

static int minute_of_day(void)
{
    const struct tm *tm = get_time();
    return tm->tm_hour * 60 + tm->tm_min;
}

bool pane_clock_due(const char *label)
{
    return pane_clock_is(label) && minute_of_day() != drawn_minute;
}

bool pane_clock_is(const char *label)
{
    return label && !strcmp(label, LABEL);
}

/* in sixteenths of a pixel, on the screen */
struct pt { int x, y; };

struct tri
{
    struct pt v[3];
    int x0, y0, x1, y1; /* its pixels' box */
};

/* a hand: a wedge from the pivot, w wide there, to its tip at length len,
   turned by phase (a whole turn 2^32) clockwise from 12 */
static void hand(struct tri *t, struct pt p, unsigned long phase, int w, int len)
{
    long c;
    const long s = fp_sincos(phase, &c);
    /* sin and cos of 2^31 times 2^-16 */
    const long ux = s >> 15, uy = -(c >> 15), nx = c >> 15, ny = s >> 15;
    t->v[0] = (struct pt){ p.x + (int)((nx * w / 2) >> 16), p.y + (int)((ny * w / 2) >> 16) };
    t->v[1] = (struct pt){ p.x + (int)((ux * len) >> 16), p.y + (int)((uy * len) >> 16) };
    t->v[2] = (struct pt){ p.x - (int)((nx * w / 2) >> 16), p.y - (int)((ny * w / 2) >> 16) };
    t->x0 = t->x1 = t->v[0].x;
    t->y0 = t->y1 = t->v[0].y;
    for (int i = 1; i < 3; i++)
    {
        t->x0 = MIN(t->x0, t->v[i].x); t->x1 = MAX(t->x1, t->v[i].x);
        t->y0 = MIN(t->y0, t->v[i].y); t->y1 = MAX(t->y1, t->v[i].y);
    }
    t->x0 >>= 4; t->y0 >>= 4; t->x1 >>= 4; t->y1 >>= 4;
}

static int edge(struct pt a, struct pt b, int x, int y)
{
    return (x - a.x) * (b.y - a.y) - (y - a.y) * (b.x - a.x);
}

static bool in_tri(const struct tri *t, int x, int y)
{
    const int e0 = edge(t->v[0], t->v[1], x, y);
    const int e1 = edge(t->v[1], t->v[2], x, y);
    const int e2 = edge(t->v[2], t->v[0], x, y);
    return (e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0);
}

static bool in_box(const struct tri *t, int px, int py)
{
    return px >= t->x0 && px <= t->x1 && py >= t->y0 && py <= t->y1;
}

void pane_clock_draw(struct screen *display, const struct viewport *vp,
                     const char *label)
{
    if (display->screen_type != SCREEN_MAIN || strcmp(label, LABEL))
        return;
    const struct tm *tm = get_time();
    drawn_minute = tm->tm_hour * 60 + tm->tm_min;

    const struct pt p = { vp->x * 16 + CLASSIC7G_CLOCK_PIVOT_X16,
                          vp->y * 16 + CLASSIC7G_CLOCK_PIVOT_Y16 };
    /* the hour hand by half degrees, the minute hand by 6 degrees */
    const unsigned long half_degree = 0xffffffffu / 720 + 1;
    struct tri hands[2];
    hand(&hands[0], p, half_degree * ((tm->tm_hour % 12) * 60 + tm->tm_min),
         CLASSIC7G_CLOCK_HOUR_W16, CLASSIC7G_CLOCK_HOUR_TIP16);
    hand(&hands[1], p, half_degree * 12 * tm->tm_min,
         CLASSIC7G_CLOCK_MINUTE_W16, CLASSIC7G_CLOCK_MINUTE_TIP16);
    const int black = CLASSIC7G_CLOCK_HUB16, white = CLASSIC7G_CLOCK_HUB_WHITE16;

    /* the pixels the hands and the hub may touch, within the viewport */
    int x0 = (p.x - black) >> 4, y0 = (p.y - black) >> 4;
    int x1 = (p.x + black) >> 4, y1 = (p.y + black) >> 4;
    for (int i = 0; i < 2; i++)
    {
        x0 = MIN(x0, hands[i].x0); y0 = MIN(y0, hands[i].y0);
        x1 = MAX(x1, hands[i].x1); y1 = MAX(y1, hands[i].y1);
    }
    x0 = MAX(x0, MAX(vp->x, 0));
    y0 = MAX(y0, MAX(vp->y, 0));
    x1 = MIN(x1, MIN(vp->x + vp->width, LCD_WIDTH) - 1);
    y1 = MIN(y1, MIN(vp->y + vp->height, LCD_HEIGHT) - 1);

    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
        {
            const bool near_hub = x >= (p.x - black) >> 4 && x <= (p.x + black) >> 4
                                  && y >= (p.y - black) >> 4 && y <= (p.y + black) >> 4;
            const bool near[2] = { in_box(&hands[0], x, y), in_box(&hands[1], x, y) };
            if (!near_hub && !near[0] && !near[1])
                continue;
            /* of 16: the samples in the hands or the hub, and in its white */
            int ink = 0, light = 0;
            for (int j = 0; j < SUB; j++)
                for (int i = 0; i < SUB; i++)
                {
                    const int sx = x * 16 + 2 + 4 * i, sy = y * 16 + 2 + 4 * j;
                    const int dx = sx - p.x, dy = sy - p.y;
                    const int d2 = dx * dx + dy * dy;
                    if (near_hub && d2 <= white * white)
                    {
                        ink++;
                        light++;
                    }
                    else if ((near_hub && d2 <= black * black)
                             || (near[0] && in_tri(&hands[0], sx, sy))
                             || (near[1] && in_tri(&hands[1], sx, sy)))
                        ink++;
                }
            if (!ink)
                continue;
            /* black over the face by the ink, the hub's white over it */
            fb_data *fb = FBADDR(x, y);
            const unsigned under = FB_UNPACK_SCALAR_LCD(*fb);
            const int keep = 16 - ink, add = 255 * light;
            *fb = FB_RGBPACK((RGB_UNPACK_RED(under) * keep + add + 8) / 16,
                             (RGB_UNPACK_GREEN(under) * keep + add + 8) / 16,
                             (RGB_UNPACK_BLUE(under) * keep + add + 8) / 16);
        }
}
