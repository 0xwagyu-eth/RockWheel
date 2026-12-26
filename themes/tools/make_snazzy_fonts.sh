#!/bin/bash
# Gives SNAZZY's KodeMono fonts the letters they lack, Greek, Cyrillic and
# more of Latin (Vietnamese), from JetBrains Mono SemiBold (SIL OFL,
# themes/fonts/.rockbox/fonts/JetBrains-Mono-OFL.txt), in the sizes whose
# letters are as tall and wide as KodeMono's: a font's blank default showed in
# their place, a menu in Russian without any text.
#
#   themes/tools/make_snazzy_fonts.sh <JetBrainsMono[wght].ttf>
#
# From themes/Snazzy/original/fonts into themes/fonts. KodeMono's own glyphs
# stay as they are. Needs FreeType and python3 with fontTools ($PYTHON for
# another python3).
set -e
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
ttf=${1:?usage: $0 <JetBrainsMono[wght].ttf>}
in="$here/../Snazzy/original/fonts"
out="$here/../fonts/.rockbox/fonts"
python="${PYTHON:-python3}"
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
if pkg-config --exists freetype2 2>/dev/null; then
    ft=$(pkg-config --cflags --libs freetype2)
else
    prefix=$(brew --prefix freetype)
    ft="-I$prefix/include/freetype2 -L$prefix/lib -lfreetype"
fi
cc -std=c99 -O2 "$root/tools/convttf.c" $ft -lm -o "$build/convttf"
"$python" -m fontTools.varLib.instancer "$ttf" wght=600 -q -o "$build/SemiBold.ttf"
while read -r font size; do
    "$build/convttf" -s 32 -l 9839 -w -A -X 72 -p "$size" -o "$build/fill.fnt" "$build/SemiBold.ttf" > /dev/null
    cp "$in/$font-KodeMono-SemiBold.fnt" "$build/font.fnt"
    "$python" "$here/merge_glyphs.py" "$build/font.fnt" "$build/fill.fnt:missing"
    cp "$build/font.fnt" "$out/$font-KodeMono-SemiBold.fnt"
done <<END
12 11
15 13
22 18
29 23
END
