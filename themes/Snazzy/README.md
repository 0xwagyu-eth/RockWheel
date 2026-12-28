# SNAZZY

SNAZZY 3.03 by Phil Graves (https://themes.rockbox.org/index.php?themeid=3627),
a Rockbox theme in two colours, changed for RockWheel. In its author's words it
is based on SPAZZ by Chuck Lardo and its spinoff SNAZZ/SNAZZ2 by Jihoon Kim,
with some elements and code altered from adwaitapod by even Dook.

`original/` has its skins, pictures, icons, text fonts and .cfg as they were
released.
`.rockbox/` is what is installed, written by `themes/tools/make_snazzy_theme.py`:
don't edit it by hand. The pictures and icons are the original's, unchanged.
What was changed:

- **Colours**: the skins name their two colours, so that Settings > Appearance >
  Theme > Colour can change them: Graphite, Pink, Green, Blue, Orange or Purple.
  The first four's dark ones are those of SNAZZY's screenshots, green's and
  blue's ink a little brighter to read.
- **Light and dark**: `SNAZZY` and `SNAZZY-Dark`, by Settings > Appearance >
  Dark Theme.
- **Now Playing**: the cover is shown, at the lock screen's size, with the
  artist, title and album beside it and the level meter smaller under them.
  RockWheel's views, which the centre button goes through:
  seeking, the large cover, the lyrics, the rating and the speed or pitch were
  added on SNAZZY's lines. Its lock screen is as it was.
- **The fonts**: Greek, Cyrillic and Vietnamese, which Kode Mono lacks, were
  added from JetBrains Mono (`themes/tools/make_snazzy_fonts.sh`).
- **Languages**: "Main Menu" is in the menus' language, and in Hebrew and Arabic
  the titles and signs stay at their places.
- **RockWheel's own screens**, as the Control Center or the equalizer, have the
  whole width under the title, without the bottom row.
- **The radio**: a screen was added, as SNAZZY has none.
- The date on the lock screen had a comment's `#` missing.

The lists, the messages, the USB screen and the Control Center are drawn by
RockWheel in SNAZZY's colours and fonts (`apps/gui/ui_theme.c`), so SNAZZY's own
quick screen and USB screen may not be seen.

Licence: Creative Commons Attribution-ShareAlike 4.0
(https://creativecommons.org/licenses/by-sa/4.0/), as the original, for all in
this folder: not the other themes' 3.0 or GPL. The fonts are Kode Mono, SIL Open
Font License 1.1 (`themes/fonts/.rockbox/fonts/Kode-Mono-OFL.txt`), with letters of
JetBrains Mono, under the same (`JetBrains-Mono-OFL.txt` beside it).
