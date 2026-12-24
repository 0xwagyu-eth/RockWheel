#!/usr/bin/env python3
# The walk of the library check's fingerprint, taken out of apps/tagcache.c as
# it is, for tests/diskuse: which files it meets, and the songs' bytes it
# gives About's count.
#
#   python3 -I tests/diskuse/make_src.py <apps/tagcache.c> <out.c>

import re, sys

with open(sys.argv[1]) as f:
    src = f.read().split('\n')

def block(head):
    """from the one line head to the first line that closes it at its start"""
    starts = [i for i, l in enumerate(src) if l == head]
    if len(starts) != 1:
        sys.exit(f'make_src.py: {len(starts)} lines "{head}"')
    i = starts[0]
    end = next(k for k in range(i, len(src)) if src[k] in ('}', '};'))
    return '\n'.join(src[i:end + 1]) + '\n'

def line(start):
    found = [l for l in src if l.startswith(start)]
    if len(found) != 1:
        sys.exit(f'make_src.py: {len(found)} lines beginning "{start}"')
    return found[0] + '\n'

parts = [f'/* taken out of {sys.argv[1]} by tests/diskuse/make_src.py */\n',
         line('#define WALK_DEPTH_MAX '), line('enum { FP_OUTSIDE, ')]
for head in ('static bool ipod_control_private(const char *path)',
             'static bool windows_bin(const char *path)',
             'static bool rockbox_dir(const char *path)',
             'static bool finder_dir(const char *path)',
             'static bool scan_enters(const char *path, bool outside)',
             'static bool outside_image(const char *path)',
             'struct fp_record', 'struct fp_sum', 'struct fp_info',
             'static void fp_sum_init(struct fp_sum *s)',
             'static void fp_add(struct fp_sum *s, const void *data, size_t len)',
             'static void fp_add_u32(struct fp_sum *s, uint32_t v)',
             'static void fp_add_name(struct fp_sum *s, const char *name)',
             'static void fp_audio(struct fp_sum *s, const char *path, uint32_t size)',
             'static bool fp_entry(struct fp_sum *s, int mode, int depth, const char *path,',
             'static bool fp_walk_dir(struct fp_sum *s, int mode, char *path, size_t len,',
             'static bool fp_walk(struct fp_sum *s, int mode, const char *top)',
             'static bool fp_files(struct fp_sum *outside, struct fp_sum *finder)'):
    parts.append(block(head))
parts.append('\n'.join(l for l in src if re.match(r'static .*\bfp_pending\w*;', l)) + '\n')
# with the test's own cut folders in what the walk found
parts.append('''static bool fp_files_cut(struct fp_sum *outside, struct fp_sum *finder)
{
    const bool walked = fp_files(outside, finder);
    outside->cut += cut_folders;
    return walked;
}
#define fp_files fp_files_cut
''')
parts.append(block('static const char *fp_files_take(struct fp_record *now, bool importing)'))
with open(sys.argv[2], 'w') as f:
    f.write('\n'.join(parts))
