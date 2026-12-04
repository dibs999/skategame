#!/usr/bin/env bash
# Baut und startet die CPU-only Tests ohne SDL2/GLEW (GL-Stubs im Temp-Ordner).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
"$ROOT/scripts/gen_stubs.sh" "$TMP/stubs"
CXX="${CXX:-g++}"
"$CXX" -std=c++17 -Wall -Wextra -O0 -I"$ROOT/src" -I"$TMP/stubs" \
  "$ROOT/tests/test_world.cpp" "$ROOT/src/world_query.cpp" "$ROOT/src/world_layout.cpp" \
  "$ROOT/src/camera.cpp" -o "$TMP/test_world"
"$TMP/test_world"
"$CXX" -std=c++17 -Wall -Wextra -O0 -I"$ROOT/src" -I"$TMP/stubs" \
  "$ROOT/tests/test_game.cpp" "$ROOT/src/game_sim.cpp" "$ROOT/src/flick.cpp" "$ROOT/src/challenge.cpp" "$ROOT/src/builder.cpp" "$ROOT/src/replay.cpp" "$ROOT/src/ambient.cpp" \
  "$ROOT/src/world_query.cpp" "$ROOT/src/world_layout.cpp" -o "$TMP/test_game"
"$TMP/test_game"
"$CXX" -std=c++17 -Wall -Wextra -O0 -I"$ROOT/src" -I"$TMP/stubs" \
  "$ROOT/tests/test_systems.cpp" "$ROOT/src/game_sim.cpp" "$ROOT/src/flick.cpp" "$ROOT/src/challenge.cpp" "$ROOT/src/builder.cpp" "$ROOT/src/replay.cpp" "$ROOT/src/ambient.cpp" \
  "$ROOT/src/audio.cpp" "$ROOT/src/world_query.cpp" "$ROOT/src/world_layout.cpp" -o "$TMP/test_systems"
"$TMP/test_systems"
