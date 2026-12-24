#!/usr/bin/env python3
"""Copies the functions of apps/settings.c that save config.cfg and
.resume.cfg, put them right and load them at boot into a file fstest.c
includes, so the crash test runs them as they are, and defines HAVE_<name> for
each one found; before them, what they use of the file's names and state, the
options of a save out of the apps/settings.h beside it, and the prototype of
settings_write_config(), which fstest.c stands in for after them. With a third
argument, apps/file_write.c too, whole but for its #include "..." lines
(fstest.c has the headers), after apps/file_write.h, and HAVE_FILE_WRITE:

    python3 -I extract.py ../../apps/settings.c settings_fns.c [file_write.c]
"""
import os
import re
import sys

NAMES = ("rename_temp_file", "settings_file_whole", "settings_file_replace",
         "settings_file_recover", "settings_save_new", "settings_save_file")
# in a tree with settings_load_file(): settings_load() with it, and the lines
# they use. fstest.c hasn't what an older settings_load() calls
LOAD = ("settings_load_file", "settings_load")
LINES = re.compile(r"#define (CONFIGFILE|RESUMEFILE)_NEW\b"
                   r"|static bool (config_unread|first_start)\b.*;"
                   r"|static int status_volume;")


def extract(lines, name):
    start = re.compile(r"^(?:static|void)\b[^;]*\b%s\(" % name)
    for i, line in enumerate(lines):
        if start.match(line):
            for j in range(i, len(lines)):
                if lines[j].rstrip("\n") == "}":
                    return i, lines[i:j + 1]
    return None, None


def save_options(path):
    """settings.h's enum of what a save writes"""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    m = re.search(r"^enum \{[^}]*\bSETTINGS_SAVE_[^}]*\};\n", text, re.M)
    if not m:
        return []
    return ['#line %d "%s"\n' % (text.count("\n", 0, m.start()) + 1, path),
            m.group()]


def without_includes(path):
    with open(path, encoding="utf-8") as f:
        lines = f.readlines()
    out = ['#line 1 "%s"\n' % path]
    for line in lines:
        out.append("\n" if line.startswith('#include "') else line)
    return out


def main():
    src, out = sys.argv[1], sys.argv[2]
    with open(src, encoding="utf-8") as f:
        lines = f.readlines()
    parts = []
    if len(sys.argv) > 3 and sys.argv[3]:
        fw = sys.argv[3]
        parts.append("#define HAVE_FILE_WRITE\n")
        parts.extend(without_includes(os.path.splitext(fw)[0] + ".h"))
        parts.extend(without_includes(fw))
    parts.extend(save_options(os.path.splitext(src)[0] + ".h"))
    names = NAMES
    if extract(lines, LOAD[0])[1]:
        names += LOAD
        for i, line in enumerate(lines):
            if LINES.match(line):
                parts.append('#line %d "%s"\n' % (i + 1, src))
                parts.append(line)
    at, body = extract(lines, "settings_write_config")
    if body:
        head = "".join(body).split("{", 1)[0].rstrip()
        parts.append('#line %d "%s"\n' % (at + 1, src))
        parts.append(head + ";\n")
    for name in names:
        at, body = extract(lines, name)
        if body:
            parts.append("#define HAVE_%s\n" % name.upper())
            parts.append('#line %d "%s"\n' % (at + 1, src))
            parts.extend(body)
    with open(out, "w", encoding="utf-8") as f:
        f.writelines(parts)


main()
