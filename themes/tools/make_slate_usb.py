#!/usr/bin/env python3
"""make_slate_usb.py <GlossySlate's folder, with .rockbox in it>"""
# Writes apps/gui/slate_usb_art.h: Glossy Slate's USB screen's disc, with the
# connector and once ejected its arrow, and its bar's light battery, on the
# charger and off, from H0NG-MUSH1's GlossySlate (GPL v3 or later). Pixels in
# RGB565 with an alpha of 8 bits; the ejected disc only where it is another.
import os
import struct
import sys

from PIL import Image, ImageChops

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                   "..", "..", "apps", "gui", "slate_usb_art.h")


def picture(folder, name):
    """PIL leaves out the alpha of a bitmap of 32 bits with a plain header"""
    path = os.path.join(folder, ".rockbox", "wps", "glossyslate", name + ".bmp")
    im = Image.open(path)
    if im.mode == "RGBA":
        return im
    data = open(path, "rb").read()
    start, = struct.unpack_from("<I", data, 10)
    up = struct.unpack_from("<i", data, 22)[0] > 0
    return Image.frombytes("RGBA", im.size, data[start:], "raw", "BGRA", 0,
                           -1 if up else 1)


def lines(values, form, n):
    for i in range(0, len(values), n):
        yield "    " + " ".join(form % v for v in values[i:i + n]) + "\n"


def table(name, im):
    px = [im.getpixel((x, y)) for y in range(im.height) for x in range(im.width)]
    c = [(r >> 3) << 11 | (g >> 2) << 5 | b >> 3 for r, g, b, _ in px]
    return ("static const unsigned short %s_px[] = {\n%s};\n"
            "static const unsigned char %s_alpha[] = {\n%s};\n"
            % (name, "".join(lines(c, "0x%04x,", 10)),
               name, "".join(lines([p[3] for p in px], "%d,", 18))))


def main(folder):
    logo = picture(folder, "usb_logo")
    size = logo.width
    first = logo.crop((0, 0, size, size))
    second = logo.crop((0, size, size, 2 * size))
    box = [ImageChops.difference(a, b).getbbox()
           for a, b in zip(first.split(), second.split())]
    box = [b for b in box if b]
    x0, y0 = min(b[0] for b in box), min(b[1] for b in box)
    x1, y1 = max(b[2] for b in box), max(b[3] for b in box)
    off, on = picture(folder, "status_battery_mono"), picture(folder, "status_charge_mono")
    text = ("/* Made by themes/tools/make_slate_usb.py from H0NG-MUSH1's GlossySlate,\n"
            "   GPL v3 or later; not edited here */\n")
    for k, v in (("DISC", size), ("ARROW_X", x0), ("ARROW_Y", y0),
                 ("ARROW_W", x1 - x0), ("ARROW_H", y1 - y0),
                 ("BATTERY_W", off.width), ("BATTERY_H", off.height // 12)):
        text += "#define SLATE_USB_%-10s %d\n" % (k, v)
    text += (table("disc", first) + table("arrow", second.crop((x0, y0, x1, y1)))
             + table("battery", off) + table("charging", on))
    open(OUT, "w").write(text)
    print(os.path.normpath(OUT), len(text), "bytes")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
