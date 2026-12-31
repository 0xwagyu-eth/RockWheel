#!/usr/bin/env python3
"""Makes Papaya's fonts from Google Sans Flex, with its corners round (its ROND
axis at 100), and Inter for the Greek and Cyrillic it hasn't. Both are under
the SIL Open Font License 1.1 (themes/fonts/.rockbox/fonts/Papaya-OFL.txt, OFL.txt).

    themes/tools/make_papaya_fonts.py <google-sans-flex> <inter>

Each folder is the "files" one of the npm package of the font's name in
@fontsource-variable, 6.0.2. Needs FreeType, a C compiler and python3 with
fontTools and brotli.
"""
import glob
import os
import subprocess
import sys
import tempfile

from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
OUT = os.path.join(HERE, "..", "fonts", ".rockbox", "fonts")

# name, height in pixels, weight, width, Inter's weight
FONTS = [
    ("Papaya-Small", 13, 500, 100, 500),
    ("Papaya-List", 17, 550, 100, 600),
    ("Papaya-Title", 21, 700, 100, 700),
    ("Papaya-Poster", 27, 1000, 82, 900),
]
LAST = 9839     # up to U+266F, as the other themes' fonts


def wanted(c):
    return 32 <= c <= LAST


def instance(path, axes):
    font = TTFont(path)
    have = {a.axisTag for a in font["fvar"].axes}
    return instantiateVariableFont(font, {k: v for k, v in axes.items() if k in have})


def build(gsf, inter, px, weight, width, inter_weight, out):
    axes = dict(opsz=min(max(px, 6), 144), wdth=width, wght=weight, ROND=100, slnt=0)
    base = instance(os.path.join(gsf, "google-sans-flex-latin-full-normal.woff2"), axes)
    upm = base["head"].unitsPerEm
    glyf, hmtx = base["glyf"], base["hmtx"]
    order = base.getGlyphOrder()
    cmap = {c: g for c, g in base.getBestCmap().items() if wanted(c)}
    others = [(p, axes) for p in sorted(glob.glob(os.path.join(gsf, "*-full-normal.woff2")))
              if any(k in p for k in ("latin-ext", "vietnamese", "math", "symbols"))]
    others += [(p, dict(wght=inter_weight, opsz=14)) for p in
               sorted(glob.glob(os.path.join(inter, "inter-*-standard-normal.woff2")))]
    for path, at in others:
        font = instance(path, at)
        glyphs, scale = font.getGlyphSet(), upm / font["head"].unitsPerEm
        for c, name in font.getBestCmap().items():
            if not wanted(c) or c in cmap:
                continue
            pen = TTGlyphPen(None)
            glyphs[name].draw(TransformPen(DecomposeTo(pen, glyphs), (scale, 0, 0, scale, 0, 0)))
            new = "u%04X" % c
            glyf[new] = pen.glyph()
            hmtx[new] = (round(font["hmtx"][name][0] * scale), 0)
            cmap[c] = new
    for name in glyf.keys():
        glyf[name].recalcBounds(glyf)
    for name in glyf.keys():
        hmtx[name] = (hmtx[name][0], getattr(glyf[name], "xMin", 0) or 0)
    for table in base["cmap"].tables:
        table.cmap = {c: g for c, g in cmap.items() if c < 0x10000}
    for tag in ("GSUB", "GPOS", "GDEF", "STAT", "HVAR", "MVAR", "avar", "vmtx", "vhea"):
        if tag in base:
            del base[tag]
    base.flavor = None
    base.save(out)
    return len(order), len(cmap)


class DecomposeTo(DecomposingRecordingPen):
    """components drawn as contours into the pen given"""
    def __init__(self, pen, glyphs):
        super().__init__(glyphs)
        self.pen = pen

    def __getattribute__(self, name):
        if name in ("moveTo", "lineTo", "curveTo", "qCurveTo", "closePath", "endPath"):
            return getattr(object.__getattribute__(self, "pen"), name)
        return object.__getattribute__(self, name)


def main():
    gsf, inter = sys.argv[1:3]
    with tempfile.TemporaryDirectory() as tmp:
        ft = subprocess.check_output(["pkg-config", "--cflags", "--libs", "freetype2"],
                                     text=True).split()
        tool = os.path.join(tmp, "convttf")
        subprocess.check_call(["cc", "-std=c99", "-O2", os.path.join(ROOT, "tools", "convttf.c")]
                              + ft + ["-lm", "-o", tool])
        for name, px, weight, width, inter_weight in FONTS:
            ttf = os.path.join(tmp, name + ".ttf")
            print(name, build(gsf, inter, px, weight, width, inter_weight, ttf))
            subprocess.check_call([tool, "-s", "32", "-l", str(LAST), "-w", "-A", "-p", str(px),
                                   "-o", os.path.join(OUT, name + ".fnt"), ttf],
                                  stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
