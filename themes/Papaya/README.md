# Papaya

Rounded cards in the colours of the album cover: the ground, the cards, the
selection and the text all take the hue of the last cover played, in the menus
and lists too. For the 320x240 screen alone, light or, with Dark Theme, dark.

Three styles, in Settings > Appearance > Theme:

- **Tiles**: a large rounded cover with the title and three round buttons
  beside it, the time in a thick bar. Covers in Cover Flow are tiles of three
  widths.
- **Poster**: the ground flooded with the cover's colour, the title in a heavy
  narrow face, a scalloped cover and a wavy progress line. Covers in Cover Flow
  spread and close up around the one chosen.
- **Dial**: a round cover in a ring that fills as the song plays. Covers in
  Cover Flow are circles on an arc.

What it draws itself:

- **Cover Flow** (`apps/plugins/pictureflow/papaya_flow.c`): Select glides the
  cover to its album's page, with the songs on cards beside it; a song chosen
  there glides it on to its place in Now Playing (`apps/gui/transition.c`).
- **Lyrics**: a card for each line, the one sung in the selection's colour
  (`apps/gui/lyrics.c`), with Large Lyrics on.
- **Equalizer**: a round bar for each band (`apps/eq_editor.c`). A band's own
  view has the curve, as in the other themes.
- Covers, bars and buttons on Now Playing: `apps/gui/papaya.c`; the shapes they
  and Cover Flow share: `apps/gui/papaya_shapes.h`; the colours:
  `ui_theme_papaya_colours()` in `apps/gui/ui_theme.c`.

Cover Flow uses functions of the firmware added with this theme: install both
together.

`.rockbox/wps/` is written by `themes/tools/make_papaya_theme.py`: don't edit it
by hand. Its places for the cover on Now Playing are also in
`papaya_np_cover()` in `apps/gui/papaya.c`, for the glide. The signs, stars and
battery are Neo's, recoloured. The fonts are made by
`themes/tools/make_papaya_fonts.py`.

Licence: Creative Commons Attribution-ShareAlike 3.0 or, at your choice, the GNU
General Public License, version 2 or later, as Neo, by Sergei Sarkisian. The
fonts: SIL Open Font License 1.1, from Google Sans Flex, with letters it lacks
from Inter (`themes/fonts/.rockbox/fonts/Papaya-OFL.txt`, `themes/fonts/OFL.txt`).
