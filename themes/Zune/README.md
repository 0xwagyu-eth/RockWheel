# Zune

Large light lower-case words, one bright colour and as little else as there can
be, on white or, with Dark Theme, on black as the player was: a look after the
menus of Microsoft's Zune. It has none of its pictures, fonts or marks.

- **Main menu**: words in 40 px, the one chosen in full ink with a line under it
  that says what is in it, the cover of the song playing faded on the right
  (`apps/gui/zune_home.c`).
- **Lists**: a 40 px heading in lower case, rows in 23 px, a bar in the accent
  at the screen's left edge on the row chosen. Names of songs, albums and
  artists keep their capitals.
- **Now Playing**: the artist large and faint behind, the cover, and a thin bar.
- **Motion**: between menus each row slides on its own, a moment after the one
  above it, and the heading trails behind them (`zune_run()` in
  `apps/gui/transition.c`). A button ends it at once.
- **Quickplay**: a word of the main menu, there in Zune alone. Its page has the
  covers of what is pinned, the albums played last and those added last. The
  wheel goes along them and Select plays one. Hold Select on a cover to pin or
  unpin it, or on an album or a playlist in Music for Pin to Quickplay. It
  holds twelve pins, in `/.rockbox/quickplay.txt` (`apps/zune_quickplay.c`).
- **Idle screen**: after a minute without a button while music plays, Now
  Playing's cover fills the screen, darkened, and the artist and the song drift
  over it in huge words. It doesn't keep the light on, and the words stand
  still while it is off: the first button then lights it, and the next has Now
  Playing back. With the light on, any button does. A Backlight longer than a
  minute shows it come in (`apps/gui/zune_idle.c`).
- **Colour** (Settings > Appearance > Theme): Magenta, Orange, Blue, Lime,
  Purple or Red. The skins and pictures are written in magenta alone, `E7008C`,
  which the firmware turns to the colour chosen (`apps/gui/ui_theme.c`). Orange,
  Blue and Lime are a tone deeper on white, where the bright ones don't read.
- **Light and dark**: `Zune` and `Zune-Dark`, by Settings > Appearance > Dark
  Theme, also while music plays.

`.rockbox/wps/` is written by `themes/tools/make_zune_theme.py`: don't edit it by
hand. The pictures are Modern's (`themes/Modern`), recoloured, but for the bars
and the knob, which the script draws.

Licence: Creative Commons Attribution-ShareAlike 3.0 or, at your choice, the GNU
General Public License, version 2 or later, as Modern, by Sergei Sarkisian. The
fonts: SIL Open Font License 1.1, from Inter (`themes/fonts/OFL.txt`).
