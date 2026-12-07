# Part of Classic (7G)'s generator (make_classic7g_theme.py): designed by Sergei Sarkisian;
# GPL v2 or later, as the rest of themes/tools. Not edited by hand: its pictures are made by it.
# The Radio pane beside the main menu, in stock 2.0.5's composition as a photo of the screen shows it (rectified;
# a photo gives places and proportions to a pixel or two and colours only roughly): a silver tabletop radio
# seen a little from the right,
# its front face growing towards its nearer right edge and its end beyond it (the front shell's grey rounded edge,
# a dark side panel, a light back rim), a round speaker grille on the left, a black display with blue level bars
# at the upper right, two round knobs, each with a mark above it, and a small hole between them, an aerial rising
# to the right from its top, a soft shadow under it and to the right of its foot. Under the radio the
# radio-waves sign and the frequency, white. Our own drawing: shapes are placed in the face's flat coordinates
# (114 x 64) and mapped onto the face's quad by a homography, so the grille is foreshortened as stock's is.
# Also our radio-waves signs: the caption's, the main menu's title bar (blue, while the radio is on) and the
# Radio screen's dark title bar (white, on a small A-frame tower).
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
import classic7g_glass as G

BOX = (176, 56, 312, 172)
# Places from the photo (rectified at 8x). The body's shading, its foot, its right end,
# the grille, the display, the knobs and the hole were measured again on 2026-12-03 against stock 2.0.5's own
# picture of the pane's radio (a private reference outside this folder, read only; the pane shows it 1:1 with its
# top left at x 174, y 61): the photo's moire hid them.
# The face is 114 x 64 flat: that makes the round mesh 36.8 x 43.3 px on it, as stock's is.
FACE = [(185.2, 88.1), (288.5, 88.1), (288.5, 160.2), (185.2, 146.1)]   # TL, TR, BR, BL in the frame
# The face's tone: grey metal, white at the upper right, darkest at the lower left, a cubic in (u, v) = the face's
# flat coordinates / (114, 64): 1, u, v, u^2, uv, v^2, u^3, u^2 v, u v^2, v^3; rms 8 against stock's. Its rounded
# top edge, two rows evener than the face (TOP_BAND: tone at the left and right ends); its left edge, one column
# darkening downwards to 0.69 of the face (LEFT_EDGE: V where it starts and is full, the factor)
FACE_L = (202.9, 54.4, -86.0, 252.5, -215.0, 81.1, -153.2, -129.7, 234.1, -93.5)
TOP_BAND = (208.0, 230.0)
LEFT_EDGE = (22.0, 42.0, 0.69)
# The right end, in layers from the face outwards, each one's tone by y (frame): the front shell's rounded edge,
# a grey band (SHELL: base tone by y; it rises 0.93 -> 1.10 across the band), lit at its top corner; a dark crease
# at SIDE_FRONT, where the side panel begins (nearer, so wider, below); the side panel, mid grey at the top,
# darkening to near black by y 124 and level below (SIDE_L); the back's rounded edge, a light line slanting in
# from x 302.5 at the top to 300.5 by y 135 (RIM_X, its tone RIM_L), with a dark line before it in the upper
# half. SIDE is the end's outline, its top right and its foot rounded.
SIDE = [(288.5, 88.1), (301.6, 88.0), (302.5, 88.4), (302.9, 89.2), (302.9, 100.0), (302.2, 108.0), (302.0, 124.0),
        (301.5, 130.0), (301.0, 135.0), (301.0, 146.0), (300.6, 147.4), (299.6, 148.6), (292.5, 156.7),
        (291.2, 157.6), (289.8, 159.0), (288.5, 160.2)]
SIDE_FOOT = SIDE[11]                       # the foot's back corner, where the line under the body ends
SHELL = [(92, 150), (124, 136), (148, 124), (160, 118)]
SIDE_FRONT = [(92, 294.0), (108, 294.0), (124, 293.3), (140, 292.8), (156, 292.2)]
CREASE_L = [(88, 92), (92, 125), (100, 100), (108, 77), (116, 56), (124, 36), (160, 30)]
SIDE_L = [(88.5, 158), (89.5, 182), (90.5, 165), (92.5, 158), (96.5, 142), (100.5, 125), (104.5, 109), (108.5, 93),
          (112.5, 80), (116.5, 69), (120.5, 60), (122.5, 52), (123.5, 43), (160, 40)]
RIM_X = [(88, 302.5), (100, 302.3), (106, 301.8), (112, 301.5), (124, 301.4), (130, 300.9), (135, 300.5), (146, 300.5)]
RIM_L = [(88.5, 180), (90, 185), (92, 162), (96, 152), (102, 140), (108, 155), (112, 176), (118, 168), (124, 155),
         (130, 138), (136, 153), (140, 158), (144, 146), (146.5, 100), (148, 45)]
FW, FH = 114.0, 64.0                       # the face, flat
# the grille (face coordinates; round on the face, so foreshortened in the frame): the mesh, a circle (centre,
# radius); round it a chrome ring (RING: its width round the mesh, and how much wider at the left, where its inner
# wall shows, narrowing as cos^6 away from there; its tone at the top and elsewhere); a thin dark line about the
# mesh's centre (radius), faint outside the ring at its top, right and foot, darker in its middle at the left.
# The mesh's tone (at its top and foot, and the change across it from left to right) and its weave, lighter every
# other row and column (rows, columns)
MESH = (28.75, 32.65, 22.75)
RING = (1.9, 3.25, 246.0, 198.0)
GROOVE_R = 26.55
MESH_L = (84.0, 54.0, 10.0)
MESH_WEAVE = (14.0, 8.0)
# the display: the window (face coordinates, its black and the grey band inside its edge); a light bezel line
# outside it (sides and top, foot); the grey band, a pixel on the left, top and right (top, foot); a grey gloss
# over its upper part (frame: its top tone at x 237 and the gain per px to the right; its lower edge by x, sloping
# up and turning up sharply at the right end; how much it darkens down to that edge)
DISPLAY = (62.25, 9.65, 103.56, 34.1)
DISPLAY_BEZEL = (210.0, 228.0)
DISPLAY_EDGE = (90.0, 66.0)
GLOSS_TOP = (64.0, 1.1)
GLOSS_FOOT = [(236, 114.6), (250, 113.0), (262, 111.8), (268, 111.3), (271, 110.3), (273, 108.8), (274, 107.6),
              (275, 106.3), (276, 104.5)]
GLOSS_FADE = 0.6
# nine level bars, pixel-aligned in the frame, 3 px wide at a 4 px pitch from x 239; each one's top row; their
# foot sloping from y 119.4 at x 240 (per px); light cyan at a bar's top darkening downwards (by rows below its
# top), deep blue below a reflection line sloping up to the right (y at x 240, per px; by px below it)
BARS_X0, BARS_TOP = 239, [108, 110, 111, 107, 107, 110, 110, 113, 112]
BARS_FOOT = (119.4, 0.055)
BAR_TOP_RGB = [(0, (172, 230, 255)), (1, (157, 210, 253)), (2, (143, 189, 238)), (3, (131, 171, 216)),
               (4, (121, 157, 199)), (5, (113, 148, 186)), (7, (105, 140, 178))]
BAR_STEP = (116.6, -0.14)
BAR_LOW_RGB = [(0, (70, 110, 155)), (1, (65, 105, 149)), (2, (62, 100, 143)), (4, (57, 94, 136))]
# the knobs, round, standing out of the face: the cap, a lit dome, white over its upper third and grey below
# (KNOB_L: tone by height from the cap's centre, the transition a pixel lower at its right edge); round it the
# knob's side, a near-black ring a little off-centre to the right (widest there, about 2 px; thin at the upper
# left; the lower left lit like the face, so no ring shows there); under it its shadow on the face, none at the
# lower left; a dark mark above each, from the ring up. Per knob: the cap's centre and radius, the ring's centre
# offset and its radius over the cap's, the shadow's offset, the mark's x and top (the nearer knob is a little
# larger and shows more of its side)
KNOBS = [(242.5, 141.0), (267.0, 143.9)]
KNOB_R = (3.7, 3.9)
KNOB_RING = [((0.4, -0.1), 1.25), ((0.9, -0.5), 1.2)]
KNOB_SHADOW = [(0.6, 2.3), (0.8, 2.3)]
KNOB_MARK = [(243.5, 132.6), (267.5, 134.6)]
KNOB_L = [(-2.4, 250), (-1.5, 247), (-0.5, 227), (0.5, 202), (1.5, 188), (2.4, 178), (3.2, 173)]   # rms 7
# between them a small round hole, dark, lit at its lower right, a glint at its upper left (frame: centre, radius)
DOT = (254.9, 141.9, 2.1)
AERIAL = ((199.5, 87.8), (271.5, 67.2), 1.4, 1.8)     # foot, tip (frame), width, ball radius
# the caption: the sign 20 x 16 from row 204, then the number 6 px after it; the group is centred on x 240 as if
# the number were "108.0", the number set from its left, so the sign stays put as the frequency changes (stock's
# sign is at x 200-219 with "87.5" in Bold 23 from x 226, its capitals from row 203)
CAPTION_TOP, CAPTION_GAP, CAPTION_WIDEST = 203, 6, '108.0'


def homography(src, dst):
    A, B = [], []
    for (x, y), (u, v) in zip(src, dst):
        A.append([x, y, 1, 0, 0, 0, -u * x, -u * y]); B.append(u)
        A.append([0, 0, 0, x, y, 1, -v * x, -v * y]); B.append(v)
    return np.append(np.linalg.solve(np.array(A, float), np.array(B, float)), 1).reshape(3, 3)


HF = homography([(0, 0), (FW, 0), (FW, FH), (0, FH)], FACE)     # face -> frame


def on_face(pts):
    out = []
    for u, v in pts:
        q = HF @ np.array([u, v, 1.0]); out.append((q[0] / q[2], q[1] / q[2]))
    return out


def ellipse_pts(cx, cy, r, n=96):
    t = np.linspace(0, 2 * np.pi, n, endpoint=False)
    return on_face(list(zip(cx + r * np.cos(t), cy + r * np.sin(t))))


def rect_pts(x0, y0, x1, y1, r=0.0, n=8):
    if r <= 0:
        return on_face([(x0, y0), (x1, y0), (x1, y1), (x0, y1)])
    pts = []
    for cx, cy, a0 in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for a in np.radians(np.linspace(a0, a0 + 90, n)):
            pts.append((cx + r * np.cos(a), cy + r * np.sin(a)))
    return on_face(pts)


def poly(pts):
    return lambda d, T, k: d.polygon([T(*p) for p in pts], fill=255)


def face_uv(X, Y):
    """the face's flat coordinates of frame points"""
    Hi = np.linalg.inv(HF)
    w = Hi[2, 0] * X + Hi[2, 1] * Y + Hi[2, 2]
    return (Hi[0, 0] * X + Hi[0, 1] * Y + Hi[0, 2]) / w, (Hi[1, 0] * X + Hi[1, 1] * Y + Hi[1, 2]) / w


def put(out, cov, colour):
    c = np.asarray(colour, float)
    a = np.clip(cov, 0, 1)[..., None]
    return out * (1 - a) + (c if c.ndim == 3 else c[None, None, :]) * a


def rgb_at(x, table):
    """colours interpolated from a table of (x, (r, g, b)) at an array of x"""
    return np.stack([np.interp(x, [a for a, _ in table], [c[ch] for _, c in table]) for ch in range(3)], -1)


def convex_hull(pts):
    """the convex hull of points, counter-clockwise (monotone chain)"""
    P = sorted(set(pts))
    cross = lambda o, a, b: (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lo, hi = [], []
    for p in P:
        while len(lo) >= 2 and cross(lo[-2], lo[-1], p) <= 0:
            lo.pop()
        lo.append(p)
    for p in reversed(P):
        while len(hi) >= 2 and cross(hi[-2], hi[-1], p) <= 0:
            hi.pop()
        hi.append(p)
    return lo[:-1] + hi[:-1]


def paint(ground, box=BOX):
    X, Y = G.grid(box)
    out = ground.astype(float)
    U, V = face_uv(X, Y)
    # the shadow: on the ground under the face's foot and to the right of the side's lower half, darkest by the body
    x0, y0 = box[:2]
    k = 8
    sh = Image.new('L', ((box[2] - x0) * k, (box[3] - y0) * k), 0)
    T = lambda x, y: ((x - x0) * k, (y - y0) * k)
    ImageDraw.Draw(sh).polygon([T(188, 147.5), T(288.5, 161.5), T(302, 151), T(305, 146), T(304, 130), T(301, 122)], fill=255)
    sh = np.asarray(sh.filter(ImageFilter.GaussianBlur(2.2 * k)), float).reshape(box[3] - y0, k, box[2] - x0, k).mean(axis=(1, 3)) / 255
    out = out * (1 - 0.6 * sh[..., None])
    # where the body stands: a dark line along the face's foot and the side's
    (lx, ly), (rx, ry) = FACE[3], FACE[2]
    foot = G.coverage(box, lambda d, T, k: d.line([T(lx + 2, ly + 0.9), T(rx, ry + 0.9), T(SIDE_FOOT[0], SIDE_FOOT[1] + 0.6)],
                                                  fill=255, width=round(2.0 * k)))
    out = put(out, foot * 0.55, (30, 32, 36))
    # the aerial, behind the body: a light rod with a darker line under it, a ball at its tip
    (fx, fy), (tx, ty), w, br = AERIAL
    under = G.coverage(box, lambda d, T, k: d.line([T(fx, fy + 0.9), T(tx, ty + 0.9)], fill=255, width=max(1, round(1.0 * k))))
    out = put(out, under * 0.45, (60, 66, 74))
    rod = G.coverage(box, lambda d, T, k: d.line([T(fx, fy), T(tx, ty)], fill=255, width=round(w * k)))
    out = put(out, rod, (232, 234, 236))
    ball = G.coverage(box, lambda d, T, k: d.ellipse([T(tx - br, ty - br), T(tx + br, ty + br)], fill=255))
    out = put(out, ball, np.stack([np.clip(250 - 40 * (Y - ty + br) / (2 * br), 190, 250)] * 3, -1))
    # the right end, layer by layer outwards (SHELL, SIDE_FRONT, CREASE_L, SIDE_L, RIM_X/RIM_L), each tone by y
    side = G.coverage(box, poly(SIDE))
    step = lambda x0: np.clip(X - x0 + 0.5, 0, 1)       # 0 left of x0, 1 right of it, over a pixel
    xj = np.interp(Y, *zip(*SIDE_FRONT))
    xr = np.interp(Y, *zip(*RIM_X))
    shell = np.interp(Y, *zip(*SHELL)) * (0.93 + 0.17 * np.clip((X - FACE[1][0]) / (xj - FACE[1][0]), 0, 1))
    panel = np.interp(Y, *zip(*SIDE_L)) * (1 - 0.05 * np.clip((X - xj - 1) / (xr - xj - 1), 0, 1))
    crease = np.interp(Y, *zip(*CREASE_L))
    tone = (1 - step(xj)) * shell + step(xj) * (1 - step(xj + 1)) * crease + step(xj + 1) * panel
    # before the rim, in the upper half, a dark line; the rim a light one, a pixel wide, fading out at the foot
    before = np.clip(1 - np.abs(X - (xr - 1)), 0, 1) * np.clip((118 - Y) / 8, 0, 1)
    tone = tone * (1 - before) + np.minimum(tone, 108) * before
    rim = np.clip(1 - np.abs(X - xr), 0, 1)
    tone = tone * (1 - rim) + np.interp(Y, *zip(*RIM_L)) * rim
    out = put(out, side, np.stack([tone, tone + 1, tone + 1], -1))
    # the shell's top corner catches the light
    glint = G.coverage(box, lambda d, T, k: d.ellipse([T(290.0, 88.0), T(293.2, 90.0)], fill=255))
    out = put(out, glint * side * 0.85, (252, 252, 250))
    # the body's top edge: a faint dark line over it
    top = G.coverage(box, lambda d, T, k: d.line([T(FACE[0][0] + 1, 87.5), T(302.0, 87.5)], fill=255, width=k))
    out = put(out, top * 0.15, (30, 32, 36))
    # the face: grey metal, white at the upper right (FACE_L); its rounded top edge, two rows evener
    # (TOP_BAND); its left edge's column darker downwards (LEFT_EDGE); outside that edge the rounded side's
    # sliver, light at the top, dark from about y 104
    sliver = G.coverage(box, lambda d, T, k: d.line([T(FACE[0][0] - 0.4, FACE[0][1] + 0.3), T(FACE[3][0] - 0.4, FACE[3][1] - 0.5)],
                                                    fill=255, width=round(0.8 * k)))
    out = put(out, sliver, np.stack([np.interp(Y, [88, 92, 100, 104, 146], [205, 180, 135, 112, 88])] * 3, -1))
    face = G.coverage(box, poly(rect_pts(0, 0, FW, FH, 2.0)))
    u, v = np.clip(U / FW, 0, 1), np.clip(V / FH, 0, 1)
    L = np.stack([np.ones_like(u), u, v, u * u, u * v, v * v, u ** 3, u * u * v, u * v * v, v ** 3], -1) @ np.array(FACE_L)
    band = np.clip(FACE[0][1] + 2.0 - Y, 0, 1)
    L = L * (1 - band) + (TOP_BAND[0] + (TOP_BAND[1] - TOP_BAND[0]) * u) * band
    e0, e1, ef = LEFT_EDGE
    L = L * (1 - (1 - ef) * np.clip((V - e0) / (e1 - e0), 0, 1) * np.clip(1.2 - U, 0, 1))
    L = np.clip(L, 0, 255)
    out = put(out, face, np.stack([L - 1, L + 2, L - 6 * np.clip((255 - L) / 30, 0, 1)], -1))
    # the grille: the ring's shadow under it, the ring (chrome, brightest at the top), the dark line round it, the
    # mesh (MESH_L), woven (MESH_WEAVE, on the frame's pixels: a 2 px pitch)
    mx, my, mr = MESH
    rw, rleft, r_top, r_side = RING
    th = np.linspace(0, 2 * np.pi, 128, endpoint=False)
    rr = mr + rw + rleft * np.maximum(0, -np.cos(th)) ** 6
    outline = lambda ox=0.0, oy=0.0: on_face(list(zip(mx + ox + rr * np.cos(th), my + oy + rr * np.sin(th))))
    drop = G.coverage(box, poly(outline(0.3, 1.6)))
    out = put(out, drop * face * 0.55, (40, 42, 46))
    ring = G.coverage(box, poly(outline()))
    up = np.clip((my - V) / (mr + rw), 0, 1) ** 1.5
    out = put(out, ring, np.stack([r_side + (r_top - r_side) * up] * 3, -1))
    loop = ellipse_pts(mx, my, GROOVE_R)
    groove = G.coverage(box, lambda d, T, k: d.line([T(*p) for p in loop + loop[:1]], fill=255, width=round(0.8 * k)))
    out = put(out, groove * (0.15 + 0.4 * np.clip((mx - U) / GROOVE_R, 0, 1) ** 4), (60, 62, 66))
    lip = G.coverage(box, poly(ellipse_pts(mx, my, mr + 0.5)))
    out = put(out, lip * 0.3, (150, 152, 156))
    mesh = G.coverage(box, poly(ellipse_pts(mx, my, mr)))
    top_l, foot_l, across = MESH_L
    mL = top_l + (foot_l - top_l) * np.clip((V - my + mr) / (2 * mr), 0, 1) + across * (U - mx) / (2 * mr)
    wr, wc = MESH_WEAVE
    mL = mL + wr * (np.floor(Y) % 2 - 0.5) + wc * (np.floor(X) % 2 - 0.5)
    out = put(out, mesh, np.stack([mL, mL, mL + 1], -1))
    # the display: the bezel's light line, the window black, the grey band inside its edge, the gloss (GLOSS_*),
    # the bars (BARS_*, BAR_*)
    a0, b0, a1, b1 = DISPLAY
    side, foot = DISPLAY_BEZEL
    bezel = G.coverage(box, poly(rect_pts(a0 - 1.1, b0 - 1.0, a1 + 1.1, b1 + 1.0)))
    out = put(out, bezel, np.stack([side + (foot - side) * np.clip(V - b1, 0, 1)] * 3, -1))
    win = G.coverage(box, poly(rect_pts(a0, b0, a1, b1)))
    out = put(out, win, (0, 0, 0))
    inner = G.coverage(box, poly(rect_pts(a0 + 1.1, b0 + 1.0, a1 - 1.1, b1)))
    e_top, e_foot = DISPLAY_EDGE
    e = e_top + (e_foot - e_top) * np.clip((V - b0) / (b1 - b0), 0, 1)
    out = put(out, np.clip(win - inner, 0, 1), np.stack([e] * 3, -1))
    yb = np.interp(X, *zip(*GLOSS_FOOT))
    g0, gain = GLOSS_TOP
    gt = (g0 + gain * (X - 237)) * (1 - GLOSS_FADE * np.clip((Y - 99.0) / (yb - 99.0), 0, 1))
    out = put(out, inner * np.clip(yb - Y + 0.5, 0, 1), np.stack([gt] * 3, -1))
    (fy0, fslope), (sy0, sslope) = BARS_FOOT, BAR_STEP
    for i, top in enumerate(BARS_TOP):
        x0 = BARS_X0 + 4 * i
        cov = ((X > x0) & (X < x0 + 3)) * (Y > top) * np.clip(fy0 + fslope * (X - 240) - (Y - 0.5), 0, 1)
        d = Y - 0.5 - top
        up = rgb_at(d, BAR_TOP_RGB)
        below = Y - (sy0 + sslope * (X - 240))
        lo = rgb_at(below, BAR_LOW_RGB)
        f = np.clip(below / 1.5, 0, 1)[..., None]
        out = put(out, cov * inner, up * (1 - f) + lo * f)
    # the knobs: the shadow of each one's silhouette, the ring (near black, fading to the face's tone at the lower
    # left), the cap over it; a dark mark above
    ell = lambda cx, cy, r: [(cx + r * np.cos(t), cy + r * np.sin(t)) for t in np.linspace(0, 2 * np.pi, 64, endpoint=False)]
    for (kx, ky), r, ((ox, oy), dr), (sx_, sy_), (mx, my) in zip(KNOBS, KNOB_R, KNOB_RING, KNOB_SHADOW, KNOB_MARK):
        outline = convex_hull(ell(kx, ky, r) + ell(kx + ox, ky + oy, r + dr))
        hull = lambda ox, oy, pts=outline: (lambda d, T, k: d.polygon([T(x + ox, y + oy) for x, y in pts], fill=255))
        sil = G.coverage(box, hull(0, 0))
        shadow = G.soft(G.coverage(box, hull(sx_, sy_)), 0.8)
        out = put(out, shadow * (1 - sil) * np.clip((X - kx + 3) / 3, 0, 1) * 0.95, (20, 22, 24))   # none at the lower left
        cap = G.coverage(box, lambda d, T, k, kx=kx, ky=ky, r=r: d.polygon([T(*p) for p in ell(kx, ky, r)], fill=255))
        lit = np.clip(((kx - X) * 0.92 + (Y - ky) * 0.39) / (0.5 * r) - 0.6, 0, 1)   # facing the lower left
        bl = 22 + 140 * lit
        out = put(out, np.clip(sil - cap, 0, 1), np.stack([bl, bl + 1, bl + 2], -1))
        cl = np.interp(Y - ky - np.clip((X - kx) / r, -1, 1), *zip(*KNOB_L))
        out = put(out, cap, np.stack([cl, cl + 1, cl - 4], -1))
        mark = G.coverage(box, lambda d, T, k, mx=mx, my=my, y1=ky + oy - r - dr: d.line([T(mx, my), T(mx, y1 + 0.5)], fill=255, width=k))
        out = put(out, mark, (34, 36, 38))
    # the hole: dark, deepest at its upper left, lit at its lower right, a glint at its upper left
    dx, dy, dr = DOT
    hole = G.coverage(box, lambda d, T, k: d.ellipse([T(dx - dr, dy - dr), T(dx + dr, dy + dr)], fill=255))
    hl = 40 + 70 * np.clip(((X - dx) + (Y - dy)) / (2 * dr) + 0.3, 0, 1)
    out = put(out, hole, np.stack([hl, hl + 1, hl + 2], -1))
    spot = G.coverage(box, lambda d, T, k: d.ellipse([T(dx - 1.0, dy - 1.9), T(dx + 0.1, dy - 0.8)], fill=255))
    out = put(out, spot * 0.75, (225, 227, 228))
    return out


def waves(size, k=8, dot=2.0, radii=(4.8, 8.6), stroke=1.8, span=60, tower=None):
    """a radio-waves sign: a dot and an arc pair each side, w x h px; tower (dot's y, legs' half spread at the
    foot, width): an A-frame from under the dot down to the foot"""
    w, h = size
    im = Image.new('L', (w * k, h * k), 0); d = ImageDraw.Draw(im)
    cx, cy = w / 2 * k, h / 2 * k
    if tower:
        cy = tower[0] * k
    d.ellipse([cx - dot * k, cy - dot * k, cx + dot * k, cy + dot * k], fill=255)
    for r in radii:
        for a0 in (-span, 180 - span):
            d.arc([cx - r * k, cy - r * k, cx + r * k, cy + r * k], a0, a0 + 2 * span, fill=255, width=round(stroke * k))
    if tower:
        for sg in (-1, 1):
            d.line([(cx, cy), (cx + sg * tower[1] * k, h * k)], fill=255, width=round(tower[2] * k))
    return np.asarray(im.resize((w, h), Image.BOX), float) / 255


def sign_rgba(cov, colour):
    """a sign's coverage as a picture in the colour: (h, w, 4) uint8"""
    a = np.zeros(cov.shape + (4,), np.uint8)
    a[..., :3] = colour
    a[..., 3] = np.clip(np.round(cov * 255), 0, 255)
    return a


# ---- the Radio screen ------------------------------------------------------------------------------------------
# After stock's as the owner's photos show it (rectified; places to a pixel or two, colours the photo's divided by
# its white, the digits, and rounded, so rough). In the backdrop: the title bar rows 0-18 grey from light at the
# top to dark at its foot, row 19 a lighter line, a soft shadow on the ground under it; the ground rows 20-198
# pale blue, lighter at the top; row 199 a half step, row 200 a light line, rows 201-203 a grey bevel, rows
# 204-239 dark grey brightening downwards, the band the dial shows on while it tunes. The firmware draws the
# frequency, its reflection and the dial (apps/radio/radio_skin.c, UI_METRIC_RADIO_7G); the skin the title, the
# sign or pause, the battery and the station's text
SCREEN_GROUND = ((221, 243, 251), (188, 215, 234))                 # rows 20 and 198
SCREEN_BAR = (200, 101, 133)                                       # grey: row 0, row 18, row 19
SCREEN_BAR_SHADOW = (0.76, 0.89, 0.96)                             # the ground's rows 20-22 under the bar
SCREEN_BAND = [(200, (238, 238, 238)), (201, (200, 200, 200)), (202, (172, 172, 172)), (203, (168, 168, 168))]
SCREEN_BAND_DARK = (204, 56, 239, 150)                             # row, grey ... row, grey
SCREEN_SIGN = (262, 2)                                             # the sign's 20 x 17, its right edge at 282
SCREEN_INK = (240, 240, 240)                                       # the sign's and pause's white


def screen_backdrop():
    """(240, 320, 3) floats"""
    img = np.zeros((240, 320, 3))
    top, foot, line = SCREEN_BAR
    for y in range(19):
        img[y] = round(top + (foot - top) * y / 18)
    img[19] = line
    a, b = np.array(SCREEN_GROUND, float)
    for y in range(20, 199):
        img[y] = np.round(a + (b - a) * (y - 20) / 178)
    for i, f in enumerate(SCREEN_BAR_SHADOW):
        img[20 + i] = np.round(img[20 + i] * f)
    img[199] = np.round((img[198] + 238) / 2)
    for y, c in SCREEN_BAND:
        img[y] = c
    y0, l0, y1, l1 = SCREEN_BAND_DARK
    for y in range(y0, y1 + 1):
        img[y] = round(l0 + (l1 - l0) * (y - y0) / (y1 - y0))
    return img


def battery_white(fill, red=False, charging=False):
    """the main menu's battery (26 x 13) for the dark bar: a white frame, a light grey ring inside it, the charge
    white (red at its lowest) over a dark inside, fill of its 20 columns; (13, 26, 4) uint8"""
    a = np.zeros((13, 26, 4), np.uint8)
    a[0:12, 0:24] = (246, 246, 246, 255)
    a[1:11, 1:23] = (214, 214, 214, 255)
    a[2:10, 2:22] = (64, 64, 64, 255)
    n = 20 if charging else max(0, min(20, fill))
    a[2:10, 2:2 + n] = (236, 70, 60, 255) if red else (250, 250, 250, 255)
    a[4:8, 24] = (228, 228, 228, 255)
    a[4:8, 25] = (200, 200, 200, 255)
    for x, y in ((0, 0), (23, 0), (0, 11), (23, 11)):
        a[y, x, 3] = 150
    if charging:
        # the bolt of the main menu's, dark on the charge
        k = 8
        im = Image.new('L', (20 * k, 8 * k), 0)
        pts = [(11.7, 0.5), (7.7, 4.9), (10.2, 4.9), (8.6, 8.5), (13.4, 3.6), (10.9, 3.6), (12.8, 0.5)]
        ImageDraw.Draw(im).polygon([(x * k, y * k) for x, y in pts], fill=255)
        bolt = np.asarray(im.resize((20, 8), Image.LANCZOS), float)[..., None] / 255
        body = a[2:10, 2:22, :3].astype(float)
        a[2:10, 2:22, :3] = np.clip(np.round(body * (1 - bolt) + np.array((56, 56, 56)) * bolt), 0, 255)
    return a


def screen_status():
    """the title bar's sign while the radio plays, and pause in standby, white: (17, 20, 4) uint8 each, at
    SCREEN_SIGN; pause's two bars 4 px wide, 3 apart, 12 rows (rows 4-15), ending where the sign does"""
    # on a small tower down to the bar's foot (stock's has legs there)
    sign = sign_rgba(waves((20, 17), dot=1.7, radii=(4.2, 8.0), stroke=1.6, span=56, tower=(8.5, 5.5, 1.3)),
                     SCREEN_INK)
    pause = np.zeros((17, 20, 4), np.uint8)
    for left in (9, 16):
        pause[2:14, left:left + 4] = SCREEN_INK + (255,)
    return [sign, pause]


def title_sign_rgba():
    """the title bar's sign while the radio is on, blue, 17 x 12, its right edge where the play glyph's tip is
    (at 122 over the main menu): (12, 17, 4) uint8"""
    return sign_rgba(waves((17, 12), dot=1.4, radii=(3.8, 6.6), stroke=1.25), (58, 150, 222))


def caption_sign_rgba():
    """the pane's caption's sign, white, 20 x 16: (16, 20, 4) uint8"""
    return sign_rgba(waves((20, 16)), (255, 255, 255))
