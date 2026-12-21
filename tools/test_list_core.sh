#!/usr/bin/env bash
# Check that the on-device line parser (src/list_core.h) extracts the same
# domains as tools/build_blocklist.py. Args: list files (downloaded by you).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
cat > "$TMP/t.cpp" <<'CPP'
#include <cstdio>
#include "list_core.h"
int main() {
  char l[256];
  bool skip = false;  // like the device, ignore lines that do not fit
  while (fgets(l, sizeof l, stdin)) {
    bool whole = strchr(l, '\n') || feof(stdin);
    if (skip || !whole) { skip = !whole; continue; }
    const char* d = listLineDomain(l);
    if (d) puts(d);
  }
}
CPP
g++ -O2 -Wall -I"$ROOT/src" "$TMP/t.cpp" -o "$TMP/t"
cat "$@" | "$TMP/t" | LC_ALL=C sort -u > "$TMP/cpp"
python3 - "$ROOT" "$@" > "$TMP/py" <<'PY'
import sys
sys.path.insert(0, sys.argv[1] + '/tools')
from build_blocklist import norm, adblock_domain
out = set()
for f in sys.argv[2:]:
    for line in open(f, errors='ignore'):
        line = line.split('#', 1)[0].strip()
        if not line or line[0] in '!/':
            continue
        p = line.split()
        d = adblock_domain(line) if line[0] in '|@[' else (
            p[1] if len(p) >= 2 and p[0] in ('0.0.0.0', '127.0.0.1', '::1', '::')
            else p[0] if len(p) == 1 else None)
        if d:
            d = norm(d)
            if '.' in d and ' ' not in d:
                out.add(d)
print('\n'.join(sorted(out, key=str.encode)))
PY
wc -l < "$TMP/cpp"
diff "$TMP/py" "$TMP/cpp" | head
cmp "$TMP/py" "$TMP/cpp" && echo "parsers agree"
