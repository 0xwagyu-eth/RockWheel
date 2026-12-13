#!/usr/bin/env python3
#             __________               __   ___.
#   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
#   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
#   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
#   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
#                     \/            \/     \/    \/            \/
#
# Copyright (C) 2026 Sergei Sarkisian
#
# This program is free software; you can redistribute it and/or
# modify it under the terms of the GNU General Public License
# as published by the Free Software Foundation; either version 2
# of the License, or (at your option) any later version.
#
# This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
# KIND, either express or implied.

"""The files check_codec_walks.py plays: for each codec whose own walk over
a file the tag reader doesn't make, a file whose walk would not end or
would run the codec's stack out, and its twin that plays:

  - MP4: a text track whose minf holds stbl atoms nested 12, 190 and
    300,000 deep (libm4a's read_other_minf).

    make_codec_walks.py <codecs' fixtures> <out dir>

writes the files and cases.txt beside them, a line for each:
<file> <warble's -c, or -> plays|as <file played alike>. Run with
python3 -I -B.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                '..', 'metadata'))
import make_tag_walks as T  # noqa: E402


def atoms(data, start=0, end=None):
    end = len(data) if end is None else end
    i = start
    while i + 8 <= end:
        size, kind = struct.unpack('>I4s', data[i:i + 8])
        yield i, size, kind
        i += size


def top(data, kind):
    return [(i, s) for i, s, k in atoms(data) if k == kind][0]


def move_stco(moov, delta):
    """moov with every stco offset in its tracks moved by delta"""
    out = bytearray(moov)

    def walk(start, end):
        for i, size, kind in atoms(out, start, end):
            if kind in (b'moov', b'trak', b'mdia', b'minf', b'stbl'):
                walk(i + 8, i + size)
            elif kind == b'stco':
                count = struct.unpack('>I', out[i + 12:i + 16])[0]
                for k in range(count):
                    p = i + 16 + 4 * k
                    v = struct.unpack('>I', out[p:p + 4])[0]
                    out[p:p + 4] = struct.pack('>I', v + delta)
    walk(0, len(out))
    return bytes(out)


def nested_stbl(data, depth):
    """a text track at the end of moov, its minf's stbl holding one more
    stbl, depth deep, the audio's offsets moved by what moov grows"""
    body = b''.join(struct.pack('>I', 8 * (depth - k)) + b'stbl'
                    for k in range(depth))
    hdlr = T.atom(b'hdlr', bytes(8) + b'text' + bytes(12) + b'\0')
    trak = T.atom(b'trak', T.atom(b'mdia', hdlr + T.atom(
        b'minf', T.atom(b'nmhd', bytes(4)) + body)))
    off, size = top(data, b'moov')
    moov = move_stco(data[off:off + size], len(trak))
    moov = struct.pack('>I', size + len(trak)) + moov[4:] + trak
    return data[:off] + moov + data[off + size:]


def make(fixtures, out):
    os.makedirs(out, exist_ok=True)

    def read(name):
        with open(os.path.join(fixtures, name), 'rb') as f:
            return f.read()

    cases = []

    def case(name, data, config, expect):
        with open(os.path.join(out, name), 'wb') as f:
            f.write(data)
        cases.append('%s %s %s' % (name, config, expect))

    aac = read('aac-lc-128.m4a')
    case('aac-lc-128.m4a', aac, '-', 'plays')
    for depth in (12, 190, 300000):
        case('nested-stbl-%d.m4a' % depth, nested_stbl(aac, depth), '-',
             'as aac-lc-128.m4a')

    with open(os.path.join(out, 'cases.txt'), 'w') as f:
        f.write('\n'.join(cases) + '\n')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    make(sys.argv[1], sys.argv[2])
