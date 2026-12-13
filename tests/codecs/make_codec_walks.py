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
    300,000 deep (libm4a's read_other_minf); mdat before moov, then an
    atom whose size takes the iPod's 32-bit offset back to the one before
    it (libm4a's skips);
  - ADX: a seek in a file that doesn't loop, and a loop that holds no
    frame;
  - VGM and VGZ: a loop that takes no time;
  - RealMedia AAC and AC3: a packet of size 0;
  - NSFE: a playlist longer than the 256 tracks it has room for.

    make_codec_walks.py <codecs' fixtures> <out dir>

writes the files and cases.txt beside them, a line for each:
<file> <warble's -c, or -> plays|as <file played alike>|error. Run with
python3 -I -B.
"""

import gzip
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


def mdat_first(data, extra=b''):
    """ftyp, mdat, moov and extra: moov after the sound it points into"""
    ftyp_off, ftyp_size = top(data, b'ftyp')
    moov_off, moov_size = top(data, b'moov')
    mdat_off, mdat_size = top(data, b'mdat')
    mdat = data[mdat_off:mdat_off + mdat_size]
    moov = move_stco(data[moov_off:moov_off + moov_size],
                     ftyp_size - mdat_off)
    return data[:ftyp_size] + mdat + moov + extra


# an 8-byte atom, then one whose size, 2^32 - 8, takes the offset past its
# header back to that atom; and bytes after it, as reading the last header
# of the file would end the walk
BACK_ATOM = (struct.pack('>I4s', 8, b'skip')
             + struct.pack('>I4s', 0xfffffff8, b'free') + bytes(8))


def adx(frames, loop=None):
    """mono ADX at 44.1 kHz of silent frames; loop: (start sample, end
    byte), the flag set"""
    chanstart = 0x40
    head = bytearray(chanstart)
    head[0:2] = b'\x80\x00'
    struct.pack_into('>H', head, 2, chanstart - 4)
    head[4:8] = bytes([3, 18, 4, 1])
    struct.pack_into('>II', head, 8, 44100, 32 * frames)
    head[0x10:0x13] = b'\x01\xf4\x04'
    if loop:
        struct.pack_into('>III', head, 0x24, 1, loop[0], 0)
        struct.pack_into('>I', head, 0x34, loop[1])
    head[chanstart - 6:chanstart] = b'(c)CRI'
    return bytes(head) + bytes(18 * frames)


def vgm(loop):
    """a PSG tone for 100 ms; loop: back to a PSG write before the end
    command, the loop taking no time"""
    tone = b'\x50\x8e\x50\x0f\x50\x90'
    data = tone + b'\x61' + struct.pack('<H', 4410)
    loop_at = 0x40 + len(data)
    data += b'\x50\x9f\x66'
    head = bytearray(0x40)
    head[0:4] = b'Vgm '
    struct.pack_into('<III', head, 4, 0x40 + len(data) - 4, 0x150, 3579545)
    struct.pack_into('<I', head, 0x18, 4410)
    if loop:
        struct.pack_into('<II', head, 0x1c, loop_at - 0x1c, 1)
    struct.pack_into('<I', head, 0x34, 0x40 - 0x34)
    return bytes(head) + data


def rm(fourcc, extradata, packet):
    """RealMedia of one stream of fourcc at 44.1 kHz, one packet"""
    prop = struct.pack('>IIIIIIIIIHH', 128000, 64000, 256, 256, 1, 3000, 0,
                       0, 0, 1, 0)
    ra = (b'.ra\xfd' + struct.pack('>I', 0x00040000) + bytes(20) + bytes(12)
          + struct.pack('>HHH', 1, 256, 256) + bytes(2)
          + struct.pack('>H', 44100) + bytes(4) + struct.pack('>H', 2)
          + bytes(6) + fourcc + bytes(3) + extradata)
    mdpr = (struct.pack('>HIIIIIII', 0, 128000, 64000, 256, 256, 0, 0, 3000)
            + bytes([5]) + b'Audio' + bytes([20]) + b'audio/x-pn-realaudio'
            + struct.pack('>I', len(ra)) + ra)
    objects = (T.rm_object(b'PROP', prop) + T.rm_object(b'MDPR', mdpr)
               + T.rm_object(b'DATA', struct.pack('>II', 1, 0) + packet))
    return T.rm_object(b'.RMF', struct.pack('>II', 0, 3)) + objects


def rm_packet(length, body):
    """version 0, stream 0, time 0, a keyframe"""
    return struct.pack('>HHHIBB', 0, length, 0, 0, 0, 2) + body


def nsfe(tracks=0):
    """NSFE of three tracks, its init and play routines returning at once,
    in a whole bank of ROM, which the emulator reads; tracks: a playlist of
    that many, each the first"""
    info = struct.pack('<HHHBBBB', 0x8000, 0x8000, 0x8000, 0, 0, 3, 0)
    plst = T.nsfe_chunk(b'plst', bytes(tracks)) if tracks else b''
    return (b'NSFE' + T.nsfe_chunk(b'INFO', info)
            + T.nsfe_chunk(b'DATA', b'\x60' * 0x8000) + plst
            + T.nsfe_chunk(b'NEND', b''))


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
    case('mdat-first.m4a', mdat_first(aac), '-', 'as aac-lc-128.m4a')
    case('mdat-first-back.m4a', mdat_first(aac, BACK_ATOM), '-',
         'as aac-lc-128.m4a')

    case('plain.adx', adx(400), '-', 'plays')
    case('seek.adx', adx(400), 'seek=100', 'plays')
    case('loop-frameless.adx', adx(400, (0, 0x40)), '-', 'as plain.adx')

    case('plain.vgm', vgm(False), '-', 'plays')
    case('loop-no-time.vgm', vgm(True), '-', 'as plain.vgm')
    # stored, not compressed: the tag reader takes a file of a VGM header's
    # size at least
    case('loop-no-time.vgz', gzip.compress(vgm(True), 0, mtime=0), '-',
         'as plain.vgm')

    # AAC's object type 2, LC, as raac.c takes the extradata's first byte;
    # a packet of size 0 with no AAC frames
    case('raac-zero-packet.rm',
         rm(b'raac', struct.pack('>I', 1) + bytes([2]),
            rm_packet(0, bytes(2 + 256))), '-', 'error')
    case('ac3-zero-packet.rm', rm(b'dnet', b'', rm_packet(0, bytes(256))),
         '-', 'error')

    # a second of each, the codec's tracks being as long as the tag reader
    # gives
    case('plain.nsfe', nsfe(), 'wait=44100:halt=1', 'plays')
    case('long-playlist.nsfe', nsfe(65536), 'wait=44100:halt=1',
         'as plain.nsfe')

    with open(os.path.join(out, 'cases.txt'), 'w') as f:
        f.write('\n'.join(cases) + '\n')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    make(sys.argv[1], sys.argv[2])
