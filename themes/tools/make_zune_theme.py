#!/usr/bin/env python3
# Makes Zune's skins and their pictures:
#
#   themes/tools/make_zune_theme.py
#
# Big light lower case words and one accent: on white (Zune), and on black as
# the player was (Zune-Dark), which Dark Theme shows. The accent is the user's
# (Settings > Appearance > Theme > Colour): wherever the skins and the pictures
# have ACCENT, the default's magenta, the firmware puts the colour chosen, a
# tone deeper on white where it needs it (apps/gui/ui_theme.c; the skins' by
# ui_theme_skin_text() and %xA). The glyphs are Modern's, in these colours; its
# fonts are make_zune_fonts.sh's. For the 320x240 screen alone.
import os
import re
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
MODERN = os.path.join(HERE, "..", "Modern", ".rockbox", "wps")
OUT = os.path.join(HERE, "..", "Zune", ".rockbox", "wps")

# as the screen's 16 bits have them, the same in both looks
ACCENT = "E7008C"
# each look's: the text and the ground, the quiet text, the large faint words
# and the stars not given, the bars' troughs, a tile without a cover; then the
# colours of Modern's look it is made from, and what they become
LOOKS = {
    "Zune": dict(
        INK="000000", GROUND="FFFFFF", DIM="737173", FAINT="B5B2B5",
        LINE="CECBCE", TILE="EFEFEF", SOURCE="Modern", PINK="DE244A",
        EMPTY="73757B", LEVEL="75757A", PANEL="EFEFF7",
        BARS=("F7F7F7", "E6E7EF")),
    "Zune-Dark": dict(
        INK="FFFFFF", GROUND="000000", DIM="848284", FAINT="4A494A",
        LINE="393839", TILE="181818", SOURCE="Modern-Dark", PINK="FF345A",
        EMPTY="8C8E94", LEVEL="8E8E93", PANEL="181C20",
        BARS=("101010", "202429")),
}


def choose(name):
    """the look the functions below make"""
    globals().update(LOOKS[name], NAME=name, PICS=os.path.join(OUT, name))


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


# ---- pictures ------------------------------------------------------------
def recolour(name, colours=None, flat=None, out=None, two=None):
    """Modern's picture with some of its colours changed, or all of it in one,
    its alpha as it is"""
    b = bytearray(open(os.path.join(MODERN, SOURCE, name), "rb").read())
    start, bpp = struct.unpack_from("<I", b, 10)[0], struct.unpack_from("<H", b, 28)[0]
    w, h = struct.unpack_from("<ii", b, 18)
    step = bpp // 8
    pitch = (w * step + 3) & ~3
    table = {rgb(k): rgb(v) for k, v in (colours or {}).items()}
    for y in range(abs(h)):
        for x in range(w):
            i = start + y * pitch + x * step
            c = (b[i + 2], b[i + 1], b[i])
            if flat and not (step == 3 and c == (0, 0, 0)):
                c = rgb(flat)
            c = table.get(c, c)
            # a glyph's edges, mixed of two of Modern's colours: all of the
            # one or the other, as the firmware changes the accent alone
            if two and c != (0, 0, 0):
                c = rgb(two[0] if c[0] - c[1] > 12 else two[1])
            b[i], b[i + 1], b[i + 2] = c[2], c[1], c[0]
    open(os.path.join(PICS, out or name), "wb").write(b)


def block(name, w, h, colour):
    """a w x h block of a colour, opaque, with an alpha channel: a picture the
    firmware can put in the user's colour"""
    r, g, bl = rgb(colour)
    ref = open(os.path.join(MODERN, "Modern-Dark", "Bar Fill.bmp"), "rb").read()
    start = struct.unpack_from("<I", ref, 10)[0]
    head = bytearray(ref[:start])
    struct.pack_into("<I", head, 2, start + w * h * 4)
    struct.pack_into("<ii", head, 18, w, h)
    struct.pack_into("<I", head, 34, w * h * 4)
    # opaque as the masks have it: Modern's bar's own middle pixel's alpha
    rw, rh = struct.unpack_from("<ii", ref, 18)
    alpha = ref[start + (abs(rh) // 2 * rw + rw // 2) * 4 + 3]
    open(os.path.join(PICS, name), "wb").write(
        bytes(head) + bytes((bl, g, r, alpha)) * (w * h))


def pictures():
    os.makedirs(PICS, exist_ok=True)
    for name in ("Playing Status", "Hold", "Night"):
        recolour(name + ".bmp", flat=INK)
    for name in ("Repeat", "Shuffle"):
        recolour(name + ".bmp", flat=FAINT, out=name + " Off.bmp")
    for name in ("Repeat", "Shuffle", "Radio Volume"):
        recolour(name + ".bmp", {PINK: ACCENT})
    for name in ("Stars", "Stars RTL", "Half Star", "Half Star RTL"):
        recolour(name + ".bmp", two=(ACCENT, FAINT))
    for name in ("Ratings", "Ratings RTL"):
        recolour(name + ".bmp", {EMPTY: FAINT})
    recolour("Battery.bmp", {LEVEL: DIM, "34C759": INK})
    for name in ("Note Playing", "Note Large"):
        recolour(name + ".bmp", flat=FAINT)
    for name in ("Volume Left", "Volume Lock", "Pitch Slower", "Pitch Faster",
                 "Pitch Normal"):
        recolour(name + ".bmp", flat=DIM)
    recolour("Radio.bmp", {BARS[0]: GROUND, BARS[1]: GROUND, PANEL: TILE})
    for name in ("Radio Volume Track", "Radio Volume Low", "Radio Volume High"):
        recolour(name + ".bmp", {PANEL: TILE})
    block("Bar Fill.bmp", BAR_W, 3, ACCENT)
    block("Bar Track.bmp", BAR_W, 3, LINE)
    block("Wide Fill.bmp", WIDE_W, 3, ACCENT)
    block("Wide Track.bmp", WIDE_W, 3, LINE)
    block("Knob.bmp", 3, 15, INK)


# ---- places --------------------------------------------------------------
ART, ART_X, ART_Y = 128, 12, 66
COL = ART_X + ART + 14
BAR_W = 320 - COL - 12
BAR_Y = ART_Y + 86
WIDE_X, WIDE_W = 40, 240
LOW = 211                       # the bottom row's text

GLYPHS = """%xl(B,Battery.bmp,0,0,43)
%xl(P,Playing Status.bmp,0,0,4)
%xl(H,Hold.bmp,1,0)
%xl(N,Night.bmp,0,0)
"""


def battery():
    modern = open(os.path.join(MODERN, "Modern-Dark.sbs")).read()
    return re.search(r"%Vl\(bat,.*\n(.*)\n", modern).group(1)


def status():
    """the row over every screen: play or pause, the time and the battery at
    the right, nothing else; Battery Percentage's level between them"""
    play = "%?mh<%xd(H)|%?mp<|%xd(Pa)|%xd(Pb)|%xd(Pc)|%xd(Pd)|||%xd(Pa)|%xd(Pb)>>"
    time = "%aR%?cf<%cH:%cM|%cl:%cM>"
    return "\n".join([
        "%?St(battery percentage)<%Vd(zpct)%Vd(zclockp)%Vd(zplayp)%?nN<%Vd(zmoonp)>"
        "|%Vd(zclock)%Vd(zplay)%?nN<%Vd(zmoon)>>",
        "%V(288,5,24,10,-)", battery(),
        "%%Vl(zpct,250,3,34,14,2)%%Vf(%s)" % DIM, "%aR%?bl<|%bl%%>",
        "%%Vl(zclock,234,3,48,14,2)%%Vf(%s)" % INK, time,
        "%%Vl(zclockp,200,3,48,14,2)%%Vf(%s)" % INK, time,
        "%Vl(zplay,234,5,10,10,-)", play, "%Vl(zplayp,200,5,10,10,-)", play,
        "%Vl(zmoon,218,5,10,10,-)", "%xd(N)", "%Vl(zmoonp,184,5,10,10,-)", "%xd(N)",
    ]) + "\n"


# ---- the lists' skin -----------------------------------------------------
def sbs():
    return "# " + NAME + """: the status row, a list's heading and the lists' places. Made by themes/tools/make_zune_theme.py
%wd
%Fl(2,14-Inter-Medium.fnt)
%Fl(3,Zune-Heading.fnt)
""" + GLYPHS + """# the main menu has no heading: its words are as large (apps/gui/zune_home.c)
%?LH<%VI(home)|%VI(wide)%Vd(heading)>
""" + status() + """%Vi(home,0,20,320,220,1)COLOURS
%Vi(wide,0,62,320,178,1)COLOURS
# the heading, off the screen's edge if it is longer
%Vl(heading,10,18,310,42,3)COLOURS
%al%Lt
%Fl(6,53-Inter-Letters.fnt,160)
""".replace("COLOURS", "%Vf(" + INK + ")%Vb(" + GROUND + ")")


# ---- Now Playing ---------------------------------------------------------
def column(name, title, artist, album, last=None):
    """the song's lines beside the cover"""
    def line(y, h, font, colour):
        return "%%Vl(%s,%d,%d,%d,%d,%d)%%Vf(%s)" % (name, COL, ART_Y + y, BAR_W, h, font, colour)
    out = [line(-4, 24, 1, INK), "%s%al" + title,
           line(25, 14, 2, ACCENT), "%s%al" + artist,
           line(43, 14, 2, DIM), "%s%al" + album]
    if last:
        out += [line(61, 14, 2, DIM), last]
    return "\n".join(out) + "\n"


def wps():
    song, album = "%?it<%it|%fn>", "%?id<%id|%Sx(Unknown Album)>"
    artist = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>"
    author = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Author)>>"
    small = ("%?Sr<%?rr<" + "|".join("%%xd(g%s)" % c for c in "abcdefghijk") + ">|%?rr<"
             + "|".join("%%xd(G%s)" % c for c in "abcdefghijk") + ">>")
    whole = ("%?Sr<%?rr<%xd(ta)|%xd(ta)%xd(hsr0)|%xd(tb)|%xd(tb)%xd(hsr1)|%xd(tc)|%xd(tc)%xd(hsr2)"
             "|%xd(td)|%xd(td)%xd(hsr3)|%xd(te)|%xd(te)%xd(hsr4)|%xd(tf)>|%?rr<%xd(Ta)|%xd(Ta)%xd(hsl0)"
             "|%xd(Tb)|%xd(Tb)%xd(hsl1)|%xd(Tc)|%xd(Tc)%xd(hsl2)|%xd(Td)|%xd(Td)%xd(hsl3)|%xd(Te)"
             "|%xd(Te)%xd(hsl4)|%xd(Tf)>>")
    halves = "".join("%%xl(hsl%d,Half Star.bmp,%d,0)\n%%xl(hsr%d,Half Star RTL.bmp,%d,0)\n"
                     % (i, 30 * i, i, 119 - 30 * i) for i in range(5))
    info = "%?kk<%Vd(song)%?St(now playing format)<%Vd(fmt)>|%Vd(show)|%Vd(book)>"
    bar = "%Vd(times)"
    foot = ("%Vd(place)%Vd(modes)%?kk<%?St(now playing rating)<%Vd(small)"
            "|%?rr<|%Vd(small)>|>>")
    art = "%?C<%Vd(art)|%Vd(noart)>"
    normal = "%Vd(artist)" + info + art + "%Vd(pb)" + bar + "%?mv(2.0)<%Vd(volume)|" + foot + ">"
    return ("# " + NAME + """: Now Playing. Made by themes/tools/make_zune_theme.py
%wd
%Fl(2,14-Inter-Medium.fnt)
%Fl(3,Zune-Heading.fnt)
""" + GLYPHS + """# the views, cycled with the centre button:
# normal | scrubber | album art | lyrics | rating | speed
%?mw<""" + normal + "|%Vd(artist)" + info + art + "%Vd(scrub)" + bar + foot
        + "|%?C<%Vd(bigart)|%Vd(bignote)>|%Vd(lyrics)%Vd(thin)%Vd(lowtimes)"
        + "|%Vd(artist)" + info + art + "%Vd(pb)" + bar + "%Vd(rating)"
        + "|%Vd(artist)" + info + art + "%Vd(pb)" + bar + "%Vd(speed)>\n" + status()
        + """# the artist, or a podcast's name, large and faint across the top and off the edge
%Vl(artist,10,18,310,42,3)%Vf(""" + FAINT + """)
%al%?kk<""" + artist + "|" + album + "|" + author + """>
# the cover, square; without one its note on a tile
""" + "%%Cl(0,0,%d,%d,c,c)\n%%Vl(art,%d,%d,%d,%d,-)\n%%Cd\n" % (ART, ART, ART_X, ART_Y, ART, ART)
        + "%xl(O,Note Playing.bmp,35,35)\n"
        + "%%Vl(noart,%d,%d,%d,%d,-)%%Vb(%s)\n%%xd(O)\n" % (ART_X, ART_Y, ART, ART, TILE)
        + "# the song beside it; a podcast's show and date; a book's author and chapter\n"
        + column("song", song + "%iE", artist, album)
        + "%%Vl(fmt,%d,%d,%d,14,2)%%Vf(%s)\n%%fB\n" % (COL, ART_Y + 61, BAR_W, FAINT)
        + column("show", song + "%iE", album, "%kd", "%nx%al%kl%ar%?ks< %ks|>")
        + column("book", song + "%iE", author, "%?kc<%kc|%id>", "%al%?ks<%ks|>")
        + """# never shown, it only gives %fB the font of the bitrate
%Vl(bitrate,0,0,1,1,2)
# the bar: a line, the accent up to the time; the scrubber's with a mark
%xl(K,Bar Track.bmp,0,0)
%xl(n,Knob.bmp,0,0)
""" + "%%Vl(pb,%d,%d,%d,3,-)\n%%pb(0,0,%d,3,Bar Fill.bmp,backdrop,K)\n" % (COL, BAR_Y, BAR_W, BAR_W)
        + "%%Vl(scrub,%d,%d,%d,15,-)\n%%pb(2,6,%d,3,Bar Fill.bmp,backdrop,K,slider,n,slidercentre)\n"
        % (COL - 2, BAR_Y - 6, BAR_W + 4, BAR_W)
        + "%xA(Bar Fill.bmp)\n"
        + "%%Vl(times,%d,%d,%d,14,2)%%Vf(%s)\n%%al%%pc%%ar−%%pr\n" % (COL, BAR_Y + 11, BAR_W, DIM)
        + "# the bottom row: the place in the list, the stars, shuffle and repeat\n"
        + "%%Vl(place,12,%d,120,14,2)%%Vf(%s)\n%%al%%pp %%Sx(of) %%pe%%?kp<  %%kp|>\n" % (LOW, DIM)
        + "%xl(G,Ratings.bmp,0,0,11)\n%xl(g,Ratings RTL.bmp,0,0,11)\n"
        + "%%Vl(small,%d,%d,76,12,-)\n%s\n" % (COL, LOW + 1, small)
        + "%xl(R,Repeat.bmp,0,0,4)\n%xl(S,Shuffle.bmp,0,0,2)\n%xA(R)\n%xA(S)\n"
        + "%xl(r,Repeat Off.bmp,0,0,4)\n%xl(s,Shuffle Off.bmp,0,0,2)\n"
        + "%%Vl(modes,291,%d,17,13,-)\n" % LOW
        + "%?mm<%xd(ra)|%xd(Ra)|%xd(Rb)|%xd(Rc)|%xd(Rd)>\n"
        + "%%Vl(modes,267,%d,17,13,-)\n%%?ps<%%?pa<%%xd(Sb)|%%xd(Sa)>|%%xd(sa)>\n" % LOW
        + """# the volume in the bottom row as the wheel turns, its lock at a limit (%nL)
%xl(v,Volume Left.bmp,0,0)
%xl(lk,Volume Lock.bmp,0,0)
%xl(w,Wide Track.bmp,0,0)
""" + "%%Vl(volume,16,%d,12,10,-)\n%%xd(v)\n" % (LOW + 2)
        + "%%Vl(volume,%d,%d,%d,15,-)\n%%pv(2,6,%d,3,Wide Fill.bmp,backdrop,w,slider,n,slidercentre)\n"
        % (WIDE_X - 2, LOW, WIDE_W + 4, WIDE_W)
        + "%%xA(Wide Fill.bmp)\n%%Vl(volume,296,%d,8,10,-)\n%%nL(-,lk)\n" % (LOW + 2)
        + """# rating: five large stars there, a half star's picture over the star after them
%xl(T,Stars.bmp,0,0,6)
%xl(t,Stars RTL.bmp,0,0,6)
""" + halves + "%xA(T)\n%xA(t)\n"
        + "%%Vl(rating,89,%d,142,22,-)\n%s\n" % (LOW - 5, whole)
        + """# the large cover, and the note in its place
%Vl(bigart,54,24,212,212,-)
%Cl(0,0,212,212,c,c)
%Cd
%xl(L,Note Large.bmp,56,56)
%Vl(bignote,54,24,212,212,-)%Vb(""" + TILE + """)
%xd(L)
# Pitch, or a podcast's or a book's speed: its value over its bar, a tortoise
# for slower and a hare for faster at the ends
%xl(slower,Pitch Slower.bmp,0,0)
%xl(faster,Pitch Faster.bmp,0,0)
%xl(normal,Pitch Normal.bmp,0,5)
""" + "%%Vl(speed,%d,%d,%d,14,2)%%Vf(%s)\n%%ac%%kv\n" % (WIDE_X, LOW - 8, WIDE_W, DIM)
        + "%%Vl(speed,16,%d,13,9,-)\n%%xd(slower)\n" % (LOW + 7)
        + "%%Vl(speed,%d,%d,%d,10,-)\n%%kb(2,0,%d,3,Wide Fill.bmp,backdrop,w,mark,normal)\n"
        % (WIDE_X - 2, LOW + 10, WIDE_W + 4, WIDE_W)
        + "%%Vl(speed,292,%d,12,10,-)\n%%xd(faster)\n" % (LOW + 7)
        + """# the lyrics in the lists' font over the bar and its times
%Vl(lyrics,12,24,296,184,1)%Vf(""" + INK + """)
""" + "%%Vl(thin,%d,216,%d,3,-)\n%%pb(0,0,%d,3,Wide Fill.bmp,backdrop,w)\n" % (WIDE_X, WIDE_W, WIDE_W)
        + "%%Vl(lowtimes,%d,223,%d,14,2)%%Vf(%s)\n%%al%%pc%%ar−%%pr\n" % (WIDE_X, WIDE_W, DIM))


def fms():
    text = open(os.path.join(MODERN, SOURCE + ".fms")).read()
    for a, b in ((BARS[0], GROUND), (BARS[1], GROUND), (PANEL, TILE), (PINK, ACCENT),
                 ("# Modern: the radio. Made by themes/tools/make_modern_theme.py",
                  "# %s: the radio, Modern's. Made by themes/tools/make_zune_theme.py" % NAME)):
        text = text.replace(a, b)
    return text


if __name__ == "__main__":
    for look in LOOKS:
        choose(look)
        pictures()
        for kind, text in (("sbs", sbs()), ("wps", wps()), ("fms", fms())):
            name = "%s.%s" % (look, kind)
            open(os.path.join(OUT, name), "w").write(text)
            print(name, len(text), "bytes")
