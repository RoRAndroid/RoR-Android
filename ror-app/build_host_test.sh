#!/usr/bin/env bash
# This file is part of RoR Android (Android port of Rigs of Rods).
# Copyright 2025-2026 RoR Android Contributors
# Licensed under the GNU General Public License v3.0 or later (see COPYING).
# Собирает host_test: приложение на ПК с Mesa EGL, кадры сохраняет в /tmp/*.ppm.
# Нужны: libegl-dev libgles2-mesa-dev (и всё из ror-parser/build_parser_test.sh).
set -euo pipefail
if [ -f "$0" ]; then HERE="$(cd "$(dirname "$0")" && pwd)"; else HERE="$(pwd)/ror-app"; fi
P="$HERE/../ror-parser"
ROR_SRC="${ROR_SRC:-$P/rigs-of-rods}"
MAIN="$ROR_SRC/source/main"; RD="$MAIN/resources/rig_def_fileformat"
OUT="${OUT:-$P/build}"; mkdir -p "$OUT"
INC="-I$P/shim"
for d in $(find "$MAIN" -type d -not -path '*/gui/imgui*'); do INC="$INC -I$d"; done
INC="$INC -I$ROR_SRC/external/header_only -I/usr/include/OGRE -I/usr/include/OIS -I$P -I$HERE -I$HERE/third_party -DFMT_HEADER_ONLY=1"
PARSER="$RD/RigDef_Parser.cpp $RD/RigDef_File.cpp $RD/RigDef_Node.cpp $RD/RigDef_SequentialImporter.cpp $RD/RigDef_Validator.cpp $P/ogre_min.cpp"
[ -f "$OUT/keyword_str.cpp" ] || bash "$P/build_parser_test.sh" >/dev/null
gcc -O2 -w -c "$HERE/third_party/miniz.c" -o "$OUT/miniz.o"
g++ -std=c++17 -O2 -w $INC "$HERE/host_test.cpp" "$HERE/game.cpp" "$HERE/mods.cpp" "$OUT/miniz.o" \
  "$P/rig_loader.cpp" "$P/mini_spawner.cpp" "$P/stubs.cpp" "$OUT/keyword_str.cpp" $PARSER \
  -lEGL -lGLESv2 -o "$OUT/host_test"
echo "Собрано: $OUT/host_test  (запуск: $OUT/host_test /путь/к/папке/с/модами)"
