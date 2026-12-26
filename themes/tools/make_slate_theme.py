#!/usr/bin/env python3
"""make_slate_theme.py <GlossySlate's folder, with .rockbox in it>"""
# Makes Glossy Slate's skins and their pictures, light and dark:
#
#   themes/tools/make_slate_theme.py <GlossySlate's folder, with .rockbox in it>
#
# The theme is H0NG-MUSH1's GlossySlate 1.2 (GPL v3 or later,
# https://github.com/H0NG-MUSH1/GlossySlate; the skin technique after
# adwaitapod, https://github.com/D0-0K/adwaitapod), whose pictures, colours and
# places these are; its own skins are for its own Rockbox, and use tags
# RockWheel doesn't have, so the skins are written here for RockWheel's. What
# RockWheel shows that GlossySlate has no view of, the lyrics, the rating, the
# speed, the idle clock and the radio, is Classic's (Classic-7G) in its colours
# and fonts. For the 320x240 screen alone.
import os
import re
import shutil
import struct
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
CLASSIC = os.path.join(HERE, "..", "Classic-7G", ".rockbox", "wps", "Classic-7G")
OUT = os.path.join(HERE, "..", "Glossy-Slate", ".rockbox", "wps")

LOOKS = {
    "GlossySlate": dict(
        SOURCE="glossyslate", DARK=False,
        INK="0D0F13", TITLE="14171C", ARTIST="2E3644", QUIET="5B6371",
        PILL="3B4350", GROUND="FFFFFF",
        TITLE_BAR=("FFFFFF", "979797", "1E1E1E"),
        PAGE=("FFFFFF", "FFFFFF", "F4F6F8", "EBEEF2")),
    "GlossySlate-Dark": dict(
        SOURCE="glossyslate_dark", DARK=True,
        INK="F1F4F8", TITLE="EEF3F5", ARTIST="C3CAD5", QUIET="8F98A7",
        PILL="CDD3DC", GROUND="121418",
        TITLE_BAR=("3A3E46", "16181D", "000000"),
        PAGE=("1B1E24", "1B1E24", "17191E", "111317")),
}
# on the pane's blue, in both looks
WHITE, PALE, SIGN, DAY = "FFFFFF", "DCE6F2", "DFE6F3", "0E1016"
PANE = 160      # its left
BAR = 22        # the title bar's rows, with its line


def choose(name, source):
    """the look the functions below make"""
    globals().update(LOOKS[name], NAME=name, PICS=os.path.join(OUT, name))
    globals()["FROM"] = os.path.join(source, ".rockbox", "wps", SOURCE)


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def shown(c):
    """a colour as the screen has it, RGB565, cut as the firmware cuts a
    skin's: a ground of it isn't dithered as it is loaded, which would show
    as stripes by the cover, whose ground is taken row by row"""
    r, g, b = c[0] >> 3, c[1] >> 2, c[2] >> 3
    return r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2


# ---- pictures ------------------------------------------------------------
def own(name):
    """a picture of GlossySlate's; an alpha channel as it has it"""
    return Image.open(os.path.join(FROM, name))


def save(im, name):
    im.save(os.path.join(PICS, name))


def copy(name, out):
    """GlossySlate's picture as it is: PIL leaves out the alpha of those of
    32 bits with a plain header"""
    shutil.copyfile(os.path.join(FROM, name), os.path.join(PICS, out))


def read(path):
    """and with it, where it has one"""
    im = Image.open(path)
    if im.mode == "RGBA":
        return im
    data = open(path, "rb").read()
    start, = struct.unpack_from("<I", data, 10)
    if struct.unpack_from("<H", data, 28)[0] != 32:
        return im
    return Image.frombytes("RGBA", im.size, data[start:], "raw", "BGRA", 0,
                           -1 if struct.unpack_from("<i", data, 22)[0] > 0 else 1)


def classic(name):
    """a picture of Classic's as it is"""
    shutil.copyfile(os.path.join(CLASSIC, name), os.path.join(PICS, name))


def gradient(im, x, y, w, h, top, foot):
    a, b = shown(rgb(top)) if y > BAR else rgb(top), rgb(foot)
    for r in range(h):
        c = tuple(p + (q - p) * r // max(h - 1, 1) for p, q in zip(a, b))
        im.paste(c, (x, y + r, x + w, y + r + 1))


def title_bar(im, w):
    gradient(im, 0, 0, w, BAR - 1, TITLE_BAR[0], TITLE_BAR[1])
    im.paste(shown(rgb(TITLE_BAR[2])), (0, BAR - 1, w, BAR))


def flat(name, colour):
    """a glyph of Classic's in one colour, its alpha as it is"""
    im = read(os.path.join(CLASSIC, name)).convert("RGBA")
    out = Image.new("RGBA", im.size, rgb(colour) + (0,))
    out.putalpha(im.getchannel("A"))
    return out


def bar(left, right, height):
    """a bar's fill whole: GlossySlate's has its rounded left end apart"""
    a, b = (read(os.path.join(FROM, n)).convert("RGBA") for n in (left, right))
    out = Image.new("RGBA", (a.width + b.width, height), (0, 0, 0, 0))
    out.paste(a, (0, 0))
    out.paste(b, (a.width, 0))
    # the last column rounded as the first, the end of a song
    for y in range(a.height):
        for x in range(a.width):
            p = a.getpixel((x, y))
            out.putpixel((out.width - 1 - x, y), p)
    return out


KNOB = 16


def knob():
    """the scrubber's: a light ball with the bar's blue in its middle"""
    n = 8
    big = Image.new("RGBA", (KNOB * n, KNOB * n), (0x3B, 0x43, 0x50, 0))
    draw = ImageDraw.Draw(big)
    for inset, colour in ((0.5, (0x3B, 0x43, 0x50)), (1.5, (0xF7, 0xF9, 0xFB)),
                          (4.5, (0x35, 0x77, 0xD9))):
        a, b = int(inset * n), int((KNOB - inset) * n) - 1
        draw.ellipse((a, a, b, b), fill=colour + (255,))
    return big.resize((KNOB, KNOB), Image.BOX)


def pictures():
    os.makedirs(PICS, exist_ok=True)
    wide = Image.new("RGB", (320, 240), shown(rgb(GROUND)))
    title_bar(wide, 320)
    save(wide, "Wide Backdrop.bmp")
    half = wide.copy()
    title_bar(half, PANE)
    half.paste(own("sidebar.bmp").convert("RGB"), (PANE, 0))
    save(half, "Backdrop.bmp")
    page = wide.copy()
    page.paste(shown(rgb(PAGE[0])), (0, BAR, 320, 139))
    gradient(page, 0, 139, 320, 57, PAGE[1], PAGE[2])
    gradient(page, 0, 196, 320, 44, PAGE[2], PAGE[3])
    save(page, "Now Playing.bmp")
    for name, out in (
            ("status_battery", "Battery"), ("status_charge", "Charge"),
            ("status_charged", "Charged"), ("status_play", "Playing"),
            ("status_lock", "Hold"), ("side_symbols", "Symbols"),
            ("tileframe", "Tile"), ("calendar", "Calendar"),
            ("system_logo", "Logo"), ("wps_track", "Bar Track"),
            ("wps_vtrack", "Volume Track"), ("wps_cap", "Bar Cap"),
            ("wps_vol_low", "Volume Low"), ("wps_vol_high", "Volume High"),
            ("wps_shuffle", "Shuffle"), ("wps_repeat", "Repeat"),
            ("wps_pill_codec", "Pill Codec"), ("wps_pill_rate", "Pill Rate")):
        copy(name + ".bmp", out + ".bmp")
    save(bar("wps_fill_l.bmp", "wps_fill_r.bmp", 10), "Bar Fill.bmp")
    save(bar("wps_vfill_l.bmp", "wps_vfill_r.bmp", 10), "Volume Fill.bmp")
    # the scrubber's, with room for its knob over and under the bar
    for name in ("Bar Track", "Bar Fill"):
        im = read(os.path.join(PICS, name + ".bmp")).convert("RGBA")
        tall = Image.new("RGBA", (im.width, KNOB), (0, 0, 0, 0))
        tall.paste(im, (0, (KNOB - im.height) // 2))
        save(tall, name.replace("Bar", "Scrub") + ".bmp")
    save(knob(), "Scrub Knob.bmp")
    # the note in a cover's place, turned with its reflection, its first frame
    for name, out, h in (("cover116_fx", "No Cover", 160),
                         ("cover100_fx", "No Cover Small", 142)):
        im = read(os.path.join(FROM, name + ".bmp"))
        save(im.crop((0, 0, im.width, h)), out + ".bmp")
    for name in ("Status Night", "Volume Lock", "Pitch Slower", "Pitch Faster",
                 "Pitch Normal", "Scrub Hints"):
        im = read(os.path.join(CLASSIC, name + ".bmp"))
        if im.mode == "RGBA":
            im = flat(name + ".bmp", TITLE if name == "Status Night" else ARTIST)
        else:
            im = lock(im)
        save(im, name + ".bmp")
    for name in ("Ratings", "Ratings RTL", "Stars", "Stars RTL", "About Logo"):
        classic(name + ".bmp")
    for name in ("Idle Play", "Idle Battery", "Idle Charge", "Idle Room"):
        classic(name + ".bmp")


def lock(im):
    """the volume's lock, a picture without an alpha channel on white: its
    ink's share of each pixel in the look's colour over an alpha"""
    grey = im.convert("L")
    out = Image.new("RGBA", im.size, rgb(ARTIST) + (0,))
    magenta = im.convert("RGB")
    alpha = Image.new("L", im.size)
    for y in range(im.height):
        for x in range(im.width):
            clear = magenta.getpixel((x, y)) == (255, 0, 255)
            alpha.putpixel((x, y), 0 if clear else 255 - grey.getpixel((x, y)))
    out.putalpha(alpha)
    return out


# ---- the title bar -------------------------------------------------------
STATUS_PICS = """%xl(Batt,Battery.bmp,0,0,12)
%xl(Charge,Charge.bmp,0,0,12)
%xl(Charged,Charged.bmp,0,0)
%xl(Play,Playing.bmp,0,0,4)
%xl(Lock,Hold.bmp,0,0)
%xl(Moon,Status Night.bmp,0,0)
"""


def title_bar_views(tag, width, text):
    """GlossySlate's title bar for a bar of that width: the battery, play or
    pause left of it, Hold's lock left of them, and the title as wide as they
    leave it; and RockWheel's own there, Battery Percentage and Night Mode's
    moon. The conditional that shows them, and their viewports"""
    views = {}
    pct_w = 34

    def view(name, x, rest):
        label = "%s%s%d" % (tag, name, x)
        views[label] = rest % dict(l=label, x=x)
        return "%%Vd(%s)" % label

    battery = view("b", width - 32, "%%Vl(%(l)s,%(x)d,4,26,13,-)\n"
                   "%%?bp<%%?bc<%%xd(Charge,%%bl)|%%xd(Charged)>|%%xd(Batt,%%bl)>")

    def rest(x, playing, hold, moon):
        out = ""
        if playing:
            x -= 13
            out += view("p", x, "%%Vl(%(l)s,%(x)d,5,9,11,-)\n"
                        "%%?mp<|%%xd(Play,1)|%%xd(Play,2)|%%xd(Play,3)|%%xd(Play,4)"
                        "|%%xd(Play,1)|%%xd(Play,2)|%%xd(Play,1)|%%xd(Play,2)>")
        if hold:
            x -= 14
            out += view("h", x, "%%Vl(%(l)s,%(x)d,4,10,12,-)%%xd(Lock)")
        if moon:
            x -= 17
            out += view("m", x, "%%Vl(%(l)s,%(x)d,3,13,14,-)%%xd(Moon)")
        label = "%st%d" % (tag, x)
        views[label] = ("%%Vl(%s,8,3,%d,16,3)%%Vf(%s)\n%s"
                        % (label, x - 4 - 8, TITLE, text))
        return out + "%%Vd(%s)" % label

    def cases(x):
        def on(test, then):
            return "%%?%s<%s|%s>" % (test, then(True), then(False))
        return on("mh", lambda hold: on("nN", lambda moon:
                  "%%?mp<%s|%s>" % (rest(x, False, hold, moon),
                                    rest(x, True, hold, moon))))

    left = width - 32
    level = view("l", left - pct_w - 3, "%%%%Vl(%%(l)s,%%(x)d,4,%d,14,2)%%%%Vf(%s)\n"
                 "%%%%aR%%%%?bl<|%%%%bl%%%%%%%%>" % (pct_w, TITLE))
    logic = (battery + "%?St(battery percentage)<" + level
             + cases(left - pct_w - 3) + "|" + cases(left) + ">")
    return logic, "\n".join(views.values()) + "\n"


TIME = ("%?cf<%cH:%cM|%?cl<1|2|3|4|5|6|7|8|9|10|11|12>:%cM %cP>")
FONTS = """%Fl(2,14-GlossySlate-Bold11.fnt)
%Fl(3,16-GlossySlate-Bold13.fnt)
%Fl(5,16-GlossySlate-Bold12.fnt)
%Fl(7,16-GlossySlate-Regular13.fnt)
%Fl(9,20-GlossySlate-Bold17.fnt)
"""


# ---- the lists' skin -----------------------------------------------------
def sbs():
    title = "%al%?LK<" + TIME + "|%?if(%Li, =, 33)<iPod|%s%Lt>>"
    wide, wide_views = title_bar_views("w", 320, title)
    half, half_views = title_bar_views("h", PANE, title)
    name = "%%Vl(%s,165,%d,150,20,9)%%Vf(" + WHITE + ")\n%%s%%ac%s\n"
    value = "%%Vl(%s,165,%d,150,16,3)%%Vf(" + WHITE + ")\n%%s%%ac%s\n"
    artist = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>"
    album = "%?id<%id|%Sx(Unknown Album)>"
    return ("# " + NAME + """: the title bar, the lists' places and the pane beside them.
# After H0NG-MUSH1's GlossySlate 1.2, GPL v3 or later.
# Made by themes/tools/make_slate_theme.py; not edited here.
%wd
""" + FONTS + """%Fl(6,46-GlossySlate-Day46.fnt)
%Fl(8,113-GlossySlate-Tiles.fnt)
%X(Backdrop.bmp)
%XW(Wide Backdrop.bmp)
""" + "%?LW<%VI(wide)" + wide + "|%VI(half)" + half + ">\n"
            + """# the pane: of Settings' rows and their values a sign on a tile, the row's
# name over it and its value under it; the date; the version; of the main menu's
# rows a large symbol; or the song playing
%?LW<|%?Lk<%Vd(tile)%Vd(sign)%Vd(name)%Vd(value)|%Vd(calendar)%Vd(day)%Vd(name)%Vd(date)|%Vd(logo)%Vd(version)|%Vd(symbol)%Vd(name)%Vd(value)|%?C<%Vd(cover)|%Vd(nocover)>%Vd(song)>>
""" + "%%Vi(wide,0,%d,320,%d,1)%%Vf(%s)%%Vb(%s)\n" % (BAR, 240 - BAR, INK, GROUND)
            + "%%Vi(half,0,%d,%d,%d,1)%%Vf(%s)%%Vb(%s)\n" % (BAR, PANE, 240 - BAR, INK, GROUND)
            + STATUS_PICS + wide_views + half_views
            + "%xl(Tile,Tile.bmp,0,0)\n%Vl(tile,201,79,78,113,-)\n%xd(Tile)\n"
            + "%Vl(sign,201,79,78,113,8)%Vf(" + SIGN + ")%Vs(over)\n%al%Lg\n"
            + name % ("name", 17, "%Ln") + value % ("value", 202, "%Lv")
            + "%xl(Calendar,Calendar.bmp,0,0)\n%Vl(calendar,182,68,116,108,-)\n%xd(Calendar)\n"
            + "%Vl(day,190,77,100,16,3)%Vf(" + WHITE + ")%Vs(over)\n%ac%Lg(1)\n"
            + "%Vl(day,190,107,100,46,6)%Vf(" + DAY + ")%Vs(over)\n%ac%Lg\n"
            + name % ("date", 207, "%?cc<%ce %cb %cY|>")
            + "%xl(Logo,Logo.bmp,0,0)\n%Vl(logo,196,51,88,88,-)\n%xd(Logo)\n"
            + name % ("version", 151, "RockWheel") + value % ("version", 173, "%Lv")
            + "%xl(Symbol,Symbols.bmp,0,0,12)\n%Vl(symbol,196,75,88,88,-)\n%xd(Symbol,%Ly)\n"
            + """# the cover turned, its reflection under it
%Cl(1,3,100,100,c,c)
%Cr(39,154)
%Vl(cover,189,33,102,142,-)
%Cd
%xl(NoCover,No Cover Small.bmp,1,0)
%Vl(nocover,189,33,102,142,-)
%xd(NoCover)
""" + "%Vl(song,168,185,144,16,3)%Vf(" + WHITE + ")\n%s%ac%?it<%it|%fn>\n"
            + "%Vl(song,168,203,144,14,2)%Vf(" + PALE + ")\n"
            + "%t(5)%s%ac" + artist + ";%t(5)%s%ac" + album + "\n"
            + """# About's logo, which the firmware draws on its cards (apps/gui/about_screen.c)
%xl(aboutlogo,About Logo.bmp,0,0)
""")


# ---- Now Playing ---------------------------------------------------------
def details():
    """The song's lines beside the cover, by what it is and the settings: the
    codec and the rate on their pills with Format (now playing format), the
    small stars with Rating, under them where both are shown"""
    title = "%s%?it<%it|%fn>%iE"
    artist = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Artist)>>"
    author = "%?ia<%ia|%?iA<%iA|%Sx(Unknown Author)>>"
    album = "%?id<%id|%Sx(Unknown Album)>"

    def line(label, y, h, font, colour, text, x=144, w=164):
        return "%%Vl(%s,%d,%d,%d,%d,%d)%%Vf(%s)\n%s\n" % (label, x, y, w, h, font,
                                                         colour, text)

    def column(label, speed, second, third):
        return (line(label, 36, 14, 2, QUIET, "%al%pp %Sx(of) %pe%ar" + speed)
                + line(label, 56, 20, 9, INK, title)
                + line(label, 79, 16, 3, ARTIST, "%s" + second)
                + line(label, 98, 16, 7, QUIET, "%s" + third))

    def small(label, y):
        row = lambda n: "|".join("%%xd(%s%s)" % (n, c) for c in "abcdefghijk")
        return "%%Vl(%s,143,%d,149,13,-)\n%%?Sr<%%?rr<%s>|%%?rr<%s>>\n" % (
            label, y, row("q"), row("R"))

    return (column("song", "%?kp<%kp|>", artist, album)
            + column("show", "%?ks<%ks|>", album, "%kd")
            + line("show", 120, 14, 2, PILL, "%kl")
            + column("book", "%?ks<%ks|>", author, "%?kc<%kc|%id>")
            + "%xl(PillC,Pill Codec.bmp,0,0)\n%xl(PillR,Pill Rate.bmp,48,0)\n"
            + "%Vl(pills,144,120,104,14,-)\n%xd(PillC)%xd(PillR)\n"
            + line("pilltext", 120, 14, 2, PILL, "%Vs(over)%ac%fc", 144, 44)
            + line("pilltext", 120, 14, 2, PILL, "%Vs(over)%ac%fk kHz", 192, 56)
            + "%xl(R,Ratings.bmp,0,0,11)\n%xl(q,Ratings RTL.bmp,83,0,11)\n"
            + small("stars", 121) + small("starslow", 141))


def view_of_classic(first, last):
    """lines of Classic's Now Playing, from the first with one text to the
    last before another"""
    text = open(CLASSIC + ".wps").read()
    a = text.index(first)
    return text[a:text.index(last, a)] if last else text[a:]


def wps():
    title = ("%al%?LK<" + TIME + "|%?if(%mw, =, 4)<%s%?it<%it|%fn>"
             "|%s%Sx(Now Playing)>>")
    logic, bar_views = title_bar_views("w", 320, title)
    marks = "%?St(now playing format)<%Vd(pills)%Vd(pilltext)|>"
    rating = "%?St(now playing rating)<%?St(now playing format)<%Vd(starslow)|%Vd(stars)>|>"
    info = ("%?C<%Vd(cover)|%Vd(nocover)>%?kk<%Vd(song)" + marks + rating
            + "|%Vd(show)|%Vd(book)" + marks + ">")
    bar_ = "%Vd(pb)%Vd(times)%?kn<%Vd(chapter)|%Vd(modes)>"
    views = ("%?mw<" + info + "%?mv(2.0)<%Vd(volume)|" + bar_ + ">"
             + "|" + info + "%Vd(scrub)%Vd(times)%?kk<%Vd(modes)|%Vd(hints)|%Vd(hints)>"
             + "|" + info + bar_
             + "|%Vd(lyricspage)%Vd(lyrics)"
             + "|" + info + "%Vd(rating)"
             + "|" + info + "%Vd(speed)>\n")
    lyrics = view_of_classic("# lyrics view:", "# the speed view,")
    lyrics = (lyrics.replace("%Vb(FFFFFF)", "%Vb(" + GROUND + ")")
              .replace("%Vl(idleclock,0,53,320,71,8)%Vf(000000)",
                       "%Vl(idleclock,0,53,320,71,8)%Vf(" + ("FFFFFF" if DARK else "000000") + ")")
              .replace("%Vf(000000)", "%Vf(" + INK + ")")
              .replace(",18,7)", ",18,9)"))
    lyrics = ("# the lyrics' page, plain, without Now Playing's shades\n"
              "%%Vl(lyricspage,0,%d,320,%d,-)\n%%dr(0,0,320,%d,%s)\n"
              % (BAR, 240 - BAR, 240 - BAR, GROUND)) + lyrics
    lyrics = lyrics.replace("%Vl(lyricsbar,312,25,7,215,-)\n",
                            "%Vl(lyricsbar,312,25,7,215,-)\n%dr(0,0,7,215," + GROUND + ")\n")
    rate = view_of_classic("%xl(T,Stars.bmp", "# lyrics view:")
    rate = rate.replace("%xA(T)\n", "").replace("%xA(t)\n", "")
    return ("# " + NAME + """: Now Playing.
# After H0NG-MUSH1's GlossySlate 1.2, GPL v3 or later.
# Made by themes/tools/make_slate_theme.py; not edited here.
%wd
%X(Now Playing.bmp)
""" + FONTS + """%Fl(8,71-Nimbus-Clock.fnt)
# the views, cycled with the centre button:
# normal | scrubber | album art | lyrics | rating | speed; no album art here
""" + views + logic + "\n" + STATUS_PICS + bar_views
            + """# the cover turned, 13 px under the title bar, its reflection to the bar
%Cl(1,4,116,116,c,c)
%Cr(41,87)
%Vl(cover,13,35,118,161,-)
%Cd
%xl(NoCover,No Cover.bmp,1,0)
%Vl(nocover,13,35,118,161,-)
%xd(NoCover)
""" + details()
            + "# never shown, it only gives %fB the font of the bitrate\n%Vl(bitrate,0,0,1,1,2)\n"
            + """# the bar and its times, the modes in the middle between them
%xl(track,Bar Track.bmp,0,0)
%xl(cap,Bar Cap.bmp,0,0)
%Vl(pb,14,200,292,10,-)
%pb(0,0,292,10,Bar Fill.bmp,backdrop,track)
""" + "%Vl(times,14,214,100,16,5)%Vf(" + ARTIST + ")\n%al%pc\n"
            + "%Vl(times,206,214,100,16,5)%Vf(" + ARTIST + ")\n%ar−%pr\n"
            + """%xl(Shuf,Shuffle.bmp,0,0,2)
%xl(Rep,Repeat.bmp,22,0,5)
%Vl(modes,142,217,36,10,-)
%?ps<%xd(Shuf,1)|%xd(Shuf,2)>%xd(Rep,%mm)
# the chapter of a file that has them, in the modes' place
""" + "%Vl(chapter,92,215,136,14,2)%Vf(" + QUIET + ")\n"
            + "%t(16)%ac%?kk<%kn%?kc< · %kc|>|%kn%?kc< · %kc|>|%kn %Sx(of) %kt>;"
            "%t(8)%s%ac%?kk<%kn%?kc< · %kc|>|%kn%?kc< · %kc|>|%kn %Sx(of) %kt>\n"
            + """# the scrubber: a knob on the bar, which the wheel moves
%xl(K,Scrub Knob.bmp,0,0)
%xl(strack,Scrub Track.bmp,0,0)
%Vl(scrub,6,197,308,16,-)
%pb(8,0,292,16,Scrub Fill.bmp,backdrop,strack,slider,K,slidercentre)
%xl(Z,Scrub Hints.bmp,0,0,2)
%Vl(hints,124,216,26,13,-)
%xd(Za)
%Vl(hints,170,216,26,13,-)
%xd(Zb)
# the volume in the bar's place while it changes; at a limit under the most a
# lock in the right speaker's
%xl(vtrack,Volume Track.bmp,0,0)
%xl(VLow,Volume Low.bmp,0,0)
%xl(V,Volume High.bmp,0,0)
%xl(lk,Volume Lock.bmp,0,0)
%Vl(volume,14,198,12,12,-)
%xd(VLow)
%Vl(volume,290,197,21,21,-)
%nL(V,lk)
%Vl(volume,34,200,252,10,-)
%pv(0,0,252,10,Volume Fill.bmp,backdrop,vtrack)
""" + "%Vl(volume,34,214,252,16,5)%Vf(" + ARTIST + ")\n%ac%?nv<%pv dB>\n"
            + "# rating: the wheel sets the stars in the bar's place\n" + rate + lyrics
            + """# Pitch, or a podcast's or a book's speed, as the volume
%xl(slower,Pitch Slower.bmp,0,0)
%xl(faster,Pitch Faster.bmp,0,0)
%xl(normal,Pitch Normal.bmp,0,11)
%Vl(speed,34,200,252,16,-)
%kb(0,0,252,10,Volume Fill.bmp,backdrop,vtrack,mark,normal)
%Vl(speed,12,199,17,12,-)
%xd(slower)
%Vl(speed,291,197,19,16,-)
%xd(faster)
""" + "%Vl(speed,34,217,252,16,5)%Vf(" + ARTIST + ")\n%ac%kv\n")


def fms():
    """Classic's, in GlossySlate's fonts; its pictures copied too"""
    text = open(CLASSIC + ".fms").read()
    for name in re.findall(r"[\w ]+\.bmp", text):
        path = os.path.join(CLASSIC, name.strip())
        out = os.path.join(PICS, name.strip())
        if os.path.exists(path) and not os.path.exists(out):
            shutil.copyfile(path, out)
    return (text.replace("make_classic7g_theme.py", "make_slate_theme.py")
            .replace("%Fl(2,17-Inter-Bold.fnt)", "%Fl(2,20-GlossySlate-Bold17.fnt)")
            .replace("%V(60,2,200,17,2)", "%V(60,1,200,20,2)")
            .replace("%Fl(3,14-Inter-Bold.fnt)", "%Fl(3,16-GlossySlate-Bold12.fnt)"))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    for look in LOOKS:
        choose(look, sys.argv[1])
        pictures()
        for kind, text in (("sbs", sbs()), ("wps", wps()), ("fms", fms())):
            name = "%s.%s" % (look, kind)
            open(os.path.join(OUT, name), "w").write(text)
            print(name, len(text), "bytes")
