#!/bin/sh
# compare_template.py: a description that is the template filled in with
# made-up values is "same"; one byte changed, it differs
set -e
header="$1"
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
python3 - "$header" "$dir/dump.xml" <<'PY'
import ast, re, sys
h = open(sys.argv[1], encoding='utf-8').read()
body = h[h.index('ipod_xml_template[] =') + len('ipod_xml_template[] ='):]
t = ''.join(ast.literal_eval('"%s"' % p) for p in re.findall(r'^"(.*)"', body, re.M))
t = t.replace('@SERIAL@', 'XX000TEST00').replace('@GUID@', '000A27001234ABCD').replace('@RAM@', '32')
open(sys.argv[2], 'w', encoding='utf-8').write(t)
PY
python3 "$(dirname "$0")/compare_template.py" "$dir/dump.xml" "$header"
sed 's/<integer>48000</<integer>44100</' "$dir/dump.xml" > "$dir/other.xml"
if python3 "$(dirname "$0")/compare_template.py" "$dir/other.xml" "$header"; then
    echo "FAIL: a changed description compared the same"
    exit 1
fi
echo "ok: compare_template.py"
