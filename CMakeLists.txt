# This file is part of RoR Android (Android port of Rigs of Rods).
# Copyright 2025-2026 RoR Android Contributors
# Licensed under the GNU General Public License v3.0 or later (see COPYING).

# Скелет нативной библиотеки для Android-приложения.
# Подключается из Gradle (externalNativeBuild { cmake { path ... } }).
# Принимает префикс, куда build_ogre_android.sh установил OGRE:
#   -DOGRE_ANDROID_PREFIX=/путь/к/install-ogre-arm64-v8a

cmake_minimum_required(VERSION 3.16)
project(ror_android LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT OGRE_ANDROID_PREFIX)
  message(FATAL_ERROR "Задайте -DOGRE_ANDROID_PREFIX=<путь к install-ogre-*>")
endif()
list(APPEND CMAKE_PREFIX_PATH "${OGRE_ANDROID_PREFIX}")

# Имена компонентов и целей для статической сборки могут отличаться
# в разных версиях OGRE; если find_package не находит, смотрите
# файлы *.cmake в ${OGRE_ANDROID_PREFIX}/lib/OGRE/cmake.
find_package(OGRE REQUIRED COMPONENTS Bites Overlay Paging RTShaderSystem MeshLodGenerator Terrain)

# --- Ядро физики RoR (узлы и балки) будет отдельной статической библиотекой,
# --- без зависимостей от OGRE и ввода. Пока заглушка.
# add_library(ror_physics STATIC src/physics/...)

# --- Точка входа Android (JNI / NativeActivity). Основа: Android-пример из OGRE.
file(GLOB APP_SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(ror_android SHARED ${APP_SOURCES})

target_include_directories(ror_android PRIVATE ${OGRE_INCLUDE_DIRS})
target_link_libraries(ror_android PRIVATE
  ${OGRE_LIBRARIES}
  # ror_physics
  android
  log
  EGL
  GLESv3
)
