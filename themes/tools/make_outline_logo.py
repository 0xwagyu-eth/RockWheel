#!/usr/bin/env python3
"""Draws the iPod classic bootloader's logo: the pineapple of Settings >
Appearance > Boot Logo as an outline, from the silver one and the red one.

    themes/tools/make_outline_logo.py [OUTPUT.bmp]

The bootloader can't know which of the two is chosen, so it shows neither's
colour: grey lines where both have their edges and the lattice of the fruit,
in the same box, for either to fill in as Rockbox starts. 8 greys, as many as
bmp2rb -p packs. Needs Pillow, numpy and scipy.
"""
import os
import sys

import numpy as np
from PIL import Image
from scipy import ndimage as nd

NATIVE = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "../../apps/bitmaps/native")
OUT = sys.argv[1] if len(sys.argv) > 1 else \
    os.path.join(NATIVE, "bootlogo_outline.74x104x16.bmp")
W, H = 74, 104
FRUIT = 50          # the row the fruit begins at, under the leaves
K = 12              # drawn this many times as large, then averaged
LINE = 1.1          # the outline's width, in pixels
LATTICE = 0.6       # the lattice's brightness beside the outline's
LEVEL = 210         # the outline's
GREYS = 8


def large(a):
    return nd.zoom(np.pad(a, 1), K, order=3, mode="grid-constant",
                   grid_mode=True)[K:-K, K:-K]


def logo(name, full):
    """How much of each pixel is logo: as it is, and with the lattice closed"""
    p = np.asarray(Image.open(os.path.join(NATIVE, name)).convert("RGB"))
    a = np.clip((p.astype(float).max(2) - 20) / (full - 20), 0, 1)
    closed = nd.grey_closing(np.pad(a, 4), size=(3, 3))[4:-4, 4:-4]
    fruit = np.arange(H)[:, None] >= FRUIT - 1
    return a, np.where(fruit, closed, a)


silver, silver_shape = logo("bootlogo_silver.74x104x16.bmp", 150)
red, red_shape = logo("bootlogo_red.74x104x16.bmp", 200)

shape = nd.gaussian_filter(large((silver_shape + red_shape) / 2), K * .35) > .5
depth = nd.distance_transform_edt(np.pad(shape, 1))[1:-1, 1:-1] / K
line = ((depth > 0) & (depth <= LINE)).astype(float)
gaps = np.clip((large(np.clip(1 - (silver + red) / 2, 0, 1)) - .12) / .35, 0, 1)
inside = (depth > LINE) & (np.arange(H * K)[:, None] >= FRUIT * K)
line = np.maximum(line, np.where(inside, gaps * LATTICE, 0))

grey = np.clip(line.reshape(H, K, W, K).mean((1, 3)) * 1.15, 0, 1)
grey = np.round(grey * (GREYS - 1)) / (GREYS - 1) * LEVEL
Image.fromarray(np.repeat(grey.round().astype(np.uint8)[..., None], 3, 2)
                ).save(OUT)
