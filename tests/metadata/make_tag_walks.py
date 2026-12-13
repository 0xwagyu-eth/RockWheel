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

"""The files test_tag_walks reads: the codecs' MP4 fixtures, tagged and with
chapters; and MP4 atoms nested as deep as the reader goes and one more, and
200,000 deep.

    make_tag_walks.py <codecs' fixtures> <out dir>

writes the files and cases.txt beside them, a line for each:
<file> <parser> reads|refused|as <file read alike>. Run with python3 -I -B.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_compilations as M   # noqa: E402

# mp4.c's MP4_MAX_DEPTH: the deepest container read, the file being 0
MAX_DEPTH = 12
# the fixtures' deepest, a sample entry in moov/trak/mdia/minf/stbl/stsd
FIXTURE_DEPTH = 6
NESTED = 200000


def atom(kind, body):
    return struct.pack('>I4s', 8 + len(body), kind) + body


HDLR_SOUN = atom(b'hdlr', bytes(8) + b'soun' + bytes(12))

# what each container's reading needs before the atom inside it: ISO
# meta's version and flags, stsd's and its count; and minf is read only
# after a sound handler in its parent
PREFIX = {b'meta': bytes(4), b'stsd': bytes(8), b'minf': HDLR_SOUN}
KINDS = (b'moov', b'udta', b'trak', b'mdia', b'minf', b'stbl', b'tref',
         b'stsd', b'meta')


def grow_moov(data, path, add):
    """add at the end of the last atom on path (from moov), the free atom
    after moov the smaller, so that mdat, which stco points into, stays"""
    found = M.mp4_find(data, path)
    last_off, last_size = found[-1]
    moov_off, moov_size = found[0]
    free_off = moov_off + moov_size
    free_size, free_kind = struct.unpack('>I4s', data[free_off:free_off + 8])
    if free_kind != b'free' or free_size < len(add) + 8:
        raise ValueError('no room after moov')
    end = last_off + last_size
    out = bytearray(data[:end] + add + data[end:free_off])
    for off, size in found:
        struct.pack_into('>I', out, off, size + len(add))
    out += struct.pack('>I4s', free_size - len(add), b'free')
    out += data[free_off + 8 + len(add):]
    assert len(out) == len(data)
    return bytes(out)


def wrap_moov(data, kind, levels):
    """moov inside levels atoms of kind, from the top level"""
    moov_off, moov_size = M.mp4_find(data, (b'moov',))[0]
    free_off = moov_off + moov_size
    free_size, free_kind = struct.unpack('>I4s', data[free_off:free_off + 8])
    inner = data[moov_off:free_off]
    for _ in range(levels):
        inner = atom(kind, PREFIX.get(kind, b'') + inner)
    if kind == b'minf':
        inner = HDLR_SOUN + inner
    grown = len(inner) - moov_size
    if free_kind != b'free' or free_size < grown + 8:
        raise ValueError('no room after moov')
    out = (data[:moov_off] + inner
           + struct.pack('>I4s', free_size - grown, b'free')
           + data[free_off + 8 + grown:])
    assert len(out) == len(data)
    return out


def nested(kind, levels):
    """levels atoms of kind, each in the one before, and nothing else"""
    prefix = PREFIX.get(kind, b'')
    step = 8 + len(prefix)
    parts = [HDLR_SOUN] if kind == b'minf' else []
    for i in range(levels):
        parts.append(struct.pack('>I4s', (levels - i) * step, kind) + prefix)
    return b''.join(parts)


def tagged(data):
    return M.tagged_m4a(data, 1, [
        (b'\xa9nam', 'Song'), (b'\xa9ART', 'Artist'), (b'\xa9alb', 'Album'),
        (b'aART', 'Album Artist'), (b'soar', 'Artist, The'),
        (b'cprt', '2026 Label'), (b'\xa9gen', 'Rock'), (b'\xa9day', '2026')])


def nero_chapters(data):
    """a Nero chapter list in moov/udta: version 1, its reserved word"""
    titles = ('One', 'Two', 'Three')
    body = bytes([1, 0, 0, 0]) + bytes(4) + bytes([len(titles)])
    for i, t in enumerate(titles):
        body += struct.pack('>QB', i * 10000000, len(t)) + t.encode()
    return grow_moov(data, (b'moov', b'udta'), atom(b'chpl', body))


def chapter_track(data):
    """a QuickTime chapter track: the sound's trak names track 2 in
    tref/chap, a text track whose samples follow it in moov"""
    data = grow_moov(data, (b'moov', b'trak'),
                     atom(b'tref', atom(b'chap', struct.pack('>I', 2))))
    titles = ('Opening', 'Middle', 'Ending')
    samples = b''.join(struct.pack('>H', len(t)) + t.encode() for t in titles)

    def trak(at):
        tkhd = atom(b'tkhd', bytes([0, 0, 0, 1]) + bytes(8)
                    + struct.pack('>I', 2) + bytes(68))
        mdhd = atom(b'mdhd', bytes(12) + struct.pack('>II', 1000, 3000)
                    + bytes(4))
        hdlr = atom(b'hdlr', bytes(8) + b'text' + bytes(12))
        stbl = atom(b'stbl', atom(b'stts', struct.pack('>IIII', 0, 1, 3, 1000))
                    + atom(b'stsc', struct.pack('>IIIII', 0, 1, 1, 3, 1))
                    + atom(b'stsz', struct.pack('>III', 0, 0, 3) + b''.join(
                        struct.pack('>I', 2 + len(t)) for t in titles))
                    + atom(b'stco', struct.pack('>III', 0, 1, at)))
        return atom(b'trak', tkhd + atom(b'mdia', mdhd + hdlr
                                         + atom(b'minf', stbl)))

    moov_off, moov_size = M.mp4_find(data, (b'moov',))[0]
    # the samples in a free atom after the track, at the end of moov
    at = moov_off + moov_size + len(trak(0)) + 8
    return grow_moov(data, (b'moov',), trak(at) + atom(b'free', samples))


def make(fixtures, out):
    os.makedirs(out, exist_ok=True)

    def read(name):
        with open(os.path.join(fixtures, name), 'rb') as f:
            return f.read()

    cases = []

    def case(name, data, parser, expect):
        with open(os.path.join(out, name), 'wb') as f:
            f.write(data)
        cases.append('%s %s %s' % (name, parser, expect))

    m4a = ('aac-lc-128.m4a', 'alac-16.m4a', 'alac-24-48k.m4a',
           'he-aac-v1-48.m4a', 'he-aac-v2-32.m4a')
    for name in m4a:
        data = read(name)
        case(name, data, 'mp4', 'reads')
        case('tagged-' + name, tagged(data), 'mp4', 'reads')
    aac, alac = read('aac-lc-128.m4a'), read('alac-16.m4a')
    case('chpl.m4b', nero_chapters(tagged(aac)), 'mp4', 'reads')
    case('chapter-track.m4b', chapter_track(alac), 'mp4', 'reads')
    # the deepest read, then one more: refused
    for kind in KINDS:
        k = kind.decode()
        n = MAX_DEPTH - FIXTURE_DEPTH
        case('wrap-%s-%d.m4a' % (k, n), wrap_moov(aac, kind, n), 'mp4',
             'as aac-lc-128.m4a')
        case('wrap-%s-%d.m4a' % (k, n + 1), wrap_moov(aac, kind, n + 1),
             'mp4', 'refused')
        case('nested-%s.m4a' % k, nested(kind, NESTED), 'mp4', 'refused')

    with open(os.path.join(out, 'cases.txt'), 'w') as f:
        f.write('\n'.join(cases) + '\n')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    make(sys.argv[1], sys.argv[2])
