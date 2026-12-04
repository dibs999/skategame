#!/usr/bin/env bash
# Syntaxpruefung aller src/*.cpp ohne SDL2/GLEW (Stubs landen in einem Temp-Ordner).
# Exit 0 = alles ok. Kein Ersatz fuer einen echten Build und kein Laufzeittest.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STUBS="$(mktemp -d)"
trap 'rm -rf "$STUBS"' EXIT
"$ROOT/scripts/gen_stubs.sh" "$STUBS"
CXX="${CXX:-g++}"
rc=0
for f in "$ROOT"/src/*.cpp; do
  echo "check $(basename "$f")"
  "$CXX" -std=c++17 -fsyntax-only -Wall -Wextra -I"$ROOT/src" -I"$STUBS" "$f" || rc=1
done
[ $rc -eq 0 ] && echo "syntax check OK"
exit $rc
