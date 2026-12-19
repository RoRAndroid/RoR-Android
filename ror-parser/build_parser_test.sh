#!/usr/bin/env bash
# This file is part of RoR Android (Android port of Rigs of Rods).
# Copyright 2025-2026 RoR Android Contributors
# Licensed under the GNU General Public License v3.0 or later (see COPYING).
# Собирает парсер RigDef из Rigs of Rods и запускает его на .truck файлах.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROR_SRC="${ROR_SRC:-$HERE/rigs-of-rods}"
OUT="${OUT:-$HERE/build}"
mkdir -p "$OUT"

if [ ! -d "$ROR_SRC" ]; then
  git clone --depth 1 https://github.com/RigsOfRods/rigs-of-rods.git "$ROR_SRC"
fi
MAIN="$ROR_SRC/source/main"
RD="$MAIN/resources/rig_def_fileformat"

# KeywordToString живёт в Application.cpp, который тянет весь игровой код,
# поэтому вынимаем из него только эту функцию.
{
  echo '#include "Application.h"'
  echo 'namespace RigDef {'
  awk '/^const char \* KeywordToString/{p=1} p{print} p&&/^}/{exit}' "$MAIN/Application.cpp" | tr -d '\r'
  echo '}'
} > "$OUT/keyword_str.cpp"

INC="-I$HERE/shim"
for d in $(find "$MAIN" -type d -not -path '*/gui/imgui*'); do INC="$INC -I$d"; done
INC="$INC -I$ROR_SRC/external/header_only -I/usr/include/OGRE -I/usr/include/OIS -I$HERE -DFMT_HEADER_ONLY=1"

PARSER_SRC="$RD/RigDef_Parser.cpp $RD/RigDef_File.cpp $RD/RigDef_Node.cpp $RD/RigDef_SequentialImporter.cpp $RD/RigDef_Validator.cpp"
LIBS=""   # OgreMain не нужен: нужное из него лежит в ogre_min.cpp
PARSER_SRC="$PARSER_SRC $HERE/ogre_min.cpp"

# 1) только парсер: считает узлы и балки
g++ -std=c++17 -O1 $INC "$HERE/driver.cpp" "$HERE/stubs.cpp" "$OUT/keyword_str.cpp" \
  $PARSER_SRC -o "$OUT/truckdump" $LIBS

# 2) парсер + упрощённый сборщик + физика: роняет машину на землю
g++ -std=c++17 -O2 $INC -I"$HERE" "$HERE/rigsim_test.cpp" "$HERE/mini_spawner.cpp" \
  "$HERE/stubs.cpp" "$OUT/keyword_str.cpp" \
  $PARSER_SRC -o "$OUT/rigsim_test" $LIBS

# 3) сценарий езды (газ, руль, тормоз, задний ход) без экрана
g++ -std=c++17 -O2 $INC -I"$HERE" "$HERE/drive_test.cpp" "$HERE/mini_spawner.cpp" \
  "$HERE/stubs.cpp" "$OUT/keyword_str.cpp" \
  $PARSER_SRC -o "$OUT/drive_test" $LIBS

if [ "$#" -gt 0 ]; then
  "$OUT/truckdump" "$@"
  for f in "$@"; do "$OUT/rigsim_test" "$f" 4 2>&1 | grep -v "parser warn"; "$OUT/drive_test" "$f" 2>&1 | grep -v "parser warn"; done
else
  echo "Собрано: $OUT/truckdump, $OUT/rigsim_test, $OUT/drive_test"
fi
