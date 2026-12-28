#!/usr/bin/env python3
# Makes SNAZZY's skins for RockWheel from its author's, and its palette:
#
#   themes/tools/make_snazzy_theme.py
#
# themes/Snazzy/original has SNAZZY 3.03's files as Phil Graves released them
# (CC BY-SA 4.0, themes/Snazzy/README.md). Its pictures are used as they are:
# they are of one bit, so they are drawn in the text's colour. Its two skins
# are changed here, by the edits below and no others:
#   - each viewport names its colours, black on white, the default pair's, in
#     whose place the firmware puts the pair chosen (Settings > Appearance >
#     Theme > Colour; apps/gui/snazzy_palette.h, written here too). Dark Theme
#     has skins of its own, SNAZZY-Dark, alike but for those names;
#   - Now Playing has RockWheel's views, which the centre button goes through;
#   - RockWheel's own screens, as the Control Center, have the whole width.
# SNAZZY has no radio screen: fms() writes one on its lines, the places of what
# the firmware draws there Modern's (radio_layout.py).
import os
import re
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
THEME = os.path.join(HERE, "..", "Snazzy")
SOURCE = os.path.join(THEME, "original", "wps")
OUT = os.path.join(THEME, ".rockbox", "wps")

TONES = ("INK", "DIM", "FAINT", "GROUND")
# each pair light then dark, in the order of enum ui_snazzy_colour
# (ui_theme.h): the ink, the quiet text, troughs and tiles, the ground. The
# pairs of SNAZZY's own screenshots are Graphite's, and Pink's, Green's and
# Blue's dark ones, the last two's inks a little brighter to read. The first is
# the default, whose tones the skins have
PALETTE = [
    ("GRAPHITE", ("100010", "524952", "CECFD6", "F7F7FF"), ("FFFFFF", "ADAAAD", "393839", "000000")),
    ("PINK",     ("8C0031", "A53463", "F7C3D6", "FFF3F7"), ("FF286B", "E7497B", "4A0C31", "000021")),
    ("GREEN",    ("004500", "296529", "BDDFBD", "F7FFF7"), ("00BA00", "089E08", "004500", "002400")),
    ("BLUE",     ("181C8C", "42499C", "C6CBF7", "F7F7FF"), ("7B8AFF", "7B82DE", "391C4A", "210421")),
    ("ORANGE",   ("632C00", "8C4910", "F7D3AD", "FFF7EF"), ("FF9200", "CE7910", "4A2800", "180C00")),
    ("PURPLE",   ("421863", "6B418C", "DEC7EF", "FFF7FF"), ("C682FF", "A571D6", "391C52", "100018")),
]


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def screen(h):
    """a colour as the screen's 16 bits have it"""
    r, g, b = rgb(h)
    r, g, b = r >> 3, g >> 2, b >> 3
    return "%02X%02X%02X" % (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


PALETTE = [(n, *(tuple(screen(c) for c in look) for look in looks)) for n, *looks in PALETTE]


def contrast(a, b):
    def light(h):
        part = [c / 255 / 12.92 if c / 255 <= 0.04045 else ((c / 255 + 0.055) / 1.055) ** 2.4
                for c in rgb(h)]
        return 0.2126 * part[0] + 0.7152 * part[1] + 0.0722 * part[2]
    a, b = sorted((light(a), light(b)))
    return (b + 0.05) / (a + 0.05)


def palette():
    """apps/gui/snazzy_palette.h; every pair reads, or this stops"""
    rows = []
    for name, *looks in PALETTE:
        for tones in looks:
            ink, dim, _, ground = tones
            assert contrast(ink, ground) >= 5, (name, ink, contrast(ink, ground))
            assert contrast(dim, ground) >= 4.5, (name, dim, contrast(dim, ground))
            assert len(set(tones)) == 4, name
        rows.append("    [UI_SNAZZY_%s] = {\n%s    }," % (name, "".join(
            "        { %s },\n" % ", ".join("RGB(0x%s, 0x%s, 0x%s)" % (c[:2], c[2:4], c[4:])
                                             for c in look) for look in looks)))
    names = "".join("#define SNAZZY_%s_%s RGB(0x%s, 0x%s, 0x%s)\n" % (look, tone, c[:2], c[2:4], c[4:])
                    for look, tones in zip(("LIGHT", "DARK"), PALETTE[0][1:])
                    for tone, c in zip(TONES, tones))
    open(os.path.join(ROOT, "apps", "gui", "snazzy_palette.h"), "w").write(
        "/* SNAZZY's pairs of colours. Made by themes/tools/make_snazzy_theme.py:\n"
        "   don't edit it by hand. Each light then dark: the ink, the quiet text,\n"
        "   troughs and tiles, the ground. The skins and ui_themes[] have the default's */\n"
        + names + "\n#define SNAZZY_TONES %d\n" % len(TONES)
        + "static const unsigned snazzy_tones[UI_SNAZZY_COUNT][2][SNAZZY_TONES] = {\n"
        + "\n".join(rows) + "\n};\n")


def edit(text, *pairs):
    for a, b in pairs:
        assert text.count(a) == 1, (text.count(a), a)
        text = text.replace(a, b)
    return text


def coloured(text, look, ink, ground):
    """each viewport in the pair's names, and a line that says what this is"""
    colours = "%%Vf(%s)%%Vb(%s)" % (ink, ground)
    text = re.sub(r"^(%V[li]?\([^)\n]*\))", lambda m: m.group(1) + colours, text, flags=re.M)
    return ("# %s: SNAZZY 3.03 by Phil Graves, CC BY-SA 4.0, changed for RockWheel by\n"
            "# themes/tools/make_snazzy_theme.py from themes/Snazzy/original\n" % look) + text


# Now Playing between the progress bar and the foot: the cover, and beside it
# what stood across the screen, the meter small. %pm is as tall as its font,
# here 5's 32 rows, and ends at the cover's foot. FILE_INFO: the original's line
SONG = """#__Artist
%Vl(MainDisplay,146,71,154,32,4)
%al%s%?ia<%ia|NO TAG>

#__Title
%Vl(MainDisplay,146,100,154,17,3)
%al%s%?it<%it|%fn>

#__Album
%Vl(MainDisplay,146,118,154,17,3)
%al%s%?id<%id|>

#__Channels
%Vl(MainDisplay,146,137,73,17,3)
%al%?St(channels)<STEREO|MONO|CUSTOM|LEFT|RIGHT|KARAOKE>

#__File Info
%Vl(MainDisplay,227,137,73,17,3)
FILE_INFO

#__Peak Meter Bars
%Vl(MainDisplay,146,157,154,33,5)
%pm

"""

# Its cover, in the lock screen's size: a skin has two sizes at most, and the
# large view's is the other. So it stands after the lock screen's %Cl, whose
# picture it draws, and before the large one's.
SONG_ART = """
#__Now Playing's Album Art (not in the original)
%Vl(MainArt,20,76,114,114,-)
%dr(0,0,114,1)%dr(0,113,114,1)%dr(0,1,1,112)%dr(113,1,1,112)
%Cd
%Vl(MainNoArt,20,76,114,114,-)
%xd(AlbumArt)
"""

# RockWheel's other views, laid out on SNAZZY's lines. Under each its heading:
# the title, a line, the artist as in SNAZZY's lists
VIEWS = """
#------ RockWheel's views (not in the original) ------#

#__Heading of the lyrics' and the rating's
%Vl(ViewHead,20,8,235,17,3)
%al%s%?ia<%ia|NO TAG>
%Vl(ViewHead,20,25,280,30,5)
%al%s%?it<%it|%fn>
%Vl(ViewHead,20,57,280,1,-)
%dr(0,0,280,1)
%Vl(ViewHead,265,8,35,20,3)
%ar%bl%%

#__Seeking, in the volume's place
%Vl(PlaySeek,20,22,45,20,3)
%ac%Vs(invert)SEEK
%Vl(PlaySeek,70,19,100,31,4)
%al%pc

#__Album Art, large
%Vl(ViewCover,63,8,194,194,-)
%dr(0,0,194,1)%dr(0,193,194,1)%dr(0,1,1,192)%dr(193,1,1,192)
%Vl(ViewCover,64,9,192,192,-)
%Cl(0,0,192,192,c,c)
%Cd

#__Lyrics, which the firmware draws in the lists' font
%Vl(lyrics,20,66,280,138,1)

#__Rating: ten bars, two a star
%Vl(Rating,20,80,280,30,4)
%acRATING%Vs(invert)
%Vl(Rating,20,126,280,44,-)
%?rr<RATING_FRAMES|RATING_BARS>

#__Speed, or Pitch
%Vl(speed,20,80,280,30,4)
%?kk<%acPITCH%Vs(invert)|%acSPEED%Vs(invert)|%acSPEED%Vs(invert)>
%Vl(speed,20,120,280,32,5)
%ac%kv
%Vl(speed,110,160,100,18,-)
%kb(0,0,100,18,VB,backdrop,VBB)
"""


def rating(n):
    """n of the ten filled, the others a line at their foot"""
    return "".join("%%dr(%d,%d,24,%d)" % (28 * i + 2, 0 if i < n else 40, 44 if i < n else 4)
                   for i in range(10))


def song(text):
    """the original's lines from the artist to the meter, by SONG's"""
    start = text.index("#__Artist\n%Vl(MainDisplay,")
    end = text.index("#__Play/Pause Icons\n", start)
    info = re.search(r"#__File Info\n%Vl\([^\n]*\n([^\n]*)\n", text[start:end]).group(1)
    return text[:start] + SONG.replace("FILE_INFO", info) + text[end:]


def steady(text):
    """left and right as drawn in a right to left language too: its texts
    changed sides in places that didn't, the title over the time"""
    return text.replace("%al", "%aL").replace("%ar", "%aR")


def wps():
    text = open(os.path.join(SOURCE, "SNAZZY.wps"), encoding="utf-8").read()
    main = ("%?mh<%Vd(LockScreen)%?C<%Vd(LockScreenA)|%Vd(LockScreenB)>"
            "|%Vd(MainDisplay)%?bc<%Vd(batCharge)|%Vd(bat)>>")
    art = "%Vd(LockScreen)%?C<%Vd(LockScreenA)|%Vd(LockScreenB)>"
    play = "%Vd(MainDisplay)%?C<%Vd(MainArt)|%Vd(MainNoArt)>%?bc<%Vd(batCharge)|%Vd(bat)>"
    bars = "|".join(rating(n) for n in range(11))
    first, rest = bars.split("|", 1)
    return edit(song(text),
                # normal | scrubber | album art | lyrics | rating | speed
                (main, "%?mh<" + art + "|%?mw<" + play + "%Vd(PlayVolume)|" + play + "%Vd(PlaySeek)"
                 + "|%Vd(ViewCover)|%Vd(ViewHead)%Vd(lyrics)|%Vd(ViewHead)%Vd(Rating)|%Vd(ViewHead)%Vd(speed)>>"),
                # the volume, or the place in the song while the wheel moves it
                ("#__Volume Text\n%Vl(MainDisplay,", "#__Volume Text\n%Vl(PlayVolume,"),
                ("#__Volume Bar\n%Vl(MainDisplay,", "#__Volume Bar\n%Vl(PlayVolume,"),
                # the signs beside them are at the right (steady())
                ("\nSHF%?ps", "\n%alSHF%?ps"), ("\n%?mm<RPT", "\n%al%?mm<RPT"),
                # a comment's sign was missing: it showed under the time
                ("\n__Date\n", "\n#__Date\n"),
                ) + SONG_ART + VIEWS.replace("RATING_FRAMES", first).replace("RATING_BARS", rest)


def sbs():
    text = open(os.path.join(SOURCE, "SNAZZY.sbs"), encoding="utf-8").read()
    own = "%?LO<%VI(ownViewport)%Vd(MainDisplay)|"
    lists = "%VI(menuViewport)%Vd(MainDisplay)"
    playing = "%?pE(15)<%?mp<|%Vd(nextInfo)>|%Vd(curInfo)>"
    return edit(text,
                # in the menus' language, as the other titles; by its icon, as
                # Extras is the main menu's screen too
                ("%?cs<Main Menu|", "%?if(%Li, =, 33)<%Sx(Main Menu)|"),
                # RockWheel's own screens take the whole width, down to the foot
                (lists + playing + ">", own + lists + "%Vd(MainFoot)" + playing + ">>"),
                ("#__Bottom Line\n%Vl(MainDisplay,", "#__Bottom Line\n%Vl(MainFoot,"),
                ("#__Play/Pause Icons\n%Vl(MainDisplay,", "#__Play/Pause Icons\n%Vl(MainFoot,"),
                ("#__Bottom Line\n%Vl(MainFoot,", "#__RockWheel's own screens\n"
                 "%Vi(ownViewport,0,58,320,182,1)\n\n#__Bottom Line\n%Vl(MainFoot,"))


def fms(look, ink, dim, ground):
    modern = open(os.path.join(HERE, "..", "Modern", ".rockbox", "wps", "Modern.fms")).read()
    body = modern[modern.index("# the frequency, drawn by the firmware"):]
    body = body[:body.index("# the volume, in the strip")]
    body = re.sub(r"%Vl\((\w+),([^)]*)\)%Vf\(\w+\)(%Vb\(\w+\))?", lambda m: "%%Vl(%s,%s)%%Vf(%s)%s" % (
        m.group(1), m.group(2), dim if m.group(1) == "rdsdim" else ink,
        "%%Vb(%s)" % ground if m.group(3) else ""), body)
    # KodeMono's digits on the same baseline, and its lines, which are taller
    for a, b in (("(freq,11,72,298,93,6)", "(freq,11,87,298,77,6)"),
                 (",14,186,292,18,9)", ",14,180,292,24,9)"), (",14,206,292,14,10)", ",14,208,292,17,3)")):
        assert a in body, a
        body = body.replace(a, b)
    head = """# LOOK: the radio, for RockWheel, on SNAZZY's lines. Made by
# themes/tools/make_snazzy_theme.py
%wd
%Fl(3,15-KodeMono-SemiBold.fnt)
%Fl(5,29-KodeMono-SemiBold.fnt)
%Fl(6,72-KodeMono-Bold.fnt)
%Fl(7,29-KodeMono-SemiBold.fnt)
%Fl(8,12-KodeMono-SemiBold.fnt)
%Fl(9,22-KodeMono-SemiBold.fnt)
%xl(VBB,vb_back.bmp,0,0)
%xl(VB,vb.bmp,0,0)
%Vd(freq)
%?mv(2.0)<%Vd(volume)|%?tv<%Vd(dial)|%?if(%mp, =, 9)<%Vd(rdsdim)|%Vd(rds)>>>
%V(20,8,100,17,3)
%al%?cf<%cH:%cM|%cl:%cM%cP>
%V(265,8,35,20,3)
%ar%bl%%
%V(20,25,280,30,5)
%al%Sx(Radio)
%V(20,57,280,1,-)
%dr(0,0,280,1)
""".replace("LOOK", look)
    return (re.sub(r"^(%V\([^)\n]*\))", lambda m: m.group(1) + "%%Vf(%s)%%Vb(%s)" % (ink, ground),
                   head, flags=re.M) + body
            + "%%Vl(volume,14,182,292,47,-)%%Vf(%s)%%Vb(%s)\n" % (ink, ground)
            + "%pv(96,14,100,18,VB,backdrop,VBB)\n")


if __name__ == "__main__":
    palette()
    os.makedirs(OUT, exist_ok=True)
    for look, tones in zip(("SNAZZY", "SNAZZY-Dark"), PALETTE[0][1:]):
        shutil.copytree(os.path.join(SOURCE, "SNAZZY"), os.path.join(OUT, look), dirs_exist_ok=True)
        for kind, text in (("sbs", sbs()), ("wps", wps())):
            text = steady(coloured(text, look, tones[0], tones[3]))
            open(os.path.join(OUT, "%s.%s" % (look, kind)), "w", encoding="utf-8").write(text)
            print(look, kind, len(text), "bytes")
        open(os.path.join(OUT, look + ".fms"), "w", encoding="utf-8").write(
            steady(fms(look, tones[0], tones[1], tones[3])))
