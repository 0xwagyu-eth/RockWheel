#!/usr/bin/env python3
# Make the Control Center's signs in Classic (7G) (apps/gui/control_center.c):
#
#     themes/tools/make_control_center_glyphs.py > apps/gui/control_center_glyphs.h
#
# Plain Python. Classic (7G)'s page 1 is drawn as its About is, white on the grey
# ground: the speakers at the ends of the volume's bar, the small one without sound,
# the large one with two waves, as Now Playing's are; Shuffle's crossed arrows and
# Repeat's loop of two arrows beside the tiles' names. The suns at the brightness's bar are
# brightness_glyphs.h's. Each drawn at eight times the size, each pixel as much ink
# as the sign covers of it, in the alpha an anti-aliased font's glyphs have (0 all
# ink, 15 none, two pixels a byte, the first in the low half, a row's width the stride);
# the firmware gives them their gradient and their shadow. The Video's and the iPod
# classic's 320x240 alone: the iPod photo has no Classic (7G).
import math

SCALE = 8


def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)
    t = max(0.0, min(1.0, t))
    cx, cy = ax + t * dx, ay + t * dy
    return math.hypot(px - cx, py - cy)


def in_triangle(px, py, a, b, c):
    def side(p, q, r):
        return (p[0] - r[0]) * (q[1] - r[1]) - (q[0] - r[0]) * (p[1] - r[1])
    d1 = side((px, py), a, b)
    d2 = side((px, py), b, c)
    d3 = side((px, py), c, a)
    neg = d1 < 0 or d2 < 0 or d3 < 0
    pos = d1 > 0 or d2 > 0 or d3 > 0
    return not (neg and pos)


def speaker(w, h, waves):
    """the speaker in a box w by h: its body and cone on the left, its waves right
    of them"""
    s = h
    body = (0.08 * s, 0.36 * s, 0.26 * s, 0.64 * s)
    cone_x0, cone_x1 = 0.26 * s, 0.52 * s
    pen = max(1.6, s * 0.085)

    def inside(x, y):
        if body[0] <= x <= body[2] and body[1] <= y <= body[3]:
            return True
        if cone_x0 <= x <= cone_x1:
            t = (x - cone_x0) / (cone_x1 - cone_x0)
            half = (0.14 + t * 0.30) * s
            if abs(y - s / 2) <= half:
                return True
        cx, cy = cone_x1 + 0.02 * s, s / 2
        d = math.hypot(x - cx, y - cy)
        ang = abs(math.atan2(y - cy, x - cx))
        for r in waves:
            if ang <= math.radians(48) and abs(d - r * s) <= pen / 2:
                return True
        return False
    return inside


def shuffle(w, h):
    pen = max(1.7, h * 0.13)
    head = h * 0.30
    left, right = w * 0.04, w - head - w * 0.02
    top, foot = h * 0.26, h * 0.74
    bend0, bend1 = w * 0.30, w * 0.62
    paths = [((left, top), (bend0, top), (bend1, foot), (right, foot)),
             ((left, foot), (bend0, foot), (bend1, top), (right, top))]
    tips = [(w - w * 0.02, foot), (w - w * 0.02, top)]

    def inside(x, y):
        for p in paths:
            for a, b in zip(p, p[1:]):
                if seg_dist(x, y, a[0], a[1], b[0], b[1]) <= pen / 2:
                    return True
        for tx, ty in tips:
            if in_triangle(x, y, (tx, ty), (tx - head, ty - head * 0.75),
                           (tx - head, ty + head * 0.75)):
                return True
        return False
    return inside


def repeat(w, h):
    pen = max(1.7, h * 0.13)
    head = h * 0.36
    x0, x1 = w * 0.08 + pen / 2, w * 0.92 - pen / 2
    y0, y1 = h * 0.26, h * 0.74
    r = (y1 - y0) / 2

    def on_loop(x, y):
        # a capsule's outline: two half circles and the lines between them
        if x0 + r <= x <= x1 - r:
            return min(abs(y - y0), abs(y - y1)) <= pen / 2
        cx = x0 + r if x < x0 + r else x1 - r
        return abs(math.hypot(x - cx, y - (y0 + y1) / 2) - r) <= pen / 2

    # a gap in the top line after its arrow, pointing right, and in the foot's
    # after its own, pointing left
    top_tip, foot_tip = w * 0.66, w * 0.34
    gap = head * 0.55

    def inside(x, y):
        upper = y < (y0 + y1) / 2
        if upper and top_tip - head * 0.4 <= x <= top_tip + gap:
            pass
        elif not upper and foot_tip - gap <= x <= foot_tip + head * 0.4:
            pass
        elif on_loop(x, y):
            return True
        if in_triangle(x, y, (top_tip, y0), (top_tip - head, y0 - head * 0.72),
                       (top_tip - head, y0 + head * 0.72)):
            return True
        return in_triangle(x, y, (foot_tip, y1), (foot_tip + head, y1 - head * 0.72),
                           (foot_tip + head, y1 + head * 0.72))
    return inside


def coverage(w, h, inside):
    rows = []
    for py in range(h):
        row = []
        for px in range(w):
            hits = sum(inside(px + (sx + 0.5) / SCALE, py + (sy + 0.5) / SCALE)
                       for sy in range(SCALE) for sx in range(SCALE))
            row.append(hits / (SCALE * SCALE))
        rows.append(row)
    return rows


def c_array(cov):
    nib = [15 - round(15 * c) for row in cov for c in row]
    if len(nib) % 2:
        nib.append(15)
    data = [nib[i] | (nib[i + 1] << 4) for i in range(0, len(nib), 2)]
    return '\n'.join('    ' + ', '.join('0x%02x' % b for b in data[i:i + 12]) + ','
                     for i in range(0, len(data), 12))


SIGNS = (
    ('SPEAKER_SMALL', 15, 15, lambda w, h: speaker(w, h, ())),
    ('SPEAKER_LARGE', 23, 23, lambda w, h: speaker(w, h, (0.20, 0.36))),
    ('SHUFFLE', 22, 16, shuffle),
    ('REPEAT', 22, 16, repeat),
)


def main():
    print('/* Made by themes/tools/make_control_center_glyphs.py: made anew, not edited.')
    print('   Classic (7G)\'s signs on the Control Center\'s page 1, 320x240; alpha as an')
    print('   anti-aliased font\'s glyphs have it, a row\'s width the stride */')
    for name, w, h, make in SIGNS:
        print('#define CC_%s_W %d' % (name, w))
        print('#define CC_%s_H %d' % (name, h))
        print('static const unsigned char cc_%s_alpha[] = {' % name.lower())
        print(c_array(coverage(w, h, make(w, h))))
        print('};')


if __name__ == '__main__':
    main()
