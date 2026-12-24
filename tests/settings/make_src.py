#!/usr/bin/env python3
# The parts of apps/settings.c that save config.cfg and .resume.cfg, put them
# right and load them at boot, taken out of the tree as they are for
# tests/settings.
#
#   python3 -I tests/settings/make_src.py <out.c>

import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

def read(path):
    with open(os.path.join(ROOT, path)) as f:
        return f.read().split('\n')

def block(src, name):
    """the static function name, from its first line to the first line that
    closes it at its start"""
    head = re.compile(r'^static\b[^;]*\b%s\(' % name)
    starts = [i for i, l in enumerate(src) if head.match(l)]
    if len(starts) != 1:
        sys.exit(f'make_src.py: {len(starts)} definitions of {name}')
    i = starts[0]
    end = next(k for k in range(i, len(src)) if src[k] == '}')
    return f'#line {i + 1} "apps/settings.c"\n' + '\n'.join(src[i:end + 1]) + '\n'

def define(src, name):
    found = [l for l in src if l.startswith(f'#define {name} ')]
    if len(found) != 1:
        sys.exit(f'make_src.py: {len(found)} #define {name}')
    return found[0] + '\n'

settings = read('apps/settings.c')
parts = ['/* taken out of apps/settings.c by tests/settings/make_src.py */\n']
for name in ('CONFIGFILE_NEW', 'RESUMEFILE_NEW'):
    parts.append(define(settings, name))
parts.append('static bool config_unread;\n')
for name in ('settings_file_whole', 'settings_file_recover',
             'settings_load_file', 'settings_save_file'):
    parts.append(block(settings, name))
with open(sys.argv[1], 'w') as f:
    f.write('\n'.join(parts))
