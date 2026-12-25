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
 * A car's audio over USB: the rate the iPod tells it, the packets' size and
 * the rate their music was decoded at, in every order of what the car asks and
 * what the iPod plays. pcm.c, pcm_mixer.c and usbstack/iap/audio.c as they
 * are, with playback.c's choice of the rate (make_rate_src.py); the codec's
 * thread, the headphones and libiap, which takes the announcement, are played
 * here. Each sample of the music says the rate it was decoded at.
 *
 ****************************************************************************/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "acclog.h"
#include "audio.h"
#include "audio_thread.h"
#include "events.h"
#include "logf.h"
#include "metadata.h"
#include "misc.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "pcm_mixer.h"
#include "pcm_sampr.h"
#include "pcm_sink.h"
#include "playback.h"
#include "settings.h"
#include "timefuncs.h"
#include "usb_drv.h"
#include "usb_iap.h"
#include "usb_iap2.h"
#include "iap/audio.h"
#include "iap/platform.h"
#include "libiap/iap.h"
#include "stubs.h"
#include "check.h"

struct user_settings global_settings;
volatile long current_tick;
struct usb_class_driver_ep_allocation usb_iap_ep_allocs[2];

/* ---- libiap and the accessory log ---------------------------------------- */

static struct IAPContext ctx;
static struct Platform platform;
static struct {
    unsigned long told;   /* the rate last announced by iAP1, 0 for none */
    int announced;
    bool refused;         /* the announcement can't be sent */
    unsigned long told2;  /* by iAP2 */
    bool iap2;
    int notes;
    char note[128];
} car;

struct IAPContext *_iap_acquire_ctx(bool lock) { (void)lock; return &ctx; }
void _iap_release_ctx(void) {}
void *iap_silent_packet(void) { static uint32_t silent[48]; return silent; }
bool usb_iap2_engaged(void) { return car.iap2; }
void usb_iap2_sink_rate(unsigned long rate) { car.told2 = rate; }

IAPBool iap_control_response(struct IAPContext *c,
                             struct IAPPlatformPendingControl pending,
                             IAPBool result)
{
    (void)c; (void)pending; (void)result;
    return iap_true;
}

IAPBool iap_select_sampr(struct IAPContext *c, uint32_t sampr)
{
    (void)c;
    if (car.refused)
        return iap_false;
    car.told = sampr;
    car.announced++;
    return iap_true;
}

void acclog_note(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(car.note, sizeof(car.note), fmt, ap);
    va_end(ap);
    car.notes++;
}

/* ---- the firmware around the PCM ------------------------------------------ */

struct stubs stubs;
unsigned sleep(unsigned ticks) { current_tick += ticks; return 0; }
int set_irq_level(int level) { (void)level; return 0; }
struct tm *get_time(void) { static struct tm tm; return &tm; }
void debugf(const char *fmt, ...) { (void)fmt; }
unsigned long iap_debug_timestamp(void) { return 0; }
void pcm_rec_lock(void) {}
void pcm_rec_unlock(void) {}
void pcm_rec_dma_init(void) {}
void pcm_rec_dma_close(void) {}
void pcm_rec_dma_start(void *addr, size_t size) { (void)addr; (void)size; }
void pcm_rec_dma_stop(void) {}
const void *pcm_rec_dma_get_peak_buffer(void) { return NULL; }
void pcm_sync_pcm_factors(void) {}
void pcm_play_dma_start_int_swvol(const void *addr, size_t size)
{
    (void)addr; (void)size;
}
void pcm_play_dma_stop_int_swvol(void) {}
bool pcm_play_dma_complete_callback_swvol(enum pcm_dma_status status,
                                          const void **addr, size_t *size)
{
    (void)status; (void)addr; (void)size;
    return false;
}
enum pcm_dma_status pcm_play_dma_status_callback_int_swvol(
    enum pcm_dma_status status)
{
    return status;
}

static void (*sink_event)(unsigned short id, void *data);
bool add_event(unsigned short id, void (*handler)(unsigned short, void *))
{
    CHECK_EQ(id, SYS_EVENT_PCM_SINK_CHANGED);
    sink_event = handler;
    return true;
}
void send_event(unsigned short id, void *data) { sink_event(id, data); }

/* ---- the choice of the rate, as it is in the tree ------------------------- */

static enum play_status {
    PLAY_STOPPED = 0,
    PLAY_PLAYING = AUDIO_STATUS_PLAY,
    PLAY_PAUSED  = AUDIO_STATUS_PLAY | AUDIO_STATUS_PAUSE,
} play_status;

static struct mp3entry track;
static int posted;          /* a decoding again asked of the audio thread */
static int effects_followed; /* a switch that kept the rate */

enum { PLAYING_ID3 };
static struct mp3entry *id3_get(int which) { (void)which; return &track; }
static struct mp3entry *valid_mp3entry(const struct mp3entry *id3)
{
    return id3->frequency ? (struct mp3entry *)id3 : NULL;
}
void voice_stop(void) {}
void audio_queue_post(long id, intptr_t data)
{
    (void)data;
    CHECK_EQ(id, Q_AUDIO_REMAKE_AUDIO_BUFFER);
    posted++;
}
intptr_t audio_queue_send(long id, intptr_t data)
{
    audio_queue_post(id, data);
    return 0;
}
int audio_status(void) { return play_status; }
struct mp3entry *audio_current_track(void) { return &track; }
void audio_output_rate_changed(void) { posted++; }
static bool car_effects_apply(void) { return false; }
void car_effects_follow(void) { effects_followed++; }

#define LOGFQUEUE logf
#include RATE_SRC

/* ---- what plays ------------------------------------------------------------ */

/* A sample: the rate it was decoded at, in hundreds, and its place */
#define SAMPLE(rate, n) (((uint32_t)((rate) / 100) << 16) | ((n) & 0xffff))
#define CHUNK 256
static struct {
    unsigned int rate;
    uint32_t next;
    uint32_t buf[2][CHUNK];
    int which;
} source;

static void source_more(const void **start, size_t *size)
{
    source.which ^= 1;
    uint32_t *buf = source.buf[source.which];
    for (int i = 0; i < CHUNK; i++)
        buf[i] = SAMPLE(source.rate, source.next++);
    *start = buf;
    *size = sizeof(source.buf[0]);
}
static const struct mixer_play_cbs source_cbs = { .get_more = source_more };

/* What came out of an output since heard_reset() */
static struct {
    long music;         /* samples of it */
    long wrong_rate;    /* decoded at another rate than the output's */
    long jumps;
    long repeats;       /* back by one mixer frame, the one in hand as
                           pcm_switch_sink() switches, which plays twice */
    long wrong_size;    /* packets not of the rate announced */
    long packets;
    uint32_t last;
} heard;

static void heard_reset(void) { memset(&heard, 0, sizeof(heard)); }

static void hear(const uint32_t *p, size_t bytes, unsigned int rate)
{
    for (size_t i = 0; i < bytes / sizeof(*p); i++)
    {
        if (p[i] == 0)
            continue;
        if ((p[i] >> 16) != rate / 100)
            heard.wrong_rate++;
        const unsigned int step = (p[i] - heard.last) & 0xffff;
        if (heard.music && step == (uint16_t)(1 - MIX_FRAME_SAMPLES))
            heard.repeats++;
        else if (heard.music && step != 1)
            heard.jumps++;
        heard.last = p[i];
        heard.music++;
    }
}

/* the headphones: a DMA of the mixer's frames, each heard as it starts */
static const unsigned long hp_samprs[] = { SAMPR_48, SAMPR_44 };
static unsigned long hp_rate;
static bool hp_on;
static void hp_play(const void *addr, size_t size)
{
    hp_on = true;
    hear(addr, size, hp_rate);
}
static void hp_stop(void) { hp_on = false; }
static void hp_nop(void) {}
static void hp_set_freq(uint16_t freq) { hp_rate = hp_samprs[freq]; }
struct pcm_sink builtin_pcm_sink = {
    .caps = { hp_samprs, ARRAYLEN(hp_samprs), 1, PCM_SINK_HWVOL },
    .ops = { hp_nop, hp_nop, hp_set_freq, hp_nop, hp_nop, hp_play, hp_stop },
};
static void headphones(int frames)
{
    const void *addr;
    size_t size;
    while (frames-- > 0 && hp_on
           && pcm_play_dma_complete_callback(PCM_DMAST_OK, &addr, &size))
    {
        hp_play(addr, size);
        pcm_play_dma_status_callback(PCM_DMAST_STARTED);
    }
}

/* the car's stream: packets while its interface is at alt 1 */
static usb_drv_batch_get_more get_packet;
static bool stream_open;
int usb_drv_batch_init(int ep, usb_drv_batch_get_more get_more)
{
    (void)ep;
    get_packet = get_more;
    stream_open = false;
    return 0;
}
int usb_drv_batch_deinit(void) { stream_open = false; return 0; }
int usb_drv_batch_start(void) { stream_open = true; return 0; }
int usb_drv_batch_stop(void) { stream_open = false; return 0; }

static void packets(int count)
{
    while (count-- > 0 && stream_open)
    {
        const void *p;
        size_t len;
        const long music = heard.music;
        const unsigned long told = car.iap2 ? car.told2 : car.told;
        get_packet(&p, &len);
        hear(p, len, told);
        heard.packets++;
        const bool fits = told == SAMPR_44 ? len == 176 || len == 180
                                           : len == told * 4 / 1000;
        /* before the first announcement there is no rate to keep to */
        if (told ? !fits : heard.music != music)
            heard.wrong_size++;
    }
}

/* ---- playback --------------------------------------------------------------- */

static void music_start(void)
{
    source.rate = mixer_get_frequency();
    mixer_channel_play_data(PCM_MIXER_CHAN_PLAYBACK, &source_cbs, NULL, 0);
}

/* The audio thread takes what was posted: all is decoded again, at the rate
   the load chooses (audio_finish_load_track()) */
static void audio_thread_runs(void)
{
    while (posted)
    {
        posted = 0;
        if (play_status == PLAY_STOPPED)
            continue;
        mixer_channel_stop(PCM_MIXER_CHAN_PLAYBACK);
        if (!audio_auto_change_frequency(&track, true)
            && play_status == PLAY_PLAYING)
            music_start();
    }
}

static void play(unsigned long rate)
{
    track.frequency = rate;
    play_status = PLAY_PLAYING;
    mixer_channel_stop(PCM_MIXER_CHAN_PLAYBACK);
    posted = 1;
    audio_thread_runs();
}

static void pause_music(void)
{
    if (play_status != PLAY_PLAYING)
        return;
    play_status = PLAY_PAUSED;
    mixer_channel_play_pause(PCM_MIXER_CHAN_PLAYBACK, false);
}

static void resume(void)
{
    if (play_status != PLAY_PAUSED)
        return;
    play_status = PLAY_PLAYING;
    if (mixer_channel_status(PCM_MIXER_CHAN_PLAYBACK) == CHANNEL_STOPPED)
        music_start();
    else
        mixer_channel_play_pause(PCM_MIXER_CHAN_PLAYBACK, true);
}

static void stop(void)
{
    play_status = PLAY_STOPPED;
    track.frequency = 0;
    mixer_channel_stop(PCM_MIXER_CHAN_PLAYBACK);
}

/* the next track at its turn (audio_finalise_track_change()) */
static void next_track(void)
{
    track.frequency = track.frequency == SAMPR_44 ? SAMPR_48 : SAMPR_44;
    audio_auto_change_frequency(&track, true);
}

/* the accessory gives its rates (iap_platform_on_acc_samprs_received()), or
   none, or starts iAP2's audio (iap2_port_audio()) */
static void connect(unsigned int rates)
{
    car.told = car.told2 = 0;
    car.announced = car.notes = 0;
    iap_audio_init();
    iap_audio_configure_samprs(rates);
    CHECK(mixer_switch_sink(PCM_SINK_IAP));
}

/* as usb_iap_disconnect() */
static void disconnect(void)
{
    pause_music();
    CHECK(mixer_switch_sink(PCM_SINK_BUILTIN));
    iap_audio_deinit();
}

/* the one rate a car that takes these is told, whatever plays */
static unsigned int one_rate(unsigned int rates)
{
    if (rates == 0 || (rates & IAP_SAMPR_BIT_44))
        return SAMPR_44;
    return rates & IAP_SAMPR_BIT_48 ? SAMPR_48 : SAMPR_32;
}

/* ---- the cases --------------------------------------------------------------- */

enum { AUDIO_THREAD, OPEN, CLOSE, SET_44, SET_48, TRACK, PAUSE, RESUME };

static void happens(int what)
{
    switch (what)
    {
        case AUDIO_THREAD: audio_thread_runs(); break;
        case OPEN:   CHECK(iap_audio_enable()); break;
        case CLOSE:  CHECK(iap_audio_disable()); break;
        case SET_44: CHECK(iap_audio_set_sampr(SAMPR_44)); break;
        case SET_48: CHECK(iap_audio_set_sampr(SAMPR_48)); break;
        case TRACK:  next_track(); break;
        case PAUSE:  pause_music(); break;
        case RESUME: resume(); break;
    }
}

/* the order numbered n of count things */
static void order(int n, const int *things, int count, int *out)
{
    int left[8];
    int f = 1;
    memcpy(left, things, count * sizeof(int));
    for (int i = 2; i < count; i++)
        f *= i;
    for (int i = 0; i < count; i++)
    {
        const int k = n / f;
        n %= f;
        if (i < count - 1)
            f /= count - 1 - i;
        out[i] = left[k];
        memmove(&left[k], &left[k + 1], (count - 1 - i - k) * sizeof(int));
    }
}

/* that music comes to the car now, at the rate told and as decoded */
static void check_car_plays(unsigned int rate, bool music)
{
    CHECK_EQ(car.iap2 ? car.told2 : car.told, rate);
    CHECK_EQ(mixer_get_frequency(), rate);
    packets(100); /* what was mixed before a pause */
    const long before = heard.music;
    packets(100);
    CHECK_EQ(heard.music > before, music);
    CHECK_EQ(heard.wrong_rate, 0);
    CHECK_EQ(heard.wrong_size, 0);
    CHECK(heard.repeats <= 1);
}

static void check_headphones_play(unsigned int rate)
{
    heard_reset();
    headphones(20);
    CHECK_EQ(mixer_get_frequency(), rate);
    CHECK(heard.music > 0);
    CHECK_EQ(heard.wrong_rate, 0);
    CHECK_EQ(heard.jumps, 0);
}

/* A session that starts and ends while a track of either rate plays, with any
   list of rates and any order of the events: one announcement, and no music at
   a rate it wasn't decoded for, in the car or after it */
static void test_sessions(void)
{
    static const int things[] = { AUDIO_THREAD, OPEN, SET_44, SET_48 };
    static const unsigned long tracks[] = { SAMPR_44, SAMPR_48, SAMPR_32, 96000 };
    check_case = "a session as a track plays";
    for (unsigned int rates = 0; rates < 8; rates++)
        for (size_t t = 0; t < ARRAYLEN(tracks); t++)
            for (int n = 0; n < 24; n++)
            {
                const unsigned int in_car = one_rate(rates);
                int events[4];
                order(n, things, 4, events);
                play(tracks[t]);
                const unsigned int own = mixer_get_frequency();
                check_headphones_play(own);
                effects_followed = 0;
                connect(rates);
                /* the same rate: nothing decoded again, nothing dropped */
                CHECK_EQ(posted, own != in_car);
                CHECK_EQ(effects_followed, own == in_car);
                for (int i = 0; i < 4; i++)
                {
                    happens(events[i]);
                    packets(30);
                }
                check_car_plays(in_car, true);
                CHECK_EQ(car.announced, 1);
                if (own == in_car)
                    CHECK_EQ(heard.jumps, 0);
                disconnect();
                CHECK_EQ(posted, own != in_car);
                audio_thread_runs();
                resume();
                check_headphones_play(own);
                stop();
            }
}

/* Tracks of the two rates in turn, a pause and all a car asks, in any order:
   the rate stays, and the music comes whenever the stream is open */
static void test_orders(void)
{
    static const int things[] = { TRACK, PAUSE, RESUME, CLOSE, OPEN, SET_44, SET_48 };
    check_case = "a track's change and what the car asks";
    for (int first = 0; first < 2; first++)
        for (int n = 0; n < 5040; n++)
        {
            int events[7];
            order(n, things, 7, events);
            play(first ? SAMPR_48 : SAMPR_44);
            connect(0);
            audio_thread_runs();
            happens(OPEN);
            heard_reset();
            for (int i = 0; i < 7; i++)
            {
                happens(events[i]);
                packets(20);
                CHECK_EQ(posted, 0);
            }
            check_car_plays(SAMPR_44, stream_open && play_status == PLAY_PLAYING);
            CHECK_EQ(car.announced, 1);
            CHECK_EQ(heard.jumps, 0);
            disconnect();
            audio_thread_runs();
            stop();
        }
}

/* Frequency's rate in a car without 44.1 kHz, and after any car; as set again
   in the car too */
static void test_frequency_set(void)
{
    check_case = "Frequency set";
    static const struct {
        int set;
        unsigned int rates, in_car;
    } cases[] = {
        { SAMPR_48, 0, SAMPR_44 },
        { SAMPR_48, IAP_SAMPR_BIT_48 | IAP_SAMPR_BIT_44, SAMPR_44 },
        { SAMPR_48, IAP_SAMPR_BIT_48 | IAP_SAMPR_BIT_32, SAMPR_48 },
        { SAMPR_44, IAP_SAMPR_BIT_48, SAMPR_48 },
        { SAMPR_44, 0, SAMPR_44 },
    };
    for (size_t i = 0; i < ARRAYLEN(cases); i++)
        for (int stopped = 0; stopped < 2; stopped++)
        {
            global_settings.play_frequency = cases[i].set;
            mixer_set_frequency(cases[i].set);
            if (!stopped)
                play(SAMPR_44);
            connect(cases[i].rates);
            audio_thread_runs();
            if (stopped)
                play(SAMPR_44);
            happens(OPEN);
            heard_reset();
            next_track();
            audio_thread_runs();
            audio_set_playback_frequency(cases[i].set);
            audio_thread_runs();
            check_car_plays(cases[i].in_car, true);
            CHECK_EQ(car.announced, 1);
            if (stopped)
                stop();
            disconnect();
            audio_thread_runs();
            CHECK_EQ(mixer_get_frequency(), cases[i].set);
            stop();
        }
    global_settings.play_frequency = 0;
}

/* Paused, or stopped, as the session starts and ends */
static void test_not_playing(void)
{
    check_case = "a session begun paused or stopped";
    play(SAMPR_48);
    pause_music();
    connect(0);
    happens(OPEN);
    packets(20);
    audio_thread_runs();
    CHECK_EQ(play_status, PLAY_PAUSED);
    heard_reset();
    packets(20);
    CHECK_EQ(heard.music, 0);
    resume();
    check_car_plays(SAMPR_44, true);
    CHECK_EQ(car.announced, 1);
    stop();
    disconnect();

    connect(0);
    CHECK_EQ(mixer_get_frequency(), SAMPR_44);
    CHECK_EQ(posted, 0);
    happens(OPEN);
    play(SAMPR_48);
    heard_reset();
    check_car_plays(SAMPR_44, true);
    CHECK_EQ(car.announced, 1);
    disconnect();
    audio_thread_runs();
    resume();
    check_headphones_play(SAMPR_48);
    stop();
}

/* A plugin with the playback channel, a video at 48 kHz: its rate stays, and
   its sound goes on, at another rate too where the car lacks its own */
static void test_plugin(void)
{
    check_case = "a plugin's sound";
    mixer_set_frequency(SAMPR_48);
    music_start();
    headphones(5);
    connect(0);
    CHECK_EQ(posted, 0);
    happens(OPEN);
    heard_reset();
    check_car_plays(SAMPR_48, true);
    CHECK_EQ(heard.jumps, 0);
    disconnect();
    check_headphones_play(SAMPR_48);

    connect(IAP_SAMPR_BIT_44);
    happens(OPEN);
    audio_thread_runs();
    heard_reset();
    packets(200);
    CHECK(heard.music > 0);
    CHECK_EQ(heard.wrong_size, 0);
    CHECK_EQ(car.told, SAMPR_44);
    disconnect();
    stop();
}

/* The accessory identifies again: its new list keeps the rate, told again, or
   lacks it, and another takes its place */
static void test_second_list(void)
{
    check_case = "a second list";
    play(SAMPR_48);
    connect(0);
    audio_thread_runs();
    happens(OPEN);
    heard_reset();
    packets(20);
    iap_audio_configure_samprs(IAP_SAMPR_BIT_32 | IAP_SAMPR_BIT_44);
    CHECK(mixer_switch_sink(PCM_SINK_IAP));
    CHECK_EQ(posted, 0);
    check_car_plays(SAMPR_44, true);
    CHECK_EQ(heard.jumps, 0);
    CHECK_EQ(car.announced, 2);

    iap_audio_configure_samprs(IAP_SAMPR_BIT_48);
    CHECK(mixer_switch_sink(PCM_SINK_IAP));
    audio_thread_runs();
    heard_reset();
    check_car_plays(SAMPR_48, true);
    disconnect();
    stop();
}

/* SET_CUR of a rate the descriptor hasn't is refused; of one it has, taken,
   and the music goes on at the rate told */
static void test_set_cur(void)
{
    check_case = "SET_CUR";
    play(SAMPR_44);
    connect(IAP_SAMPR_BIT_44);
    happens(OPEN);
    CHECK(iap_audio_set_sampr(SAMPR_44));
    heard_reset();
    CHECK(!iap_audio_set_sampr(96000));
    CHECK(!iap_audio_set_sampr(0));
    CHECK(iap_audio_set_sampr(SAMPR_48));
    CHECK(iap_audio_set_sampr(SAMPR_32));
    check_car_plays(SAMPR_44, true);
    CHECK_EQ(heard.jumps, 0);
    CHECK_EQ(car.notes, 0);
    disconnect();
    stop();
}

/* an iAP2 car is told the rate only by iAP2, an iAP1 car only by iAP1, and the
   log says if it wasn't told */
static void test_announcement(void)
{
    check_case = "the announcement";
    play(SAMPR_48);
    car.iap2 = true;
    connect(0);
    audio_thread_runs();
    happens(OPEN);
    heard_reset();
    check_car_plays(SAMPR_44, true);
    CHECK_EQ(car.announced, 0);
    disconnect();
    audio_thread_runs();
    car.iap2 = false;

    resume();
    car.refused = true;
    connect(0);
    audio_thread_runs();
    CHECK_EQ(car.announced, 0);
    CHECK_EQ(car.notes, 1);
    CHECK(strstr(car.note, "44100 Hz not announced") != NULL);
    car.refused = false;
    disconnect();
    stop();
}

/* USB Audio Out (usb_audio_out.c): the host, no accessory, sets the rate,
   before it opens the stream, after it or as it plays, over any track; nothing
   goes to libiap, the packets and the music are at the host's rate, and the
   headphones have the music while the stream is closed. A car's session after
   it has its own rates again. */
static void test_plain(void)
{
    static const unsigned long rates[] = { SAMPR_48, SAMPR_44, SAMPR_32 };
    static const unsigned long tracks[] = { SAMPR_44, SAMPR_48, SAMPR_32, 96000 };
    check_case = "USB Audio Out";
    for (size_t t = 0; t < ARRAYLEN(tracks); t++)
        for (size_t r = 0; r < ARRAYLEN(rates); r++)
            for (int when = 0; when < 3; when++)
            {
                play(tracks[t]);
                const unsigned int own = mixer_get_frequency();
                car.told = car.told2 = 0;
                car.announced = car.notes = 0;
                CHECK(plain_audio_init(0x81, SAMPR_48));
                CHECK_EQ(pcm_current_sink(), PCM_SINK_BUILTIN);
                check_headphones_play(own);
                CHECK(!plain_audio_set_sampr(96000));
                CHECK(!plain_audio_set_sampr(0));
                if (when == 0)
                    CHECK(plain_audio_set_sampr(rates[r]));
                /* packets() goes by the rate the host set */
                car.told = when == 0 ? rates[r] : SAMPR_48;
                CHECK(plain_audio_open());
                heard_reset();
                packets(when == 2 ? 200 : 0);
                if (when == 2)
                    CHECK_EQ(heard.wrong_size, 0);
                if (when != 0)
                {
                    CHECK(plain_audio_set_sampr(rates[r]));
                    car.told = rates[r];
                }
                heard_reset();
                packets(50); /* before the audio thread has the change */
                CHECK_EQ(heard.wrong_size, 0);
                audio_thread_runs();
                heard_reset();
                check_car_plays(rates[r], true);
                CHECK_EQ(heard.jumps, 0);
                /* the same again changes nothing */
                CHECK(plain_audio_set_sampr(rates[r]));
                CHECK_EQ(posted, 0);
                next_track();
                audio_thread_runs();
                heard_reset();
                check_car_plays(rates[r], true);
                /* a pause sends silence of the same size */
                pause_music();
                packets(100);
                heard_reset();
                packets(100);
                CHECK_EQ(heard.music, 0);
                CHECK_EQ(heard.wrong_size, 0);
                CHECK_EQ(heard.packets, 100);
                resume();
                /* closed: the headphones'; opened again: the host's */
                CHECK(plain_audio_close());
                CHECK_EQ(pcm_current_sink(), PCM_SINK_BUILTIN);
                audio_thread_runs();
                check_headphones_play(mixer_get_frequency());
                CHECK(plain_audio_open());
                audio_thread_runs();
                heard_reset();
                check_car_plays(rates[r], true);
                plain_audio_deinit();
                CHECK_EQ(pcm_current_sink(), PCM_SINK_BUILTIN);
                CHECK(!stream_open);
                CHECK_EQ(car.announced, 0);
                CHECK_EQ(car.told2, 0);
                audio_thread_runs();
                stop();

                /* and a car right after it */
                play(SAMPR_48);
                connect(IAP_SAMPR_BIT_48 | IAP_SAMPR_BIT_44);
                audio_thread_runs();
                happens(OPEN);
                heard_reset();
                check_car_plays(SAMPR_44, true);
                CHECK_EQ(car.announced, 1);
                disconnect();
                audio_thread_runs();
                stop();
            }
}

/* A car that asks a hundred times a second for an hour */
static void test_stream_notes(void)
{
    check_case = "the stream's notes";
    int noted = 0, first = 0;
    memset(&stream_log, 0, sizeof(stream_log));
    stream_log.left = STREAM_NOTES;
    stream_log.since = current_tick = LONG_MAX - 5; /* past the tick's wrap */
    for (int i = 0; i < 3600 * HZ; i++)
    {
        noted += stream_may_note();
        if (i == HZ)
            first = noted;
        current_tick = (long)((unsigned long)current_tick + 1);
    }
    CHECK_EQ(first, STREAM_NOTES);
    CHECK(noted <= STREAM_NOTES + 3600 / 10);
    /* and after a quiet while all are to be had again */
    current_tick += 3600 * HZ;
    for (noted = 0; stream_may_note(); noted++);
    CHECK_EQ(noted, STREAM_NOTES);
}

int main(void)
{
    ctx.platform = &platform;
    pcm_init();
    pcm_postinit();
    mixer_channel_set_amplitude(PCM_MIXER_CHAN_PLAYBACK, MIX_AMP_UNITY);
    car_output_init();
    test_sessions();
    test_orders();
    test_frequency_set();
    test_not_playing();
    test_plugin();
    test_second_list();
    test_set_cur();
    test_announcement();
    test_plain();
    test_stream_notes();
    return check_done("iap audio");
}
