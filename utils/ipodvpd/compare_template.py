#!/usr/bin/env python3
"""Whether a description read with ipodvpd is a RockWheel template's, as
usb_storage.c fills it in: the template from the header, with the dump's own
SerialNumber, FireWireGUID and RAM, compared byte for byte.

    compare_template.py dump.xml firmware/usbstack/ipod_sysinfo_5g.h

Exit 0 and "same" if it is; else 1 and where they part. For an iPod Video
under RockWheel with no iPod_Control/Device/SysInfoExtended on its disk;
with that file, RockWheel gives the file, to compare with cmp instead."""
import ast
import re
import sys

dump = open(sys.argv[1], encoding='utf-8').read()
header = open(sys.argv[2], encoding='utf-8').read()
body = header[header.index('ipod_xml_template[] =') + len('ipod_xml_template[] ='):]
template = ''.join(ast.literal_eval('"%s"' % p)
                   for p in re.findall(r'^"(.*)"', body, re.M))


def value(key, kind):
    m = re.search(r'<key>%s</key>\s*<%s>([^<]*)</%s>' % (key, kind, kind), dump)
    return m.group(1) if m else ''


want = (template.replace('@SERIAL@', value('SerialNumber', 'string'))
        .replace('@GUID@', value('FireWireGUID', 'string'))
        .replace('@RAM@', value('RAM', 'integer')))
if want == dump:
    print('same: the template with this iPod\'s serial number, GUID and RAM')
    sys.exit(0)
at = next((i for i, (a, b) in enumerate(zip(want, dump)) if a != b),
          min(len(want), len(dump)))
line = want.count('\n', 0, at) + 1
print('differs at byte %d, line %d of %d and %d bytes' % (at, line, len(want),
                                                          len(dump)))
print('template: %r' % want[max(0, at - 40):at + 40])
print('dump:     %r' % dump[max(0, at - 40):at + 40])
sys.exit(1)
