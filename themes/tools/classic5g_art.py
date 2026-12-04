#!/usr/bin/env python3
"""Classic (5G)'s pictures, drawn by stock 1.3's shapes and shading: the title
bar's gradient, battery, play, pause and lock, Now Playing's bar fill and its
rating star. The tones were measured on a stock 5G's screen and are written
down here as numbers; the shapes are polygons and supersampled masks fitted
to stock's coverage. Nothing is copied from Apple's pictures.
make_classic5g_theme.py writes the theme's files from these.

Needs Pillow and numpy.
"""
import math
import numpy as np
from PIL import Image, ImageDraw

# the title bar, as 1.3's: rows 0-22 a linear gradient, row 23 its line
BAR_TOP, BAR_BOT, BAR_LINE = (247, 247, 255), (198, 203, 206), (90, 97, 107)
BAR_ROWS = 23
BAYER = np.array([0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5])


def dither565(c, x0=0, y0=0):
    """c: float RGB 0..255, (h, w, 3), its top left at screen (x0, y0): the RGB565 value the firmware's 4x4
    ordered dither (classic_power.c dither565()) picks for each pixel, expanded to 8 bits as the LCD shows it"""
    c = np.asarray(c, float)
    h, w = c.shape[:2]
    ys = (np.arange(h) + y0) & 3
    xs = (np.arange(w) + x0) & 3
    d = (2 * BAYER[ys[:, None] * 4 + xs[None, :]] + 1) * 4080
    c16 = np.round(c * 16)
    r = np.clip((c16[..., 0] * 992 + d) // 130560, 0, 31).astype(int)
    g = np.clip((c16[..., 1] * 2016 + d) // 130560, 0, 63).astype(int)
    b = np.clip((c16[..., 2] * 992 + d) // 130560, 0, 31).astype(int)
    return np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], -1).astype(np.uint8)


def grad_rows(c0, c1, n, w):
    t = np.arange(n)[:, None, None] / max(1, n - 1)
    return np.broadcast_to(np.asarray(c0, float) * (1 - t) + np.asarray(c1, float) * t, (n, w, 3))


def bar_ground(w=320, x0=0, y0=0):
    """(24, w, 3) uint8: the bar's gradient dithered as at screen (x0, y0), and its line"""
    out = np.zeros((BAR_ROWS + 1, w, 3), np.uint8)
    out[:BAR_ROWS] = dither565(grad_rows(BAR_TOP, BAR_BOT, BAR_ROWS, w), x0, y0)
    out[BAR_ROWS] = BAR_LINE
    return out


# Now Playing's bar, as 1.3's: the track's rows (grey levels), the shadow's under it, the fill's mean tones
TRACK_ROWS = [214, 222, 239, 239, 239, 222, 214, 198, 214, 231, 239, 247, 255, 255, 247]
SHADOW_ROWS = [173, 181, 198, 231, 247]
FILL_ROWS = [(82, 158, 255), (107, 174, 255), (123, 190, 255), (132, 190, 255), (123, 190, 255),
             (99, 174, 255), (74, 158, 255), (41, 142, 255), (74, 166, 255), (107, 182, 255), (123, 199, 255),
             (140, 207, 255), (148, 223, 255), (156, 231, 255), (148, 223, 255)]


import math
import numpy as np
from PIL import Image, ImageDraw


def hx(s):
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))


def tones(*hexes):
    return [hx(h) for h in hexes]


def rgba(h, w):
    return np.zeros((h, w, 4), float)


def put(a, y, x, col, alpha=1.0):
    a[y, x, :3] = col; a[y, x, 3] = alpha


def to_u8(a):
    out = np.zeros(a.shape, np.uint8)
    out[..., :3] = np.clip(np.round(a[..., :3]), 0, 255)
    out[..., 3] = np.clip(np.round(a[..., 3] * 255), 0, 255)
    return out


def mask(w, h, fn, k=8):
    m = Image.new('L', (w * k, h * k), 0)
    fn(ImageDraw.Draw(m), k)
    return np.asarray(m, float).reshape(h, k, w, k).mean(axis=(1, 3)) / 255


def poly_mask(w, h, pts, k=8):
    return mask(w, h, lambda d, k: d.polygon([(x * k, y * k) for x, y in pts], fill=255), k)


def stops(n, table):
    """table: [(t 0..1, colour)]; n rows sampled at row centres"""
    ts = np.array([t for t, _ in table]); cs = np.array([c for _, c in table], float)
    t = (np.arange(n) + 0.5) / n
    return np.stack([np.interp(t, ts, cs[:, i]) for i in range(3)], -1)


def over(img, x, y, col, a):
    """col: (h, w, 3) or a colour; a: (h, w) alpha"""
    h, w = a.shape
    reg = img[y:y + h, x:x + w].astype(float)
    c = np.asarray(col, float)
    if c.ndim == 1:
        c = np.broadcast_to(c, (h, w, 3))
    img[y:y + h, x:x + w] = np.round(reg * (1 - a[..., None]) + c * a[..., None]).astype(np.uint8)


# ---- the title bar's battery: its body 23 x 12 at x 288-310, y 5-16, the terminal 2 x 6 at x 311-312, y 8-13,
# a light line under it on row 17; inside, 21 columns x 289-309, rows 6-15 ---------------------------------------
FRAME_TOP = tones('737d94', '526173') + tones('314152') * 19 + tones('425163', '737d94')
FRAME_BOT = tones('9ca2b5', '8c9aad') + tones('848ea5') * 19 + tones('8c96ad', '9ca2b5')
FRAME_L = tones('4a5973', '4a556b', '4a5573', '525d73', '5a657b', '636d84', '636d84', '6b798c', '737d94', '73829c')
FRAME_R = tones('4a596b', '39415a', '424d63', '4a556b', '525d73', '5a657b', '5a6984', '636d84', '63718c', '7b8a9c')
TERM = [tones(a, b) for a, b in (('4a556b', '8492a5'), ('7b8694', '4a5573'), ('c6cfde', '5a657b'),
                                  ('9ca2ad', '636d84'), ('7b8694', '636d84'), ('737d94', '8c9aad'))]
GREEN_T = tones('73db39', 'b5f784', 'c6ff8c', 'a5fb63', '7be339', '63cf29', '39b208', '298e00', '298608', '39a210')
GREEN_END = tones('94e76b', 'c6fba5', 'd6ffad', 'bdfb8c', '9ceb6b', '8cdb5a', '6bc739', '5aaa31', '5aa639', '6bba42')
RED_T = tones('e73c31', 'ef7d7b', 'ef9a9c', 'ef656b', 'ef3431', 'de2821', 'ce0808', 'ad0008', '940408', 'bd0808')
EMPTY_T = tones('525563', '5a616b', '636973', '6b717b', '73798c', '7b8694', '848e9c', '8c96a5', '949ead', '9ca2b5')
SILVER_T = tones('d6dbef', 'efefff', 'f7f7f7', 'f7fbff', 'deebff', 'c6cbde', 'a5aebd', '8c96a5', '949ead', 'b5bace')
UNDER = hx('f7f7f7')
BATT_XY = (288, 5)
# the small bolt (charging, charged), fitted to stock's coverage (x 295-304, rows 4-16: a wide upper half slanting
# left, a step out to the right, a tail down to the lower left); its tone a plane, lighter at the upper left and
# darker to the lower right (green level 24.3 - 4.52 u - 7.15 v about (299.5, 10.5)), over a neutral dark ramp
SMALL_BOLT = [(298.18, 4.27), (302.56, 5.36), (300.83, 9.07), (304.47, 9.0), (296.44, 16.88), (298.1, 12.08),
              (294.72, 11.99)]
SMALL_BOLT_PLANE = (24.3, -4.52, -7.15, 299.5, 10.5)
BOLT_RAMP = tones('081008', '101410', '181c18', '212421', '292c29', '313431', '393c39', '424142', '525552')


def bolt_tone(g):
    gs = np.array([c[1] for c in BOLT_RAMP], float)
    cs = np.array(BOLT_RAMP, float)
    return np.stack([np.interp(g, gs, cs[:, i]) for i in range(3)], -1)


def battery(level=20, state=None):
    """an RGBA icon (13 x 25) for x 288, y 5: level of 20; state None, 'charging' (silver body, the bolt),
    'charged' (full green, the bolt)"""
    a = rgba(13, 25)
    for x in range(23):
        put(a, 0, x, FRAME_TOP[x]); put(a, 11, x, FRAME_BOT[x])
    for i in range(10):
        put(a, 1 + i, 0, FRAME_L[i]); put(a, 1 + i, 22, FRAME_R[i])
    for i, (c0, c1) in enumerate(TERM):
        put(a, 3 + i, 23, c0); put(a, 3 + i, 24, c1)
    for x in range(24):
        put(a, 12, x, UNDER if 0 < x < 23 else hx('e7ebef'))
    if state == 'charged':
        level = 20
    cols = 21 if level >= 20 else max(0, min(20, level))
    fill = RED_T if 0 < level <= 2 and state is None else GREEN_T
    for i in range(10):
        for x in range(21):
            if state == 'charging':
                c = SILVER_T[i]
            elif x < cols:
                c = GREEN_END[i] if cols == 21 and x in (0, 20) else fill[i]
            else:
                c = EMPTY_T[i]
            put(a, 1 + i, 1 + x, c)
    if state in ('charging', 'charged'):
        bx, by = BATT_XY
        pts = [(x - bx, y - by) for x, y in SMALL_BOLT]
        m = poly_mask(25, 13, pts, k=8)
        A, B, C, ux, vy = SMALL_BOLT_PLANE
        X, Y = np.meshgrid(np.arange(25) + bx, np.arange(13) + by)
        col = bolt_tone(A + B * (X - ux) + C * (Y - vy))
        a[..., :3] = a[..., :3] * (1 - m[..., None]) + col * m[..., None]
        a[..., 3] = np.maximum(a[..., 3], m)
    return to_u8(a)


# ---- pause and play, from stock's measured shading. Both lie in rows 5-17 from x 8.
# Pause: two bars 5 x 13 at x 8-12 and 16-20, vertical gradients measured per row for the edge columns, the
# inner columns and the centre column (stock's foot: a darker centre on row 15, a lighter one on row 16); the edges
# are a deeper, more saturated blue, the right edge lighter in the middle rows. Play: a triangle (8, 4.7),
# (21.2, 11.5), (8, 18.3), fitted to stock's edge pixels: its left column and the last whole pixel of each row
# (the rim) take per-row tones, the anti-aliased pixels beyond the rim the rim's tone at their coverage, and the
# inside a surface lightest left of the middle (x ~9-11, rows 10-12), darker toward the top, the foot and the
# point; every tone from one blue ramp measured by green ---------------------------------------------------------
PAUSE_XY = (8, 5)
PLAY_XY = (8, 5)
PAUSE_EDGE_L = tones('00308c', '0041ad', '0059ce', '0069de', '1886de', '189eef', '218eef', '219eef', '1886de',
                     '0061ce', '1061bd', '0049b5', '00419c')
PAUSE_EDGE_R = tones('00308c', '0041ad', '0059ce', '0061ce', '189eef', '18aee7', '29b6e7', '29b6e7', '189eef',
                     '1061bd', '0861c6', '0041ad', '00419c')
PAUSE_INNER = tones('00308c', '1061bd', '1879de', '218eef', '31aef7', '4acff7', '4acff7', '4acff7', '31aef7',
                    '219eef', '1886de', '1061bd', '00419c')
PAUSE_CENTRE = {8: hx('39bef7'), 10: hx('1061bd'), 11: hx('1879de')}
BLUE_RAMP = tones('00308c', '00419c', '0849ad', '0859bd', '0861d6', '1869ce', '0871de', '1879de', '1086de',
                  '218eef', '1c9eef', '29aef7', '29b6f7', '31bef7', '42cff7')
PLAY_TRI = [(8.0, 4.7), (21.2, 11.5), (8.0, 18.3)]
PLAY_AA = 1.2                     # stock's anti-aliased pixels read ~1.2 x their coverage
PLAY_LEFT = [48, 73, 89, 97, 134, 158, 158, 158, 134, 113, 89, 89, 65]      # green, rows 5-17
PLAY_RIM = [48, 65, 73, 89, 89, 89, 97, 121, 113, 113, 89, 89, 65]
PLAY_SURF = (212.6, -6.53, 2.87, -1.27, -2.31, 0.74, -16.0)   # g = a + b u + c v + d u2 + e v2 + f uv + h |v|, u = x - 11, v = y - 11


def blue(g):
    gs = np.array([c[1] for c in BLUE_RAMP], float)
    cs = np.array(BLUE_RAMP, float)
    return np.stack([np.interp(g, gs, cs[:, i]) for i in range(3)], -1)


def pause():
    a = rgba(13, 13)
    for bx in (0, 8):
        for y in range(13):
            for i in range(5):
                c = PAUSE_EDGE_L[y] if i == 0 else PAUSE_EDGE_R[y] if i == 4 else \
                    PAUSE_CENTRE.get(y, PAUSE_INNER[y]) if i == 2 else PAUSE_INNER[y]
                put(a, y, bx + i, c)
    return to_u8(a)


def play():
    """13 x 14 for (8, 5): the triangle's point reaches x 21 (anti-aliased)"""
    h, w = 13, 14
    x0, y0 = PLAY_XY
    pts = [(x - x0, y - y0) for x, y in PLAY_TRI]
    cov = poly_mask(w, h, pts, k=16)
    a = rgba(h, w)
    full = cov >= 0.75
    for y in range(h):
        xs = np.nonzero(full[y])[0]
        last = xs.max() if len(xs) else 0
        for x in range(w):
            if cov[y, x] <= 0.02:
                continue
            sx, sy = x0 + x, y0 + y
            if x == 0:
                g = PLAY_LEFT[y]
            elif x >= last:
                g = PLAY_RIM[y]
            else:
                A, B, C, D, E, F, H = PLAY_SURF
                u, v = sx - 11, sy - 11
                g = A + B * u + C * v + D * u * u + E * v * v + F * u * v + H * abs(v)
            a[y, x, :3] = blue(g)
            a[y, x, 3] = 1.0 if x <= last else min(1.0, PLAY_AA * cov[y, x])
    return to_u8(a)


# ---- the Hold lock, from stock's measured geometry and shading: 10 x 14 at x 27-36, rows
# 4-17. The shackle the band between two rounded arches open at the foot (outer x 28.2-35.8 from y 3.9, corners
# r 3.6; inner x 30.0-34.0 from y 5.4, corners r 1.5; fitted to stock's coverage), down to the body at y 9: 1 px
# dark legs with their outer pixels anti-aliased and a 4 px opening. The body rows 9-16: a darker top row, a light
# line on row 10, then a surface lighter at the upper left and darker to the lower right, lighter again in the
# inner right column and the last inner row; its edge columns darker, its foot row darkest; a light line under it
# on row 17. Tones come from one measured grey ramp (by green), dithered to RGB565 as the title bar is ----------
LOCK_XY = (27, 4)
GREY_RAMP = tones('182021', '292c31', '313839', '393c42', '39414a', '424952', '4a4d52', '525963', '5a616b',
                  '63656b', '8c8e94', '8c96a5', '9ca2a5', 'adb2b5')
SHACKLE = dict(outer=(28.2, 35.8, 3.9, 3.6), inner=(30.0, 34.0, 5.4, 1.5), g_top=0x41, g_low=0x38)
# the body's green level: edge columns from 0x3c (row 10) to 0x2c (row 15), the right 4 darker; row 9 0x4d;
# row 10 0x96 (its ends 0x92); the inner surface g = a + b*u + c*v + d*u*v + e*v*v, u = x - 31.5, v = y - 13 (screen),
# + RIM in the inner right column, + LOW on row 15; row 16 0x20, its ends 0x36; row 17 0x9e, its ends 0xb2
LOCK_EDGE = (0x3c, 0x2c, -4)
LOCK_SURF = (79.6, -2.58, -11.3, 0.15, -1.91)
LOCK_RIM, LOCK_LOW = 13.9, 21.9


def grey(g):
    """the measured grey ramp's colour for a green level"""
    gs = np.array([c[1] for c in GREY_RAMP], float)
    cs = np.array(GREY_RAMP, float)
    return np.stack([np.interp(g, gs, cs[:, i]) for i in range(3)], -1)


def dither_at(c, x0, y0):
    return dither565(c, x0, y0).astype(float)


def lock():
    x0, y0 = LOCK_XY
    h, w = 14, 10
    g = np.zeros((h, w)); a = np.zeros((h, w))
    # the shackle, supersampled
    k = 8
    ys = (np.arange(h * k) + 0.5) / k + y0
    xs = (np.arange(w * k) + 0.5) / k + x0
    X, Y = np.meshgrid(xs, ys)
    S = SHACKLE

    def arch(x0, x1, top, r):
        cx = np.clip(X, x0 + r, x1 - r)
        return (X >= x0) & (X <= x1) & (Y >= top) & (np.hypot(X - cx, np.minimum(Y - (top + r), 0)) <= r)
    band = arch(*S['outer']) & ~arch(*S['inner']) & (Y < 9)
    cover = band.reshape(h, k, w, k).mean(axis=(1, 3))
    ty = np.clip((np.arange(h) + y0 - 4) / 4.0, 0, 1)[:, None]
    g = np.where(cover > 0, S['g_top'] + (S['g_low'] - S['g_top']) * ty, 0)
    a = cover.copy()
    # the body
    e0, e1, er = LOCK_EDGE
    A, B, C, D, E = LOCK_SURF
    for sy in range(9, 18):
        iy = sy - y0
        for ix in range(w):
            sx = x0 + ix
            edge = ix in (0, w - 1)
            if sy == 9:
                v = 0x4d
            elif sy == 10:
                v = (0x3c if edge else (0x92 if ix in (1, w - 2) else 0x96))
            elif sy == 16:
                v = 0x36 if edge else 0x20
            elif sy == 17:
                v = 0xb2 if edge else 0x9e
            elif edge:
                v = e0 + (e1 - e0) * (sy - 10) / 5.0 + (er if ix == w - 1 else 0)
            else:
                u, vv = sx - 31.5, sy - 13
                v = A + B * u + C * vv + D * u * vv + E * vv * vv + (LOCK_RIM if sx == 35 else 0) + \
                    (LOCK_LOW if sy == 15 else 0)
            g[iy, ix] = v; a[iy, ix] = 1.0
    col = dither_at(grey(g), x0, y0)
    out = rgba(h, w)
    out[..., :3] = col; out[..., 3] = a
    return to_u8(out)


# ---- Now Playing's bar fill: stock repeats a tile 16 px wide from the fill's left end; per
# row a wave along x, light at the tile's column 0, dark at column 8. Measured per row (rows 186-200): the
# red and green swing of a 16 px cosine fitted to it (R, G; blue stays 255). The tile: the rows' mean tones
# (FILL_ROWS) plus that cosine --------------------------------------------------------------------
FILL_PERIOD = 16
FILL_SWING = [(1.6, 9.4), (4.3, 6.2), (7.7, 2.7), (10.1, 4.4), (9.8, 4.3), (11.8, 5.2), (13.7, 6.8), (15.3, 7.8),
              (15.8, 9.6), (12.9, 8.2), (11.7, 9.2), (11.8, 7.8), (11.0, 8.5), (11.7, 8.0), (11.4, 8.3)]


def fill_tile(fill_rows):
    """(15, 16, 3) float: the tile the theme's progress bar image would repeat"""
    p = np.arange(FILL_PERIOD)
    w = np.cos(2 * np.pi * p / FILL_PERIOD)
    out = np.zeros((len(fill_rows), FILL_PERIOD, 3))
    for y, (c, (ar, ag)) in enumerate(zip(fill_rows, FILL_SWING)):
        out[y, :, 0] = c[0] + ar * w
        out[y, :, 1] = c[1] + ag * w
        out[y, :, 2] = c[2]
    return np.clip(out, 0, 255)


# ---- the rating star (stock's five stars are one bitmap), drawn at (x, y) in its 33 x 31 cell.
# Its shape fitted to stock's coverage: a five-point star about (16.5, 17.4) of the cell, outer radius 16.5, inner
# 0.40 of it (a little thicker than a regular star's 0.38), stretched 4 % across and 2.5 % down, its top point
# 1.2 px higher. Its body a vertical gradient through
# ten blues measured from it, lightest in the top arm (rows 4-7), mid blue at the side arms' top edge, deep
# blue at the feet, smooth; then quantised to the 15 colours of stock's interior by serpentine Floyd-Steinberg
# error diffusion, which gives stock's fine irregular grain (an ordered matrix gave a visible grid). The rim, its
# last whole pixels, 4.5 palette steps darker, diffused with the body; the anti-aliased edge the rim's smooth
# tone at its coverage. No highlight stripe ---------------------------------------------------------------------
STAR_CENTRE, STAR_R, STAR_RATIO = (16.48, 17.37), 16.48, 0.404
STAR_SX, STAR_SY, STAR_APEX, STAR_AA = 1.04, 1.025, 1.16, 1.0
STAR_PAL = tones('0830c6', '1020ad', '1841ce', '1859de', '2169de', '2179de', '298eef', '399eef', '39a6ef',
                 '42bef7', '4acfff')
STAR_LEVEL = [(3, 9), (4, 10), (7, 10), (8, 9), (11, 8.2), (13, 7), (19, 4), (22, 3), (24, 2), (25, 2), (28, 1),
              (30, 0.5)]                      # (row of the cell, palette level), linear between
STAR_RIM = 4.5
STAR_FS_PAL = tones('0830c6', '1020ad', '1841ce', '1859de', '1861de', '2169de', '2179de', '298eef', '3951ce',
                    '3961d6', '399eef', '39a6ef', '42bef7', '4acfff', '52cfff')     # stock's interior, measured
STAR_NOISE, STAR_SEED = 5.0, 5    # a faint grain in the smooth star (lightness std, 8-bit), fixed seed: it
#                                  breaks diffusion's regular patterns on the flat rows; 5 matches stock's grain


def star_points(cx, cy, r_out, r_in):
    p = []
    for i in range(10):
        r = r_out if i % 2 == 0 else r_in
        t = -math.pi / 2 + i * math.pi / 5
        p.append((cx + r * math.cos(t), cy + r * math.sin(t)))
    return p


INSET_SIGN = 1


def inset(pts, d):
    """the polygon's edges moved d inward (counter-clockwise on screen: its interior to the right of each edge)"""
    n = len(pts)
    lines = []
    for i in range(n):
        (x0, y0), (x1, y1) = pts[i], pts[(i + 1) % n]
        ex, ey = x1 - x0, y1 - y0
        L = math.hypot(ex, ey)
        nx, ny = -ey / L, ex / L
        lines.append(((x0 + nx * d * INSET_SIGN, y0 + ny * d * INSET_SIGN), (ex, ey)))
    out = []
    for i in range(n):
        (p0, e0), (p1, e1) = lines[i - 1], lines[i]
        den = e0[0] * e1[1] - e0[1] * e1[0]
        t = ((p1[0] - p0[0]) * e1[1] - (p1[1] - p0[1]) * e1[0]) / den
        out.append((p0[0] + t * e0[0], p0[1] + t * e0[1]))
    return out


def smooth_level(level):
    pal = np.array(STAR_PAL, float)
    lv = np.clip(level, 0, len(pal) - 1)
    lo = np.floor(lv).astype(int); hi = np.minimum(lo + 1, len(pal) - 1)
    t = (lv - lo)[..., None]
    return pal[lo] * (1 - t) + pal[hi] * t


def diffuse(col, where, pal):
    """serpentine Floyd-Steinberg: col (h, w, 3) float quantised to pal where 'where'; the error goes to the
    neighbours that are also quantised"""
    pal = np.asarray(pal, float)
    c = col.copy()
    out = col.copy()
    h, w = where.shape
    for y in range(h):
        xs = range(w) if y % 2 == 0 else range(w - 1, -1, -1)
        d = 1 if y % 2 == 0 else -1
        for x in xs:
            if not where[y, x]:
                continue
            q = pal[np.argmin(((pal - c[y, x]) ** 2).sum(-1))]
            out[y, x] = q
            e = c[y, x] - q
            for dx, dy, k in ((d, 0, 7), (-d, 1, 3), (0, 1, 5), (d, 1, 1)):
                xx, yy = x + dx, y + dy
                if 0 <= xx < w and yy < h and where[yy, xx]:
                    c[yy, xx] += e * k / 16
    return out


def star(img, x, y, w=33, h=31):
    cx, cy = STAR_CENTRE
    pts = [(cx + (px - cx) * STAR_SX, cy + (py - cy) * STAR_SY)
           for px, py in star_points(cx, cy, STAR_R, STAR_R * STAR_RATIO)]
    pts[0] = (pts[0][0], pts[0][1] - STAR_APEX)
    cov = np.minimum(1.0, poly_mask(w, h, pts, k=8) * STAR_AA)
    full = cov >= 0.9
    pad = np.pad(cov, 1)
    nb_min = np.minimum.reduce([pad[:-2, 1:-1], pad[2:, 1:-1], pad[1:-1, :-2], pad[1:-1, 2:]])
    rim = full & (nb_min < 0.5)
    rows = np.arange(h)
    lvl = np.interp(rows, [r for r, _ in STAR_LEVEL], [v for _, v in STAR_LEVEL])[:, None].repeat(w, 1)
    lvl = np.where(full & ~rim, lvl, lvl - STAR_RIM)
    rng = np.random.default_rng(STAR_SEED)
    base = smooth_level(lvl) + rng.normal(0, STAR_NOISE, (h, w))[..., None]
    col = diffuse(base, full, STAR_FS_PAL)
    a = np.where(full, 1.0, cov)
    over(img, x, y, col, a)


# ---- a list row's chevron, in stock's 7 x 11 box: two strokes 2.3 px wide meeting at the right, supersampled ----
CHEVRON_W, CHEVRON_H = 7, 11


def chevron(k=12):
    """(11, 7) float: its coverage"""
    w, h = CHEVRON_W, CHEVRON_H
    im = Image.new('L', (w * k, h * k), 0)
    d = ImageDraw.Draw(im)
    s = 2.3 * k
    pts = [(0.9 * k, 0.9 * k), (w * k - 1.6 * k, h * k / 2), (0.9 * k, h * k - 0.9 * k)]
    d.line(pts, fill=255, width=int(s), joint='curve')
    return np.asarray(im.resize((w, h), Image.BOX), dtype=float) / 255
