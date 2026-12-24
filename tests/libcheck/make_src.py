#!/usr/bin/env python3
# The library check's fingerprint, taken out of apps/tagcache.c as it is, for
# tests/libcheck: its walks, its identity, its doubts, its save and the skip.
#
#   python3 -I tests/libcheck/make_src.py <apps/tagcache.c> <out.c>

import re, sys

with open(sys.argv[1]) as f:
    src = f.read().split('\n')

def block(head, required=True):
    """from the one line head to the first line that closes it at its start"""
    starts = [i for i, l in enumerate(src) if l == head]
    if len(starts) != 1:
        if not required and not starts:
            return ''
        sys.exit(f'make_src.py: {len(starts)} lines "{head}"')
    i = starts[0]
    end = next(k for k in range(i, len(src)) if src[k] in ('}', '};'))
    return '\n'.join(src[i:end + 1]) + '\n'

def line(pattern, count=1):
    found = [l for l in src if re.match(pattern, l)]
    if len(found) < count:
        sys.exit(f'make_src.py: {len(found)} lines "{pattern}"')
    return '\n'.join(found) + '\n'

parts = [f'/* taken out of {sys.argv[1]} by tests/libcheck/make_src.py */\n',
         line(r'#define TAGCACHE_(FILE_\w+|STATEFILE) '),
         line(r'#define (WALK_DEPTH_MAX|MAX_STATIC_ROOTS|ORDER_NAMES_ONLY) ', 3),
         line(r'#define FP_\w+ ', 4),
         line(r'enum \{ FP_OUTSIDE, ')]
for head in ('struct tagcache_header {', 'struct master_header {',
             'static bool ipod_control_private(const char *path)',
             'static bool windows_bin(const char *path)',
             'static bool rockbox_dir(const char *path)',
             'static bool finder_dir(const char *path)',
             'static bool scan_enters(const char *path, bool outside)',
             'static bool outside_image(const char *path)',
             'static bool scan_walks_folder_of(const char *path)',
             'struct fp_record'):
    parts.append(block(head))
parts.append('static struct master_header current_tcmh;\n')
parts.append(line(r'static .*\bfp_(saved|pending)\w*;', 5))
for head, required in (
        ('static bool scan_folders_set(void)', True),
        ('struct fp_sum', True), ('struct fp_info', True),
        ('static void fp_sum_init(struct fp_sum *s)', True),
        ('static void fp_add(struct fp_sum *s, const void *data, size_t len)', True),
        ('static void fp_add_u32(struct fp_sum *s, uint32_t v)', True),
        ('static void fp_add_name(struct fp_sum *s, const char *name)', True),
        ('static void fp_audio(struct fp_sum *s, const char *path, uint32_t size)', False),
        ('static bool fp_entry(struct fp_sum *s, int mode, int depth, const char *path,', True),
        ('static bool fp_walk_dir(struct fp_sum *s, int mode, char *path, size_t len,', True),
        ('static bool fp_walk(struct fp_sum *s, int mode, const char *top)', True),
        ('static bool fp_files(struct fp_sum *outside, struct fp_sum *finder)', True),
        ('static bool fp_identity(struct fp_sum *s, uint64_t *core)', True),
        ('static bool fp_walks_folders(void)', True),
        ('static const char *fp_doubt(bool importing)', True),
        ('static unsigned long fp_us(void)', True),
        ('static long fp_ms_since(unsigned long start)', True),
        ('static const char *fp_files_take(struct fp_record *now, bool importing)', True),
        ('static bool fp_files_now(const char *what, struct fp_record *now)', True),
        ('static int fp_outside_songs(void)', True),
        ('static bool fp_check_skip(void)', True),
        ('static uint32_t fp_crc(const struct fp_record *r)', True),
        ('static void fp_load(void)', True),
        ('static void fp_check_end(const char *incomplete)', True)):
    parts.append(block(head, required))
with open(sys.argv[2], 'w') as f:
    f.write('\n'.join(parts))
