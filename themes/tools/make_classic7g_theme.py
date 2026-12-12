#!/usr/bin/env python3
"""Classic (7G), a stock iPod classic's look with firmware 2.0.5 on the iPod
Video, in Classic's Inter: its skins and pictures, all of them made here,
never edited by hand.

    python3 themes/tools/make_classic7g_theme.py [--natural-earth <folder>]

writes themes/Classic-7G/.rockbox: wps/Classic-7G.sbs (the title bar over
every list, and the main menu's pane), .wps (Now Playing) and .fms (the
radio's screen), backdrops/Classic7G_bd.bmp and the pictures in
wps/Classic-7G; and
apps/gui/classic7g_glyphs.h, the lists' chevron, which line.c draws;
apps/gui/classic7g_hint_art.h, the hints' band's ground, which list.c draws;
and
apps/gui/classic7g_clock.h, the Extras clock's hands, which
skin_engine/pane_clock.c draws; apps/gui/classic7g_bar_art.h, Cover Flow's
title bar, which classic5g_power.c draws; apps/gui/classic7g_settings_art.h,
Brightness's, Volume Limit's and About's dark title bar, ground and the box of
the first two, which classic5g_power.c, brightness_strip.c and volume_limit.c
draw (classic7g_settings.py).

The places and colours are measured on a stock iPod classic's screens with
2.0.5 (the radio pane's partly on the owner's photos of its screen); the drawings are ours (classic7g_art.py and the pane's icons,
classic7g_note.py, classic7g_photos.py, classic7g_radio.py,
classic7g_shuffle.py, classic7g_extras.py and Now Playing's signs,
classic7g_np.py). The Settings pane's logo is the one of Classic's About
Backdrop, moved onto this pane's ground, and so is About's (About Logo.bmp),
at stock's size on About's ground: on a branch whose Classic has the
neutral picture, run it again there. The Extras pane's map is drawn from
Natural Earth's 1:110m land and lakes (public domain,
naturalearthdata.com): give the folder with ne_110m_land.geojson and
ne_110m_lakes.geojson by --natural-earth; without it the Extras picture
already made is kept.

Now Playing is Classic's (iClassic-Square.wps), with this theme's title bar
and bar and an explicit song's E badge after its name: its texts and views,
with stock's inks, stars, scrubber's knob and shuffle and repeat signs and
their places (classic7g_np.py), and the Pitch view's tortoise and hare
(pitch_glyphs.py) in those signs' ink and thin lines. Its idle clock, as
stock's, is the firmware's to draw: the skin gives its line, font and colours,
and its signs (classic7g_clock.py).

The dark look, Dark Theme's, is made from the light one here too, by
Classic Dark's rule (make_dark_theme.py): wps/Classic-7G-Dark.sbs, .wps and
.fms, backdrops/Classic7G_bd_dark.bmp and the pictures in
wps/Classic-7G-Dark, the main menu's pane's among them as they are.

Needs Pillow and numpy.
"""
import argparse
import os
import re
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import classic7g_art as A  # noqa: E402
import classic7g_clock as CLOCK  # noqa: E402
import classic7g_extras as EX  # noqa: E402
import classic7g_note as NOTE  # noqa: E402
import classic7g_np as NP  # noqa: E402
import classic7g_photos as PHOTOS  # noqa: E402
import classic7g_radio as RADIO  # noqa: E402
import classic7g_settings as SETTINGS  # noqa: E402
import classic7g_shuffle as SHUFFLE  # noqa: E402
import make_classic5g_theme as C5  # noqa: E402
import make_dark_theme as MD  # noqa: E402
import make_pane_shadow as PS  # noqa: E402
import pitch_glyphs as PG  # noqa: E402
from classic5g_art import dither565, lock  # noqa: E402
from merge_fonts import Fnt, ink  # noqa: E402

THEMES = os.path.join(HERE, '..')
ROOT = os.path.join(THEMES, 'Classic-7G', '.rockbox')
NAME = 'Classic-7G'
WPS = os.path.join(ROOT, 'wps')
ART = os.path.join(WPS, NAME)
DARK_NAME = NAME + '-Dark'
DARK_ART = os.path.join(WPS, DARK_NAME)
FONTS = os.path.join(THEMES, 'fonts', '.rockbox', 'fonts')
CLASSIC = os.path.join(THEMES, 'iClassic-Square', '.rockbox', 'wps')
GLYPHS_H = os.path.join(HERE, '..', '..', 'apps', 'gui', 'classic7g_glyphs.h')
CLOCK_H = os.path.join(HERE, '..', '..', 'apps', 'gui', 'classic7g_clock.h')
BAR_H = os.path.join(HERE, '..', '..', 'apps', 'gui', 'classic7g_bar_art.h')
SETTINGS_H = os.path.join(HERE, '..', '..', 'apps', 'gui', 'classic7g_settings_art.h')
HINT_H = os.path.join(HERE, '..', '..', 'apps', 'gui', 'classic7g_hint_art.h')
HEADER = '# Made by themes/tools/make_classic7g_theme.py; not edited here.\n'

W, H = 320, 240
BAR = A.BAR                 # the title bar's rows, its line the last
PANE = 160                  # the main menu's pane's first column
SHADOW = PS.profile(100)    # the list's shadow over it, Classic's (make_pane_shadow.py)

LIST_FONT = '24-Inter-Bold'     # font 1: the lists', the pane's large lines
TITLE_FONT = '17-Inter-Bold'    # the title bar's, the pane's small lines
LEVEL_FONT = '14-Inter-Bold'    # Battery Percentage
TIMES_FONT = '18-Inter-Bold'    # Now Playing's times
NUMERAL_FONT = '14-Inter-Medium'  # the Extras clock's numerals, 8 px digits as stock's
PANE_TEXT = 'ffffff'
INFO_INK = '393C39'         # Now Playing's artist, album and count, stock's one dark grey


class Font:
    def __init__(self, name):
        self.name = name
        self.f = Fnt(os.path.join(FONTS, name + '.fnt'))

    def rows(self, c):
        """the cell's rows with ink of c (at least half covered)"""
        return [y + self.f.ascent for y, row in ink(self.f, ord(c))[1].items() if any(v < 8 for v in row)]

    def cap_top(self):
        """the row of the cell a capital's ink starts on"""
        return min(self.rows('H'))

    def base(self):
        """the row of the cell a capital's ink ends on"""
        return max(self.rows('H'))

    def advance(self, s):
        return sum(self.f.width(ord(c)) for c in s)

    def draw(self, img, x, y, s, colour):
        """s with its cell's top left at x, y, into img (floats), by each pixel's coverage"""
        for c in s:
            w, rows = ink(self.f, ord(c))
            for dy, row in rows.items():
                for i, v in enumerate(row):
                    a = (15 - v) / 15
                    if a > 0:
                        p = img[y + dy + self.f.ascent, x + i]
                        img[y + dy + self.f.ascent, x + i] = p * (1 - a) + np.asarray(colour, float) * a
            x += w


LIST = Font(LIST_FONT)
TITLE = Font(TITLE_FONT)
LEVEL = Font(LEVEL_FONT)
TIMES = Font(TIMES_FONT)


def text_vp(name, x, cap_top, w, font, number, colour='000000'):
    """a viewport whose text's capitals start on row cap_top"""
    return '%%Vl(%s,%d,%d,%d,%d,%d)%%Vf(%s)' % (name, x, cap_top - font.cap_top(), w, font.f.height,
                                               number, colour)


# --- pictures ----------------------------------------------------------------------
def to_u8(a):
    return np.clip(np.round(a), 0, 255).astype(np.uint8)


def rows_of(a):
    return [[tuple(int(v) for v in a[y, x]) for x in range(a.shape[1])] for y in range(a.shape[0])]


def write16(name, a, x0=0, y0=0, folder=None):
    """an opaque picture (h, w, 3) floats whose top left is at screen (x0, y0), dithered there as the
    backdrop is, so that it meets it without a seam"""
    C5.write_bmp16(os.path.join(folder or ART, name), rows_of(dither565(a, x0, y0)))


def ground():
    """the screen under the lists of half the width: (240, 320, 3) floats, the pane's ground unshaded"""
    g = np.full((H, W, 3), 255.0)
    g[:BAR, :PANE] = A.title_bar(PANE)
    g[:, PANE:] = A.pane_ground()
    return g


# Now Playing's cover: its space of 136 at (9, 33), where the firmware turns it as stock's (ui_theme.c
# classic7g_angle); Classic's, whose note on its tile is the placeholder, at (12, 41)
NP_COVER = (9, 33, 136)
CLASSIC_COVER = (12, 41)
NP_SPILL = 12               # how far past the space a turned cover goes (skin_display.c ART_SPILL)
# its reflection: 0.51 of the cover at its top, fading as stock's over 74 rows to the screen's foot (%Cr)
NP_REFLECTION = (80, 130, 74)
# the lyrics view's header, as stock's: the firmware draws it over the first lines of the lyrics' viewport and
# scrolls it with them (skin_display.c skin_lyrics_head_draw()); never shown by the skin. "lyricshead" its rows,
# four of the lyrics' 18; the cover in 55 x 55 at (8, 33), the album and the artist in black over the stars,
# as Now Playing's, from x 79; the thumb that fades once the wheel moves them at x 314-317, as stock's
LYRICS_HEAD = ('# the lyrics view\'s header, which the WPS code draws over the lyrics\' first lines and scrolls with\n'
               '# them: its rows, the cover, the album, the artist and the stars; and the thumb beside them, which\n'
               '# fades once the wheel moves them. Never shown here\n'
               '%%Vl(lyricshead,8,%d,304,72,-)\n'
               '%%Vl(lyricscover,8,33,55,55,-)\n'
               '%%Vl(lyricsalbum,78,30,230,18,7)%%Vf(000000)\n'
               '%%Vl(lyricsartist,78,47,230,18,3)%%Vf(000000)\n'
               '%%Vl(lyricsstars,78,65,66,13,-)\n'
               '%%Vl(lyricsbar,312,%d,7,%d,-)\n' % (BAR + 5, BAR + 5, H - BAR - 5))
# the idle clock, as stock's: the firmware draws it a minute after the light goes out while music plays on
# battery, over all of the screen (wps.c, skin_display.c skin_idle_clock_draw()); never shown by the skin.
# "idleclock" the time's line, centred, in 71-Nimbus-Clock (make_clock_font.py) on a baseline at row 122, its
# ink and ground the clock's; the signs (classic7g_clock.py) where stock's are
CLOCK_FONT = '71-Nimbus-Clock.fnt'
IDLE_CLOCK = ('# the idle clock, which the WPS code draws over all of the screen a minute after the light goes\n'
              '# out while music plays on battery: the time, the play sign, and the battery, its charge and\n'
              '# the room left drawn at its level. Never shown here\n'
              '%%Vl(idleclock,0,53,320,71,%d)%%Vf(000000)%%Vb(FFFFFF)\n'
              '%%xl(idleplay,Idle Play.bmp,88,151)\n'
              '%%xl(idlebattery,Idle Battery.bmp,160,150)\n'
              '%%xl(idlecharge,Idle Charge.bmp,164,154)\n'
              '%%xl(idleroom,Idle Room.bmp,164,154)\n')
CLOCK_FONT_ID = 8


def backdrops():
    g = ground()
    g[:, PANE:] = A.shade(g[:, PANE:], SHADOW)
    write16('Classic7G_bd.bmp', g, folder=os.path.join(ROOT, 'backdrops'))
    wide = np.full((H, W, 3), 255.0)
    wide[:BAR] = A.title_bar(W)
    write16('Wide Backdrop.bmp', wide)
    # Now Playing's: Classic's note on its tile where a cover goes, which the firmware draws as the cover when
    # there is none, turned and with its reflection (skin_display.c draw_backdrop_placeholder()). Under it the
    # ground alone: the firmware draws the cover's reflection into this picture there, under the times and the
    # views' bars, which draw their own track (Bar Track.bmp)
    place_tile(wide, os.path.join(CLASSIC, 'iClassic-Square'))
    write16('Now Playing.bmp', wide)


def place_tile(img, folder):
    """Classic's note on its tile, from the iClassic_bg.bmp in folder, into img where a cover goes"""
    classic = np.asarray(Image.open(os.path.join(folder, 'iClassic_bg.bmp')).convert('RGB')).astype(float)
    nx, ny, n = NP_COVER
    cx, cy = CLASSIC_COVER
    # its RGB565 values as floats that write16's dither keeps, wherever the tile goes
    tile = classic[cy:cy + n, cx:cx + n].astype(int)
    levels = np.stack([tile[..., 0] >> 3, tile[..., 1] >> 2, tile[..., 2] >> 3], -1)
    img[ny:ny + n, nx:nx + n] = levels * (255.0 / np.array([31, 63, 31]))


# the battery's frames: charging (twice, as Classic's), charged, then its levels 0 to 20
BATTERY_FRAMES = [A.battery(22, charging=True)] * 2 + [A.battery(22)] + \
    [A.battery(round(22 * i / 20), red=i <= 2) for i in range(21)]
# each frame's kind for the dark look (make_dark_theme.py battery_pixel()): charging's green with the bolt
BATTERY_KINDS = ['bolt'] * 2 + ['level'] * 22


def battery_part(x, y):
    """the place of a pixel of classic7g_art.py battery(): its inside of 22 columns on rows 1-10, the light
    line under it on row 12, the rest its rim and terminal"""
    return 'inside' if 1 <= x <= 22 and 1 <= y <= 10 else 'line' if y == 12 else 'rim'


def dark_battery(a, kind):
    """a battery of classic7g_art.py battery() in the dark look, a dark body: its colours by battery_pixel()
    at their places, its alpha kept, what is transparent staying so"""
    out = a.copy()
    for y in range(a.shape[0]):
        for x in range(a.shape[1]):
            out[y, x, :3] = MD.battery_pixel(tuple(int(v) for v in a[y, x, :3]), battery_part(x, y), kind)
    out[a[..., 3] == 0] = 0
    return out


def playing_frames(bar):
    """play and pause drawn into the bar (20, W, 3) at the play glyph's place, its box from 2 px up and left"""
    frames = []
    for draw in (A.draw_play, A.draw_pause):
        b = bar.copy()
        x0 = W - 49
        draw(b, x0, 3)
        frames.append(dither565(b[1:1 + A.GLYPH_BOX, x0 - 2:x0 - 2 + A.GLYPH_BOX], x0 - 2, 1))
    return np.concatenate(frames)


def bar_pictures():
    C5.write_bmp32(os.path.join(ART, 'Status Battery.bmp'), BATTERY_FRAMES)
    C5.write_bmp16(os.path.join(ART, 'Status Playing.bmp'), rows_of(playing_frames(A.title_bar(W))))
    C5.write_bmp32(os.path.join(ART, 'Status Hold.bmp'), [A.hold_lock()])
    C5.write_bmp32(os.path.join(ART, 'Radio Hold.bmp'), [lock()])
    C5.write_bmp32(os.path.join(ART, 'Status Night.bmp'), [C5.MOON])
    C5.write_bmp32(os.path.join(ART, 'Status Radio.bmp'), [RADIO.title_sign_rgba()])


def boxed(paint, box, base=None):
    """an icon painted over the pane's ground in its box, as an opaque picture there"""
    g = ground() if base is None else base
    x0, y0, x1, y1 = box
    g[y0:y1, x0:x1] = paint(g[y0:y1, x0:x1])
    return g[y0:y1, x0:x1], x0, y0


def backdrop_logo():
    """the logo of Classic's About Backdrop, its pane's columns: each pixel's difference from the old ground
    there, the old ground taken per row from beside the logo; and the box of all that differs, the logo with
    its soft shadow some 10 px round its ink, y0, y1, x0, x1, 2 px wider round"""
    a = np.asarray(Image.open(os.path.join(CLASSIC, 'iClassic-Square', 'About Backdrop.bmp'))
                   .convert('RGB')).astype(float)
    pane = a[:, PANE:]
    xl, xr = 30, 128
    t = np.clip((np.arange(160) - xl) / (xr - xl), 0, 1)
    left, right = pane[:, xl - 4:xl].mean(1), pane[:, xr:xr + 4].mean(1)
    old = left[:, None, :] + (right - left)[:, None, :] * t[None, :, None]
    diff = pane - old
    m = np.abs(diff).sum(2) > 4
    m[160:] = False
    m[:40] = False
    m[:, :xl] = False
    m[:, xr:] = False
    ys, xs = np.where(m)
    pad = 2
    return diff, (ys.min() - pad, ys.max() + 1 + pad, xs.min() - pad, xs.max() + 1 + pad)


def logo_box():
    """the logo of Classic's About Backdrop moved onto this pane at its middle (239, 103)"""
    diff, (y0, y1, x0, x1) = backdrop_logo()
    dx, dy = 239 - PANE - (x0 + x1) // 2, 103 - (y0 + y1) // 2
    g = ground()
    sub = g[y0 + dy:y1 + dy, PANE + x0 + dx:PANE + x1 + dx] + diff[y0:y1, x0:x1]
    return np.clip(sub, 0, 255), PANE + x0 + dx, y0 + dy


def about_logo():
    """the same logo for About's cards (classic7g_settings.py) as stock 2.0.5's: its pixels lighter than the
    ground alone, without the shadow round it, which stock's has not; ABOUT_LOGO_SCALE of its size, its ink's
    middle (where it is lighter by 40 and more) at ABOUT_LOGO_INK, over About's ground and band; widened by
    columns and rows of the ground so that the firmware, which puts the picture's middle at ABOUT_LOGO_MIDDLE,
    puts it there. The picture and its top left"""
    diff, (y0, y1, x0, x1) = backdrop_logo()
    part = diff[y0:y1, x0:x1].copy()
    part[part.sum(2) < 0] = 0
    h, w = part.shape[:2]
    s = SETTINGS.ABOUT_LOGO_SCALE
    nw, nh = int(round(w * s)), int(round(h * s))
    scaled = np.stack([np.asarray(Image.fromarray(part[..., c].astype(np.float32), 'F')
                                  .resize((nw, nh), Image.LANCZOS)) for c in range(3)], -1).astype(float)
    scaled[scaled.sum(2) < 3] = 0
    ys, xs = np.where(scaled.sum(2) > 0)
    scaled = scaled[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    nh, nw = scaled.shape[:2]
    ys, xs = np.where(scaled.sum(2) > 40)
    ix, iy = (xs.min() + xs.max()) / 2, (ys.min() + ys.max()) / 2
    tx = int(round(SETTINGS.ABOUT_LOGO_INK[0] - ix))
    ty = int(round(SETTINGS.ABOUT_LOGO_INK[1] - iy))
    mx, my = SETTINGS.ABOUT_LOGO_MIDDLE

    def widen(t, n, m):
        """the least columns before and after n at t that put their middle at m"""
        for k in range(2 * n):
            for before in range(k + 1):
                if t - before == m - (n + k) // 2:
                    return before, k - before
        raise AssertionError('no widening')
    left, right = widen(tx, nw, mx)
    top, foot = widen(ty, nh, my)
    scaled = np.pad(scaled, ((top, foot), (left, right), (0, 0)))
    px, py = tx - left, ty - top
    assert (px, py) == (mx - scaled.shape[1] // 2, my - scaled.shape[0] // 2)
    g = SETTINGS.ground16(band=True) / 16.0
    sub = g[py:py + scaled.shape[0], px:px + scaled.shape[1]] + scaled
    return np.clip(sub, 0, 255), px, py


def disk_pictures():
    g = ground()
    for name, used in (('Disk Track.bmp', 0.0), ('Disk Fill.bmp', 1.0)):
        part = g[A.DISK_Y:A.DISK_Y + A.DISK_H, A.DISK_X:A.DISK_X + A.DISK_W].copy()
        A.paste_rgba(part, A.disk_bar(used), 0, 0)
        write16(name, part, A.DISK_X, A.DISK_Y)


COVER = (192, 52, 96)        # the pane's cover: its place and size
BED = 7                      # the shadow's room round it


def cover_shadow():
    """under the pane's cover: a shadow 7 px right and 9 down, black at 110, blurred by 3, in four pictures
    round the cover, none under it: a viewport's pictures drawn again at an update would cover it. Returns
    their boxes, (x, y, w, h), and names"""
    from PIL import ImageDraw, ImageFilter
    cx, cy, n = COVER
    size = n + 2 * BED
    sh = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    ImageDraw.Draw(sh).rectangle((BED, BED + 2, BED + n - 1, BED + n + 1), fill=(0, 0, 0, 110))
    g = ground()
    x0, y0 = cx - BED, cy - BED
    bed = g[y0:y0 + size, x0:x0 + size].copy()
    A.paste_rgba(bed, sh.filter(ImageFilter.GaussianBlur(3)), 0, 0)
    out = []
    for name, (x, y, w, h) in (('Top', (0, 0, size, BED)), ('Left', (0, BED, BED, n)),
                               ('Right', (BED + n, BED, BED, n)), ('Foot', (0, BED + n, size, BED))):
        write16('Cover Shadow %s.bmp' % name, bed[y:y + h, x:x + w], x0 + x, y0 + y)
        out.append(((x0 + x, y0 + y, w, h), 'Cover Shadow %s.bmp' % name))
    return out


NUMERAL = Font(NUMERAL_FONT)
NUMERAL_INK = (49, 48, 49)


def numeral(img, n, cx, cy):
    """the clock's numeral n, its ink centred on (cx, cy)"""
    s = str(n)
    rows = [r for c in s for r in NUMERAL.rows(c)]
    cols = []
    x = 0
    for c in s:
        w, rs = ink(NUMERAL.f, ord(c))
        cols += [x + i for row in rs.values() for i, v in enumerate(row) if v < 8]
        x += w
    left = int(round(cx - (max(cols) - min(cols) + 1) / 2)) - min(cols)
    top = int(round(cy - (max(rows) - min(rows) + 1) / 2)) - min(rows)
    NUMERAL.draw(img, left, top, s, NUMERAL_INK)


EXTRAS_BOX = (PANE, 40, W, 194)     # the map's rows, New Zealand's the lowest, and the clock's shadow's


def extras_picture(natural_earth):
    if not natural_earth:
        print('Extras: no --natural-earth, the picture made already kept')
        return
    g = ground()
    EX.paint(g, os.path.join(natural_earth, 'ne_110m_land.geojson'),
             os.path.join(natural_earth, 'ne_110m_lakes.geojson'), numeral)
    x0, y0, x1, y1 = EXTRAS_BOX
    write16('Extras.bmp', g[y0:y1, x0:x1], x0, y0)


def pane_pictures(natural_earth):
    """the pane's pictures; returns the logo's place and the cover's shadow's parts"""
    for name, mod in (('Note Icon.bmp', NOTE), ('Photos Icon.bmp', PHOTOS), ('Radio Icon.bmp', RADIO)):
        part, x0, y0 = boxed(mod.paint, mod.BOX)
        write16(name, part, x0, y0)
    part, x0, y0 = boxed(lambda g: SHUFFLE.paint(g, SHUFFLE.params()), SHUFFLE.BOX)
    write16('Shuffle Pane.bmp', part, x0, y0)   # Shuffle Icon.bmp is Now Playing's, Classic's
    part, x0, y0 = logo_box()
    write16('Settings Logo.bmp', part, x0, y0)
    write16('About Logo.bmp', *about_logo())
    disk_pictures()
    extras_picture(natural_earth)
    return (x0, y0), cover_shadow()


def write565(name, a, folder=None):
    """an opaque picture (h, w, 3) floats, each pixel the nearest RGB565 colour: no dither, a row of one colour
    stays one"""
    a = np.clip(np.round(np.asarray(a, float)), 0, 255).astype(int)
    r, g, b = (a[..., 0] * 31 + 127) // 255, (a[..., 1] * 63 + 127) // 255, (a[..., 2] * 31 + 127) // 255
    q = np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], -1)
    C5.write_bmp16(os.path.join(folder or ART, name), rows_of(q))


def pitch_pictures():
    """the Pitch view's tortoise and hare (pitch_glyphs.py) at Classic's heights, as lines a pixel wide, and
    Normal's mark at Classic's share, in the shuffle and repeat signs' ink: name -> (h, w, 4) uint8"""
    out = {}
    for name, (w, h, rows), share in (('Pitch Slower.bmp', PG.render(PG.TORTOISE, 12, True), 255),
                                      ('Pitch Faster.bmp', PG.render(PG.HARE, 16, True), 255),
                                      ('Pitch Normal.bmp', PG.triangle(4), 150)):
        a = np.zeros((h, w, 4), np.uint8)
        a[..., :3] = NP.INK
        a[..., 3] = np.asarray(rows, int) * share // 255
        a[a[..., 3] == 0] = 0
        out[name] = a
    return out


def np_signs():
    """Now Playing's pictures drawn as stock's (classic7g_np.py) and the Pitch view's: name -> frames"""
    shuffle, repeats = NP.mode_signs()
    out = {'Ratings.bmp': NP.ratings_strip(), 'Ratings RTL.bmp': NP.ratings_strip(True),
           'Stars.bmp': NP.stars_strip(), 'Stars RTL.bmp': NP.stars_strip(True), 'Scrub Knob.bmp': [NP.knob()],
           'Shuffle Icon.bmp': [shuffle], 'Repeat Icon.bmp': repeats}
    out.update((name, [a]) for name, a in pitch_pictures().items())
    return out


def np_pictures():
    # the bar's fill and its track, each with its reflection, which the bars of the views draw over the
    # cover's reflection; its rows flat, as stock's
    write565('Bar Fill.bmp', A.np_bar(True))
    write565('Bar Track.bmp', A.np_bar(False))
    for name, frames in np_signs().items():
        C5.write_bmp32(os.path.join(ART, name), frames)
    for name, a in CLOCK.pictures().items():
        C5.write_bmp32(os.path.join(ART, name), [a])


def bmp_size(name):
    import struct
    b = open(os.path.join(ART, name), 'rb').read()
    w, h = struct.unpack_from('<ii', b, 18)
    return w, abs(h)


# --- the title bar -------------------------------------------------------------------
BATTERY = '%?bp<%?bc<%t(1.0)%xd(Ba);%t(1.0)%xd(Bb)|%xd(Bc)>|%?bl<' + \
    '|'.join(['%xd(Bd)'] + ['%%xd(B%s)' % chr(ord('d') + i) for i in range(21)] + ['%xd(Bx)'] * 2) + '>>'
PLAYING = '%?mp<|%xd(Pa)|%xd(Pb)|%xd(Pa)|%xd(Pa)|%xd(Pa)|%xd(Pb)|%xd(Pa)|%xd(Pb)>'
LEVEL_W = 34                # Battery Percentage's room, "100%" and a little
HOLD_GAP = (6, 4)           # Hold's lock so far left of the play glyph's box, as stock's, or of Night Mode's moon


def bar_layout(x1):
    """the places of the bar's glyphs for a bar ending before x1: the battery, the level's room, the play
    glyph's box (without and with the level), the moon (the same), Hold's lock left of the play glyph or of the
    moon (the same), and where the title ends in each case"""
    bx = x1 - 31
    level_x = bx - 3 - LEVEL_W
    play = (x1 - 49 - 2, level_x - 13 - 2)
    mw, mh = C5.MOON.shape[1], C5.MOON.shape[0]
    moon = tuple(p - 2 - mw for p in play)
    hold = tuple(p - HOLD_GAP[0] - A.HOLD_W for p in play)
    hold_moon = tuple(m - HOLD_GAP[1] - A.HOLD_W for m in moon)
    return {'bat': bx, 'level': level_x, 'play': play, 'moon': moon, 'moon_y': (BAR - 1 - mh) // 2,
            'hold': hold, 'hold_moon': hold_moon,
            'title': (play[0] - 4, play[1] - 4), 'title_moon': (moon[0] - 4, moon[1] - 4),
            'title_hold': (hold[0] - 4, hold[1] - 4), 'title_hold_moon': (hold_moon[0] - 4, hold_moon[1] - 4)}


def glyph_choice(play, radio):
    """the play glyph's viewport, or while the radio plays the radio's sign's"""
    return '%%?if(%%mp, =, 8)<%%Vd(%s)|%%Vd(%s)>' % (radio, play)


def title_choice(p, s):
    """the title's viewport with Battery Percentage (p 'p') or without (p ''), Night Mode's moon, and under Hold
    the lock left of the moon or of the play glyph, the title then ending before it"""
    return ('%?nN<%?mh<%Vd(tk{p}n{s})%Vd(lk{p}n{s})|%Vd(t{p}n{s})>%Vd(moon{p}{s})'
            '|%?mh<%Vd(tk{p}{s})%Vd(lk{p}{s})|%Vd(t{p}{s})>>').format(p=p, s=s)


def bar_choice(s):
    """the viewports shown for the bar's state: Battery Percentage, Night Mode, Hold"""
    return ('%?St(battery percentage)<' + title_choice('p', s) + '%Vd(level' + s + ')' +
            glyph_choice('playp' + s, 'radiop' + s) +
            '|' + title_choice('', s) + glyph_choice('play' + s, 'radio' + s) +
            '>%Vd(bat' + s + ')')


def bar_lines(x1, s, title, fonts=(2, 3)):
    """the bar's viewports for a bar ending before x1, labelled with the suffix s; fonts: the skin's
    numbers of the title's font and Battery Percentage's"""
    L = bar_layout(x1)
    y = 13 - TITLE.base()          # the title's capitals' foot on row 13, as stock's
    out = []
    for label, right in (('t', L['title'][0]), ('tn', L['title_moon'][0]), ('tp', L['title'][1]),
                         ('tpn', L['title_moon'][1]), ('tk', L['title_hold'][0]),
                         ('tkn', L['title_hold_moon'][0]), ('tkp', L['title_hold'][1]),
                         ('tkpn', L['title_hold_moon'][1])):
        out += ['%%Vl(%s%s,6,%d,%d,%d,%d)%%Vf(000000)' % (label, s, y, right - 6, TITLE.f.height, fonts[0]),
                title]
    out += ['%%Vl(bat%s,%d,3,%d,%d,-)' % (s, L['bat'], A.BATTERY_W, A.BATTERY_H), BATTERY]
    level_y = 4 + (11 - (LEVEL.base() - LEVEL.cap_top() + 1)) // 2 - LEVEL.cap_top()
    out += ['%%Vl(level%s,%d,%d,%d,%d,%d)%%Vf(000000)' % (s, L['level'], level_y, LEVEL_W, LEVEL.f.height,
                                                         fonts[1]),
            '%aR%?bl<|%bl%%>']
    for label, x in (('play', L['play'][0]), ('playp', L['play'][1])):
        out += ['%%Vl(%s%s,%d,1,%d,%d,-)' % (label, s, x, A.GLYPH_BOX, A.GLYPH_BOX), PLAYING]
    # the radio's sign, its ink's right edge where the play glyph's tip is (3 px in from its box's end), its
    # plate a pixel round it
    sh, sw = RADIO.title_sign_rgba().shape[:2]
    for label, x in (('radio', L['play'][0]), ('radiop', L['play'][1])):
        out += ['%%Vl(%s%s,%d,3,%d,%d,-)' % (label, s, x + A.GLYPH_BOX - 1 - sw, sw, sh), '%xd(rtb)']
    # Hold's lock, from row 3 as stock's
    for label, x in (('lk', L['hold'][0]), ('lkn', L['hold_moon'][0]), ('lkp', L['hold'][1]),
                     ('lkpn', L['hold_moon'][1])):
        out += ['%%Vl(%s%s,%d,3,%d,%d,-)' % (label, s, x, A.HOLD_W, A.HOLD_H), '%xd(h)']
    mw, mh = C5.MOON.shape[1], C5.MOON.shape[0]
    for label, x in (('moon', L['moon'][0]), ('moonp', L['moon'][1])):
        out += ['%%Vl(%s%s,%d,%d,%d,%d,-)' % (label, s, x, L['moon_y'], mw, mh), '%xd(N)']
    return out


# a picture's label is a letter or 3 characters or more: %xd(ab) is b's frame of a. The play glyph in
# Classic's Colour (%xA), as Classic's
BAR_PICTURES = ['%xl(B,Status Battery.bmp,0,0,24)', '%xK(B)',
                '%xl(P,Status Playing.bmp,0,0,2)', '%xA(P)',
                '%xl(h,Status Hold.bmp,0,0)',
                '%xl(N,Status Night.bmp,0,0)',
                '%xl(rtb,Status Radio.bmp,0,0)']


# --- the lists' skin and the main menu's pane --------------------------------------------
def pane_lines():
    out = []
    # Settings: the iPod's name, the logo, the disk's bar and its free space
    lx, ly = logo_xy
    lw, lh = bmp_size('Settings Logo.bmp')
    out += ['# Settings: the iPod\'s name over the logo, the disk\'s bar, the free space',
            text_vp('name', 166, 21, 148, LIST, 1, PANE_TEXT), '%ac%ne',
            '%xl(logo,Settings Logo.bmp,0,0)', '%%Vl(logo,%d,%d,%d,%d,-)' % (lx, ly, lw, lh), '%xd(logo)',
            '%xl(disktrack,Disk Track.bmp,0,0)',
            '%%Vl(disk,%d,%d,%d,%d,-)' % (A.DISK_X, A.DISK_Y, A.DISK_W, A.DISK_H),
            '%%nu(0,0,%d,%d,Disk Fill.bmp,backdrop,disktrack)' % (A.DISK_W, A.DISK_H),
            text_vp('free', 166, 200, 148, LIST, 1, PANE_TEXT), '%s%ac%nf',
            '# About\'s logo, which the firmware draws on its cards (apps/gui/about_screen.c finds it by its label)',
            '%xl(aboutlogo,About Logo.bmp,0,0)']
    # Extras: the map and the clock, the date
    x0, y0, x1, y1 = EXTRAS_BOX
    out += ['# Extras: the map and the clock\'s face, the hands over it drawn by the firmware into the viewport',
            '# labelled paneclock (apps/gui/skin_engine/pane_clock.c); the date, its day unpadded as stock\'s, none',
            '# with the clock never set',
            '%xl(map,Extras.bmp,0,0)', '%%Vl(paneclock,%d,%d,%d,%d,-)' % (x0, y0, x1 - x0, y1 - y0), '%xd(map)',
            text_vp('date', 166, 208, 148, LIST, 1, PANE_TEXT), '%ac%?cb<%cb ' + DAY + ' %cY|>']
    # Photos: the slideshow (Music's viewport), or the icon and their count without it; or the icon and
    # "No Photos"
    px0, py0, px1, py1 = PHOTOS.BOX
    out += ['# Photos: a slideshow of them, drawn by the firmware (the viewport labelled slideshow, Music\'s), in',
            '# the main menu and in Photos\' own menu, an album\'s its own there; black until the first is read, or',
            '# with none to come the icon and their count; or the icon and "No Photos"',
            '%xl(I,Photos Icon.bmp,0,0)', '%%Vl(nophotos,%d,%d,%d,%d,-)' % (px0, py0, px1 - px0, py1 - py0),
            '%xd(I)', text_vp('photocaption', 166, 167, 148, LIST, 1, PANE_TEXT), '%ac%nP']
    # Shuffle Songs: the iPod's name over the icon, the library's songs under it
    sx0, sy0, sx1, sy1 = SHUFFLE.BOX
    out += ['# Shuffle Songs: the iPod\'s name (Settings\' viewport) over the icon, the songs under it',
            '%xl(shuffle,Shuffle Pane.bmp,0,0)',
            '%%Vl(shuffleicon,%d,%d,%d,%d,-)' % (sx0, sy0, sx1 - sx0, sy1 - sy0), '%xd(shuffle)',
            text_vp('shufflecount', 166, 193, 148, LIST, 1, PANE_TEXT), '%ac%ns']
    # the radio
    rx0, ry0, rx1, ry1 = RADIO.BOX
    sign_x, num_x, num_w = radio_caption()
    out += ['# the radio: its icon; under it the sign and the frequency, set from its left in a box as wide as',
            '# "108.0", the pair in the middle of the pane as if it were that; as stock\'s, no station\'s name',
            '%xl(R,Radio Icon.bmp,0,0)', '%%Vl(radioicon,%d,%d,%d,%d,-)' % (rx0, ry0, rx1 - rx0, ry1 - ry0),
            '%xd(R)', '%xl(rsg,Radio Sign.bmp,0,0)',
            '%%Vl(radiosign,%d,%d,20,16,-)' % (sign_x, RADIO.CAPTION_TOP + 1), '%xd(rsg)',
            text_vp('radiofreq', num_x, RADIO_CAPTION_CAP, num_w, LIST, 1, PANE_TEXT), '%aL%tf']
    # Music: the albums' pictures one after another, panning behind the pane, drawn by the firmware into the
    # viewport labelled slideshow (apps/gui/skin_engine/menu_slideshow.c)
    out += ['# Music: the slideshow of the albums\' pictures, or the note and the songs without any',
            '%Vl(slideshow,160,0,160,240,-)']
    # the note: nothing playing, or a song without a cover
    nx0, ny0, nx1, ny1 = NOTE.BOX
    out += ['# npnote, empty and under the note, shows with it only for a song playing without a cover: Why No',
            '# Cover\'s place (cover_caution.c)', '%%Vl(npnote,%d,%d,1,1,-)' % (nx0, ny0),
            '# the note, with the library\'s songs under it while nothing plays',
            '%xl(n,Note Icon.bmp,0,0)', '%%Vl(note,%d,%d,%d,%d,-)' % (nx0, ny0, nx1 - nx0, ny1 - ny0),
            '%xd(n)', text_vp('count', 166, 167, 148, LIST, 1, PANE_TEXT), '%ac%ns']
    # Now Playing: the cover over its shadow, the song, the artist, the album
    out += ['# a song playing: its cover, its shadow round it, or the note; its name, artist and album']
    for i, ((x, y, w, h), name) in enumerate(shadow_parts):
        out += ['%%xl(bed%d,%s,0,0)' % (i, name), '%%Vl(shadow,%d,%d,%d,%d,-)' % (x, y, w, h), '%%xd(bed%d)' % i]
    cx, cy, n = COVER
    out += ['%%Cl(0,0,%d,%d,c,c)' % (n, n), '%%Vl(a,%d,%d,%d,%d,-)' % (cx, cy, n, n), '%Cd',
            text_vp('np', 166, 171, 148, LIST, 1, PANE_TEXT),
            '%t(6)%s%ac%?it<%it|%?fn<%fn|>>;%t(12)%ac%?it<%it|%?fn<%fn|>>',
            text_vp('np', 166, 193, 148, TITLE, 2, PANE_TEXT),
            '%t(6)%ac%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>;%t(6)%s%ac%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>;'
            '%t(6)%ac%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>',
            text_vp('np', 166, 210, 148, TITLE, 2, PANE_TEXT),
            '%t(12)%ac%?id<%id|%Sx(Unknown Album)>;%t(6)%s%ac%?id<%id|%Sx(Unknown Album)>']
    return out


# the day of the month unpadded, "Dec 2 2026": %cd as a conditional gives the day less one, day 1 the last
# option
DAY = '%?cd<' + '|'.join(str(d) for d in list(range(2, 32)) + [1]) + '>'
NP_PANE = '%?C<%Vd(shadow)%Vd(a)%Vd(np)|%Vd(npnote)%Vd(note)%Vd(np)>'
RADIO_PANE = '%Vd(radioicon)%Vd(radiosign)%Vd(radiofreq)'
# by the row (%LS): Settings, Extras, Photos (its slideshow, or without it the icon and the count), Radio, Music
# (its slideshow, or without a picture the note and the library's songs), Shuffle Songs; any other row the song
# playing, or the note and the library's songs
PANE_CHOICE = ('%?LW<|%?LS<%Vd(name)%Vd(logo)%Vd(disk)%Vd(free)|%Vd(paneclock)%Vd(date)'
               '|%?nP<%?LP<%Vd(slideshow)|%Vd(nophotos)%Vd(photocaption)>|%Vd(nophotos)%Vd(photocaption)>|'
               + RADIO_PANE +
               '|%?LP<%Vd(slideshow)|%Vd(note)%Vd(count)>|%Vd(name)%Vd(shuffleicon)%Vd(shufflecount)'
               '|%?mp<%Vd(note)%Vd(count)|' + '|'.join([NP_PANE] * 6) + '|' + RADIO_PANE + '|' + RADIO_PANE +
               '>>>')
# Time in Title: the time in the title's place 2 s after the screen's name (title_time.c), 12 hours as stock's
# "7:17 PM": the hour unpadded, %cl as a conditional giving the hour
TIME = '%?cf<%cH:%cM|%?cl<' + '|'.join(str(h) for h in range(1, 13)) + '>:%cM %cP>'



def sbs():
    title = '%al%?LK<' + TIME + '|%?if(%Li, =, 33)<iPod|%s%Lt>>'
    lines = [HEADER.rstrip(),
             '# Classic (7G)\'s title bar over every list, as a stock iPod classic\'s with 2.0.5: its',
             '# gradient and line in the backdrop, the title in Inter Bold 17 from x 6, its capitals\' foot on',
             '# row 13, cut 4 px before the play glyph; the battery 31 px from the bar\'s end, play or pause',
             '# 18 px left of it; Battery Percentage left of the battery, Night Mode\'s moon left of the play glyph,',
             '# Hold\'s lock left of them, the title then cut 4 px before it.',
             '# The main menu\'s list is 160 px wide, the pane right of it the whole height (the backdrop,',
             '# with the list\'s shadow over it); every other list the whole width (Wide Backdrop.bmp).',
             '%wd',
             '%%Fl(2,%s.fnt,512)' % TITLE_FONT,
             '%%Fl(3,%s.fnt,512)' % LEVEL_FONT,
             '%?LW<%VI(wide)' + bar_choice('w') + '|%VI(half)' + bar_choice('h') + '>',
             PANE_CHOICE,
             '%%Vi(wide,0,%d,%d,%d,1)%%Vf(000000)%%Vb(FFFFFF)' % (BAR, W, H - BAR),
             '%%Vi(half,0,%d,%d,%d,1)%%Vf(000000)%%Vb(FFFFFF)' % (BAR, PANE, H - BAR),
             '%XW(Wide Backdrop.bmp)']
    lines += BAR_PICTURES
    lines += ['# the bar across the screen']
    lines += bar_lines(W, 'w', title)
    lines += ['# the bar over the main menu\'s list']
    lines += bar_lines(PANE, 'h', title)
    lines += pane_lines()
    return '\n'.join(lines) + '\n'


# --- the Radio pane's caption and the Radio screen ---------------------------------------
# The pane's frequency in the lists' font, the nearest of Classic's to stock's Bold 23 (its digits 11 rows to
# stock's 17), its capitals in the middle of the sign's 16 rows
RADIO_CAPTION_CAP = 206


def radio_caption():
    """the pane's caption: the sign's column, the number's viewport's column and width, to the pane's margin, for
    a region's 50 kHz steps ("107.95") wider than the box the pair is set in"""
    a, b = C5.Font(LIST_FONT).ink(RADIO.CAPTION_WIDEST)
    total = 20 + RADIO.CAPTION_GAP + (b - a + 1)
    x0 = int(round(240 - total / 2))
    num_x = x0 + 20 + RADIO.CAPTION_GAP - a
    return x0, num_x, 314 - num_x


# The screen's fonts at stock 2.0.5's sizes: the digits Inter Bold at an em of 69 (make_radio_fonts.sh), a flat
# one's 50 rows as stock's; "MHz" at 28, its capitals' 21 rows as stock's; the dial's numbers in Battery
# Percentage's Bold 14, 8 rows as stock's
RADIO_DIGITS_FONT = '84-Inter-Digits'
RADIO_DIGITS = Fnt(os.path.join(FONTS, RADIO_DIGITS_FONT + '.fnt'))
RADIO_FOOT = 132            # the digits' and "MHz"'s last full row, as stock's
RADIO_REFLECTION = 40       # the reflection's rows under it, which the firmware draws (radio_skin.c REFLECT_ROWS)
DIAL_BAND = (204, 36)       # the band's rows, the dial's viewport (radio_skin.c dial_7g)
DIAL_X = (1, 318)           # the dial's viewport's columns: its ticks from x 20 to 300, 14 px a MHz, as stock's
NEEDLE = 'C89623'           # a favourite's mark's orange (the firmware draws the needle in stock's gradient)
TICKS = '949294'            # stock's ticks' grey, the numbers' too
RADIO_VOLUME = ('Radio Volume Track.bmp', 'Radio Volume Fill.bmp', 'Radio Volume Low.bmp',
                'Radio Volume High.bmp')


def radio_pictures():
    C5.write_bmp16(os.path.join(ART, 'Radio Backdrop.bmp'), rows_of(RADIO.screen_backdrop()))
    C5.write_bmp32(os.path.join(ART, 'Radio Battery.bmp'), RADIO.screen_batteries())
    C5.write_bmp32(os.path.join(ART, 'Radio Status.bmp'), RADIO.screen_status())
    C5.write_bmp32(os.path.join(ART, 'Radio Sign.bmp'), [RADIO.caption_sign_rgba()])
    for name, bar in zip(RADIO_VOLUME[:2], RADIO.volume_bars()):
        C5.write_bmp16(os.path.join(ART, name), rows_of(bar))
    for name, (picture, _, _) in zip(RADIO_VOLUME[2:], RADIO.speakers()):
        C5.write_bmp32(os.path.join(ART, name), [picture])


def fms():
    sx, sy, sw, sh = RADIO.SCREEN_SIGN
    bx, bt = RADIO.SCREEN_BATTERY
    level_x = bx - 3 - LEVEL_W
    shift = sx + sw - level_x                    # the sign moved left of Battery Percentage's room
    mw, mh = C5.MOON.shape[1], C5.MOON.shape[0]
    moon_y = bt + (11 - mh) // 2
    lock_h, lock_w = lock().shape[:2]
    level_y = bt + (11 - (LEVEL.base() - LEVEL.cap_top() + 1)) // 2 - LEVEL.cap_top()
    ink = '%02X%02X%02X' % tuple(SETTINGS.INK)
    freq_y = RADIO_FOOT - (RADIO_DIGITS.ascent - 1)
    by, bh = DIAL_BAND
    dx, dw = DIAL_X
    tx, ty = RADIO.VOLUME_TRACK
    tw, th = SETTINGS.TRACK[2:]
    (_, lx, ly), (_, hx, hy) = RADIO.speakers()
    status = '%?mh<%xd(h)|%?if(%mp, =, 9)<%xd(Sb)|%xd(Sa)>>'
    lines = [HEADER.rstrip(),
             '# Classic (7G)\'s radio, as a stock iPod classic\'s with 2.0.5: the title bar and the ground of',
             '# Settings\' own screens, the frequency large and white, mirrored under it, and the dark band',
             '# under them. The firmware draws the frequency, its reflection and the dial into the viewports',
             '# "freq" and "dial" (apps/radio/radio_skin.c, as UI_METRIC_RADIO_7G has them), in the colours',
             '# of those and of "unit" and "fav", which are only read, the needle in stock\'s gradient. On the',
             '# band: the dial while the frequency changes and 3.1 s after (%tu), as stock\'s; the volume while',
             '# it changes, its track Brightness\'s, a speaker each side; Select: the station\'s name and its',
             '# text (RDS), as on Classic\'s strip. In the title bar the sign while it plays, pause in standby.',
             '%wd',
             '%X(Radio Backdrop.bmp)',
             '%%Fl(2,%s.fnt)' % TITLE_FONT,
             '%%Fl(3,%s.fnt)' % LEVEL_FONT,
             '%%Fl(4,%s.fnt)' % RADIO_DIGITS_FONT,
             '%Fl(5,35-Inter-Unit.fnt)',
             '%xl(B,Radio Battery.bmp,0,0,24)',
             '%xl(S,Radio Status.bmp,0,0,2)',
             '%%xl(h,Radio Hold.bmp,%d,%d)' % ((sw - lock_w) // 2, (sh - lock_h) // 2),
             '%xl(N,Status Night.bmp,0,0)',
             '# (an image\'s label of one or two characters is read as a label and a subimage\'s letter)',
             '%%xl(vtrack,%s,0,0)' % RADIO_VOLUME[0],
             '%%xl(vlow,%s,%d,%d)' % (RADIO_VOLUME[2], lx, ly - by),
             '%%xl(vhigh,%s,%d,%d)' % (RADIO_VOLUME[3], hx, hy - by),
             '%?St(battery percentage)<%?nN<%Vd(moonp)|>%Vd(level)%Vd(signp)|%?nN<%Vd(moon)|>%Vd(sign)>%Vd(bat)',
             '%Vd(freq)',
             '%?mv(2.0)<%Vd(volume)|%?tv<%?tu(3.1)<%Vd(dial)|>|%Vd(rds)>>',
             '# the title in the bar\'s grey, its capitals\' foot on row 14, as Settings\' screens have it',
             '%%V(60,%d,200,%d,2)%%Vf(%s)' % (14 - TITLE.base(), TITLE.f.height, ink),
             '%ac%Sx(Radio)',
             '%%Vl(bat,%d,%d,24,11,-)' % (bx, bt), BATTERY,
             '%%Vl(level,%d,%d,%d,%d,3)%%Vf(%s)' % (level_x, level_y, LEVEL_W, LEVEL.f.height, ink),
             '%aR%?bl<|%bl%%>',
             '%%Vl(sign,%d,%d,%d,%d,-)' % (sx, sy, sw, sh), status,
             '%%Vl(signp,%d,%d,%d,%d,-)' % (sx - shift, sy, sw, sh), status,
             '%%Vl(moon,%d,%d,%d,%d,-)' % (sx - 2 - mw, moon_y, mw, mh), '%xd(N)',
             '%%Vl(moonp,%d,%d,%d,%d,-)' % (sx - shift - 2 - mw, moon_y, mw, mh), '%xd(N)',
             '# the frequency: the digits\' and "MHz"\'s foot on row %d, their reflection under it' % RADIO_FOOT,
             '%%Vl(freq,0,%d,%d,%d,4)%%Vf(FFFFFF)%%Vb(FFFFFF)' % (freq_y, W, RADIO_FOOT + RADIO_REFLECTION - freq_y + 1),
             '%Vl(unit,0,0,1,1,5)%Vf(FFFFFF)%Vb(FFFFFF)',
             '%%Vl(fav,0,0,1,1,-)%%Vf(%s)%%Vb(%s)' % (NEEDLE, NEEDLE),
             '# the dial on the band, its numbers in Bold 14',
             '%%Vl(dial,%d,%d,%d,%d,3)%%Vf(%s)%%Vb(%s)' % (dx, by, dw, bh, TICKS, TICKS),
             '# the station\'s name (RDS), or a favourite\'s, over its text (RadioText); the first viewport',
             '# of each clears the band',
             '%%Vl(rds,0,%d,%d,%d,-)' % (by, W, bh),
             text_vp('rds', 6, 210, W - 12, TITLE, 2, 'FFFFFF'),
             '%s%ac%?ty<%ty|%?Tn<%Tn|>>',
             text_vp('rds', 6, 225, W - 12, LEVEL, 3, 'D0D0D0'),
             '%s%ac%tz',
             '# the volume as it changes: the speakers, and the track filled to it',
             '%%Vl(volume,0,%d,%d,%d,-)' % (by, W, bh),
             '%xd(vlow)%xd(vhigh)',
             '%%pv(%d,%d,%d,%d,%s,backdrop,vtrack)' % (tx, ty - by, tw, th, RADIO_VOLUME[1])]
    return '\n'.join(lines) + '\n'


# --- Now Playing: Classic's, with this theme's bar and title bar --------------------------
def font_number(skin, font):
    """the number the skin loads font as"""
    m = re.search(r'^%%Fl\((\d+),%s\.fnt' % re.escape(font.name), skin, re.M)
    assert m, font.name
    return int(m.group(1))


def replace_once(s, old, new):
    assert s.count(old) == 1, old
    return s.replace(old, new)


def top_split(s):
    """a conditional's branches, s split at its '|'s outside any nested <...>"""
    out, depth, start = [], 0, 0
    for i, c in enumerate(s):
        depth += {'<': 1, '>': -1}.get(c, 0)
        if c == '|' and depth == 0:
            out.append(s[start:i])
            start = i + 1
    return out + [s[start:]]


def wps():
    s = open(os.path.join(CLASSIC, 'iClassic-Square.wps')).read()
    s = s[s.index('#\n# WPS File\n') + len('#\n# WPS File\n'):]
    head = [HEADER.rstrip(),
            '# Classic (7G)\'s Now Playing: Classic\'s (themes/iClassic-Square, CC BY-SA 3.0, after',
            '# Humberto Santana\'s iClassic Square), its texts, views and pictures, with this theme\'s title',
            '# bar and a stock iPod classic\'s bar: x 54-265, its body on rows 207-220, its reflection under',
            '# it; the times in Inter Bold 18 beside it. The cover turned as stock\'s, its reflection to the',
            '# screen\'s foot under the times and the bar; no large cover\'s view']
    s = replace_once(s, '%X(iClassic_bg.bmp)', '%X(Now Playing.bmp)')
    # an explicit song's E badge after its name, scrolling or still (%iE); still, a name too long ends in "…"
    # before it (%nx)
    title = '%t(8)%s%al%?it<%it|%fn>;%t(16)%al%?it<%it|%fn>'
    assert s.count(title) == 9, s.count(title)
    s = s.replace(title, '%t(8)%s%al%?it<%it|%fn>%iE;%t(16)%nx%al%?it<%it|%fn>%iE')
    # the title bar
    start = s.index('%?mv(5)<%?St(battery percentage)<%Vd(titlebat)')
    end_mark = '%Vl(nightnum1i,231,4,16,16,-)\n%xd(N)\n'
    end = s.index(end_mark) + len(end_mark)
    bar = ['# the title bar, as the lists\'']
    # in the lyrics view the song's name, as stock's (%if takes %mw's number, the view's + 1: the lyrics' 4)
    title = '%?if(%mw, =, 4)<%s%?it<%it|%fn>|%s%Sx(Now Playing)>'
    bar += [bar_choice('w')] + BAR_PICTURES + bar_lines(W, 'w', '%al%?LK<' + TIME + '|' + title + '>',
                                                        (font_number(s, TITLE), font_number(s, LEVEL)))
    s = s[:start] + '\n'.join(bar) + '\n' + s[end:]
    # the bar and its views
    t = 210 - TIMES.cap_top() - A.NP_BAR_Y       # the times' capitals from row 210, as stock's
    times = font_number(s, TIMES)
    bw = A.NP_BAR_X1 - A.NP_BAR_X0
    # each view's bar draws its track over the cover's reflection, which runs under it
    s = replace_once(s, '%Vl(pb,0,206,320,23,2)%Vf(000000)\n%pb(58,0,204,23,PB.bmp,times,0,inset,8,14)\n'
                        '%xA(PB.bmp)\n',
                     '%%xl(track,Bar Track.bmp,0,0)\n'
                     '%%Vl(pb,0,%d,320,%d,%d)%%Vf(000000)\n'
                     '%%pb(%d,0,%d,%d,Bar Fill.bmp,backdrop,track,times,%d,inset,8,14)\n'
                     '# the fill in Classic\'s Colour, the volume\'s and the speed\'s too, which are this picture\n'
                     '%%xA(Bar Fill.bmp)\n'
                     % (A.NP_BAR_Y, A.NP_BAR_ROWS, times, A.NP_BAR_X0, bw, A.NP_BAR_ROWS, t))
    s = replace_once(s, '%xl(K,Scrub Knob.bmp,0,0)\n', '%xl(K,Scrub Knob.bmp,0,0)\n%xA(K)\n')
    s = replace_once(s, '%Vl(volume,51,206,218,23,-)\n%pv(7,0,204,23,PB.bmp)',
                     '%%Vl(volume,%d,%d,%d,%d,-)\n%%pv(7,0,%d,%d,Bar Fill.bmp,backdrop,track)'
                     % (A.NP_BAR_X0 - 7, A.NP_BAR_Y, bw + 14, A.NP_BAR_ROWS, bw, A.NP_BAR_ROWS))
    s = replace_once(s, '%Vl(volume,273,203,21,21,-)', '%Vl(volume,277,203,21,21,-)')
    s = replace_once(s, '%Vl(volume,34,204,13,19,-)', '%Vl(volume,30,204,13,19,-)')
    s = replace_once(s, '%Vl(volume,58,225,204,13,2)', '%%Vl(volume,%d,226,%d,13,2)' % (A.NP_BAR_X0, bw))
    # the scrubber's without its fill, as stock's: the track its fill too
    s = replace_once(s, '# scrubber: the progress bar with a slider, the wheel moves it\n',
                     '# scrubber: the bar\'s track without its fill, as stock\'s, and a slider, the\n'
                     '# wheel moves it\n')
    s = replace_once(s, '%Vl(scrub,0,206,320,23,2)%Vf(000000)\n'
                        '%pb(58,0,204,23,PB.bmp,slider,K,slidercentre,times,0,inset,8,14)',
                     '%%Vl(scrub,0,%d,320,%d,%d)%%Vf(000000)\n'
                     '%%pb(%d,0,%d,%d,Bar Track.bmp,backdrop,track,slider,K,slidercentre,times,%d,inset,8,14)'
                     % (A.NP_BAR_Y, A.NP_BAR_ROWS, times, A.NP_BAR_X0, bw, A.NP_BAR_ROWS, t))
    s = replace_once(s, '%Vl(chapter,12,225,296,13,2)', '%Vl(chapter,12,226,296,13,2)')
    s = replace_once(s, '%Vl(chapterscrub,48,225,224,13,2)', '%Vl(chapterscrub,48,226,224,13,2)')
    s = replace_once(s, '%Vl(hints,16,225,26,13,-)', '%Vl(hints,16,226,26,13,-)')
    s = replace_once(s, '%Vl(hints,278,225,26,13,-)', '%Vl(hints,278,226,26,13,-)')
    # the rating view: stock's stars, half stars drawn in their frames (classic7g_np.py), over the bar's place
    # and the cover's reflection
    start = s.index('# rating: whole stars in place of the progress bar')
    vp = s.index('%Vl(rating,58,206,204,24,-)\n', start)
    end = s.index('\n', vp + len('%Vl(rating,58,206,204,24,-)\n')) + 1     # the line after it, the choice
    frames = '|'.join('%%xd(T%s)' % chr(ord('a') + i) for i in range(11))
    x = NP.BIG_X0 - A.NP_BAR_X0
    s = s[:start] + '\n'.join([
        '# rating: stock\'s stars in the bar\'s place, over its reflection\'s, a frame for',
        '# each rating by halves (%rr); the wheel sets them; right to left (%Sr) their',
        '# mirror, set from the right',
        '%%xl(T,Stars.bmp,%d,0,11)' % x, '%xC(T)', '%xA(T)', '%%xl(t,Stars RTL.bmp,%d,0,11)' % x, '%xC(t)',
        '%xA(t)',
        '%%Vl(rating,%d,%d,%d,%d,-)' % (A.NP_BAR_X0, NP.BIG_Y0, bw, NP.BIG_H),
        '%?Sr<%?rr<' + frames.replace('(T', '(t') + '>|%?rr<' + frames + '>>']) + '\n' + s[end:]
    # the details: the artist, album and count in one dark grey, as stock's
    s, n = re.subn(r'^(%Vl\((?:s[01][01][np]?|e|b[01][01]),[^)]*\))%Vf\((?:666666|767676)\)',
                   r'\g<1>%Vf(' + INFO_INK + ')', s, flags=re.M)
    assert n == 34, n
    # the rating view keeps the small stars, as stock's: its details the normal view's
    s = replace_once(s, '# rating view leaves the small stars out, the speed view a book\'s speed:\n'
                        '# neither moves as it is set\n',
                     '# speed view leaves a book\'s speed out, so that it doesn\'t move as it is set;\n'
                     '# the rating view keeps the small stars, as stock\'s; with Rating\'s Rated their\n'
                     '# row is kept, set or not, as stock\'s, so the details stay as a star is set\n')
    head_ = '%?if(%mw, <, 3)<'
    line = next(t for t in s.split('\n') if t.startswith(head_ + '%?kk<'))
    normal, rest = line[len(head_):].split('|%?mw<||%?C<|', 1)
    assert rest.startswith(normal + '>||') and rest.endswith('>>')
    rating, speed = top_split(rest[len(normal) + 3:-2])
    line_ = head_ + normal + '|%?mw<||%?C<|' + normal + '>||' + normal + '|' + speed + '>>'
    # with Rating's Rated, the stars' row kept whether a star is set or not, as stock's: the details don't move
    # as the song is rated (stock 2.0.5, an unrated song's normal and rating views and one star set)
    for no, yes in (('s01', 's11'), ('s00', 's10')):
        for tail in ('%?kp<%Vd({0}p)|%Vd({0}n)>', '%Vd({0}n)'):
            a, b = '%Vd({0})'.format(no) + tail.format(no), '%Vd({0})'.format(yes) + tail.format(yes)
            line_ = line_.replace('%?rr<' + a + '|' + b + '>', b)
    assert '%?rr<' not in line_
    s = replace_once(s, line, line_)
    # the small stars: the set ones only, 3 px lower than Classic's (classic7g_np.py)
    s = replace_once(s, '# the details; five stars of the Ratings picture, the set ones over the outlines;\n'
                        '# right to left (%Sr) their mirror, make_rtl_stars.py\'s, at the column\'s other\n'
                        '# end and set from the right, in the same viewport, as wide as the column\n',
                     '# the details; the set stars of the Ratings picture, as stock\'s; right to left\n'
                     '# (%Sr) their mirror at the column\'s other end, set from the right, in the same\n'
                     '# viewport, as wide as the column\n')
    sw = 308 - NP.SMALL_X0
    s = replace_once(s, '%xl(q,Ratings RTL.bmp,84,0,11)', '%%xl(q,Ratings RTL.bmp,%d,0,11)' % (sw - NP.SMALL_W))
    for vp, y in (('s10', NP.SMALL_Y0), ('s11', NP.SMALL_Y0 - 10)):
        s = replace_once(s, '%%Vl(%s,160,%d,148,13,-)' % (vp, y - 3),
                         '%%Vl(%s,%d,%d,%d,13,-)' % (vp, NP.SMALL_X0, y, sw))
    # the shuffle and repeat signs at stock's places (classic7g_np.py)
    s = replace_once(s, '# repeat and shuffle under the status bar\'s right end, ending where the battery does\n',
                     '# repeat and shuffle under the title bar\'s right end, as stock\'s; shuffle left of\n'
                     '# repeat when both show\n')
    # Shuffle Albums with shuffle's sign, as stock's: %pa is never set (skin_tokens.c), its picture not needed
    s = replace_once(s, '%xl(A,Status Shuffle Albums.bmp,3,2)\n', '')
    assert s.count('%?pa<%xd(A)|%xd(S)>') == 5
    s = s.replace('%?pa<%xd(A)|%xd(S)>', '%xd(S)')
    s = replace_once(s, '%Vl(mode1,297,25,19,20,-)',
                     '%%Vl(mode1,%d,%d,%d,%d,-)' % (NP.SIGN_X0, NP.SIGN_Y0, NP.SIGN_W, NP.SIGN_H))
    s = replace_once(s, '%Vl(mode2,274,25,19,20,-)',
                     '%%Vl(mode2,%d,%d,%d,%d,-)' % (NP.SIGN_X0 - NP.SHUFFLE_W, NP.SIGN_Y0, NP.SHUFFLE_W, NP.SIGN_H))
    # the cover: its space, its reflection to the screen's foot, and the room round it cleared without a
    # cover, above the reflection's rows, which the firmware keeps in the backdrop
    nx, ny, n = NP_COVER
    sx0, sy0 = max(nx - NP_SPILL, 0), max(ny - NP_SPILL, BAR)
    s = replace_once(s, '# with its reflection under it, angled if the setting says\n%Cr\n',
                     '# with its reflection under it to the screen\'s foot, fading as stock\'s, angled if the setting\n'
                     '# says\n%%Cr(%d,%d,%d)\n' % NP_REFLECTION)
    s = replace_once(s, '# 12 px round the cover\'s place, as far as a turned one goes, and the reflection\'s 22\n'
                        '# rows under it; before the cover\'s viewport, which draws over it\n'
                        '%Vl(spill,0,29,160,170,-)\n%Vl(info,12,41,136,136,-)\n',
                     '# 12 px round the cover\'s place, as far as a turned one goes; before the cover\'s viewport,\n'
                     '# which draws over it\n%%Vl(spill,%d,%d,%d,%d,-)\n%%Vl(info,%d,%d,%d,%d,-)\n'
                     % (sx0, sy0, nx + n + NP_SPILL - sx0, ny + n - sy0, nx, ny, n, n))
    # no album art view, as stock has none: no second %Cl, so the centre button skips it (wps.c)
    s = replace_once(s, '# normal | scrubber | album art | lyrics | rating | speed\n',
                     '# normal | scrubber | album art | lyrics | rating | speed; no album art here, as stock has\n'
                     '# none: there is no second, large cover\n')
    s = replace_once(s, '|%?C<%Vd(bigart)|%Vd(info)%Vd(pb)>|', '|%Vd(info)%Vd(pb)|')
    s = replace_once(s, '# album art view: a second, large album art; the small one above is\n'
                        '# hidden with the rest of the "info" viewports\n'
                        '%xl(F,Art Mask.bmp,0,0)\n%xl(G,Art Mask.bmp,260,0)\n%Vl(bigart,0,24,320,216,-)\n'
                        '# 200x200, the size Finder makes the covers in, so nothing is scaled, in the\n'
                        '# middle of the rows under the status bar\n%Cl(60,8,200,200,c,c)\n%Cd%xd(F)%xd(G)\n', '')
    s = replace_once(s, '%Vl(lyrics,8,29,304,207,5)%Vf(000000)\n',
                     '%%Vl(lyrics,8,%d,304,%d,5)%%Vf(000000)\n' % (BAR + 5, H - BAR - 5)
                     + LYRICS_HEAD + IDLE_CLOCK % CLOCK_FONT_ID)
    s = replace_once(s, '%Fl(7,17-Inter-Bold.fnt)\n',
                     '%%Fl(7,17-Inter-Bold.fnt)\n%%Fl(%d,%s)\n' % (CLOCK_FONT_ID, CLOCK_FONT))
    s = replace_once(s, '%Vl(speed,51,206,218,23,-)\n%kb(7,0,204,23,PB.bmp,mark,normal)',
                     '%%Vl(speed,%d,%d,%d,%d,-)\n%%kb(7,0,%d,%d,Bar Fill.bmp,backdrop,track,mark,normal)'
                     % (A.NP_BAR_X0 - 7, A.NP_BAR_Y, bw + 14, A.NP_BAR_ROWS, bw, A.NP_BAR_ROWS))
    s = replace_once(s, '%Vl(speed,30,207,17,12,-)', '%Vl(speed,26,207,17,12,-)')
    s = replace_once(s, '%Vl(speed,273,205,19,16,-)', '%Vl(speed,277,205,19,16,-)')
    s = replace_once(s, '%Vl(speed,58,225,204,13,2)', '%%Vl(speed,%d,226,%d,13,2)' % (A.NP_BAR_X0, bw))
    return '\n'.join(head) + '\n' + s


# Classic's Now Playing pictures this one draws as Classic does
CLASSIC_PICTURES = ['Scrub Hints.bmp', 'Volume Lock.bmp', 'Volume Right.bmp']
# and those that lie over the cover's reflection, which Classic draws on its ground: their ink with alpha, so
# that the reflection shows round them (unblended from the ground under each row, its first pixel)
CLASSIC_OVER_REFLECTION = ['Volume Left.bmp']


def unblended(rgb):
    """(h, w, 3) uint8 drawn on a light ground, each row's at its first pixel: (h, w, 4) uint8, the ink with the
    alpha that gives the picture back on that ground"""
    p = rgb.astype(float)
    ground = p[:, :1, :]
    a = np.clip(1 - p.min(-1, keepdims=True) / np.maximum(ground.min(-1, keepdims=True), 1), 0, 1)
    ink = np.where(a > 0, (p - ground * (1 - a)) / np.maximum(a, 1e-6), 0)
    a = np.round(a * 255)
    out = np.concatenate([np.clip(np.round(ink), 0, 255), a], -1).astype(np.uint8)
    out[a[..., 0] < 3] = 0
    return out


def classic_pictures():
    import shutil
    for name in CLASSIC_PICTURES:
        shutil.copyfile(os.path.join(CLASSIC, 'iClassic-Square', name), os.path.join(ART, name))
    for name in CLASSIC_OVER_REFLECTION:
        rgb = np.asarray(Image.open(os.path.join(CLASSIC, 'iClassic-Square', name)).convert('RGB'))
        C5.write_bmp32(os.path.join(ART, name), [unblended(rgb)])


# --- the firmware's glyphs ---------------------------------------------------------
def clock_h():
    """the Extras clock's hands for skin_engine/pane_clock.c: in sixteenths of a pixel, from the paneclock
    viewport's corner"""
    f = EX.fit()
    x0, y0 = EXTRAS_BOX[:2]
    s16 = lambda v: int(round(v * 16))
    lines = ['/* Made by themes/tools/make_classic7g_theme.py; not edited here. */',
             '/* Classic (7G)\'s Extras clock\'s hands (classic7g_extras.py), drawn by pane_clock.c: black',
             '   wedges from the pivot, broad there and pointed, no tails; the hub a white disc in a black one.',
             '   In sixteenths of a pixel, from the corner of the viewport labelled paneclock */',
             '#define CLASSIC7G_CLOCK_PIVOT_X16 %d' % s16(f['pivot'][0] - x0),
             '#define CLASSIC7G_CLOCK_PIVOT_Y16 %d' % s16(f['pivot'][1] - y0),
             '#define CLASSIC7G_CLOCK_HOUR_W16 %d' % s16(f['hour']['w0']),
             '#define CLASSIC7G_CLOCK_HOUR_TIP16 %d' % s16(f['hour']['tip']),
             '#define CLASSIC7G_CLOCK_MINUTE_W16 %d' % s16(f['minute']['w0']),
             '#define CLASSIC7G_CLOCK_MINUTE_TIP16 %d' % s16(f['minute']['tip']),
             '#define CLASSIC7G_CLOCK_HUB16 %d' % s16(f['hub']['black']),
             '#define CLASSIC7G_CLOCK_HUB_WHITE16 %d' % s16(f['hub']['white'])]
    write_if_changed(CLOCK_H, '\n'.join(lines) + '\n')


def write_if_changed(path, text):
    """written only when it changes, so that make doesn't rebuild its users for nothing"""
    if not os.path.exists(path) or open(path).read() != text:
        with open(path, 'w') as f:
            f.write(text)


def glyphs_h():
    cover = A.chevron()
    lines = ['/* Made by themes/tools/make_classic7g_theme.py; not edited here. */',
             '/* Classic (7G)\'s chevron at a list row\'s end, as a stock iPod classic\'s: %dx%d,'
             % (A.CHEVRON_W, A.CHEVRON_H),
             '   a stroke 2.9 px wide bent at the right; centred in a row of 24 (line.c), its ink on',
             '   the row\'s rows 5 to 17 */',
             '#define CLASSIC7G_CHEVRON_W %d' % A.CHEVRON_W,
             '#define CLASSIC7G_CHEVRON_H %d' % A.CHEVRON_H]
    lines += C5.alpha_table('classic7g_chevron_alpha', cover)
    write_if_changed(GLYPHS_H, '\n'.join(lines) + '\n')


def bar_h():
    """Cover Flow's title bar as the skin's across the screen with neither Battery Percentage nor Night Mode
    (bar_lines()), for classic5g_power.c, in the light look and the dark one: its rows' dither, which repeats
    every 4 px; the battery and the play and pause glyphs as runs over it (make_classic5g_theme.py runs()), each
    as the skin shows it; the battery's inside by its level, as BATTERY_FRAMES has it; the title's ink"""
    L = bar_layout(W)
    bx, by = L['bat'], 3
    hex16 = lambda vals: ' '.join('0x%04x,' % int(v) for v in vals)

    def look(dark):
        flat = dark_title_bar(W) if dark else A.title_bar(W)
        ground = dither565(flat)
        assert (ground == np.tile(ground[:, :4], (1, W // 4, 1))).all()
        bat = (lambda *a, **k: dark_battery(A.battery(*a, **k), 'bolt' if k.get('charging') else 'level')) \
            if dark else A.battery

        def over_bar(icon, x, y):
            img = ground.copy()
            h, w = icon.shape[:2]
            part = img[y:y + h, x:x + w]
            opaque = icon[..., 3:] == 255
            assert ((icon[..., 3] == 0) | (icon[..., 3] == 255)).all()
            img[y:y + h, x:x + w] = np.where(opaque, np.stack([np.asarray(C5.to565(c)) for c in
                                                               icon[..., :3].reshape(-1, 3)]).reshape(h, w, 3),
                                             part)
            return C5.runs(img, ground)

        def glyph(draw):
            g = flat.copy()
            draw(g, L['play'][0] + 2, 3)
            return C5.runs(dither565(g), ground)

        empty = bat(0)
        full_green, full_red = bat(22), bat(22, red=True)
        tones = {name: [C5.rgb565([[C5.to565(img[1 + y, 1 + col, :3])]])[0][0] for y in range(10)]
                 for name, img, col in (('green', full_green, 0), ('red', full_red, 0), ('end', empty, 0),
                                        ('empty', empty, 1))}
        ink = C5.rgb565([[C5.to565(MD.INK if dark else (0, 0, 0))]])[0][0]
        return {'rows': C5.rgb565(ground[:, :4]), 'tones': tones, 'ink': ink,
                'words': [('charging', 'the battery charging', over_bar(bat(22, charging=True), bx, by)),
                          ('charged', 'the battery charged', over_bar(bat(22), bx, by)),
                          ('battery', 'the battery, its inside drawn over it by its level', over_bar(empty, bx, by)),
                          ('play', 'the play glyph', glyph(A.draw_play)),
                          ('pause', 'the pause glyph', glyph(A.draw_pause))]}

    looks = [look(False), look(True)]
    lines = ['/* Made by themes/tools/make_classic7g_theme.py; not edited here. */',
             '/* Classic (7G)\'s title bar for Cover Flow, as its skin\'s across the screen (Classic-7G.sbs, and',
             '   Classic-7G-Dark.sbs in the dark look) with neither Battery Percentage nor Night Mode: rows 0-%d,'
             % (BAR - 1),
             '   the last its line, each row\'s RGB565 for x & 3, the backdrop\'s dither; the title in %s'
             % TITLE_FONT,
             '   from x 6, its cell\'s top on row %d, in %d px, in the look\'s ink; the battery and the play and'
             % (13 - TITLE.base(), L['title'][0] - 6),
             '   pause glyphs as runs over the bar, as classic5g_power_art.h\'s. The battery\'s inside: 22 columns',
             '   from x %d, rows %d-%d; of a level of 20, those filled, then a column ending the charge (none'
             % (bx + 1, by + 1, by + 10),
             '   when full), then the empty part; the charge red at a level of 2 and less */',
             '#define CLASSIC7G_BAR_ROWS %d' % BAR,
             '#define CLASSIC7G_TITLE_FONT "%s.fnt"' % TITLE_FONT,
             '#define CLASSIC7G_TITLE_X 6',
             '#define CLASSIC7G_TITLE_Y %d' % (13 - TITLE.base()),
             '#define CLASSIC7G_TITLE_ROOM %d' % (L['title'][0] - 6),
             '#define CLASSIC7G_BATTERY_X %d' % (bx + 1),
             '#define CLASSIC7G_BATTERY_Y %d' % (by + 1),
             '#define CLASSIC7G_BATTERY_COLS 22',
             'static const unsigned char classic7g_battery_fill[21] = {',
             '    ' + ' '.join('%d,' % round(22 * i / 20) for i in range(21)),
             '};',
             'struct classic7g_bar',
             '{',
             '    const unsigned short (*rows)[4];',
             '    const unsigned short *charging, *charged, *battery, *play, *pause;',
             '    /* the battery\'s inside, a colour a row */',
             '    const unsigned short *green, *red, *end, *empty;',
             '    unsigned short ink;',
             '};']
    for suffix, lk in (('', looks[0]), ('_dark', looks[1])):
        lines.append('/* the %s look */' % ('dark' if suffix else 'light'))
        lines.append('static const unsigned short classic7g_bar_rows%s[CLASSIC7G_BAR_ROWS][4] = {' % suffix)
        lines += ['    { %s },' % hex16(r).rstrip(',') for r in lk['rows']]
        lines.append('};')
        for name in ('green', 'red', 'end', 'empty'):
            lines += ['static const unsigned short classic7g_battery_%s%s[10] = {' % (name, suffix),
                      '    ' + hex16(lk['tones'][name]), '};']
        for name, comment, w in lk['words']:
            lines.append('/* %s */' % comment)
            lines.append('static const unsigned short classic7g_bar_%s%s[] = {' % (name, suffix))
            for i in range(0, len(w), 10):
                lines.append('    ' + hex16(w[i:i + 10]))
            lines.append('};')
    lines.append('/* by Dark Theme */')
    lines.append('static const struct classic7g_bar classic7g_bar_looks[2] = {')
    for suffix, lk in (('', looks[0]), ('_dark', looks[1])):
        names = ['classic7g_bar_rows' + suffix] + ['classic7g_bar_%s%s' % (n, suffix) for n in
                                                    ('charging', 'charged', 'battery', 'play', 'pause')] + \
            ['classic7g_battery_%s%s' % (n, suffix) for n in ('green', 'red', 'end', 'empty')]
        names.append('0x%04x' % int(lk['ink']))
        lines += ['    %s %s,' % ('{' if i == 0 else ' ', ', '.join(names[i:i + 3])) for i in range(0, len(names), 3)]
        lines[-1] = lines[-1][:-1] + ' },'
    lines.append('};')
    write_if_changed(BAR_H, '\n'.join(lines) + '\n')


# --- the hints' band under Settings' lists, as stock's Settings pane -----------------------------
HINT_FIRST_ROW = BAR      # the first row a band may start on, under the title bar


def hint_h():
    """the hints' band's ground for list.c (UI_METRIC_HINT_PANE): on each screen row from HINT_FIRST_ROW the
    Settings pane's slate, its columns past the list's shadow averaged, and the list's shadow over the band's top
    rows, Classic's at 100 % (make_pane_shadow.py); the same in both looks"""
    g = np.clip(np.round(A.pane_ground()[HINT_FIRST_ROW:, 30:].mean(1)), 0, 255).astype(int)
    shadow = PS.profile(100)
    lines = ['/* Made by themes/tools/make_classic7g_theme.py (hint_h()); not edited here. */',
             '/* Classic (7G)\'s hints\' band as a stock iPod classic\'s Settings pane (UI_METRIC_HINT_PANE): the',
             '   pane\'s slate on each screen row from CLASSIC7G_HINT_FIRST_ROW, R, G, B, its columns past the',
             '   list\'s shadow averaged; and the list\'s shadow over the band\'s first rows, each row so much of',
             '   256 to black. The same in both looks */',
             '#define CLASSIC7G_HINT_FIRST_ROW %d' % HINT_FIRST_ROW,
             'static const unsigned char classic7g_hint_ground[%d][3] = {' % len(g)]
    for i in range(0, len(g), 6):
        lines.append('    ' + ' '.join('{ %d, %d, %d },' % tuple(c) for c in g[i:i + 6]))
    lines += ['};', 'static const unsigned char classic7g_hint_shadow[%d] = {' % len(shadow),
              '    ' + ' '.join('%d,' % v for v in shadow), '};']
    write_if_changed(HINT_H, '\n'.join(lines) + '\n')


# --- the dark look, by Classic Dark's rule (make_dark_theme.py) ---------------------------------
# The dark look's pictures that are the light one's: the main menu's pane, dark in both as Classic Dark's, the
# radio's on its own dark title bar and band, About's logo on its ground, which is stock's in both, and the
# scrubber's knob, which reads on both
DARK_SAME = ['Note Icon.bmp', 'Photos Icon.bmp', 'Radio Icon.bmp', 'Radio Sign.bmp', 'Shuffle Pane.bmp',
             'Settings Logo.bmp', 'About Logo.bmp', 'Disk Track.bmp', 'Disk Fill.bmp', 'Extras.bmp',
             'Cover Shadow Top.bmp', 'Cover Shadow Left.bmp', 'Cover Shadow Right.bmp', 'Cover Shadow Foot.bmp',
             'Radio Battery.bmp', 'Radio Status.bmp', 'Scrub Knob.bmp'] + list(RADIO_VOLUME)
# the radio's ground dimmed as Classic Dark dims its radio's (B4BB8E to 4C5238)
RADIO_DIM = 0.42


def per_pixel(a, fn):
    """(h, w, 3) values through fn, from a pixel's (r, g, b) ints to another's: floats"""
    a = np.clip(np.round(a), 0, 255).astype(int)
    out = np.empty(a.shape, float)
    seen = {}
    for y in range(a.shape[0]):
        for x in range(a.shape[1]):
            p = tuple(int(v) for v in a[y, x])
            if p not in seen:
                seen[p] = fn(p)
            out[y, x] = seen[p]
    return out


def dark_rgba(a, fn=MD.header_pixel):
    """a picture with alpha, (h, w, 4) uint8, its colours through fn and its alpha kept: what is transparent
    stays so"""
    out = a.copy()
    out[..., :3] = to_u8(per_pixel(a[..., :3], fn))
    out[a[..., 3] == 0] = 0
    return out


def dark_title_bar(w):
    """the title bar as Classic Dark's: its gradient the way it runs in a dark grey (header_tone), its line near
    black. Not by header_pixel(), whose rule for the glyphs would light the rows under luma 191, which this
    gradient, darker at its foot than Classic's, reaches"""
    out = A.title_bar(w)
    out[:BAR - 1] = per_pixel(out[:BAR - 1], MD.header_tone)
    out[BAR - 1] = [max(0, c - 100) // 8 for c in A.BAR_LINE]
    return out


def dark_backdrops():
    g = ground()
    g[:, PANE:] = A.shade(g[:, PANE:], SHADOW)
    g[:BAR, :PANE] = dark_title_bar(PANE)
    g[BAR:, :PANE] = MD.BG
    write16('Classic7G_bd_dark.bmp', g, folder=os.path.join(ROOT, 'backdrops'))
    wide = np.empty((H, W, 3))
    wide[:] = MD.BG
    wide[:BAR] = dark_title_bar(W)
    write16('Wide Backdrop.bmp', wide, folder=DARK_ART)
    # Now Playing's from its own copy, its ground the one RGB565 colour the firmware packs MD.BG to, as floats
    # write16's dither keeps (as place_tile()'s): the cover's reflection (skin_display.c strip_ready()) goes
    # only where the backdrop equals the ground it samples beside the cover, so a dithered ground showed through
    # it as a grid of dots
    np_ground = wide.copy()
    np_ground[BAR:] = np.array([MD.BG[0] >> 3, MD.BG[1] >> 2, MD.BG[2] >> 3]) * (255.0 / np.array([31, 63, 31]))
    # Classic Dark's note on its darkened tile
    place_tile(np_ground, os.path.join(CLASSIC, 'iClassic-Square-Dark'))
    write16('Now Playing.bmp', np_ground, folder=DARK_ART)


def dark_np_bar(filled):
    """np_bar() in the dark look: the fill as it is, the track a dark gloss (header_tone); under each its
    reflection over the dark ground, the fill's at FILL_MIRROR's strengths, the track's at the light band's
    (its way from white toward the track's row it mirrors)"""
    n = len(A.TRACK)
    out = np.empty((A.NP_BAR_ROWS, A.NP_BAR_X1 - A.NP_BAR_X0, 3))
    out[:] = MD.BG
    bg = np.array(MD.BG, float)
    if filled:
        fr = A.fill_rows()
        for i, c in enumerate(fr):
            out[i] = c
        for i, a in enumerate(A.FILL_MIRROR):
            out[n + 1 + i] = bg + (np.array(fr[12 - i], float) - bg) * a
    else:
        track = [MD.header_tone(A.hexc(c)) for c in A.TRACK]
        for i, c in enumerate(track):
            out[i] = c
        for i, c in enumerate(A.TRACK_MIRROR):
            src = A.hexc(A.TRACK[n - 1 - i])
            a = min(1.0, (255 - sum(A.hexc(c)) / 3) / max(1, 255 - sum(src) / 3))
            out[n + 1 + i] = bg + (np.array(track[n - 1 - i], float) - bg) * a
    return out


def dark_classic_pictures():
    """Classic Dark's own of the pictures Classic's light ones are copied for; of those over the cover's
    reflection, the ink by glyph_pixel()'s rule: INK, as opaque as the light one's pixel is dark"""
    import shutil
    for name in CLASSIC_PICTURES:
        shutil.copyfile(os.path.join(CLASSIC, 'iClassic-Square-Dark', name), os.path.join(DARK_ART, name))
    for name in CLASSIC_OVER_REFLECTION:
        rgb = np.asarray(Image.open(os.path.join(CLASSIC, 'iClassic-Square', name)).convert('RGB')).astype(int)
        luma = (54 * rgb[..., 0] + 183 * rgb[..., 1] + 19 * rgb[..., 2]) >> 8
        alpha = np.round(255 * (1 - np.minimum(luma / 236, 1)))
        out = np.zeros(rgb.shape[:2] + (4,), np.uint8)
        out[..., :3] = MD.INK
        out[..., 3] = alpha
        out[alpha < 3] = 0
        C5.write_bmp32(os.path.join(DARK_ART, name), [out])


def dark_pictures():
    import shutil
    dark_backdrops()
    C5.write_bmp32(os.path.join(DARK_ART, 'Status Battery.bmp'),
                   [dark_battery(f, k) for f, k in zip(BATTERY_FRAMES, BATTERY_KINDS)])
    C5.write_bmp16(os.path.join(DARK_ART, 'Status Playing.bmp'), rows_of(playing_frames(dark_title_bar(W))))
    C5.write_bmp32(os.path.join(DARK_ART, 'Status Hold.bmp'), [dark_rgba(A.hold_lock())])
    C5.write_bmp32(os.path.join(DARK_ART, 'Radio Hold.bmp'), [dark_rgba(lock())])
    C5.write_bmp32(os.path.join(DARK_ART, 'Status Night.bmp'), [dark_rgba(C5.MOON)])
    C5.write_bmp32(os.path.join(DARK_ART, 'Status Radio.bmp'), [dark_rgba(RADIO.title_sign_rgba())])
    write565('Bar Fill.bmp', dark_np_bar(True), folder=DARK_ART)
    write565('Bar Track.bmp', dark_np_bar(False), folder=DARK_ART)
    C5.write_bmp16(os.path.join(DARK_ART, 'Radio Backdrop.bmp'), rows_of(RADIO.screen_backdrop(RADIO_DIM)))
    dark_classic_pictures()
    for name, frames in np_signs().items():
        if name not in DARK_SAME:
            C5.write_bmp32(os.path.join(DARK_ART, name), [dark_rgba(f) for f in frames])
    # the idle clock's signs in the ink of its time, which Dark Theme's rule (DARK_TEXT) gives
    for name, a in CLOCK.pictures(MD.INK).items():
        C5.write_bmp32(os.path.join(DARK_ART, name), [a])
    for name in DARK_SAME:
        shutil.copyfile(os.path.join(ART, name), os.path.join(DARK_ART, name))


DARK_TEXT = {k.upper(): v for k, v in MD.TEXT.items()}
DARK_TEXT[INFO_INK] = DARK_TEXT['666666']       # Now Playing's details: Classic Dark's artist's
DARK_BACK = {k.upper(): v for k, v in MD.BACK.items()}


def dark_skin(text, colours):
    """a light skin's text for the dark look, whose pictures are in its own folder (by the skin's name); with
    colours, its inks and grounds by Classic Dark's tables. The radio's keep theirs: its title bar is dark in
    both, and the firmware reads its viewports' colours (radio_skin.c)"""
    head = HEADER + '# The dark look\'s (Dark Theme), made from the light one\'s by Classic Dark\'s rule.\n'
    assert text.startswith(HEADER)
    text = head + text[len(HEADER):]
    if colours:
        def sub(m):
            table = DARK_TEXT if m.group(1) == 'f' else DARK_BACK
            return '%%V%s(%s)' % (m.group(1), table.get(m.group(2).upper(), m.group(2)))
        text = re.sub(r'%V([fb])\(([0-9A-Fa-f]{6})\)', sub, text)
    return text


def check_pictures(text, folder):
    """every picture the skin names in its folder is there"""
    text = '\n'.join(line for line in text.split('\n') if not line.startswith('#'))
    names = re.findall(r'%x[lL]\([^,]+,([^,)]+)', text) + re.findall(r'%X[WS]?\(([^)]+)\)', text) + \
        re.findall(r'%(?:pb|pv|kb|nu)\([^)]*?,([^,)]+\.bmp)', text)
    for name in names:
        if not name.startswith('/'):
            assert os.path.exists(os.path.join(folder, name)), name


logo_xy = shadow_parts = None


def main():
    global logo_xy, shadow_parts
    p = argparse.ArgumentParser()
    p.add_argument('--natural-earth', help='the folder with ne_110m_land.geojson and ne_110m_lakes.geojson')
    args = p.parse_args()
    os.makedirs(ART, exist_ok=True)
    os.makedirs(DARK_ART, exist_ok=True)
    os.makedirs(os.path.join(ROOT, 'backdrops'), exist_ok=True)
    glyphs_h()
    clock_h()
    bar_h()
    hint_h()
    write_if_changed(SETTINGS_H, SETTINGS.header(RADIO.speakers_moved(SETTINGS.VOLUME_SPEAKERS)))
    backdrops()
    bar_pictures()
    logo_xy, shadow_parts = pane_pictures(args.natural_earth)
    np_pictures()
    radio_pictures()
    classic_pictures()
    dark_pictures()
    for ext, text in (('sbs', sbs()), ('wps', wps()), ('fms', fms())):
        dark = dark_skin(text, ext != 'fms')
        for name, folder, t in ((NAME, ART, text), (DARK_NAME, DARK_ART, dark)):
            check_pictures(t, folder)
            with open(os.path.join(WPS, name + '.' + ext), 'w') as f:
                f.write(t)


if __name__ == '__main__':
    main()
