#!/usr/bin/env python3
"""Updating Library's sign, shown on its screen as each theme's USB screen
is drawn (apps/gui/usb_screen.c library_screen_show(),
apps/gui/classic_power.c): two eighth notes joined by a beam inside two
refresh arrows, our own drawing (plans 2.3, updating-library-screen,
candidate A), each drawn at its screen's size from the same geometry, never
scaled as pixels:

    python3 themes/tools/make_library_signs.py

writes apps/gui/library_signs.h:
- Classic's: in black on its USB screen's orange disc, as the dock
  connector, the arrows a band cut square, the note solid, with the lit
  line over the upper arrow that the car has over its roof; for the
  Video's disc and the photo's. Classic (5G)'s screen draws the Video's on
  the same disc.
- Modern's: in its quiet grey, the arrows a line with round ends as its USB
  sign's outline, the note solid; one mask on the Video and the iPod photo,
  as all of Modern's glyphs.
- Neo's and Dieter's: the arrows of each one's USB sign, the very mask its
  own generator made (apps/gui/neo_usb_glyphs.h, dieter_glyphs.h: made
  anew here when those change), with the note inside them; Neo's solid,
  drawn by rows in the note's two tones as its USB sign, 84 x 84 on both
  screens; Dieter's in its sync sign's ink line, on that sign's canvas, on
  the Video and on the photo.

The note is the tallest that keeps clear of the arrows by the theme's gap,
up to a height: Neo's, whose arrowheads reach into the ring, moved from the
middle to where the opening is widest. The masks are in Rockbox's alpha
format, as an anti-aliased font's glyphs: 4 bits a pixel from 0 opaque to
15 clear, the low nibble first, the rows running on without padding,
coverage measured on 8 x 8 samples a pixel. They carry no colour: the
firmware draws them in each look's own. No picture of Apple's is used.

Needs numpy and Pillow.
"""
import math
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_car_signs as CS  # noqa: E402
import make_classic_charge as MCC  # noqa: E402

GUI = os.path.join(HERE, '..', '..', 'apps', 'gui')
SS = 8


# ---- shapes as signed distances (negative inside), sampled at SS x SS a pixel ----------------------------------
def grid(w, h, ox, oy):
    ys = (np.arange(h * SS) + 0.5) / SS - oy
    xs = (np.arange(w * SS) + 0.5) / SS - ox
    return np.meshgrid(xs, ys)


def down(inside, w, h):
    a = inside.reshape(h, SS, w, SS).mean(axis=(1, 3))
    return np.round(a * 15) / 15


def sd_ellipse(X, Y, cx, cy, rx, ry, rot):
    """about the distance to a turned ellipse, near enough at its edge"""
    c, s = math.cos(rot), math.sin(rot)
    u = (X - cx) * c + (Y - cy) * s
    v = -(X - cx) * s + (Y - cy) * c
    return (np.hypot(u / rx, v / ry) - 1) * min(rx, ry)


def sd_arc(X, Y, r, a0, a1, w, round_ends):
    """a line w wide along the circle of radius r about (0, 0) from angle a0 to a1, clockwise on the
    screen (y down); its ends round, or cut square along the radii"""
    on = np.mod(np.arctan2(Y, X) - a0, 2 * math.pi) <= a1 - a0
    band = np.abs(np.hypot(X, Y) - r) - w / 2
    if round_ends:
        e0 = np.hypot(X - r * math.cos(a0), Y - r * math.sin(a0))
        e1 = np.hypot(X - r * math.cos(a1), Y - r * math.sin(a1))
        return np.where(on, band, np.minimum(e0, e1) - w / 2)
    # off the arc: outside the half-planes the radii at its ends bound
    out0 = -(X * -math.sin(a0) + Y * math.cos(a0))
    out1 = X * -math.sin(a1) + Y * math.cos(a1)
    return np.where(on, band, np.maximum(band, np.minimum(out0, out1)))


def arrowhead(r, a, s, length):
    """a triangle at the point at angle a of the circle of radius r, pointing on clockwise: its base
    across the circle 2 s wide, its tip length ahead"""
    ex, ey = r * math.cos(a), r * math.sin(a)
    tx, ty = -math.sin(a), math.cos(a)
    nx, ny = math.cos(a), math.sin(a)
    return [(ex + tx * length, ey + ty * length), (ex + nx * s, ey + ny * s), (ex - nx * s, ey - ny * s)]


def arrows(X, Y, r, w, s, length, span, round_ends):
    """two arcs from 0.25 and pi + 0.25 rad, each ending in an arrowhead, as Dieter's sync sign"""
    d = np.full(X.shape, np.inf)
    for a0 in (0.25, math.pi + 0.25):
        d = np.minimum(d, sd_arc(X, Y, r, a0, a0 + span, w, round_ends))
        d = np.minimum(d, CS.sd_poly(X, Y, arrowhead(r, a0 + span, s, length)))
    return d


def note(X, Y, cx, cy, h, line=None):
    """two eighth notes joined by a beam, h tall, their box's middle on (cx, cy): the heads low on the
    left and a little higher on the right, the stems up from the heads' right sides, the beam rising
    to the right. Solid (line None): turned oval heads, the stems 0.13 and the beam 0.30 of half the
    height. Else in a line that wide: round heads, the stems that line, the beam 1.2 of it"""
    u = h / 2.0
    cx += 0.19 * u
    lx, rx = cx - 0.36 * u, cx + 0.50 * u          # the stems' right edges
    ly, ry = cy + 0.66 * u, cy + 0.52 * u          # the heads' middles
    top_l, top_r = cy - 0.70 * u, cy - 0.86 * u    # the beam's top edge at the stems
    if line is None:
        stem, beam = 0.13 * u, 0.30 * u
        hx, hy, rot = 0.30 * u, 0.22 * u, -0.38
        parts = [sd_ellipse(X, Y, lx - hx * 0.78, ly, hx, hy, rot),
                 sd_ellipse(X, Y, rx - hx * 0.78, ry, hx, hy, rot),
                 CS.sd_poly(X, Y, [(lx - stem, top_l), (lx, top_l), (lx, ly), (lx - stem, ly)]),
                 CS.sd_poly(X, Y, [(rx - stem, top_r), (rx, top_r), (rx, ry), (rx - stem, ry)]),
                 CS.sd_poly(X, Y, [(lx - stem, top_l), (rx, top_r), (rx, top_r + beam),
                                   (lx - stem, top_l + beam)])]
    else:
        stem, beam, hr = line, 1.2 * line, 0.24 * u
        sx_l, sx_r = lx - stem / 2, rx - stem / 2
        parts = [np.hypot(X - (lx - hr), Y - ly) - hr,
                 np.hypot(X - (rx - hr), Y - ry) - hr,
                 CS.seg_dist(X, Y, (sx_l, top_l + beam / 2), (sx_l, ly)) - stem / 2,
                 CS.seg_dist(X, Y, (sx_r, top_r + beam / 2), (sx_r, ry)) - stem / 2,
                 CS.seg_dist(X, Y, (sx_l, top_l + beam / 2), (sx_r, top_r + beam / 2)) - beam / 2]
    return np.minimum.reduce(parts)


def grown(cov, g):
    """the pixels with any ink of a mask, grown by g pixels round"""
    ink = cov > 0
    out = np.zeros_like(ink)
    for dy in range(-g, g + 1):
        for dx in range(-g, g + 1):
            if dx * dx + dy * dy <= g * g:
                out |= np.roll(np.roll(ink, dy, axis=0), dx, axis=1)
    return out


def fit_note(size, ring, gap, hmax, line=None, room=0.0):
    """the tallest note, to a quarter pixel and no taller than hmax, whose ink is gap pixels clear
    of the ring's (a mask size x size); its middle the canvas's, or moved by up to room pixels in
    half-pixel steps, the nearest the middle of the tallest. Its mask"""
    X, Y = grid(size, size, size / 2.0, size / 2.0)
    keep = grown(ring, gap)
    steps = np.arange(-room, room + 0.25, 0.5) if room else [0.0]
    best = None
    for cy in steps:
        for cx in steps:
            lo, hi = 8.0, hmax + 0.25
            while hi - lo > 0.25:
                m = (lo + hi) / 2
                if np.any(keep & (down(note(X, Y, cx, cy, m, line) <= 0, size, size) > 0)):
                    hi = m
                else:
                    lo = m
            key = (lo, -(cx * cx + cy * cy))
            if best is None or key > best[0]:
                best = (key, cx, cy)
    (h, _), cx, cy = best
    return down(note(X, Y, cx, cy, h, line) <= 0, size, size), h


# ---- the USB signs the arrows are taken from ----------------------------------------------------------------
def header_mask(name, array, wdef, hdef, screen=None):
    """a mask of a generated header in apps/gui, for screen 'photo' or 'video' where it has one of
    each (#ifdef UI_220X176 ... #else ... #endif): coverage 0..1"""
    text = open(os.path.join(GUI, name)).read()
    if screen:
        head, _, rest = text.partition('#ifdef UI_220X176')
        photo, _, video = rest.partition('\n#else')
        text = photo if screen == 'photo' else video
    w = int(re.search(r'#define %s (\d+)' % wdef, text).group(1))
    h = int(re.search(r'#define %s (\d+)' % hdef, text).group(1))
    body = re.search(r'static const unsigned char %s\[\] = \{(.*?)\};' % array, text, re.S).group(1)
    data = [int(v, 16) for v in re.findall(r'0x([0-9a-fA-F]{2})', body)]
    n = np.array([(data[i >> 1] >> ((i & 1) * 4)) & 15 for i in range(w * h)], float)
    return (15 - n.reshape(h, w)) / 15


# ---- each theme's ---------------------------------------------------------------------------------------------
def classic_sign(r):
    """on the disc of radius r, from its middle (a pixel corner): the ink, and the light line over
    the upper arrow (its top row moved up a pixel, less the arrow, over the sign's top rows) at 0.8,
    each as (dx, dy, mask). The arrows' line 6 px on the Video's disc, the heads 19 across and 10
    long, each arc 2.25 rad; on the photo's the same by r / 47, the line 4"""
    k = r / 47.0
    size = 2 * int(math.ceil(33 * k))
    w = 6.0 if r >= 40 else 4.0
    ring_r, s, length = 26.0 * k, 9.5 * k, 10.0 * k
    X, Y = grid(size, size, size / 2.0, size / 2.0)
    ring = down(arrows(X, Y, ring_r, w, s, length, 2.25, False) <= 0, size, size)
    sign, _ = fit_note(size, ring, 3 if r >= 40 else 2, 34.0 * k)
    ink = np.maximum(ring, sign)
    lit = np.clip(np.roll(ring, -1, axis=0) - ink, 0, 1)
    lit *= (np.arange(size)[:, None] - size / 2.0 < -(ring_r - 2))
    out = []
    for a in (ink, np.round(lit * 0.8 * 15) / 15):
        x0, y0, x1, y1 = CS.ink_box(a)
        out.append((x0 - size // 2, y0 - size // 2, a[y0:y1, x0:x1]))
    return out


def modern_sign():
    """the arrows a line of 4 with round ends on a circle of 31, the heads 16 across and 8.5 long,
    each arc 2.35 rad; the note solid, 4 clear of them, up to 40 tall. Its ink's box"""
    size = 74
    X, Y = grid(size, size, size / 2.0, size / 2.0)
    ring = down(arrows(X, Y, 31.0, 4.0, 8.0, 8.5, 2.35, True) <= 0, size, size)
    sign, _ = fit_note(size, ring, 4, 40.0)
    a = np.maximum(ring, sign)
    x0, y0, x1, y1 = CS.ink_box(a)
    return a[y0:y1, x0:x1]


def neo_sign():
    """its USB sign's arrows with the note, solid, 2 clear of them: as tall as the opening between
    the arrowheads allows (coordinator 2026-12-05), its middle moved by up to 5 to where that is"""
    ring = header_mask('neo_usb_glyphs.h', 'neo_usb_usb_alpha', 'NEO_USB_USB_W', 'NEO_USB_USB_H')
    sign, h = fit_note(ring.shape[0], ring, 2, 48.0, room=5.0)
    return np.maximum(ring, sign), h


def dieter_sign(screen):
    """its USB sign's arrows with the note in their line (4 on the Video, 3 on the photo), 5 or 4
    clear of them, up to 40 or 30 tall; on that sign's canvas"""
    ring = header_mask('dieter_glyphs.h', 'dieter_usb_alpha', 'DIETER_USB_W', 'DIETER_USB_H', screen)
    video = screen == 'video'
    sign, _ = fit_note(ring.shape[0], ring, 5 if video else 4, 40.0 if video else 30.0,
                       line=4.0 if video else 3.0)
    return np.maximum(ring, sign)


# ---- the header -----------------------------------------------------------------------------------------------
HEAD = '/* Made by themes/tools/make_library_signs.py: made anew, not edited.'


def screen_part(out, screen):
    a = dieter_sign(screen)
    x0, y0, x1, y1 = CS.ink_box(a)
    out.append('/* Dieter\'s: its ink\'s box at DIETER_LIB_X, _Y of a square canvas of')
    out.append('   DIETER_LIB_CANVAS, its USB sign\'s, which the screen places as that sign */')
    out.append('#define DIETER_LIB_CANVAS %d' % a.shape[0])
    out.append('#define DIETER_LIB_X %d' % x0)
    out.append('#define DIETER_LIB_Y %d' % y0)
    CS.mask_out(out, 'dieter_lib', a[y0:y1, x0:x1])
    r = (MCC.PHOTO if screen == 'photo' else MCC.VIDEO)['disc']['r']
    (ix, iy, ink), (lx, ly, lit) = classic_sign(r)
    out.append('/* Classic\'s on the disc of radius %d: its ink at CLASSIC_LIB_DX, _DY from' % r)
    out.append('   the disc\'s middle, in the connector\'s black, and the light line over the')
    out.append('   upper arrow, the disc\'s colour lit by it as the connector\'s tip is */')
    out.append('#define CLASSIC_LIB_DISC_R %d' % r)
    out.append('#define CLASSIC_LIB_DX %d' % ix)
    out.append('#define CLASSIC_LIB_DY %d' % iy)
    CS.mask_out(out, 'classic_lib', ink)
    out.append('#define CLASSIC_LIB_LIT_DX %d' % lx)
    out.append('#define CLASSIC_LIB_LIT_DY %d' % ly)
    CS.mask_out(out, 'classic_lib_lit', lit)


def main():
    out = [HEAD,
           '   Updating Library\'s sign on its screen (usb_screen.c, classic_power.c):',
           '   two eighth notes inside two refresh arrows, in each theme\'s',
           '   construction. The masks in Rockbox\'s alpha format (4 bits from 0',
           '   opaque to 15 clear, low nibble first, rows run on), drawn in each',
           '   look\'s own colours */',
           '#ifdef UI_220X176']
    screen_part(out, 'photo')
    out.append('#else')
    screen_part(out, 'video')
    out.append('#endif')
    CS.mask_out(out, 'modern_lib', modern_sign(),
                'Modern\'s, one mask on both screens, its ink\'s box, in the quiet grey')
    neo, h = neo_sign()
    CS.mask_out(out, 'neo_lib', neo,
                'Neo\'s, its USB sign\'s canvas, drawn in its place by rows in the note\'s two tones')
    CS.write('library_signs.h', out)
    print('library_signs.h written; Neo\'s note %.2f px tall' % h)


if __name__ == '__main__':
    main()
