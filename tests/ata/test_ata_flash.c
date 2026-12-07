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
 * firmware/drivers/ata_flash.c's ata_identify_says_flash(), included here
 * for its model helpers, against ata_identify_isssd() as it was at BASE (ref/ata_ref.c), as the iPod Video and photo build it (an
 * unknown model isn't an adapter: they time the power-on) and as the classic
 * does (it is). Drives: the owner's, from the drive.txt RockWheel writes
 * (samples/), a user's adapter's words, and made-up ones after the stock
 * disks, CF cards and a microdrive. Each has what it was and what it is to
 * be on each; then random words, where a change from BASE must be one of
 * the rules that changed.
 *
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned short *identify_now;
static unsigned short *ata_get_identify(void) { return identify_now; }

#include "ata_ref.c"
#include "ata_flash.c"

#define WORDS 256

static int failed, checks;

static void load(unsigned short *id, const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", SAMPLES, name);
    FILE *f = fopen(path, "r");
    if (!f)
    {
        printf("FAIL no sample %s\n", path);
        exit(1);
    }
    memset(id, 0, WORDS * sizeof(*id));
    char line[256];
    int seen = 0;
    while (fgets(line, sizeof(line), f))
    {
        unsigned w, v[8];
        if (sscanf(line, "w%3u: %x %x %x %x %x %x %x %x", &w, &v[0], &v[1],
                   &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) != 9
            || w % 8 || w >= WORDS)
            continue;
        for (int i = 0; i < 8; i++)
            id[w + i] = v[i];
        seen += 8;
    }
    fclose(f);
    if (seen != WORDS)
    {
        printf("FAIL sample %s: %d words\n", name, seen);
        exit(1);
    }
}

static void model(unsigned short *id, const char *s)
{
    char m[40];
    memset(m, ' ', sizeof(m));
    memcpy(m, s, strlen(s) < sizeof(m) ? strlen(s) : sizeof(m));
    for (int i = 0; i < 20; i++)
        id[27 + i] = (unsigned char)m[2 * i] << 8 | (unsigned char)m[2 * i + 1];
}

/* s as the model's last letters */
static void model_at_end(unsigned short *id, const char *s)
{
    char m[41];
    snprintf(m, sizeof(m), "%40s", s);
    model(id, m);
}

/* a stock disk's words: the photo's Toshiba's, with its model */
static unsigned short disk[WORDS];

static void a_disk(unsigned short *id, const char *name)
{
    memcpy(id, disk, sizeof(disk));
    model(id, name);
}

/* a CF card: the signature, CFA in a valid word 83, power level 0 */
static void a_cf_card(unsigned short *id, const char *name)
{
    memset(id, 0, WORDS * sizeof(*id));
    id[0] = 0x848a;
    id[83] = 0x4004;
    model(id, name);
}

struct result { int ref, video, classic; };

static struct result ask(unsigned short *id)
{
    identify_now = id;
    struct result r;
    r.ref = ref_ata_identify_isssd() != 0;
    r.video = ata_identify_says_flash(id, 0) != 0;
    r.classic = ata_identify_says_flash(id, 1) != 0;
    return r;
}

static void expect(const char *name, unsigned short *id, int ref, int video,
                   int classic, const char *why)
{
    const struct result r = ask(id);
    checks++;
    const int ok = r.ref == ref && r.video == video && r.classic == classic;
    if (!ok)
        failed++;
    printf("%s %-44s %-5s %-5s %-5s %s\n", ok ? "  " : "FAIL", name,
           r.ref ? "flash" : "disk", r.video ? "flash" : "disk",
           r.classic ? "flash" : "disk", why);
    if (!ok)
        printf("     expected      %d %d %d\n", ref, video, classic);
}

static unsigned long long seed = 0x0123456789abcdefULL;
static unsigned rnd(void)
{
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return seed >> 33;
}

static unsigned short pick(const unsigned short *v, int n)
{
    return v[rnd() % n];
}

int main(void)
{
    static unsigned short id[WORDS];
    load(disk, "photo-toshiba-mk3006gal.txt");

    printf("   drive                                        BASE  "
           "Video classic  (Video/photo: their power-on timing unchanged)\n");

    load(id, "video-iflash.txt");
    expect("owner's Video: iFlash (drive.txt)", id, 1, 1, 1,
           "163, 83 (valid), model");
    load(id, "photo-iflash.txt");
    expect("owner's photo: iFlash (drive.txt)", id, 1, 1, 1,
           "163, 83 (valid), model");
    load(id, "photo-toshiba-mk3006gal.txt");
    expect("owner's photo: TOSHIBA MK3006GAL (drive.txt)", id, 0, 0, 0,
           "a stock disk");

    /* a user's adapter for an mSATA card, from the drive.txt it sent */
    memset(id, 0, sizeof(id));
    id[0] = 0x0040; id[83] = 0x7509; id[168] = 0x0007; id[169] = 0x0001;
    id[217] = 0x0001;
    model(id, "JINZHE 256GB");
    expect("a user's JINZHE 256GB (its drive.txt's words)", id, 1, 1, 1,
           "217, 168, TRIM");

    /* the owner's classic: an iFlash too; no drive.txt there (drive_info.c
       is built only where the power-on is timed). Its words as the Video's */
    load(id, "video-iflash.txt");
    expect("owner's classic: iFlash uDUAL, as the Video's", id, 1, 1, 1,
           "163, 83 (valid), model");

    static const char *const disks[] = {
        "TOSHIBA MK3008GAL", "TOSHIBA MK6008GAH", "TOSHIBA MK8010GAH",
        "TOSHIBA MK3006GAL", "TOSHIBA MK6006GAH", "TOSHIBA MK1634GAL",
        "TOSHIBA MK1626GCB", "TOSHIBA MK2431GAH", "MK8022GAA",
        "SAMSUNG HS081HA", "SAMSUNG HS12YHA", "HS161JQ", "HS12YHA",
        "HITACHI HTC426040G9AT00", "HTC426060G9AT00", "HTS541612J9SA00",
    };
    for (unsigned i = 0; i < sizeof(disks) / sizeof(*disks); i++)
    {
        char name[64];
        snprintf(name, sizeof(name), "disk: %s", disks[i]);
        a_disk(id, disks[i]);
        expect(name, id, 0, 0, 0, "a stock or 1.8\" disk's model");
    }

    a_cf_card(id, "SanDisk SDCFX-016G");
    id[163] = 0x0092;
    expect("CF card, CFA and advanced timing", id, 1, 1, 1, "163, 83");
    a_cf_card(id, "SanDisk SDCFB-1024");
    expect("CF card, CFA, no advanced timing", id, 1, 1, 1, "83 (valid)");
    a_cf_card(id, "CF CARD 4GB");
    id[83] = 0;
    expect("CF card, the signature alone", id, 0, 1, 1,
           "changed: the CF signature");
    a_cf_card(id, "CF CARD 4GB");
    id[0] = 0x844a; id[83] = 0;
    expect("CF card, 0x844a alone", id, 0, 1, 1,
           "changed: the CF signature");
    a_cf_card(id, "CF CARD 4GB");
    id[83] = 0; id[160] = 0x8064;
    expect("CF card, the signature, power level 1", id, 0, 0, 0,
           "taken for a microdrive, as before");

    /* microdrives: CF's signature and CFA, CF+ power level 1 */
    a_cf_card(id, "HMS360404D5CF00");
    id[83] = 0x5004; id[160] = 0x81f4;
    expect("microdrive: Hitachi HMS360404D5CF00", id, 0, 0, 0,
           "160 bit 15: a disk");
    a_cf_card(id, "ST1.3 Series ST640211CF");
    id[83] = 0x500c; id[160] = 0x8190;
    expect("microdrive: Seagate ST640211CF", id, 0, 0, 0,
           "160 bit 15: a disk");

    a_disk(id, "SD CF ADAPTER");
    id[217] = 0x0100;
    expect("adapter: rate 0x0100 (byte-swapped)", id, 0, 1, 1,
           "changed: 217 swapped");
    a_disk(id, "iFlash-Solo");
    expect("iFlash: the model alone", id, 0, 1, 1, "changed: the model");
    a_disk(id, "SD-CF ADAPTER V2");
    expect("adapter of no make, nothing said", id, 0, 0, 1,
           "classic: unknown model");
    a_disk(id, "Generic SSD 128GB");
    expect("adapter of no make, nothing said (2)", id, 0, 0, 1,
           "classic: unknown model");
    a_disk(id, "ACME 1.8 HDD 120");
    id[217] = 0x0e10;
    expect("disk of no make that gives its speed", id, 0, 0, 0,
           "the speed vetoes the model");
    a_disk(id, "ACME 1.8 HDD 120");
    expect("disk of no make, no speed", id, 0, 0, 1,
           "classic: the accepted guess");
    a_disk(id, "TOSHIBA MK1634GAL");
    id[83] = 0x0004;
    expect("83 bit 2 with 15:14 = 00 (not valid)", id, 1, 0, 0,
           "changed: 83 not valid");
    a_disk(id, "TOSHIBA MK1634GAL");
    id[83] = 0x8004;
    expect("83 bit 2 with 15:14 = 10 (not valid)", id, 1, 0, 0,
           "changed: 83 not valid");
    a_disk(id, "TOSHIBA MK1634GAL");
    id[0] = 0x848a; id[217] = 0x0e10;
    expect("CF signature with a speed", id, 0, 0, 0, "the speed vetoes");
    a_disk(id, "SAMSUNG HS12YHA");
    id[217] = 0x0001;
    expect("a disk's model, 217 solid state", id, 1, 1, 1, "217 first");

    memset(id, 0, sizeof(id));
    expect("all words 0 (nothing read)", id, 0, 0, 0, "no model, no guess");
    memset(id, 0xff, sizeof(id));
    expect("all words 0xffff", id, 1, 1, 1, "163 > 0, as before");
    a_disk(id, "");
    expect("a disk's words, a blank model", id, 0, 0, 0, "no guess");
    a_disk(id, "MK3008GAL");
    id[27] = 0x01ff;
    expect("a model with unprintable letters", id, 0, 0, 0, "no guess");

    /* the model rules: where in the 40 letters, and words of them */
    a_disk(id, "THE iFlash");
    expect("model: iFlash after a word", id, 0, 1, 1, "changed: the model");
    a_disk(id, "");
    model_at_end(id, "iFlash");
    expect("model: iFlash at its end", id, 0, 1, 1, "changed: the model");
    model_at_end(id, "iFlas");
    expect("model: iFlas cut at its end", id, 0, 0, 1, "classic: unknown");
    a_disk(id, "XMK3008GAL");
    expect("model: MK not at a word's start", id, 0, 0, 1, "classic: unknown");
    a_disk(id, "MKX008GAL");
    expect("model: MK and no digit", id, 0, 0, 1, "classic: unknown");
    model_at_end(id, "MK30");
    expect("model: MK and a digit at its end", id, 0, 0, 0, "a disk");
    model_at_end(id, "MK");
    expect("model: MK, its last letters", id, 0, 0, 1, "classic: unknown");
    a_disk(id, "toshiba mk3008gal");
    expect("model: lower case", id, 0, 0, 1, "classic: unknown");

    printf("%d drives, %d failed\n", checks, failed);

    /* random words: every change from BASE is one of the changed rules */
    static const unsigned short w0s[] = { 0, 0x0040, 0x045a, 0x848a, 0x844a,
                                          0x8000, 0xffff, 0x0c5a };
    static const unsigned short w83s[] = { 0, 0x0004, 0x4004, 0x8004, 0xc004,
                                           0x7404, 0x7d09, 0x5004, 0xffff,
                                           0x4000 };
    static const unsigned short w160s[] = { 0, 0x8000, 0x81f4, 0x0064, 0xffff };
    static const unsigned short w163s[] = { 0, 0, 0, 0x0012, 0x0092 };
    static const unsigned short w168s[] = { 0, 0, 0, 0x0003, 0x0005, 0x0006,
                                            0x0007, 0xfff5 };
    static const unsigned short w169s[] = { 0, 0, 0, 0x0001, 0xfffe };
    static const unsigned short w217s[] = { 0, 0, 0x0001, 0x0100, 0x0400,
                                            0x0401, 0x0e10, 0x1194, 0xfffe,
                                            0xffff, 0x0002 };
    static const char *const models[] = {
        "TOSHIBA MK3008GAL", "MK1634GAL", "SAMSUNG HS12YHA", "HS081HA",
        "HTC426040G9AT00", "iFlash-Platform iPod Adapters", "JINZHE 256GB",
        "SD CF ADAPTER", "", "HMS360404D5CF00", "X iFlash", "MKZ", "HSX1",
    };
    long random_failed = 0;
    const long rounds = 2000000;
    for (long n = 0; n < rounds; n++)
    {
        memset(id, 0, sizeof(id));
        id[0] = pick(w0s, sizeof(w0s) / sizeof(*w0s));
        id[83] = pick(w83s, sizeof(w83s) / sizeof(*w83s));
        id[160] = pick(w160s, sizeof(w160s) / sizeof(*w160s));
        id[163] = pick(w163s, sizeof(w163s) / sizeof(*w163s));
        id[168] = pick(w168s, sizeof(w168s) / sizeof(*w168s));
        id[169] = pick(w169s, sizeof(w169s) / sizeof(*w169s));
        id[217] = pick(w217s, sizeof(w217s) / sizeof(*w217s));
        model(id, models[rnd() % (sizeof(models) / sizeof(*models))]);
        if (rnd() % 8 == 0)
            id[27 + rnd() % 20] = rnd() & 0xffff;

        const struct result r = ask(id);
        const int speed = id[217] >= 0x0401 && id[217] <= 0xfffe;
        const int pl1 = id[160] & 0x8000;
        const int cfa_invalid = (id[83] & 0x0004) && (id[83] & 0xc000) != 0x4000;
        const int added = id[217] == 0x0100
            || ((id[0] == 0x848a || id[0] == 0x844a) && !pl1 && !speed)
            || ata_id_model_has(id, "iFlash");
        int bad = 0;
        /* the Video's and photo's: flash only by a new rule, a disk only
           by word 83 not being valid */
        if (r.video && !r.ref && !added)
            bad = 1;
        if (!r.video && r.ref && !(cfa_invalid && !pl1))
            bad = 2;
        /* the classic's: the Video's, and the guess for an unknown model */
        if (r.classic < r.video)
            bad = 3;
        if (r.classic != r.video
            && (speed || pl1 || ata_id_hard_disk_model(id)
                || !ata_id_model_readable(id)))
            bad = 4;
        if (bad && random_failed++ < 10)
            printf("FAIL random %d: w0 %04x w83 %04x w160 %04x w163 %04x "
                   "w168 %04x w169 %04x w217 %04x: %d %d %d\n", bad, id[0],
                   id[83], id[160], id[163], id[168], id[169], id[217],
                   r.ref, r.video, r.classic);
    }
    printf("random words: %ld, %ld failed\n", rounds, random_failed);
    return failed || random_failed;
}
