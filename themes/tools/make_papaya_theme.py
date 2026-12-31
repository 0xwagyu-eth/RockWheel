#!/usr/bin/env python3
# Makes Papaya's skins and their pictures:
#
#   themes/tools/make_papaya_theme.py
#
# Rounded cards on a ground in the hue of the cover, dark (Papaya-Dark) and
# light. The colours here are Neo's, each only the name of a surface or a text,
# which the firmware gives the cover's hue (apps/gui/ui_theme.c papaya_make()).
# The bars, the buttons and the covers' shapes are drawn by the firmware
# (apps/gui/papaya.c): %pb and %pv without a picture, %nB and %Cd. The glyphs
# are Neo's; the lists' and the radio's skins are Neo's with changes. Its fonts
# are make_papaya_fonts.py's. For the 320x240 screen alone.
import os
import re
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
NEO = os.path.join(HERE, "..", "Neo", ".rockbox", "wps")
OUT = os.path.join(HERE, "..", "Papaya", ".rockbox", "wps")
MADE = "Made by themes/tools/make_papaya_theme.py"

# dark, light: the text, the small text, the accent's text, the ground, a
# group's bar (a card), a hairline, the paint of the large signs
INK, SMALL, ACCENT, GROUND, CARD, LINE, SIGN = (
    "EFEBE7", "B5B2A5", "B5B6A5", "211C18", "312C29", "313029", "A59E94")
LIGHT = {INK: "292421", SMALL: "52514A", ACCENT: "52554A", GROUND: "EFEBE7",
         CARD: "DEDBD6", LINE: "E7DFD6", SIGN: "6B6963"}
FONTS = {"15-Inter-Medium": "Papaya-Small", "15-Inter-SemiBold": "Papaya-Small",
         "18-Inter-SemiBold": "Papaya-List", "17-Inter-Medium-13": "Papaya-Small",
         "14-Inter-Medium": "Papaya-Small"}


def neo(name):
    text = open(os.path.join(NEO, name)).read()
    for a, b in FONTS.items():
        text = text.replace(a + ".fnt", b + ".fnt")
    # the clock's grey is the small texts' here
    return text.replace("B5AEA5", SMALL)


def viewport(text, name, *place):
    """a viewport of Neo's moved"""
    new, n = re.subn(r"(%%V[li]\(%s,)-?\d+,-?\d+,-?\d+,-?\d+," % name,
                     lambda m: m.group(1) + "%d,%d,%d,%d," % place, text)
    assert n == 1, (name, n)
    return new


# ---- the lists' skin -----------------------------------------------------
PANE = (166, 34, 148, 200)      # the main menu's card


def sbs():
    text = neo("Neo-Dark.sbs")
    text = re.sub(r"# Neo:.*\n", "# NAME: the status line and the main menu's pane. " + MADE
                  + ", from Neo's\n", text, count=1)
    # no hairlines
    for label in ("rulewide", "rulehalf", "column"):
        text = re.sub(r"%%Vd\(%s\)" % label, "", text)
        text = re.sub(r"%%Vl\(%s,.*\n" % label, "", text)
    text = viewport(text, "half", 0, 29, 164, 210)
    # while a song plays its cover for every row without a pane of its own
    stopped = "|%?LP<%Vd(slideshow)|%Vd(surface)%Vd(note)%Vd(stopped)>|"
    playing = re.search(r"\|(%\?mp<%Vd\(surface\).*?%Vd\(stopped\)>)>", text).group(1)
    assert text.count(stopped) == 1
    text = text.replace(stopped, "|" + playing + "|")
    # a song playing: its cover 132 px, rounded, on the ground, its lines
    # under it; without one the note on its tile
    text = re.sub(r"%Vd\(surface\)(%Vd\((sa|npnote)\))", r"\1", text)
    text = text.replace("%Cl(0,0,96,96,c,c)", "%Cl(0,0,136,136,c,c)")
    text = viewport(text, "sa", 174, 36, 136, 136)
    text = re.sub(r"%Vl\(npnote,.*\n.*\n",
                  "%%Vl(npnote,174,36,136,136,-)%%Vb(%s)\n%%xd(Q)%%nc\n" % CARD, text)
    text = text.replace("%xl(O,Note Pane.bmp,0,0)\n",
                        "%xl(O,Note Pane.bmp,0,0)\n%xl(Q,Note Pane.bmp,26,26)\n%xG(Q)\n")
    lines = iter((178, 196, 212))
    text = re.sub(r"%Vl\(np,166,\d+,148,15,\d\)(%Vf\(\w+\))%Vb\(\w+\)",
                  lambda m: "%%Vl(np,168,%d,148,15,2)%s" % (next(lines), m.group(1)), text)
    # the other rows' pane: a card of its own, rounded
    text = text.replace("%Vl(surface,160,0,160,240,-)%Vb(312C29)",
                        "%%Vl(surface,%d,%d,%d,%d,-)%%Vb(312C29)\n%%nc" % PANE)
    text = text.replace("%Vl(slideshow,160,0,160,240,-)", "%Vl(slideshow,166,29,154,211,-)")
    for label in ("about", "nophotos", "photocaption", "stopped", "date", "shufname",
                  "shufcount", "panetime"):
        text = re.sub(r"%%Vl\(%s,160,(\d+),160," % label, r"%%Vl(%s,168,\1,144," % label, text)
    return text


# ---- Now Playing ---------------------------------------------------------
def status():
    """the clock, the title and the glyphs over every view, Neo's"""
    text = neo("Neo-Dark.wps")
    head = re.search(r"%\?St\(battery percentage\)<%Vd\(pnpclock\).*\n", text).group(0)
    body = re.search(r"(%Vl\(npclock,.*?)%V\(0,28,320,1,-\).*?\n(.*?)%Vl\(mode1,", text, re.S)
    glyphs = "".join(re.findall(r"%xl\([BPHNMDE],.*\n|%xC\([BPHNMDE]\)\n", text))
    return glyphs, head + body.group(1) + body.group(2)


ART = 140
TITLE = "%?it<%it|%fn>"
ALBUM = "%?id<%id|%Sx(Unknown Album)>"
ARTIST = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>"
AUTHOR = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Author)>>"
# by the track's kind (%kk): a song; an episode; a book
SECOND = "%?kk<" + ARTIST + "|" + ALBUM + "|" + AUTHOR + ">"
THIRD = "%?kk<" + ALBUM + "|%kd|%?kc<%kc|%id>>"
PLACE = "%pp %Sx(of) %pe"
FORMAT = "%?kk<%?St(now playing format)<%fB>|%?ks<%ks>|%?ks<%ks>>"


def vl(name, x, y, w, h, font="-", colour=None):
    return "%%Vl(%s,%d,%d,%d,%d,%s)%s\n" % (name, x, y, w, h, font,
                                            "%%Vf(%s)" % colour if colour else "")


def style(tiles, poster, dial):
    return "%?St(papaya style)<" + "|".join((tiles, poster, dial)) + ">"


def shows(*names):
    return "".join("%%Vd(%s)" % n for n in names)


def words(name, x, w, y, title_h, pitch, fonts, align="%al"):
    """a title of one line or two, then the artist's and the album's lines"""
    out = ""
    for n in (1, 2):
        out += vl("%s%d" % (name, n), x, y, w, title_h * n, fonts[0], INK)
        out += "\n".join("%%nw(%d)" % (k + 1) for k in range(n)) + "%iE\n"
        low = y + title_h * n + 3
        out += vl("%s%d" % (name, n), x, low, w, pitch[0], fonts[1], ACCENT)
        out += "%s" + align + SECOND + "\n"
        out += vl("%s%d" % (name, n), x, low + pitch[0], w, pitch[1], 4, SMALL)
        out += "%s" + align + THIRD + "\n"
    return out


def wps():
    glyphs, line = status()
    neo_wps = neo("Neo-Dark.wps")
    # by the style, what a view shows of the song, and the bar's place
    two = lambda name: "%%?nW(title%s)<%%Vd(%s2)|%%Vd(%s1)>" % (name[0], name, name)
    art = lambda s: "%%?C<%%Vd(art%s)|%%Vd(none%s)>" % (s, s)
    # the ring stays round the dial's cover in every view of the song
    song = lambda ring="ring": style(two("tw") + art("t") + shows("buttons"),
                                     two("pw") + art("p") + shows("number"),
                                     shows(ring) + art("d"))
    bar = style(shows("tbar", "tfoot"), shows("pbar", "times"), shows("dw", "times"))
    scrub = style(shows("tscrub", "tfoot"), shows("pscrub", "times"), shows("dw", "times"))
    # what takes the bar's place, lower under the dial's
    low = lambda name: style(shows(name), shows(name), shows(name + "d"))
    views = [
        song() + "%?mv(2.0)<" + low("volume") + "|" + bar + ">",
        song("dscrub") + scrub,
        "%?C<%Vd(bigart)|%Vd(bignote)>",
        shows("lyrics", "lbar"),
        song() + low("rating"),
        song() + low("speed"),
    ]
    stars = re.search(r"%xl\(T,Stars\.bmp.*?(?=%Vl\(rating)", neo_wps, re.S).group(0)
    rating = re.search(r"%Vl\(rating,.*\n(.*)\n", neo_wps).group(1)
    small = re.search(r"%Vl\(s110,163,139,144,12,-\)\n(.*)\n", neo_wps).group(1)
    pictures = re.search(r"%xl\(G,Ratings\.bmp.*?(?=%Vl\(s100)", neo_wps, re.S).group(0)
    out = ("# NAME: Now Playing. " + MADE + "\n%wd\n"
           "%Fl(2,Papaya-Title.fnt)\n%Fl(4,Papaya-Small.fnt)\n%Fl(5,Papaya-Small.fnt)\n"
           "%Fl(6,Papaya-Small.fnt)\n%Fl(7,Papaya-Poster.fnt)\n" + glyphs +
           "# the views, cycled with the centre button:\n"
           "# normal | scrubber | album art | lyrics | rating | speed;\n"
           "# in each what Settings > Appearance > Theme > Style asks for:\n"
           "# Tiles | Poster | Dial\n%?mw<" + "|".join(views) + ">\n" + line)
    out += "# never shown: whether the title takes two lines there (%nW)\n"
    out += vl("titlet", 164, 0, 146, 44, 2) + vl("titlep", 14, 0, 156, 56, 7)
    out += vl("titled", 0, 0, 1, 1, 2)
    out += "# the cover, its shape the style's\n"
    out += "%%Cl(0,0,%d,%d,c,c)\n" % (ART, ART)
    out += "%xl(O,Note Playing.bmp,43,43)\n%xN(O)\n"
    places = {"t": (12, 34), "p": (172, 34), "d": (90, 38)}
    out += "# the ring round the dial's, drawn before it\n"
    out += vl("ring", 80, 28, 160, 160) + "%pb(0,0,160,160)\n"
    out += vl("dscrub", 80, 28, 160, 160) + "%pb(0,0,160,160,noborder)\n"
    for s, (x, y) in places.items():
        out += vl("art" + s, x, y, ART, ART) + "%Cd\n"
        out += vl("none" + s, x, y, ART, ART)[:-1] + "%%Vb(%s)\n%%xd(O)%%nc\n" % CARD
    out += "# Tiles\n" + words("tw", 164, 146, 36, 22, (17, 16), (2, 4))
    out += "# play or pause, shuffle, repeat\n"
    out += vl("buttons", 164, 134, 144, 40) + "%nB\n"
    out += vl("tbar", 12, 182, 296, 28, 4) + "%pb(0,0,296,28)\n"
    out += vl("tscrub", 12, 182, 296, 28, 4) + "%pb(0,0,296,28,noborder)\n"
    out += vl("tfoot", 16, 216, 110, 15, 4, SMALL) + "%al" + PLACE + "%?kp<  %kp>\n"
    out += vl("tfoot", 194, 216, 110, 15, 4, SMALL) + "%ar" + FORMAT + "\n"
    out += pictures
    out += vl("tfoot", 126, 218, 68, 12) + "%?St(now playing rating)<" + small + "|%?rr<|" \
        + small + ">>\n"
    out += "# Poster\n" + words("pw", 14, 156, 36, 28, (18, 16), (7, 1))
    out += vl("number", 14, 148, 150, 28, 7, SIGN) + "%al%pp/%pe\n"
    out += vl("pbar", 14, 186, 292, 16) + "%pb(0,0,292,16)\n"
    out += vl("pscrub", 14, 186, 292, 16) + "%pb(0,0,292,16,noborder)\n"
    out += "# Dial\n" + vl("dw", 14, 190, 292, 22, 2, INK) + "%s%ac" + TITLE + "\n"
    out += "# the times under both\n"
    out += vl("times", 14, 214, 60, 15, 4, SMALL) + "%al%pc\n"
    out += vl("times", 246, 214, 60, 15, 4, SMALL) + "%ar-%pr\n"
    out += vl("times", 76, 214, 168, 15, 4, ACCENT) \
        + "%s%ac%?St(papaya style)<|" + FORMAT + "|" + SECOND + ">\n"
    out += "# never shown, it only gives %fB the font of the bitrate\n"
    out += "%Vl(bitrate,0,0,1,1,4)\n"
    out += "# five large stars; the wheel sets them\n" + stars
    out += "%xl(slower,Pitch Slower.bmp,0,0)\n%xl(faster,Pitch Faster.bmp,0,0)\n"
    for d, top, bar_h in (("", 178, 28), ("d", 190, 24)):
        y = top + 4
        out += "# in the bar's place: the volume as the wheel turns, the stars, and\n" \
               "# Pitch, or a podcast's or a book's speed\n"
        out += vl("volume" + d, 0, top, 320, 240 - top)
        out += vl("volume" + d, 12, y, 296, bar_h, 4) + "%%pv(0,0,296,%d)\n" % bar_h
        out += vl("volume" + d, 14, 220, 292, 15, 4, SMALL) + "%ac%nv\n"
        out += vl("rating" + d, 0, top, 320, 240 - top)
        out += vl("rating" + d, 99, y + 16, 121, 17) + rating + "\n"
        out += vl("speed" + d, 0, top, 320, 240 - top)
        out += vl("speed" + d, 34, y, 252, bar_h) + "%%kb(0,0,252,%d)\n" % bar_h
        out += vl("speed" + d, 14, y + bar_h // 2 - 6, 13, 13) + "%xd(slower)\n"
        out += vl("speed" + d, 293, y + bar_h // 2 - 6, 13, 13) + "%xd(faster)\n"
        out += vl("speed" + d, 14, 220, 292, 15, 4, SMALL) + "%ac%kv\n"
    out += "# the large cover, and the note in its place\n"
    out += vl("bigart", 60, 34, 200, 200) + "%Cl(0,0,200,200,c,c)\n%Cd\n"
    out += "%xl(L,Note Large.bmp,58,58)\n%xN(L)\n"
    out += vl("bignote", 60, 34, 200, 200)[:-1] + "%%Vb(%s)\n%%xd(L)%%nc\n" % CARD
    out += "# the lyrics over the bar\n"
    out += vl("lyrics", 12, 32, 296, 170, 1, INK)
    out += vl("lbar", 12, 206, 296, 26, 4) + "%pb(0,0,296,26)\n"
    return out


def fms():
    text = neo("Neo-Dark.fms")
    return re.sub(r"# Neo:.*\n", "# NAME: the radio, Neo's. " + MADE + "\n", text, count=1)


if __name__ == "__main__":
    for look, source in (("Papaya", "Neo"), ("Papaya-Dark", "Neo-Dark")):
        os.makedirs(os.path.join(OUT, look), exist_ok=True)
        for kind, text in (("sbs", sbs()), ("wps", wps()), ("fms", fms())):
            if kind == "fms" and look == "Papaya":
                # the radio's card is a picture, whose colours its texts have
                text = re.sub(r"# Neo:.*\n", "# NAME: the radio, Neo's. " + MADE + "\n",
                              neo("Neo.fms"), count=1)
            elif look == "Papaya":
                for a, b in LIGHT.items():
                    text = text.replace(a, "#" + b)
                text = text.replace("#", "\0").replace("\0", "#")
                text = re.sub(r"#(%s)" % "|".join(LIGHT.values()), r"\1", text)
            text = text.replace("NAME", look, 1)
            open(os.path.join(OUT, look + "." + kind), "w").write(text)
            for picture in set(re.findall(r"%xl\(\w+,([^,)]+\.bmp)|%X\(([^)]+)\)|(Radio Volume\.bmp)",
                                          text)):
                name = next(p for p in picture if p)
                shutil.copyfile(os.path.join(NEO, source, name), os.path.join(OUT, look, name))
        print(look, "made")
