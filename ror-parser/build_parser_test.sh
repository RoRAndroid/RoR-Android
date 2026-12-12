#!/usr/bin/env bash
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
INC="$INC -I$ROR_SRC/external/header_only -I/usr/include/OGRE -I/usr/include/OIS"

g++ -std=c++17 -O1 $INC \
  "$HERE/driver.cpp" "$HERE/stubs.cpp" "$OUT/keyword_str.cpp" \
  "$RD/RigDef_Parser.cpp" "$RD/RigDef_File.cpp" "$RD/RigDef_Node.cpp" \
  "$RD/RigDef_SequentialImporter.cpp" "$RD/RigDef_Validator.cpp" \
  -o "$OUT/truckdump" -lOgreMain -lfmt -langelscript

if [ "$#" -gt 0 ]; then "$OUT/truckdump" "$@"; else echo "Собрано: $OUT/truckdump"; fi
