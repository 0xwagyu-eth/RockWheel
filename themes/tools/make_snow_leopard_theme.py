#!/usr/bin/env python3
"""Snow Leopard, a look after Mac OS X 10.6 and its iTunes: its skins and
pictures, all of them made here, never edited by hand.

    python3 themes/tools/make_snow_leopard_theme.py

writes themes/Snow-Leopard/.rockbox: wps/Snow-Leopard.sbs (the title bar over
every list, and the main menu's pane), .wps (Now Playing) and .fms (the
radio), the pictures in wps/Snow-Leopard and backdrops/SnowLeopard_bd.bmp; and
the dark look's, Dark Theme's, beside them with "-Dark" and "_dark". For the
320x240 screens alone.

The lists' skin is Classic's (make_classic7g_theme.py), with this theme's title
bar, its title in the middle, and the pane's icons painted over this theme's
ground. Now Playing is written here; its small signs are Modern's in this
theme's inks (make_zune_theme.py recolour()). The radio is Classic's.

The window's buttons, the aurora behind the pane, the display and the bars are
drawn here: nothing is taken from Apple's pictures.

Needs Pillow and numpy.
"""
import os
import re
import shutil
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_classic7g_theme as C7  # noqa: E402
import make_zune_theme as SIGNS  # noqa: E402

A, C5, MD = C7.A, C7.C5, C7.MD
W, H, BAR, PANE = C7.W, C7.H, C7.BAR, C7.PANE
CLASSIC_ART = C7.ART
CLASSIC_FMS = os.path.join(C7.WPS, 'Classic-7G.fms')
NAME = 'Snow-Leopard'
ROOT = os.path.join(HERE, '..', NAME, '.rockbox')
WPS = os.path.join(ROOT, 'wps')
HEADER = '# Made by themes/tools/make_snow_leopard_theme.py; not edited here.\n'
LIST_FONT = '19-Inter-SemiBold'
hexc = A.hexc

LOOKS = {
    NAME: dict(
        BD='SnowLeopard_bd.bmp', SOURCE='Modern', PINK='DE244A', EMPTY='73757B',
        # a window's title bar and toolbar, top to foot, and its line
        TOP='e4e4e4', FOOT='a8a8a8', LIT='f4f4f4', LINE='515151', TITLE='2b2b2b',
        LIST='FFFFFF', SOURCE_LIST='D6DDE5', TEXT='000000',
        # iTunes' display: its glass over and under the middle, its ink
        GLASS=('f7f9e8', 'eaeed3', 'dfe4c4', 'e9edd2'), RIM='6e6f62', INK='24261C', DIM='55584A',
        TROUGH='c3c8a8', SIGN='3A3A3A', OFF='7E7E7E', ON='1F62C4'),
    NAME + '-Dark': dict(
        BD='SnowLeopard_bd_dark.bmp', SOURCE='Modern-Dark', PINK='FF345A', EMPTY='8C8E94',
        TOP='5c5d60', FOOT='36373a', LIT='737478', LINE='0c0c0c', TITLE='e6e6e8',
        LIST='292829', SOURCE_LIST='313439', TEXT='EDEDEF',
        GLASS=('2b3138', '22272d', '1a1e23', '20252b'), RIM='0a0a0a', INK='DCEBFA', DIM='93A3B3',
        TROUGH='3c444d', SIGN='D8D8DA', OFF='85868A', ON='6EA4EA'),
}


def choose(name):
    """the look the functions below make"""
    globals().update(LOOKS[name], LOOK=name, ART=os.path.join(WPS, name))
    os.makedirs(ART, exist_ok=True)


def lerp(a, b, t):
    return np.asarray(a, float) * (1 - t) + np.asarray(b, float) * t


def supersampled(w, h, draw, k=8):
    """(h, w, 4) uint8 of what draw(d, k) draws k times as large"""
    im = Image.new('RGBA', (w * k, h * k), (0, 0, 0, 0))
    draw(ImageDraw.Draw(im), k)
    a = np.asarray(im).astype(float)
    a[..., :3] *= a[..., 3:] / 255
    a = a.reshape(h, k, w, k, 4).mean((1, 3))
    alpha = np.maximum(a[..., 3:], 1e-6)
    return np.concatenate([a[..., :3] * 255 / alpha, a[..., 3:]], -1).clip(0, 255).round().astype(np.uint8)


# ---- a window ------------------------------------------------------------
BUTTONS = (('ff6a5e', 'c8281c'), ('ffd04a', 'c98d10'), ('8fdc55', '3f9a1c'))
BUTTON_X, BUTTON_STEP, BUTTON_D = 7, 15, 11
TITLE_X = BUTTON_X + 2 * BUTTON_STEP + BUTTON_D + 6
TITLE_LEAST = 36                # "iPod"


def button(light, dark):
    """one of the three, a glass bead: deep at its top, glowing at its foot, a gleam under its rim"""
    n = BUTTON_D
    k = 16
    y, x = np.mgrid[0:n * k, 0:n * k].astype(float)
    u, v = (x + .5) / (n * k) * 2 - 1, (y + .5) / (n * k) * 2 - 1
    r = np.hypot(u, v)
    c = lerp(hexc(dark), hexc(light), np.clip(.25 + .5 * (v + 1), 0, 1)[..., None])
    c = lerp(c, (255, 255, 255), (.35 * np.exp(-((v - .75) / .35) ** 2 - (u / .6) ** 2))[..., None])
    gleam = ((u / .55) ** 2 + ((v + .52) / .3) ** 2) < 1
    c = lerp(c, (255, 255, 255), (gleam * .75)[..., None])
    c = lerp(c, np.array(hexc(dark)) * .55, np.clip((r - .8) / .15, 0, 1)[..., None])
    a = np.concatenate([c, ((r < 1) * 255.0)[..., None]], -1)
    a[..., :3] *= a[..., 3:] / 255
    a = a.reshape(n, k, n, k, 4).mean((1, 3))
    alpha = np.maximum(a[..., 3:], 1e-6)
    return np.concatenate([a[..., :3] * 255 / alpha, a[..., 3:]], -1).clip(0, 255).round().astype(np.uint8)


def chrome(w, rows, top=None, foot=None):
    """a bar of the window's grey, rows high, lit along its top, over its line"""
    t = np.arange(rows - 1)[:, None, None] / (rows - 2)
    out = np.zeros((rows, w, 3))
    out[:rows - 1] = lerp(hexc(top or TOP), hexc(foot or FOOT), t)
    out[0] = hexc(LIT)
    out[rows - 1] = hexc(LINE)
    return out


def window_top(w, rows=BAR):
    out = chrome(w, rows)
    for i, (light, dark) in enumerate(BUTTONS):
        A.paste_rgba(out, button(light, dark), BUTTON_X + i * BUTTON_STEP, 4)
    return out


# ---- the pane ------------------------------------------------------------
def aurora():
    """the pane's (240, 160, 3) ground: curtains of light over a violet night, dark at the foot, where the
    pane's words are"""
    y, x = np.mgrid[0:240, 0:160].astype(float)
    u, v = x / 160, y / 240
    g = np.zeros((240, 160, 3))
    stops = ((0, '1b1147'), (.35, '3c2a86'), (.62, '2c2f86'), (1, '0a1238'))
    for (a, ca), (b, cb) in zip(stops, stops[1:]):
        m = (v >= a) & (v <= b)
        g[m] = lerp(hexc(ca), hexc(cb), ((v - a) / (b - a))[..., None])[m]
    light = np.zeros_like(g)
    # each curtain: its foot's line across the pane, how far it reaches up from it, its colours, its strength
    for foot, bend, phase, reach, low, high, strength in (
            (.66, .07, .4, .42, 'd85fd0', '5a4fe0', .75),
            (.52, .10, 2.1, .36, '6fb4ff', '7a3fd0', .60),
            (.78, .05, 4.0, .30, '3fd0d8', '3a50c8', .38)):
        line = foot + bend * np.sin(u * 4.2 + phase) + .03 * np.sin(u * 11 + phase * 2)
        up = (line - v) / reach
        body = np.where(up >= 0, np.exp(-up * 2.4), np.exp(-(up * reach / .018) ** 2))
        # its folds, rays that lean with the line
        fold = .62 + .38 * np.sin(u * 34 + 5 * np.sin(u * 5 + phase) + up * 1.5) * np.sin(u * 13 + phase)
        c = lerp(hexc(low), hexc(high), np.clip(up * 1.3, 0, 1)[..., None])
        light += c * (body * fold * strength)[..., None]
    g = 255 - (255 - g) * (255 - np.clip(light, 0, 255)) / 255
    rng = np.random.default_rng(106)
    for _ in range(70):
        sx, sy = rng.integers(0, 160), int(rng.random() ** 1.4 * 200)
        g[sy, sx] = lerp(g[sy, sx], (255, 255, 255), rng.uniform(.15, .7))
    g *= (1 - .55 * np.clip((v - .62) / .3, 0, 1))[..., None]
    return np.clip(g, 0, 255)


def extras(old, new):
    """Classic's map and clock moved from its pane's ground onto this one's: what is lighter than the old
    ground as so much white, what is darker as so much shade, the clock itself as it is"""
    x0, y0, x1, y1 = C7.EXTRAS_BOX
    a = np.asarray(Image.open(os.path.join(CLASSIC_ART, 'Extras.bmp')).convert('RGB')).astype(float)
    old, new = (g[y0:y1, x0 - PANE:x1 - PANE] for g in (old, new))
    share = ((a - old) / (255 - old)).mean(2, keepdims=True)
    share[np.abs(share) < .02] = 0
    out = np.where(share > 0, lerp(new, (255, 255, 255), np.clip(share, 0, 1)),
                   new * np.clip((a / old).mean(2, keepdims=True), 0, 1))
    yy, xx = np.mgrid[0:y1 - y0, 0:x1 - x0]
    disc = np.hypot(xx - 79.5, yy - 77.5) < 49
    out[disc] = a[disc]
    C7.write16('Extras.bmp', out, x0, y0)


# ---- Now Playing's pictures ----------------------------------------------
TOOL = 76                       # the window's top with the display in it, its line the last row
LCD_X, LCD_Y, LCD_W, LCD_H = 10, 22, 300, 49
FOOT_Y = 218                    # the bar at the window's foot
BLACK = 0


def display_panel(out):
    """iTunes' display let into the window's top"""
    k = 8
    def rounded(x0, y0, x1, y1, r):
        im = Image.new('L', (W * k, TOOL * k), 0)
        ImageDraw.Draw(im).rounded_rectangle((x0 * k, y0 * k, x1 * k - 1, y1 * k - 1), radius=r * k, fill=255)
        return (np.asarray(im).reshape(TOOL, k, W, k).mean((1, 3)) / 255)[..., None]
    x0, y0, x1, y1 = LCD_X, LCD_Y, LCD_X + LCD_W, LCD_Y + LCD_H
    top = out[:TOOL]
    top[:] = lerp(top, lerp(top, (255, 255, 255), .45 if LOOK == NAME else .12), rounded(x0, y0 + 1, x1, y1 + 1, 6))
    top[:] = lerp(top, hexc(RIM), rounded(x0, y0, x1, y1, 6))
    glass = np.zeros_like(top)
    half = LCD_H // 2
    for i in range(LCD_H):
        a, b, t = (GLASS[0], GLASS[1], i / half) if i < half else (GLASS[2], GLASS[3], (i - half) / (LCD_H - half))
        glass[y0 + i] = lerp(hexc(a), hexc(b), t)
    glass[y0 + 1] *= .84        # the rim's shade on it
    glass[y0 + 2] *= .94
    top[:] = lerp(top, glass, rounded(x0 + 1, y0 + 1, x1 - 1, y1 - 1, 5))


def now_playing():
    out = np.full((H, W, 3), float(BLACK))
    out[:TOOL] = window_top(W, TOOL)
    display_panel(out)
    out[FOOT_Y:] = chrome(W, H - FOOT_Y + 1)[:H - FOOT_Y]
    out[FOOT_Y - 1] = hexc(LINE)
    C7.write16('Now Playing.bmp', out)


def rgba_file(name, a):
    C5.write_bmp32(os.path.join(ART, name), [a])


KNOB_H = 13                     # a bar's picture's rows, its knob's, which the firmware cuts at them


def track(w, h, line, fill, inside):
    """a bar's trough or its fill, h rows in the middle of KNOB_H: a line round it, and inside it"""
    whole = np.zeros((KNOB_H, w, 4), np.uint8)
    a = whole[(KNOB_H - h) // 2:(KNOB_H + h) // 2]
    a[..., :3], a[..., 3] = hexc(line), 255
    a[1:h - 1, 1:w - 1, :3] = hexc(fill)
    if inside:                  # the fill goes to its end without the line there
        a[1:h - 1, 1:, :3] = hexc(fill)
    return whole


def np_pictures():
    now_playing()
    # the play sign's ground is the bar's, which runs on under the display here
    C5.write_bmp16(os.path.join(ART, 'Status Playing Tall.bmp'),
                   C7.rows_of(C7.playing_frames(window_top(W, TOOL)[:BAR])))
    rgba_file('Bar Track.bmp', track(TIME_W, 7, DIM, TROUGH, False))
    rgba_file('Bar Fill.bmp', track(TIME_W, 7, DIM, DIM, True))
    rgba_file('Wide Track.bmp', track(WIDE_W, 7, '5a5a5a', 'c9c9c9', False))
    blue = track(WIDE_W, 7, '1f4f93', '5c93d5', True)
    blue[4:6, 1:, :3] = hexc('9cc0ec')
    rgba_file('Wide Fill.bmp', blue)
    # the display's playhead, a diamond; the scrubber's, and the volume's knob, a bead of steel
    rgba_file('Diamond.bmp', supersampled(11, 13, lambda d, k: d.polygon(
        [(5.5 * k, k), (11 * k, 6.5 * k), (5.5 * k, 12 * k), (0, 6.5 * k)], fill=hexc(INK) + (255,))))
    rgba_file('Diamond On.bmp', supersampled(13, 13, lambda d, k: (
        d.polygon([(6.5 * k, 0), (13 * k, 6.5 * k), (6.5 * k, 13 * k), (0, 6.5 * k)], fill=hexc('1f4f93') + (255,)),
        d.polygon([(6.5 * k, 1.6 * k), (11.4 * k, 6.5 * k), (6.5 * k, 11.4 * k), (1.6 * k, 6.5 * k)],
                  fill=hexc('5c93d5') + (255,)))))
    knob = supersampled(13, 13, lambda d, k: (
        d.ellipse((0, 0, 13 * k - 1, 13 * k - 1), fill=hexc('4a4a4a') + (255,)),
        d.ellipse((k, k, 12 * k - 1, 12 * k - 1), fill=hexc('dcdcdc') + (255,))))
    shade = np.linspace(1.12, .78, 13)[:, None, None]
    knob[..., :3] = (knob[..., :3] * shade).clip(0, 255)
    rgba_file('Knob.bmp', knob)
    # the note of a song without a cover, on a tile of the source list's blue
    tile = np.zeros((COVER, COVER, 3))
    tile[:] = lerp(hexc('8d9db4'), hexc('4a5870'), np.linspace(0, 1, COVER)[:, None, None])
    note = np.asarray(Image.open(os.path.join(CLASSIC_ART, 'Note Icon.bmp')).convert('RGB')).astype(float)
    bx0, by0, bx1, by1 = C7.NOTE.BOX
    old = A_PANE_GROUND[by0:by1, bx0 - PANE:bx1 - PANE]
    share = np.clip(((note - old) / (255 - old)).mean(2, keepdims=True), 0, 1)
    ny, nx = (COVER - share.shape[0]) // 2, (COVER - share.shape[1]) // 2
    part = tile[ny:ny + share.shape[0], nx:nx + share.shape[1]]
    part[:] = lerp(part, (255, 255, 255), share)
    C7.write16('No Cover.bmp', tile)
    # Modern's signs in this window's inks
    SIGNS.SOURCE, SIGNS.PICS = SOURCE, ART
    for name in ('Repeat', 'Shuffle'):
        SIGNS.recolour(name + '.bmp', flat=OFF, out=name + ' Off.bmp')
        SIGNS.recolour(name + '.bmp', {PINK: ON, 'FFFFFF' if 'Dark' in LOOK else '000000': ON})
    for name in ('Ratings', 'Ratings RTL'):
        SIGNS.recolour(name + '.bmp', flat=SIGN)
    for name in ('Stars', 'Stars RTL', 'Half Star', 'Half Star RTL'):
        SIGNS.recolour(name + '.bmp', two=(ON, OFF))
    for name in ('Volume Left', 'Volume Lock', 'Pitch Slower', 'Pitch Faster', 'Pitch Normal'):
        SIGNS.recolour(name + '.bmp', flat=SIGN)


# ---- the skins -----------------------------------------------------------
def centred_bar(text):
    """Classic's title bar's lines with the title in the middle of the window, clear of its buttons and of what
    is right of it; on the main menu's half bar in the room between them, and none where that is under
    TITLE_LEAST, as beside Battery Percentage"""
    def place(m):
        label, y, w, rest = m.group(1), m.group(2), int(m.group(3)), m.group(4)
        right, wide = 6 + w, label.endswith('w')
        left = max(TITLE_X, W - right) if wide else TITLE_X
        room = right - left
        return '%%Vl(%s,%d,%s,%d,%s)%%Vf(%s)\n%s' % (label, left, y, max(room, 1), rest, TITLE,
                                                   '%ac' + m.group(5) if room >= TITLE_LEAST else '')
    text = re.sub(r'%Vl\((tk?p?n?[wh]),6,(\d+),(\d+),(\d+,\d+)\)%Vf\(000000\)\n%al(.*)', place, text)
    return re.sub(r'(%Vl\(level[wh],[^)]*\))%Vf\(000000\)', r'\1%Vf(' + TITLE + ')', text)


def own_header(text, says):
    lines = text.split('\n')
    while lines and lines[0].startswith('#'):
        lines.pop(0)
    return HEADER + '# ' + LOOK + ': ' + says + '\n' + '\n'.join(lines)


def sbs():
    text = own_header(centred_bar(C7.sbs()), 'the title bar over every list, and the main menu\'s pane')
    for name, ground in (('wide', LIST), ('half', SOURCE_LIST)):
        text, n = re.subn(r'(%%Vi\(%s,[^)]*\))%%Vf\(000000\)%%Vb\(FFFFFF\)' % name,
                          r'\1%Vf(' + TEXT + ')%Vb(' + ground + ')', text)
        assert n == 1, name
    return text


COVER, COVER_Y = 116, 81
COVER_X = (W - COVER) // 2
MIRROR = FOOT_Y - 1 - COVER_Y - COVER
TIME_X, TIME_W = 62, 196
BAR_Y = 58
WIDE_X, WIDE_W = 60, 200
LOW = FOOT_Y + 4


def np_title_bar():
    """the title bar's lines of the lists' skin, for a bar across the screen"""
    title = ('%al%?LK<' + C7.TIME + '|%s%Sx(Now Playing)>')
    lines = centred_bar('\n'.join(C7.bar_lines(W, 'w', title, fonts=(3, 4))))
    text = '\n'.join([C7.bar_choice('w', W)] + C7.BAR_PICTURES) + '\n' + lines + '\n'
    return text.replace('Status Playing.bmp', 'Status Playing Tall.bmp')


def lcd_lines(name, title, line):
    return ('%%Vl(%s,%d,%d,%d,15,5)%%Vf(%s)\n%%s%%ac%s%%iE\n' % (name, LCD_X + 8, LCD_Y + 4, LCD_W - 16, INK, title)
            + '%%Vl(%s,%d,%d,%d,14,2)%%Vf(%s)\n%%s%%ac%s\n' % (name, LCD_X + 8, LCD_Y + 19, LCD_W - 16, DIM, line))


def wps():
    song = '%?it<%it|%fn>'
    album = '%?id<%id|%Sx(Unknown Album)>'
    artist = '%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>'
    author = '%?ia<%ia|%?iA<%iA|%Sx(Unknown Author)>>'
    stars = ('%?Sr<%?rr<' + '|'.join('%%xd(g%s)' % c for c in 'abcdefghijk') + '>|%?rr<'
             + '|'.join('%%xd(G%s)' % c for c in 'abcdefghijk') + '>>')
    whole = ('%?Sr<%?rr<%xd(ta)|%xd(ta)%xd(hsr0)|%xd(tb)|%xd(tb)%xd(hsr1)|%xd(tc)|%xd(tc)%xd(hsr2)'
             '|%xd(td)|%xd(td)%xd(hsr3)|%xd(te)|%xd(te)%xd(hsr4)|%xd(tf)>|%?rr<%xd(Ta)|%xd(Ta)%xd(hsl0)'
             '|%xd(Tb)|%xd(Tb)%xd(hsl1)|%xd(Tc)|%xd(Tc)%xd(hsl2)|%xd(Td)|%xd(Td)%xd(hsl3)|%xd(Te)'
             '|%xd(Te)%xd(hsl4)|%xd(Tf)>>')
    halves = ''.join('%%xl(hsl%d,Half Star.bmp,%d,0)\n%%xl(hsr%d,Half Star RTL.bmp,%d,0)\n'
                     % (i, 30 * i, i, 119 - 30 * i) for i in range(5))
    lcd = '%?kk<%Vd(song)|%Vd(show)|%Vd(book)>%Vd(times)'
    art = '%?C<%Vd(art)|%Vd(noart)>'
    foot = '%Vd(place)%Vd(modes)%?kk<%?St(now playing rating)<%Vd(small)|%?rr<|%Vd(small)>|>>'
    normal = lcd + '%Vd(pb)' + art
    out = [HEADER + '# ' + LOOK + ': Now Playing, iTunes\' display over the cover', '%wd', '%X(Now Playing.bmp)',
           '%Fl(2,14-Inter-Medium.fnt)', '%Fl(3,' + C7.TITLE_FONT + '.fnt,512)', '%Fl(4,' + C7.LEVEL_FONT + '.fnt)',
           '%Fl(5,15-Inter-SemiBold.fnt)',
           '# the views, cycled with the centre button:',
           '# normal | scrubber | album art | lyrics | rating | speed',
           '%?mw<' + normal + '%?mv(2.0)<%Vd(volume)|' + foot + '>'
           '|' + lcd + '%Vd(scrub)' + art + foot +
           '|%Vd(black)%?C<%Vd(bigart)|%Vd(bignote)>'
           '|' + lcd + '%Vd(pb)%Vd(lyrics)' + foot +
           '|' + normal + '%Vd(rating)'
           '|' + normal + '%Vd(speed)>',
           np_title_bar().rstrip(),
           '# the display: a song\'s name, its artist and album; a podcast\'s show and date; a book\'s author and chapter',
           lcd_lines('song', song, artist + ' — ' + album).rstrip(),
           lcd_lines('show', song, album + '%?kd< · %kd|>').rstrip(),
           lcd_lines('book', song, author + '%?kc< · %kc|>').rstrip(),
           '%%Vl(times,%d,%d,%d,14,2)%%Vf(%s)' % (LCD_X + 9, BAR_Y - 4, LCD_W - 18, DIM), '%al%pc%ar−%pr',
           '%xl(K,Bar Track.bmp,0,0)', '%xl(k,Diamond.bmp,0,0)', '%xl(q,Diamond On.bmp,0,0)',
           '%%Vl(pb,%d,%d,%d,13,-)' % (TIME_X - 6, BAR_Y - 3, TIME_W + 12),
           '%%pb(6,0,%d,13,Bar Fill.bmp,backdrop,K,slider,k,slidercentre)' % TIME_W,
           '%%Vl(scrub,%d,%d,%d,13,-)' % (TIME_X - 6, BAR_Y - 3, TIME_W + 12),
           '%%pb(6,0,%d,13,Bar Fill.bmp,backdrop,K,slider,q,slidercentre)' % TIME_W,
           '# the cover over its reflection, on black',
           '%%Cl(0,0,%d,%d,c,c)' % (COVER, COVER), '%%Cr(%d,96)' % MIRROR,
           '%%Vl(art,%d,%d,%d,%d,-)' % (COVER_X, COVER_Y, COVER, COVER + MIRROR), '%Cd',
           '%xl(O,No Cover.bmp,0,0)', '%%Vl(noart,%d,%d,%d,%d,-)' % (COVER_X, COVER_Y, COVER, COVER), '%xd(O)',
           '# the bar at the foot: shuffle and repeat, the place in the list, the stars',
           '%xl(R,Repeat.bmp,0,0,4)', '%xl(S,Shuffle.bmp,0,0,2)', '%xl(r,Repeat Off.bmp,0,0,4)',
           '%xl(s,Shuffle Off.bmp,0,0,2)',
           '%%Vl(modes,10,%d,17,13,-)' % LOW, '%?ps<%?pa<%xd(Sb)|%xd(Sa)>|%xd(sa)>',
           '%%Vl(modes,36,%d,17,13,-)' % LOW, '%?mm<%xd(ra)|%xd(Ra)|%xd(Rb)|%xd(Rc)|%xd(Rd)>',
           '%%Vl(place,90,%d,140,14,2)%%Vf(%s)' % (LOW, TITLE), '%ac%pp %Sx(of) %pe',
           '%xl(G,Ratings.bmp,0,0,11)', '%xl(g,Ratings RTL.bmp,0,0,11)',
           '%%Vl(small,%d,%d,76,12,-)' % (W - 10 - 76, LOW + 1), stars,
           '# the volume there as the wheel turns, its lock at a limit (%nL)',
           '%xl(v,Volume Left.bmp,0,0)', '%xl(lk,Volume Lock.bmp,0,0)', '%xl(w,Wide Track.bmp,0,0)',
           '%xl(n,Knob.bmp,0,0)',
           '%%Vl(volume,%d,%d,12,10,-)' % (WIDE_X - 26, LOW + 2), '%xd(v)',
           '%%Vl(volume,%d,%d,%d,13,-)' % (WIDE_X - 6, LOW, WIDE_W + 12),
           '%%pv(6,0,%d,13,Wide Fill.bmp,backdrop,w,slider,n,slidercentre)' % WIDE_W, '%xA(Wide Fill.bmp)',
           '%%Vl(volume,%d,%d,8,10,-)' % (WIDE_X + WIDE_W + 14, LOW + 2), '%nL(-,lk)',
           '# rating: five large stars there, a half star\'s picture over the star after them',
           '%xl(T,Stars.bmp,0,0,6)', '%xl(t,Stars RTL.bmp,0,0,6)', halves.rstrip(),
           '%%Vl(rating,89,%d,142,22,-)' % FOOT_Y, whole,
           '# the large cover on black under the title bar, and the note in its place',
           '%%Vl(black,0,%d,%d,%d,-)' % (BAR, W, H - BAR), '%%dr(0,0,%d,%d,000000)' % (W, H - BAR),
           '%Cl(0,0,212,212,c,c)', '%Vl(bigart,54,24,212,212,-)', '%dr(0,0,212,212,000000)', '%Cd',
           '%%Vl(bignote,%d,%d,%d,%d,-)' % (COVER_X, 72, COVER, COVER), '%xd(O)',
           '# Pitch, or a podcast\'s or a book\'s speed, there: its bar between a tortoise and a hare, its value',
           '%xl(slower,Pitch Slower.bmp,0,0)', '%xl(faster,Pitch Faster.bmp,0,0)', '%xl(normal,Pitch Normal.bmp,0,11)',
           '%%Vl(speed,14,%d,13,9,-)' % (LOW + 3), '%xd(slower)',
           '%%Vl(speed,34,%d,%d,17,-)' % (LOW, WIDE_W + 4),
           '%%kb(2,0,%d,13,Wide Fill.bmp,backdrop,w,mark,normal)' % WIDE_W,
           '%%Vl(speed,%d,%d,12,10,-)' % (34 + WIDE_W + 10, LOW + 2), '%xd(faster)',
           '%%Vl(speed,%d,%d,52,14,2)%%Vf(%s)' % (W - 60, LOW, TITLE), '%ar%kv',
           '# the lyrics, where the cover is', '%%Vl(lyrics,12,%d,296,%d,1)%%Vf(FFFFFF)%%Vb(000000)'
           % (TOOL + 4, FOOT_Y - TOOL - 6)]
    return '\n'.join(out) + '\n'


def fms():
    """Classic's, whose pictures are copied"""
    for name in os.listdir(CLASSIC_ART):
        if name.startswith('Radio ') and name not in ('Radio Icon.bmp', 'Radio Sign.bmp'):
            shutil.copyfile(os.path.join(CLASSIC_ART, name), os.path.join(ART, name))
    return own_header(open(CLASSIC_FMS).read(), 'the radio, Classic\'s')


# ---- Classic's generator put to this theme's files, bar and ground -------
A_PANE_GROUND = A.pane_ground()


def borrow():
    ground = aurora()
    A.title_bar = window_top
    A.pane_ground = lambda: ground.copy()
    C7.ROOT, C7.NAME, C7.WPS = ROOT, NAME, WPS
    C7.LIST = C7.Font(LIST_FONT)
    C7.LIST_FONT = LIST_FONT
    return ground


def backdrops(ground):
    g = np.empty((H, W, 3))
    g[:] = hexc(SOURCE_LIST)
    g[:BAR, :PANE] = window_top(PANE)
    g[:, PANE:] = A.shade(ground, C7.PS.profile(60))
    C7.write16(BD, g, folder=os.path.join(ROOT, 'backdrops'))
    wide = np.empty((H, W, 3))
    wide[:] = hexc(LIST)
    wide[:BAR] = window_top(W)
    C7.write16('Wide Backdrop.bmp', wide)


def main():
    os.makedirs(os.path.join(ROOT, 'backdrops'), exist_ok=True)
    ground = borrow()
    for look in LOOKS:
        choose(look)
        C7.ART = ART
        backdrops(ground)
        C7.bar_pictures()
        if look != NAME:        # the signs of a dark bar
            C5.write_bmp32(os.path.join(ART, 'Status Battery.bmp'),
                           [C7.dark_battery(f, k) for f, k in zip(C7.BATTERY_FRAMES, C7.BATTERY_KINDS)])
            for name, a in (('Status Hold.bmp', A.hold_lock()), ('Status Night.bmp', C5.MOON),
                            ('Status Radio.bmp', C7.RADIO.title_sign_rgba())):
                C5.write_bmp32(os.path.join(ART, name), [C7.dark_rgba(a)])
        C7.logo_xy, C7.shadow_parts = C7.pane_pictures(None)
        extras(A_PANE_GROUND, ground)
        C5.write_bmp32(os.path.join(ART, 'Radio Sign.bmp'), [C7.RADIO.caption_sign_rgba()])
        np_pictures()
        for ext, text in (('sbs', sbs()), ('wps', wps()), ('fms', fms())):
            C7.check_pictures(text, ART)
            with open(os.path.join(WPS, look + '.' + ext), 'w', encoding='utf-8') as f:
                f.write(text)
            print('%s.%s' % (look, ext), len(text), 'bytes')


if __name__ == '__main__':
    main()
