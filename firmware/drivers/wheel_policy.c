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
 * The click wheel's reading comes from button-clickwheel.c:
 * Copyright (C) 2002 by Daniel Stenberg
 * iPod driver based on code from the ipodlinux project - http://ipodlinux.org
 * Copyright (c) 2003-2005 Bernard Leach (leachbj@bouncycastle.org)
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
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "wheel_policy.h"

/* WHEEL_ACCEL_FACTOR = 2^16 / WHEEL_ACCEL_START
 *
 * WHEEL_ACCEL_START: the speed in degrees a second, configured per target,
 * above which a driver that measures degrees a second starts accelerating.
 * The factor is scaled by 1<<16 for the 32-bit integer operations below. */
#define WHEEL_ACCEL_FACTOR (1<<16)/WHEEL_ACCEL_START

bool wheel_data_staged(unsigned int data)
{
    return (data & WHEEL_DATA_WHEEL) && (data & WHEEL_DATA_STAGED);
}

int wheel_data_speed(unsigned int data)
{
    if ((data & WHEEL_DATA_WHEEL) == 0)
        return 0;
    if (data & WHEEL_DATA_STAGED)
        return data & (WHEEL_DATA_STAGED - 1);

    /* read driver's velocity from data */
    unsigned int v = data & 0xffffff;

    /* v = 28.4 fixed point */
    v = (WHEEL_ACCEL_FACTOR * v)>>(16-4);

    /* Calculate real numbers item to scroll based upon acceleration
     * setting, use correct roundoff */
#if   (WHEEL_ACCELERATION == 1)
    v = (v*v     + (1<< 7))>> 8;
#elif (WHEEL_ACCELERATION == 2)
    v = (v*v*v   + (1<<11))>>12;
#elif (WHEEL_ACCELERATION == 3)
    v = (v*v*v*v + (1<<15))>>16;
#endif

    return v;
}

int wheel_data_rows(unsigned int data)
{
    int delta = wheel_data_steps(data);
    const int v = wheel_data_speed(data);

    if (v > 1)
        delta *= wheel_data_staged(data) ? MIN(v, WHEEL_STAGE_ROWS) : v;

    return delta;
}

int wheel_event_steps(unsigned int data)
{
    if (wheel_data_is_wheel(data))
        return MAX(1, wheel_data_steps(data));
    return 1;
}

/* A list of two screens or fewer goes a row a step, without the steps the UI
   was too busy for; Apple's patent (US 7,312,785) doesn't speed up one of
   four of its screens. Turned fast, a list over LONG_LIST goes further by
   the square root of how many times LONG_LIST it is (13000 songs 5 times,
   1700 albums twice), the stages' most too. */
#define LONG_LIST 500

struct wheel_rows wheel_list_rows(unsigned int data, int items, int lines)
{
    struct wheel_rows r;

    if (wheel_data_is_wheel(data) && items <= 2 * lines)
        data = 1u << 24;
    /* a step at least, as for a remote's next and previous, of no data */
    r.rows = MAX(1, wheel_data_rows(data));
    r.speed = wheel_data_speed(data);
    r.steps = MAX(1, wheel_data_steps(data));
    if (r.speed > 1 && items > LONG_LIST)
    {
        const unsigned target = (unsigned)items * 256 / LONG_LIST;
        unsigned scale = 16; /* in sixteenths */
        while ((scale + 1) * (scale + 1) <= target)
            scale++;
        if (wheel_data_staged(data))
            r.rows = wheel_data_steps(data)
                     * MIN(r.speed, WHEEL_STAGE_ROWS * (int)scale / 16);
        else
            r.rows = r.rows * (int)scale / 16;
    }
    return r;
}

#if CONFIG_KEYPAD == IPOD_4G_PAD && !defined(IPOD_MINI)
/* The click wheel's readings, for button-clickwheel.c. Times are 32 bits
   that come round, USEC_TIMER's each 72 minutes: compared as TIME_AFTER()
   does, on the difference */

#define WHEEL_FAST_OFF_TIMEOUT   250000 /* timeout for acceleration = 250ms */
#define WHEEL_REPEAT_TIMEOUT     250000 /* timeout for button repeat = 250ms */
#define WHEEL_UNTOUCH_TIMEOUT    150000 /* timeout for untouching wheel = 150ms */
#define USEC_TICKS(usec)         ((usec) / (1000000 / HZ))
/* degrees a second: no thumb is faster, but the place can jump a quarter of
   a turn as a finger lifts, which would make the list leap */
#define WHEEL_SPEED_MAX          2160
/* A reading after none for longer, the wheel touched all the while, counts
   from where the finger is then: the wheel's link was reset, or the finger
   was off it a moment, and that jump isn't a turn */
#define WHEEL_GAP_USEC 60000
/* Over accel_start, a turn a second, each stage_usec of it doubles the rows
   a step goes, to 1 << WHEEL_STAGES as far as a list lets it; slower, a turn
   the other way or a pause, and it's a row again. The doubling and its eight
   rows at most are Apple's patent's (US 7,312,785); the pause's 250 ms is
   Rockbox's (FS#7738) */
#define WHEEL_STAGES     6
/* The steps held back while the queue is full: a turn at most, as a second's
   worth at a high stage would go thousands of rows. A clear of the queue
   drops them too. */
#define WHEEL_CARRY_MAX(config) ((unsigned int)(config)->clicks)
/* The UI stands still when an event isn't taken for this long (one is drawn
   in under 60 ms); the stages don't go on then, as the list doesn't show
   them */
#define WHEEL_STALL_USEC 150000
/* The dead zone (Wheel Sensitivity's Low and Medium), as in Apple's 6G wheel
   decoder (disassembly: github.com/davidmonterocrespo24/qemu-ipod-classic,
   include/hw/arm/ipod_classic/ipod_classic_wheel.h): from a touch, a lift, a
   press's quiet or the gap rule's fresh start, a move of WHEEL_DZ_PASS places
   goes through at once; smaller ones add up, and the first WHEEL_DZ of them
   are dropped */
#define WHEEL_DZ_PASS 6
#define WHEEL_DZ      4

static inline bool after(uint32_t a, uint32_t b)
{
    return (int32_t)(b - a) < 0;
}

#ifdef BOOTLOADER
/* The bootloader uses C's / and %: the same values in less code, as it has
   to fit the classic's NOR (bootloader.make) and links the library's
   division anyway */
static inline int place_in_turn(int x, int clicks)
{
    return x % clicks;
}

static inline unsigned int whole_steps(unsigned int places, int step)
{
    return places / (unsigned int)step;
}

static inline int32_t per_clicks(int32_t x, int clicks)
{
    return x / clicks;
}
#else
/* The interrupt's arithmetic without a library division: the iPods' ARM
   cores have no divide instruction. x % clicks as C has it, for an x a turn
   or two from 0 at most, as every sum of places here is */
static inline int place_in_turn(int x, int clicks)
{
    if (x >= 0)
        while (x >= clicks)
            x -= clicks;
    else
        while (x <= -clicks)
            x += clicks;
    return x;
}

/* places / step, by a constant for each step a wheel takes: Wheel
   Sensitivity's 4 and 6 places, Fine's 2 and 3 */
static inline unsigned int whole_steps(unsigned int places, int step)
{
    switch (step)
    {
        case 2: return places / 2;
        case 3: return places / 3;
        case 4: return places / 4;
        case 6: return places / 6;
        default: return places / (unsigned int)step;
    }
}

/* x / clicks, as C has it: by the constant for the click wheel's 96 */
static inline int32_t per_clicks(int32_t x, int clicks)
{
    return clicks == 96 ? x / 96 : x / clicks;
}
#endif /* BOOTLOADER */

void wheel_lift(struct wheel_state *s, uint32_t tick)
{
    s->dz_armed = true;
    s->dz_acc = 0;
    if (s->touched)
        s->untouch_tick = tick;
    s->touched = false;
}

void wheel_read(struct wheel_state *s, const struct wheel_config *config,
                const struct wheel_input *in, struct wheel_event *ev)
{
    ev->direction = 0;
    ev->repeat = false;
    ev->post = false;
    ev->steps = 0;
    ev->new_touch = false;

    /* The press quiet (s->pressed): a button down, or released under
       WHEEL_PRESS_QUIET_USEC ago, timed from the first reading without one,
       as none may come while one is held still; unsigned, as after() fails
       2^31 ticks on. Tracked in a game too, so Menu's release, which quits
       it, is quiet in the screen after */
    if (wheel_packet_pressed(in->packet))
        s->pressed = s->down = true;
    else if (s->down)
    {
        s->down = false;
        s->release_tick = in->tick;
    }
    else if (s->pressed && in->tick - s->release_tick
                           > (uint32_t)USEC_TICKS(WHEEL_PRESS_QUIET_USEC))
        s->pressed = false;

    if (!wheel_packet_touched(in->packet))
    {
        /* In this case the finger was lifted from the scrollwheel. */
        wheel_lift(s, in->tick);
        ev->stage = s->stage;
        return;
    }

    const uint32_t usec = in->usec;
    const int position = wheel_packet_position(in->packet);
    const int before = s->position;     /* the dead zone's */
    s->position = position;

    /* Check whether the scrollwheel was untouched by accident or by will. */
    /* This is needed because wheel may be untoched very shortly during rotation */
    if (!s->touched
        && after(in->tick, s->step_tick + USEC_TICKS(WHEEL_UNTOUCH_TIMEOUT)))
    {
        /* wheel has been really untouched -> reset internal variables */
        s->old      = -1;
        s->velocity = 0;
        s->stage    = 0;
        s->carry    = 0;
        s->last_dir = 0;
    }
    else
    {
        /* wheel was shortly untouched by accident -> leave internal variables */
        s->touched = true;
    }

    const uint32_t since_reading = (usec - s->reading_usec) & 0x7fffffff;
    s->reading_usec = usec;

    if (s->old < 0)
    {
        /* scrollwheel was touched for the first time after finger lifting */
        s->old = position;
        s->touched = true;
        s->dz_armed = true;
        s->dz_acc = 0;
        ev->new_touch = true;
        ev->stage = s->stage;
        return;
    }

    if (s->pressed && in->press_quiet)
    {
        /* as from a touch where the finger is */
        s->old      = position;
        s->delta    = 0;
        s->carry    = 0;
        s->velocity = 0;
        s->stage    = 0;
        s->last_dir = 0;
        s->dz_armed = true;
        s->dz_acc   = 0;
        ev->stage = s->stage;
        return;
    }

    if (config->dead_zone && s->dz_armed)
    {
        /* the finger followed until it has gone through the zone */
        int move = position - before;
        if (move < -config->clicks / 2)
            move += config->clicks;
        else if (move > config->clicks / 2)
            move -= config->clicks;
        if (move >= WHEEL_DZ_PASS || move <= -WHEEL_DZ_PASS)
            s->dz_armed = false;
        else
        {
            s->dz_acc += move;
            if (s->dz_acc < WHEEL_DZ && s->dz_acc > -WHEEL_DZ)
            {
                s->old = position;
                s->delta = 0;
                ev->stage = s->stage;
                return;
            }
            const int past = s->dz_acc > 0 ? s->dz_acc - WHEEL_DZ
                                           : s->dz_acc + WHEEL_DZ;
            s->old = place_in_turn(position - past + config->clicks,
                                   config->clicks);
            s->dz_armed = false;
        }
    }

    const int clicks = config->clicks;
    const int sensitivity = config->sensitivity;
    int delta = position - s->old;

    /* Taking into account wrapping during transition from highest
     * to lowest wheel position and back */
    if      (delta < -clicks/2)
        delta += clicks; /* Forward wrapping case */
    else if (delta >  clicks/2)
        delta -= clicks; /* Backward wrapping case */
    /* two steps and more at once after none for a while: turned
       slowly, readings far apart are of a click or two */
    if (since_reading > WHEEL_GAP_USEC
        && (delta >= 2 * sensitivity || delta <= -2 * sensitivity))
    {
        s->old = position;
        delta = 0;
        /* a fresh start, so the dead zone's again: the move that passed it
           is the one dropped here */
        s->dz_armed = true;
        s->dz_acc = 0;
    }
    s->delta = delta;
    /* A step is sensitivity of the wheel's 96 places, however its readings
       come; what's left of one stays. Medium's 15 degrees a row is the best
       fit for Apple's 5.5G firmware run in an emulator */
    const int direction = delta < 0 ? -1 : 1;

    /* Fine (button_wheel_fine()) steps half as far, but the first after a
       touch, a reversal or a pause is whole, so a resting finger can't creep */
    const int step = in->fine ? sensitivity / 2 : sensitivity;
    const bool going_on =
        s->last_dir == direction
        && after(s->step_tick + USEC_TICKS(WHEEL_REPEAT_TIMEOUT), in->tick);
    const int first = going_on ? step : sensitivity;

    /* Getting the direction from the delta.
     * Need at least some clicks to be sure to avoid haptic fuzziness */
    if (delta < first && delta > -first)
    {
        ev->stage = s->stage;
        return;
    }

    /* the time since the last step, in 31 bits */
    int32_t v = (usec - s->step_usec) & 0x7fffffff;

    /* undo signedness, and whole steps only */
    delta = delta > 0 ? delta : -delta;
    delta = (int)whole_steps(delta, step) * step;
    s->delta = delta;

    if (in->queue_clears != s->seen_clears)
    {
        s->seen_clears = in->queue_clears;
        s->carry = 0;
    }
    /* add the current delta */
    s->carry = MIN(s->carry + delta, WHEEL_CARRY_MAX(config));

    v = v ? (1000000 * delta) / v : 0;  /* clicks/sec = 1000000 * clicks/usec */
    /* conversion to degree/sec, wrapping in 32 bits as -fno-strict-overflow
       has it: only readings under 9 us apart would overflow */
    v = per_clicks((int32_t)((uint32_t)v * 360u), clicks);
    v = (v<0) ? -v : v;                 /* undo signedness */
    v = MIN(v, WHEEL_SPEED_MAX);

    /* some velocity filtering to smooth things out, but a slowdown to land
       on an item counts at once, or a turn would pass in big steps */
    if (v < (int32_t)s->velocity / 2)
        s->velocity = (s->velocity + (uint32_t)v) / 2;
    else
        s->velocity = (15 * s->velocity + (uint32_t)v) / 16;
    /* limit to 24 bit */
    s->velocity = MIN(s->velocity, 0xffffffu);

    /* direction reversals must nullify acceleration and accumulator */
    if (direction != s->last_dir)
    {
        s->last_dir = direction;
        s->velocity = 0;
        s->carry    = 0;
    }
    /* on same direction REPEAT is assumed when new click is within timeout */
    else if (after(s->step_tick + USEC_TICKS(WHEEL_REPEAT_TIMEOUT), in->tick))
    {
        ev->repeat = true;
    }
    /* timeout nullifies acceleration and accumulator */
    if (after(in->tick, s->step_tick + USEC_TICKS(WHEEL_FAST_OFF_TIMEOUT)))
    {
        s->velocity = 0;
        s->carry    = 0;
    }

    if (s->velocity < config->accel_start)
    {
        s->stage = 0;
        s->stage_usec = usec;
    }
    /* no further while the UI stands still and doesn't show it */
    else if (!in->queue_empty && after(usec, s->post_usec + WHEEL_STALL_USEC))
        s->stage_usec = usec;
    else if (s->stage < WHEEL_STAGES
             && after(usec, s->stage_usec + config->stage_usec))
    {
        s->stage++;
        s->stage_usec = usec;
    }

    /* The queue should have no other events when scrolling */
    if (in->send_events && in->queue_empty)
    {
        /* each step = scrolling 1 item; the post carries the steps since the
           last one, which a full queue held back, at the current stage */
        ev->post = true;
        ev->steps = MAX(1u, MIN(whole_steps(s->carry, step), 127u));
        s->post_usec = usec;
        s->carry = 0;
    }
    /* a screen that reads where the wheel is has the steps */
    if (!in->send_events)
        s->carry = 0;

    ev->direction = direction;
    ev->stage = s->stage;
    s->step_usec = usec;
    s->step_tick = in->tick;
    s->old = place_in_turn(s->old + direction * delta + clicks, clicks);
}
#endif /* IPOD_4G_PAD */
