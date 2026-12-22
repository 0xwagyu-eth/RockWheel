#!/usr/bin/env python3
# Makes Nothing's skins, and the pictures its author's theme hasn't:
#
#   uv run --no-project --with pillow python3 themes/tools/make_nothing_theme.py
#
# After nhphuc09's Nothing theme for Rockbox (MIT, .rockbox/wps/Nothing/LICENSE.txt):
# dot-matrix words on black (Nothing-Dark) or pale grey (Nothing) and one red.
# Its pictures in .rockbox/wps/Nothing*/ with names in small letters are the
# author's, as they came, and are not written here; the others are. What
# differs from it is in themes/Nothing/README.md: the cover above all is
# square, not a disc. For the 320x240 screen alone.
import os
import struct

from PIL import Image, ImageDraw

import make_zune_theme as zune      # Modern's pictures in a theme's colours

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "Nothing", ".rockbox", "wps")
RED = "D71921"
# as the screen's 16 bits have them, no grey of them green or pink: the text,
# the ground, the quiet text; the rest as make_zune_theme.py's
LOOKS = {
    "Nothing": dict(
        INK="000000", GROUND="EFEFEF", DIM="5A595A", FAINT="ADAEAD",
        LINE="D6D7D6", TILE="FFFFFF", SOURCE="Modern", PINK="DE244A",
        EMPTY="73757B", LEVEL="75757A", PANEL="EFEFF7",
        BARS=("F7F7F7", "E6E7EF")),
    "Nothing-Dark": dict(
        INK="FFFFFF", GROUND="000000", DIM="ADAEAD", FAINT="4A494A",
        LINE="393839", TILE="181818", SOURCE="Modern-Dark", PINK="FF345A",
        EMPTY="8C8E94", LEVEL="8E8E93", PANEL="181C20",
        BARS=("101010", "202429")),
}


def choose(name):
    """the look the functions below make, and make_zune_theme.py's"""
    look = LOOKS[name]
    globals().update(look, NAME=name)
    zune.__dict__.update(look, NAME=name, ACCENT=RED, OUT=OUT,
                         PICS=os.path.join(OUT, name))


# ---- pictures ------------------------------------------------------------
def alpha_bmp(name, im):
    """an RGBA picture as a BMP of 32 bits, its alpha as Modern's have theirs"""
    ref = open(os.path.join(zune.MODERN, "Modern-Dark", "Knob.bmp"), "rb").read()
    start = struct.unpack_from("<I", ref, 10)[0]
    head = bytearray(ref[:start])
    w, h = im.size
    down = struct.unpack_from("<i", ref, 22)[0] < 0
    struct.pack_into("<I", head, 2, start + w * h * 4)
    struct.pack_into("<ii", head, 18, w, -h if down else h)
    struct.pack_into("<I", head, 34, w * h * 4)
    px = im.load()
    rows = range(h) if down else range(h - 1, -1, -1)
    body = b"".join(bytes((px[x, y][2], px[x, y][1], px[x, y][0], px[x, y][3]))
                    for y in rows for x in range(w))
    open(os.path.join(zune.PICS, name), "wb").write(bytes(head) + body)


def pictures():
    for name in ("Playing Status", "Hold", "Night"):
        zune.recolour(name + ".bmp", flat=INK)
    zune.recolour("Radio Volume.bmp", {PINK: RED})
    for name in ("Stars", "Stars RTL", "Half Star", "Half Star RTL"):
        zune.recolour(name + ".bmp", two=(RED, FAINT))
    for name in ("Ratings", "Ratings RTL"):
        zune.recolour(name + ".bmp", {EMPTY: FAINT})
    zune.recolour("Battery.bmp", {LEVEL: DIM, "34C759": INK})
    for name in ("Pitch Slower", "Pitch Faster", "Pitch Normal"):
        zune.recolour(name + ".bmp", flat=DIM)
    zune.recolour("Radio.bmp", {BARS[0]: GROUND, BARS[1]: GROUND, PANEL: TILE})
    for name in ("Radio Volume Track", "Radio Volume Low", "Radio Volume High"):
        zune.recolour(name + ".bmp", {PANEL: TILE})

    def author(name):
        return Image.open(os.path.join(zune.PICS, name)).convert("RGB")
    # the full view's note, the author's at twice its size
    note = author("noart.bmp").resize((216, 216), Image.NEAREST)
    note.crop((2, 2, 214, 214)).save(os.path.join(zune.PICS, "Note Large.bmp"))
    # the lock alone, from the author's pair of nothing and it
    author("s_lock.bmp").crop((0, 14, 10, 28)).save(os.path.join(zune.PICS, "Lock.bmp"))
    # the bar's dots in rows as many as the mark's, which the firmware draws in
    # the bar's height; magenta isn't drawn
    for name, out in (("pb_fill", "Scrub Fill"), ("pb_bg", "Scrub Track")):
        tall = Image.new("RGB", (296, KNOB), (255, 0, 255))
        tall.paste(author(name + ".bmp"), (0, 2))
        tall.save(os.path.join(zune.PICS, out + ".bmp"))
    # the scrubber's mark, a red dot
    big = Image.new("L", (KNOB * 8, KNOB * 8), 0)
    ImageDraw.Draw(big).ellipse((0, 0, KNOB * 8 - 1, KNOB * 8 - 1), fill=255)
    knob = Image.new("RGBA", (KNOB, KNOB), tuple(bytes.fromhex(RED)) + (0,))
    knob.putalpha(big.resize((KNOB, KNOB), Image.LANCZOS))
    alpha_bmp("Knob.bmp", knob)


# ---- the parts both skins have -------------------------------------------
KNOB = 9
FONTS = """%Fl(2,28-Dot57-Big.fnt)
%Fl(3,36-Dot57.fnt)
%Fl(4,24-Dot57-Bold.fnt)
%Fl(5,24-Dot57.fnt)
%Fl(6,14-Inter-Medium.fnt)
%Fl(7,14-Inter-SemiBold.fnt)
"""
CLOCK = "%?cc<%?cf<%cH:%cM|%cl:%cM>|>"
SONG = "%?it<%it|%fn>"
ALBUM = "%?id<%id|%Sx(Unknown Album)>"
ARTIST = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>"
AUTHOR = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Author)>>"


def vp(name, x, y, w, h, font="-", colour=None):
    return "%%Vl(%s,%d,%d,%d,%d,%s)%s\n" % (
        name, x, y, w, h, font, "%%Vf(%s)" % colour if colour else "")


def ring(letters):
    """the battery's ring of dots: white, red at 20% or less, and red with a
    dot in its middle while it charges"""
    def frames(c):
        return ("%?bl<" + "|".join("%%xd(%s%s)" % (c, f) for f in "aabcdefghijklm") + ">")
    plain, low, charging = letters
    return "%%?bc<%s|%%?if(%%bl,<,21)<%s|%s>>\n" % (
        frames(charging), frames(low), frames(plain))


def bars(letter):
    """the equaliser's steps while a song plays, still else"""
    return ";".join("%%t(0.2)%%?mp<|%%xd(%s%s)|%%xd(%sa)>" % (letter, f, letter)
                    for f in "abcd") + "\n"


# ---- the lists' skin -----------------------------------------------------
def sbs():
    return ("# " + NAME + """: the lists' heading, the main menu's clock and its card. Made by themes/tools/make_nothing_theme.py
%wd
# the main menu's ground has the card at its foot, the others' only the dots
%X(m_backdrop.bmp)
%XW(backdrop.bmp)
""" + FONTS + """%xl(n,m_noart.bmp,0,0)
%xl(K,m_track.bmp,0,0)
%xl(P,m_play.bmp,0,0,2)
%xl(E,m_eq.bmp,0,0,4)
%xl(L,s_lock.bmp,0,0,2)
%xl(Z,s_bolt.bmp,0,0,2)
%xl(G,s_ring.bmp,0,0,13)
%xl(H,s_ring_low.bmp,0,0,13)
%xl(J,s_ring_chg.bmp,0,0,13)
%xl(O,k_lock.bmp,0,0,2)
%xl(Y,k_bolt.bmp,0,0,2)
%xl(V,k_ring.bmp,0,0,13)
%xl(W,k_ring_low.bmp,0,0,13)
%xl(X,k_ring_chg.bmp,0,0,13)
%Cl(0,0,32,32,c,c)
# Cover Flow's bar alone | the main menu | every other list
%?LB<%VI(wide)%Vd(bar)|%?LH<%VI(home)%Vd(k)%?mp<%Vd(z)|%Vd(m)>|%VI(wide)%Vd(t)%Vd(s)%?St(battery percentage)<%Vd(two)|%Vd(one)>>>
""" + "%%Vi(home,0,58,320,120,1)%%Vf(%s)%%Vb(%s)\n" % (INK, GROUND)
        + "%%Vi(wide,0,48,320,192,1)%%Vf(%s)%%Vb(%s)\n" % (INK, GROUND)
        + "# a list's name, and at its right the time and the battery's ring, or its\n"
        "# level under the time with Battery Percentage\n"
        + vp("t", 12, 6, 186, 36, 3, INK) + "%s%al%Lt\n"
        + vp("s", 201, 18, 10, 14) + "%?mh<%xd(Lb)|%xd(La)>\n"
        + vp("s", 276, 18, 10, 14) + "%?bc<%xd(Zb)|%xd(Za)>\n"
        + vp("s", 290, 16, 18, 18) + ring("GHJ")
        + vp("one", 212, 12, 60, 24, 5, DIM) + "%ar" + CLOCK + "\n"
        + vp("two", 212, 2, 60, 24, 5, DIM) + "%ar" + CLOCK + "\n"
        + vp("two", 212, 21, 60, 24, 5, DIM) + "%ar%?bl<|%bl%%>\n"
        + "# the same in the 24 rows over Cover Flow\n"
        + vp("bar", 12, 0, 196, 24, 4, INK) + "%s%al%Lt\n"
        + vp("bar", 212, 0, 60, 24, 5, DIM) + "%ar" + CLOCK + "\n"
        + vp("bar", 276, 6, 10, 14) + "%?bc<%xd(Zb)|%xd(Za)>\n"
        + vp("bar", 290, 4, 18, 18) + ring("GHJ")
        + "# the main menu: a large clock, the date and the battery\n"
        + vp("k", 12, 10, 110, 28, 2, INK) + "%?cc<%?cf<%cH:%cM|%cl:%cM>|>\n"
        + vp("k", 124, 2, 184, 24, 5, DIM) + "%ar%?cc<%ca %cd %cb|>\n"
        + vp("k", 204, 31, 10, 14) + "%?mh<%xd(Ob)|%xd(Oa)>\n"
        + vp("k", 218, 31, 10, 14) + "%?bc<%xd(Yb)|%xd(Ya)>\n"
        + vp("k", 232, 25, 52, 24, 5, DIM) + "%ar%?bl<|%bl%%>\n"
        + vp("k", 290, 29, 18, 18) + ring("VWX")
        + "# the song playing on the card, its cover square\n"
        + vp("m", 12, 194, 32, 32) + "%?C<%Cd|%xd(n)>\n"
        + vp("m", 52, 186, 190, 24, 4, INK) + "%s" + SONG + "\n"
        + vp("m", 52, 208, 190, 24, 5, DIM) + "%s%?ia<%ia|%?iA<%iA|>>\n"
        + vp("m", 252, 204, 15, 12) + bars("E")
        + vp("m", 274, 195, 30, 30) + "%?mp<%xd(Pa)|%xd(Pb)|%xd(Pa)|%xd(Pb)|%xd(Pb)>\n"
        + vp("m", 52, 233, 190, 2) + "%pb(0,0,190,2,m_fill.bmp,backdrop,K)\n"
        + vp("z", 6, 198, 308, 24, 5, DIM) + "%acNOTHING PLAYING\n")


# ---- Now Playing ---------------------------------------------------------
ART = 108
TEXT_X, TEXT_W = 134, 174
WIDE_X, WIDE_W = 50, 220            # the speed's bar, between its animals


def lines(name, second, third, end):
    """the song's three lines beside the cover; NEXT in the last one's place
    in a song's last seconds has a viewport of its own"""
    return (vp(name, TEXT_X, 66, TEXT_W, 24, 4, INK) + "%s%al" + SONG + "%iE\n"
            + vp(name, TEXT_X, 92, TEXT_W, 24, 5, DIM) + "%s%al" + second + "\n"
            + vp(end, TEXT_X, 116, TEXT_W, 24, 5, DIM) + "%s%al" + third + "\n")


def wps():
    def small(name, y):
        stars = "|".join("%%xd(%%s%s)" % c for c in "abcdefghijk")
        return (vp(name, 122, y, 76, 12)
                + "%?Sr<%?rr<" + stars.replace("%s", "g") + ">|%?rr<"
                + stars.replace("%s", "G") + ">>\n")
    whole = ("%?Sr<%?rr<%xd(ta)|%xd(ta)%xd(hsr0)|%xd(tb)|%xd(tb)%xd(hsr1)|%xd(tc)|%xd(tc)%xd(hsr2)"
             "|%xd(td)|%xd(td)%xd(hsr3)|%xd(te)|%xd(te)%xd(hsr4)|%xd(tf)>|%?rr<%xd(Ta)|%xd(Ta)%xd(hsl0)"
             "|%xd(Tb)|%xd(Tb)%xd(hsl1)|%xd(Tc)|%xd(Tc)%xd(hsl2)|%xd(Td)|%xd(Td)%xd(hsl3)|%xd(Te)"
             "|%xd(Te)%xd(hsl4)|%xd(Tf)>>")
    halves = "".join("%%xl(hsl%d,Half Star.bmp,%d,0)\n%%xl(hsr%d,Half Star RTL.bmp,%d,0)\n"
                     % (i, 30 * i, i, 119 - 30 * i) for i in range(5))
    base = ("%Vd(top)%?mh<%Vd(hold)|%Vd(dot)>%?kk<%Vd(song)%?pE(15)<%?It<%Vd(next)|%Vd(album)>|%Vd(album)>"
            "|%Vd(show)|%Vd(book)>%?C<%Vd(art)|%Vd(noart)>%Vd(times)")

    # between the times: the stars, the format under them, or either alone
    def stars(yes, no):
        return "%?St(now playing rating)<" + yes + "|%?rr<" + no + "|" + yes + ">>"
    middle = ("%?kk<%?St(now playing format)<" + stars("%Vd(small2)%Vd(fmt2)", "%Vd(fmt1)")
              + "|" + stars("%Vd(small1)", "") + ">||>")
    return ("# " + NAME + """: Now Playing. Made by themes/tools/make_nothing_theme.py
%wd
%X(backdrop.bmp)
""" + FONTS + """%xl(D,blink.bmp,0,0,2)
%xl(E,eq.bmp,0,0,4)
%xl(N,noart.bmp,0,0)
%xl(B,pb_bg.bmp,0,0)
%xl(b,Scrub Track.bmp,0,0)
%xl(S,shuffle.bmp,24,18,2)
%xl(V,prev.bmp,86,20)
%xl(P,play.bmp,138,6,2)
%xl(X,next.bmp,210,20)
%xl(R,repeat.bmp,272,18,3)
%xl(O,speaker.bmp,18,14)
%xl(U,vol_bg.bmp,0,0)
%xl(K,Knob.bmp,0,0)
%xl(k,Lock.bmp,0,0)
# the views, cycled with the centre button:
# normal | scrubber | album art | lyrics | rating | speed
%?mw<""" + base + "%Vd(pb)" + middle + "%?mv(2.0)<%Vd(volume)|%Vd(keys)>"
        + "|" + base + "%Vd(scrub)" + middle + "%Vd(keys)"
        + "|%?C<%Vd(bigart)|%Vd(bignote)>|%Vd(lyrics)%Vd(thin)%Vd(lowtimes)"
        + "|" + base + "%Vd(pb)%Vd(rating)"
        + "|" + base + "%Vd(pb)" + middle + "%Vd(speed)>\n"
        + "# a dot that blinks while it plays, or the lock with Hold on; the place in\n"
        "# the list; the pitch or a book's speed in the label's place\n"
        + vp("dot", 12, 14, 8, 8)
        + "%t(0.5)%?mp<%xd(Da)|%xd(Db)|%xd(Da)|%xd(Db)|%xd(Db)>;%t(0.5)%xd(Da)\n"
        + vp("hold", 10, 11, 10, 14) + "%xd(k)\n"
        + vp("top", 24, 6, 170, 24, 5, INK) + "%?kp<%kp|%?ks<%ks|NOW PLAYING>>\n"
        + vp("top", 198, 6, 110, 24, 5, DIM) + "%ar%pp/%pe\n"
        + vp("top", TEXT_X, 34, 148, 28, 2, INK) + "%pc\n"
        + vp("top", 284, 36, 20, 24) + bars("E")
        + "# the cover, square\n"
        + "%%Cl(0,0,%d,%d,c,c)\n" % (ART, ART)
        + vp("art", 12, 34, ART, ART) + "%Cd\n"
        + vp("noart", 12, 34, ART, ART) + "%xd(N)\n"
        + "# the song beside it; a podcast's show and date; a book's author and chapter\n"
        + lines("song", ARTIST, "%?id<%id|>", "album")
        + vp("next", TEXT_X, 116, TEXT_W, 24, 5, RED) + "%sNEXT > %It\n"
        + lines("show", ALBUM, "%kd", "show")
        + lines("book", AUTHOR, "%?kc<%kc|%id>", "book")
        + "# the bar of dots, the scrubber's with a mark, and the times under it\n"
        + vp("pb", 12, 150, 296, 4) + "%pb(0,0,296,4,pb_fill.bmp,backdrop,B)\n"
        + vp("scrub", 6, 148, 308, KNOB)
        + "%%pb(6,0,296,%d,Scrub Fill.bmp,backdrop,b,slider,K,slidercentre)\n" % KNOB
        + vp("times", 12, 156, 96, 24, 5, DIM) + "%al-%pr\n"
        + vp("times", 200, 156, 108, 24, 5, DIM) + "%ar%pt\n"
        + "%xl(G,Ratings.bmp,0,0,11)\n%xl(g,Ratings RTL.bmp,0,0,11)\n"
        + small("small1", 163) + small("small2", 157)
        + vp("fmt1", 110, 162, 100, 14, 6, DIM) + "%ac%fB\n"
        + vp("fmt2", 110, 170, 100, 14, 6, DIM) + "%ac%fB\n"
        + "# never shown, it only gives %fB the font of the bitrate\n"
        + vp("bitrate", 0, 0, 1, 1, 6)
        + "# shuffle, the keys and repeat; the volume in their place as the wheel\n"
        "# turns, with its lock at a limit (%nL)\n"
        + vp("keys", 0, 184, 320, 56) + "%?ps<%xd(Sb)|%xd(Sa)>\n%xd(V)\n"
        + "%?mp<%xd(Pa)|%xd(Pb)|%xd(Pa)|%xd(Pb)|%xd(Pb)>\n%xd(X)\n"
        + "%?mm<%xd(Ra)|%xd(Rb)|%xd(Rc)|%xd(Rb)|%xd(Rb)>\n"
        + vp("volume", 0, 184, 48, 56) + "%xd(O)\n"
        + vp("volume", 50, 208, 168, 4) + "%pv(0,0,168,4,vol_fill.bmp,backdrop,U)\n"
        + vp("volume", 222, 203, 10, 14) + "%nL(-,k)\n"
        + vp("volume", 234, 198, 76, 24, 5, INK) + "%ar%nv(1)\n"
        + """# rating: five large stars there, a half star's picture over the star after them
%xl(T,Stars.bmp,0,0,6)
%xl(t,Stars RTL.bmp,0,0,6)
""" + halves + vp("rating", 89, 200, 142, 22) + whole + "\n"
        + "# the large cover, and the note in its place\n"
        + vp("bigart", 54, 14, 212, 212) + "%Cl(0,0,212,212,c,c)\n%Cd\n"
        + "%xl(L,Note Large.bmp,0,0)\n" + vp("bignote", 54, 14, 212, 212) + "%xd(L)\n"
        + """# Pitch, or a podcast's or a book's speed: its value over its bar, a tortoise
# for slower and a hare for faster at the ends
%xl(slower,Pitch Slower.bmp,0,0)
%xl(faster,Pitch Faster.bmp,0,0)
%xl(normal,Pitch Normal.bmp,0,6)
""" + vp("speed", WIDE_X, 186, WIDE_W, 24, 5, INK) + "%ac%kv\n"
        + vp("speed", 26, 213, 13, 9) + "%xd(slower)\n"
        + vp("speed", WIDE_X, 215, WIDE_W, 11)
        + "%%kb(0,0,%d,4,pb_fill.bmp,backdrop,B,mark,normal)\n" % WIDE_W
        + vp("speed", 282, 213, 12, 10) + "%xd(faster)\n"
        + "# the lyrics in the lists' font over the bar and its times\n"
        + vp("lyrics", 12, 8, 296, 196, 1, INK)
        + vp("thin", 12, 209, 296, 4) + "%pb(0,0,296,4,pb_fill.bmp,backdrop,B)\n"
        + vp("lowtimes", 12, 214, 296, 24, 5, DIM) + "%al%pc%ar-%pr\n")


def fms():
    return zune.fms().replace("make_zune_theme.py", "make_nothing_theme.py")


if __name__ == "__main__":
    for look in LOOKS:
        choose(look)
        pictures()
        for kind, text in (("sbs", sbs()), ("wps", wps()), ("fms", fms())):
            name = "%s.%s" % (look, kind)
            open(os.path.join(OUT, name), "w").write(text)
            print(name, len(text), "bytes")
