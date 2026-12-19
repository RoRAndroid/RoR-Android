#!/usr/bin/env bash
# This file is part of RoR Android (Android port of Rigs of Rods).
# Copyright 2025-2026 RoR Android Contributors
# Licensed under the GNU General Public License v3.0 or later (see COPYING).
# Шаг 1: кросс-сборка OGRE под Android (arm64, GLES3) через NDK.
#
# Запуск (Linux или WSL2):
#   export ANDROID_NDK=$HOME/Android/Sdk/ndk/<версия>
#   ./build_ogre_android.sh
#
# ВАЖНО: опции OGRE ниже написаны по памяти и могут отличаться в вашей версии.
# Если cmake ругается на неизвестную опцию, сверяйтесь с docs/ и CMakeLists.txt
# в исходниках OGRE. RoR использует 1.11.6.1 (кастомная сборка), а в основной
# ветке OGRE 1.11.x тег называется v1.11.6. Если 1.11 не собирается современным
# NDK, пробуйте старый NDK (r21-r23) или OGRE 1.12.x (OGRE_TAG=v1.12.13).

set -euo pipefail
export CMAKE_POLICY_VERSION_MINIMUM=3.5
: "${ANDROID_NDK:?Задайте ANDROID_NDK, путь к папке NDK}"

ABI="${ABI:-arm64-v8a}"
API="${API:-24}"                      # minSdk; 24 = Android 7.0
OGRE_TAG="${OGRE_TAG:-v1.11.6}"
OGRE_SRC="${OGRE_SRC:-$PWD/ogre}"
BUILD_DIR="${BUILD_DIR:-$PWD/build-ogre-$ABI}"
INSTALL_DIR="${INSTALL_DIR:-$PWD/install-ogre-$ABI}"

if [ ! -d "$OGRE_SRC" ]; then
  git clone --branch "$OGRE_TAG" --depth 1 \
    https://github.com/OGRECave/ogre.git "$OGRE_SRC"
fi

sed -i 's|-DBASH=sh|-DBASH=/bin/sh|' "$OGRE_SRC/CMake/Dependencies.cmake"
cmake -S "$OGRE_SRC" -B "$BUILD_DIR" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$ABI" \
  -DANDROID_PLATFORM="android-$API" \
  -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$INSTALL_DIR" \
  -DOGRE_STATIC=ON \
  -DOGRE_BUILD_DEPENDENCIES=ON \
  -DOGRE_BUILD_RENDERSYSTEM_GLES2=ON \
  -DOGRE_BUILD_COMPONENT_BITES=ON \
  -DOGRE_BUILD_COMPONENT_OVERLAY=ON \
  -DOGRE_BUILD_COMPONENT_PAGING=ON \
  -DOGRE_BUILD_COMPONENT_TERRAIN=ON \
  -DOGRE_BUILD_COMPONENT_RTSHADERSYSTEM=ON \
  -DOGRE_BUILD_COMPONENT_MESHLODGENERATOR=ON \
  -DOGRE_BUILD_SAMPLES=OFF \
  -DOGRE_BUILD_TOOLS=OFF \
  -DOGRE_BUILD_TESTS=OFF

cmake "$BUILD_DIR"
cmake --build "$BUILD_DIR" --parallel
cmake --install "$BUILD_DIR"

echo
echo "Готово. OGRE установлен в: $INSTALL_DIR"
echo "Дальше: соберите Android-проект, который линкуется с этим префиксом"
echo "(см. CMakeLists.txt рядом) и запустите на телефоне."
