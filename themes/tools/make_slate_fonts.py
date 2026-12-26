#!/usr/bin/env python3
"""Glossy Slate's fonts for RockWheel, from the theme's own:

    themes/tools/make_slate_fonts.py <GlossySlate's .rockbox/fonts>

GlossySlate's text fonts (Liberation Sans 2, SIL Open Font License 1.1, their
text GlossySlate-OFL.txt) have Latin, Greek and Cyrillic. The letters they lack
of the languages RockWheel speaks, Vietnamese, Hebrew, Arabic and Thai, and the
rest of the punctuation are put in from the theme's Inter fonts of the nearest
size (merge_fonts.py made those), on the same baseline. What neither has is of
no width, which the firmware draws from Unifont: the ideographs and Hangul, as
in Zune. The clock's, the date's and the settings' tiles' fonts are copied."""
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from merge_fonts import Fnt, repack  # noqa: E402

FONTS = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                     "..", "fonts", ".rockbox", "fonts")
# each with the Inter font its other letters are from
TEXT = {
    "14-GlossySlate-Bold11": "14-Inter-Bold",
    "16-GlossySlate-Bold12": "14-Inter-Bold",
    "16-GlossySlate-Bold13": "14-Inter-Bold",
    "16-GlossySlate-Regular13": "14-Inter-Medium",
    "20-GlossySlate-Bold17": "18-Inter-Bold",
    "24-GlossySlate-Bold14": "17-Inter-Bold",
}
COPIED = ("46-GlossySlate-Day46.fnt", "70-GlossySlate-Clock58.fnt",
          "113-GlossySlate-Tiles.fnt", "GlossySlate-OFL.txt")
# not the ideographs, the kana and Hangul
OTHER = ((0x0020, 0x2FFF), (0xFB00, 0xFDFF), (0xFE70, 0xFEFF))


def merge(own, inter):
    glyphs = {}
    for lo, hi in OTHER:
        for c in range(lo, hi + 1):
            if own.has(c):
                glyphs[c] = own.glyph(c)
            elif inter.has(c):
                bits, w, _ = repack(inter, c, own.height, own.ascent)
                glyphs[c] = bits, w
    last = max(glyphs)
    bits, offsets, widths = bytearray(), [], bytearray()
    for c in range(own.first, last + 1):
        g, w = glyphs.get(c, (b"", 0))
        offsets.append(len(bits) if w else 0)
        widths.append(w)
        bits += g
    count = last - own.first + 1
    # long offsets, as firmware/font.c tells them: by the bits' size
    bits = bits.ljust(0xFFDC, b"\0")
    out = bytearray(b"RB12" + struct.pack("<4H", max(widths), own.height, own.ascent, 1)
                    + struct.pack("<6I", own.first, own.default, count, len(bits),
                                  count, count))
    out += bits
    out += b"\0" * (-len(out) & 3)
    out += struct.pack("<%dI" % count, *offsets) + widths
    return bytes(out), len(glyphs)


def main():
    source = sys.argv[1]
    for name, inter in TEXT.items():
        data, n = merge(Fnt(os.path.join(source, name + ".fnt")),
                        Fnt(os.path.join(FONTS, inter + ".fnt")))
        with open(os.path.join(FONTS, name + ".fnt"), "wb") as f:
            f.write(data)
        print("%-26s %5d glyphs, %d bytes" % (name, n, len(data)))
    for name in COPIED:
        shutil.copyfile(os.path.join(source, name), os.path.join(FONTS, name))


if __name__ == "__main__":
    main()
