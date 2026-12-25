#!/usr/bin/env python3
# What chooses the output's rate, taken out of the tree as it is for tests/iap's
# test_iap_audio: playback.c's choice for a sink and for a track, misc.c's
# listener of a sink's switch, and usb_iap.c's count of the stream's notes.
#
#   python3 -I tests/iap/make_rate_src.py <the tree> <out.c>

import os
import sys

PARTS = [
    ('apps/playback.c', 'static bool sink_has_rate(enum pcm_sink_ids sink, unsigned long rate)', '}'),
    ('apps/playback.c', 'static bool sink_keeps_44(enum pcm_sink_ids sink)', '}'),
    ('apps/playback.c', 'static unsigned long audio_guess_frequency(const struct mp3entry *id3,', '}'),
    ('apps/playback.c', 'static bool audio_auto_change_frequency(struct mp3entry *id3, bool play)', '}'),
    ('apps/playback.c', 'void audio_set_playback_frequency(unsigned int sample_rate_hz)', '}'),
    ('apps/playback.c', 'unsigned int audio_sink_rate(enum pcm_sink_ids sink, bool *remake)', '}'),
    ('apps/misc.c', 'static void car_sink_changed(unsigned short id, void *data)', '}'),
    ('apps/misc.c', 'void car_output_init(void)', '}'),
    ('firmware/usbstack/usb_iap.c', '#define STREAM_NOTES      16', '} stream_log;'),
    ('firmware/usbstack/usb_iap.c', 'static bool stream_may_note(void) {', '}'),
]

def part(root, name, first, last):
    """the lines from first to the next that is last"""
    with open(os.path.join(root, name)) as f:
        src = f.read().split('\n')
    if src.count(first) != 1:
        sys.exit(f'make_rate_src.py: {src.count(first)} lines "{first}" in {name}')
    start = src.index(first)
    return '\n'.join(src[start:src.index(last, start) + 1]) + '\n'

with open(sys.argv[2], 'w') as f:
    f.write('/* taken out of the tree by tests/iap/make_rate_src.py */\n\n')
    f.write('\n'.join(part(sys.argv[1], *p) for p in PARTS))
