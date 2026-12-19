# This file is part of RoR Android (Android port of Rigs of Rods).
# Copyright 2025-2026 RoR Android Contributors
# Licensed under the GNU General Public License v3.0 or later (see COPYING).

cmake_minimum_required(VERSION 3.18)
project(ror_drive C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Передаются скриптом build_apk.sh
set(ROR_SRC "" CACHE PATH "Исходники Rigs of Rods (нужен только парсер файлов машин)")
set(STAGE_INC "" CACHE PATH "Папка с заголовками OGRE, fmt, OIS (копии из apt)")
set(KEYWORD_CPP "" CACHE FILEPATH "Сгенерированный keyword_str.cpp")

set(PARSER_DIR ${CMAKE_SOURCE_DIR}/../ror-parser)
set(RD ${ROR_SRC}/source/main/resources/rig_def_fileformat)

file(GLOB_RECURSE ROR_DIRS LIST_DIRECTORIES true ${ROR_SRC}/source/main/*)
set(ROR_INCLUDES ${ROR_SRC}/source/main)
foreach(d ${ROR_DIRS})
  if(IS_DIRECTORY ${d} AND NOT d MATCHES "gui/imgui")
    list(APPEND ROR_INCLUDES ${d})
  endif()
endforeach()

add_library(native_app_glue STATIC ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(native_app_glue PUBLIC ${ANDROID_NDK}/sources/android/native_app_glue)

add_library(miniz STATIC third_party/miniz.c)
target_compile_options(miniz PRIVATE -w)

add_library(ror_drive SHARED
  android_main.cpp game.cpp mods.cpp
  ${PARSER_DIR}/rig_loader.cpp ${PARSER_DIR}/mini_spawner.cpp ${PARSER_DIR}/stubs.cpp ${PARSER_DIR}/ogre_min.cpp
  ${KEYWORD_CPP}
  ${RD}/RigDef_Parser.cpp ${RD}/RigDef_File.cpp ${RD}/RigDef_Node.cpp
  ${RD}/RigDef_SequentialImporter.cpp ${RD}/RigDef_Validator.cpp)

target_include_directories(ror_drive PRIVATE
  ${PARSER_DIR}/shim ${ROR_INCLUDES} ${ROR_SRC}/external/header_only
  ${STAGE_INC} ${STAGE_INC}/OGRE ${STAGE_INC}/OIS
  ${PARSER_DIR} ${CMAKE_SOURCE_DIR})
set(APP_VER_CODE 1001 CACHE STRING "Version code")
set(APP_VER_NAME "0.1001" CACHE STRING "Version name")
target_compile_definitions(ror_drive PRIVATE FMT_HEADER_ONLY=1 APP_VER_CODE=${APP_VER_CODE} APP_VER_NAME="${APP_VER_NAME}")
target_compile_options(ror_drive PRIVATE -w -O2)
# android_native_app_glue ждёт, что ANativeActivity_onCreate не выбросят при линковке
set_target_properties(ror_drive PROPERTIES LINK_FLAGS "-u ANativeActivity_onCreate")
target_link_libraries(ror_drive native_app_glue miniz android log EGL GLESv2 OpenSLES)
