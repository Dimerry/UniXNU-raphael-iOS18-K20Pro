#!/bin/sh
# Add SweetAdrenoUserClient to a stock iOS iconservicesagent's IOKit user-client allow-list and ad-hoc sign it.
#   patch-iconservicesagent.sh STOCK_ICONSERVICESAGENT OUT
# Install OUT with an atomic rename (mv), never by overwriting the running executable in place.
set -eu
[ $# -eq 2 ] || { echo "usage: $0 STOCK_ICONSERVICESAGENT OUT" >&2; exit 2; }
IN=$1 OUT=$2
[ -r "$IN" ] || { echo "$IN: not readable" >&2; exit 1; }
tmp=$(mktemp -t icents.XXXXXX)
trap 'rm -f "$tmp"' EXIT
codesign -d --entitlements :- "$IN" > "$tmp" 2>/dev/null
python3 - "$tmp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
needle = '<string>AGXSharedUserClient</string>'
if '<string>SweetAdrenoUserClient</string>' not in s:
    if needle not in s:
        raise SystemExit('unexpected iconservicesagent entitlements: no AGXSharedUserClient')
    s = s.replace(needle, needle + '<string>SweetAdrenoUserClient</string>', 1)
    open(p, 'w').write(s)
PY
cp "$IN" "$OUT"
chmod 755 "$OUT"
codesign -f -s - --entitlements "$tmp" "$OUT" >/dev/null 2>&1
echo "$OUT"
