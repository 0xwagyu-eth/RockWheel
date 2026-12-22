#!/bin/bash
# Makes Zune's two fonts from Inter Display Light (SIL OFL,
# themes/fonts/OFL.txt): the headings' and the main menu's, lower case only
# (lower_case.py), and the lists'.
#
#   themes/tools/make_zune_fonts.sh <folder with InterDisplay-Light.ttf>
#
# Needs FreeType and python3 with fontTools ($PYTHON for another python3).
set -e
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
ttf=${1:?usage: $0 <folder with InterDisplay-Light.ttf>}/InterDisplay-Light.ttf
out="$here/../fonts/.rockbox/fonts"
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
if pkg-config --exists freetype2 2>/dev/null; then
    ft=$(pkg-config --cflags --libs freetype2)
else
    prefix=$(brew --prefix freetype)
    ft="-I$prefix/include/freetype2 -L$prefix/lib -lfreetype"
fi
cc -std=c99 -O2 "$root/tools/convttf.c" $ft -lm -o "$build/convttf"
"${PYTHON:-python3}" "$here/lower_case.py" "$ttf" "$build/Lower.ttf"
# Latin, Greek, Cyrillic and the marks up to U+266F, as the other themes' fonts
"$build/convttf" -s 32 -l 9839 -w -A -p 40 -o "$out/Zune-Heading.fnt" "$build/Lower.ttf" > /dev/null
"$build/convttf" -s 32 -l 9839 -w -A -p 23 -o "$out/Zune-List.fnt" "$ttf" > /dev/null
ls -l "$out"/Zune-*.fnt
