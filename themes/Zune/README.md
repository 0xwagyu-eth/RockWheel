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
