# Glossy Slate

H0NG-MUSH1's [GlossySlate](https://github.com/H0NG-MUSH1/GlossySlate) 1.2 in
RockWheel: glossy blue selection bars, a silver or slate title bar, and beside
the menus a blue pane that shows the row chosen. GlossySlate is a Rockbox of its
own, whose skins use tags RockWheel doesn't have, so its skins can't be copied
here; the look is made again from its pictures, fonts, colours and places. For
the 320x240 screen (iPod Video and classic).

- **Main menu**: the pane has a large symbol for the row, with the albums
  counted under Music's, or on Now Playing the turned cover over its reflection.
- **Settings**: beside the lists the row's sign on a black glass tile, its name
  over it and its value under it; the date on a calendar for Date & Time
  (`UI_METRIC_SETTINGS_PANE`, `apps/menu.c`; which row has which sign is in
  `apps/gui/setting_tiles.c`). A value that is too wide for the list shows in
  the pane alone. The hints other themes have under these lists don't show.
- **Albums**: rows of 52 px with their covers. The covers are the lists' stored
  ones of 36 px made larger.
- **Now Playing**: the turned cover with rounded corners, and the format and the
  sample rate on pills. They are Now Playing's Format setting, and the level in dB
  under the volume's bar its Volume Number: choosing the theme turns both on.
- **USB**: GlossySlate's screen (`apps/gui/slate_usb.c`).
- **Light and dark**: `GlossySlate` and `GlossySlate-Dark`, by Settings >
  Appearance > Dark Theme.

What GlossySlate has no view of, or RockWheel draws itself, is Classic's: Cover
Flow, the radio, About, Control Center, the charging screen, lyrics, ratings.
GlossySlate's quick menu, lock screen, radio stations and recording screen are
features of its firmware and aren't here.

`.rockbox/wps/` is written by `themes/tools/make_slate_theme.py`, the fonts by
`make_slate_fonts.py` and the USB screen's pictures by `make_slate_usb.py`, each
from a copy of GlossySlate's folder: don't edit them by hand.

Licence: GlossySlate's theme is by H0NG-MUSH1, under the GNU General Public
License, version 3 or later; its skin technique builds on
[adwaitapod](https://github.com/D0-0K/adwaitapod) by D0-0K. The skins and
pictures here and `apps/gui/slate_usb_art.h` are made from it and are under the
same licence, so a RockWheel built with them is distributed under version 3.
Classic's few pictures among them are under `themes/README.md`'s. The fonts:
SIL Open Font License 1.1, from Liberation Sans 2
(`GlossySlate-OFL.txt`), with letters it lacks from Inter. Version 3's text is
installed as `.rockbox/docs/GlossySlate-GPL-3.txt`.
