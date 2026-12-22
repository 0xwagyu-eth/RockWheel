#!/usr/bin/env python3
# Zune's headings are lower case in every language with letter cases: a copy
# of a font whose capitals are drawn as their small letters, so that a title,
# an artist's name and the main menu's words need no text of their own.
#
#   themes/tools/lower_case.py Inter-Light.ttf Inter-Light-Lower.ttf
import sys
from fontTools.ttLib import TTFont

font = TTFont(sys.argv[1])
moved = 0
for table in font["cmap"].tables:
    if not table.isUnicode():
        continue
    cmap = table.cmap
    for code in list(cmap):
        low = chr(code).lower()
        # the capital I with a dot is an i and a combining dot: the i alone
        if len(low) > 1:
            low = low[0]
        if ord(low) != code and ord(low) in cmap:
            cmap[code] = cmap[ord(low)]
            moved += 1
font.save(sys.argv[2])
print("%d capitals drawn as small letters" % moved)
