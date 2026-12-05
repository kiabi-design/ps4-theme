#!/usr/bin/env bash
# Host (Linux/macOS) regression test of the portable C++ core through the C API.
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
CORE="$HERE/core"
INC="-I$CORE/capi -I$CORE/pkg_engine -I$CORE/at9 -I$CORE/kvag -I$CORE/vag -I$CORE/import"
mkdir -p "$W/obj" "$W/out"
for f in "$CORE"/pkg_engine/*.cpp "$CORE"/at9/*.cpp "$CORE"/kvag/*.cpp "$CORE"/vag/*.cpp "$CORE"/import/*.cpp "$CORE"/capi/*.cpp; do
  echo "${CXX:-c++} -std=c++17 -O1 -c $INC $f -o $W/obj/$(echo "${f#$CORE/}" | tr / _).o"
done | xargs -P"$(nproc 2>/dev/null || sysctl -n hw.ncpu)" -I{} sh -c '{}'
${CC:-cc} -c "$HERE/tests/smoke.c" -I"$CORE/capi" -o "$W/smoke.o"
${CXX:-c++} "$W"/obj/*.o "$W/smoke.o" -lz -o "$W/smoke"
python3 "$HERE/tests/make_project.py" "$W/proj"
python3 "$HERE/tests/make_tone.py" "$W/tone.pcm"
"$W/smoke" "$W/proj" "$W/out" "$W/tone.pcm"
# PKG import round-trip: every file of the inner PFS must come back byte-identical
for f in theme.xml texture/background/homescreen.png texture/background/functionscreen.png; do
  cmp "$W/proj/$f" "$W/out/imported/$f" || { echo "IMPORT MISMATCH: $f"; exit 1; }
done
echo "IMPORT ROUND-TRIP OK"
for f in t.pkg bgm_home.at9 se_cursor.vag; do
  [ -s "$W/out/$f" ] || { echo "MISSING OUTPUT: $f"; exit 1; }
done
echo "SMOKE PASS (pkg $(wc -c < "$W/out/t.pkg") B, at9 $(wc -c < "$W/out/bgm_home.at9") B, vagp $(wc -c < "$W/out/se_cursor.vag") B)"
