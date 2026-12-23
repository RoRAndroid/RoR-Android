# This file is part of RoR Android (Android port of Rigs of Rods).
# Copyright 2025-2026 RoR Android Contributors
# Licensed under the GNU General Public License v3.0 or later (see COPYING).

cmake_minimum_required(VERSION 3.18)
project(ror_drive C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(ROR_SRC "" CACHE PATH "Rigs of Rods source tree")
set(STAGE_INC "" CACHE PATH "Staged headers: OGRE, fmt, OIS")
set(KEYWORD_CPP "" CACHE FILEPATH "Generated keyword_str.cpp")

set(PARSER_DIR ${CMAKE_SOURCE_DIR}/../ror-parser)
set(ROR_MAIN ${ROR_SRC}/source/main)
set(RD ${ROR_MAIN}/resources/rig_def_fileformat)

file(GLOB_RECURSE ROR_DIRS LIST_DIRECTORIES true ${ROR_MAIN}/*)
set(ROR_INCLUDES ${ROR_MAIN})
foreach(d ${ROR_DIRS})
  if(IS_DIRECTORY ${d} AND NOT d MATCHES "gui/imgui")
    list(APPEND ROR_INCLUDES ${d})
  endif()
endforeach()


# Build-local copy of Collisions.{h,cpp} with CELL_SIZE=8 (avoids Android Scudo 256MB per-class OOM
# on giant road/ground plates like NeoQ2 while keeping 100% of collision triangles & exact physics math).
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/gen_col)
file(READ ${ROR_MAIN}/physics/collision/Collisions.h _COL_H)
string(FIND "${_COL_H}" "static const int CELL_SIZE = 2.0;" _COL_POS)
if(_COL_POS EQUAL -1)
  message(FATAL_ERROR "CELL_SIZE = 2.0 not found in Collisions.h")
endif()
string(REPLACE "static const int CELL_SIZE = 2.0;" "static const int CELL_SIZE = 4;" _COL_H "${_COL_H}")
string(REPLACE "static const int HASH_POWER = 20;" "static const int HASH_POWER = 18;" _COL_H "${_COL_H}")
file(WRITE ${CMAKE_BINARY_DIR}/gen_col/Collisions.h "${_COL_H}")
file(READ ${ROR_MAIN}/physics/collision/Collisions.cpp _COL_CPP)
string(REPLACE "bool Collisions::nodeCollision(node_t *node, float dt)\n{\n    // find the correct cell" "bool Collisions::nodeCollision(node_t *node, float dt)\n{\n    if (m_collision_tris.empty() && m_collision_boxes.empty()) return false;\n    // find the correct cell" _COL_CPP "${_COL_CPP}")
string(REPLACE "Real v = App::GetGameContext()->GetTerrain()->getHeightAt(node->AbsPosition.x, node->AbsPosition.z);" "Real v = ror_fast_height(node->AbsPosition.x, node->AbsPosition.z);" _COL_CPP "${_COL_CPP}")
string(REPLACE "Ogre::Vector3 normal = App::GetGameContext()->GetTerrain()->GetNormalAt(node->AbsPosition.x, v, node->AbsPosition.z);" "float _fn[3]; ror_fast_normal(node->AbsPosition.x, node->AbsPosition.z, _fn); Ogre::Vector3 normal(_fn[0], _fn[1], _fn[2]);" _COL_CPP "${_COL_CPP}")
string(REPLACE "ground_model_t* ogm = landuse ? landuse->getGroundModelAt(node->AbsPosition.x, node->AbsPosition.z) : nullptr;\n        // when landuse fails or we don't have it, use the default value\n        if (!ogm) ogm = defaultgroundgm;" "ground_model_t* ogm = static_cast<ground_model_t*>(ror_fast_ground_model(node->AbsPosition.x, node->AbsPosition.z));\n        if (!ogm) ogm = defaultgroundgm;" _COL_CPP "${_COL_CPP}")
file(WRITE ${CMAKE_BINARY_DIR}/gen_col/Collisions.cpp "extern \"C\" { float ror_fast_height(float x, float z); void ror_fast_normal(float x, float z, float* out3); void* ror_fast_ground_model(float x, float z); }\n${_COL_CPP}")


# Build-local ActorSpawner.h: zero-initialize uninitialized airplane/wing/material flags
# (prevents SEGV in Autopilot::setInertialReferences on RESET for planes without wingtip lights).
file(READ ${ROR_MAIN}/physics/ActorSpawner.h _AS_H)
string(REPLACE "bool                     m_apply_simple_materials;" "bool                     m_apply_simple_materials = false;" _AS_H "${_AS_H}")
string(REPLACE "int                            m_airplane_left_light;"  "int                            m_airplane_left_light = 0;"  _AS_H "${_AS_H}")
string(REPLACE "int                            m_airplane_right_light;" "int                            m_airplane_right_light = 0;" _AS_H "${_AS_H}")
string(REPLACE "float                          m_wing_area;"            "float                          m_wing_area = 0.0f;"         _AS_H "${_AS_H}")
string(REPLACE "float                          m_fuse_z_min;"           "float                          m_fuse_z_min = 0.0f;"        _AS_H "${_AS_H}")
string(REPLACE "float                          m_fuse_z_max;"           "float                          m_fuse_z_max = 0.0f;"        _AS_H "${_AS_H}")
string(REPLACE "float                          m_fuse_y_min;"           "float                          m_fuse_y_min = 0.0f;"        _AS_H "${_AS_H}")
string(REPLACE "float                          m_fuse_y_max;"           "float                          m_fuse_y_max = 0.0f;"        _AS_H "${_AS_H}")
string(REPLACE "int                            m_first_wing_index;"     "int                            m_first_wing_index = -1;"    _AS_H "${_AS_H}")
file(WRITE ${CMAKE_BINARY_DIR}/gen_col/ActorSpawner.h "${_AS_H}")
file(READ ${ROR_MAIN}/physics/ActorSpawner.cpp _AS_CPP)
string(REPLACE "RoR::VideoCamera vcam;" "return; // headless GLES2\n        RoR::VideoCamera vcam;" _AS_CPP "${_AS_CPP}")
file(WRITE ${CMAKE_BINARY_DIR}/gen_col/ActorSpawner.cpp "${_AS_CPP}")
file(READ ${ROR_MAIN}/physics/ActorForcesEuler.cpp _AFE_CPP)
string(REPLACE "    this->UpdateBoundingBoxes();\n    this->CalcEventBoxes();\n    this->CalcReplay();" "    if (doUpdate) this->UpdateBoundingBoxes();" _AFE_CPP "${_AFE_CPP}")
string(REPLACE "    this->CalcForceFeedback(doUpdate);" "    // skipped on mobile (no FFB wheel)" _AFE_CPP "${_AFE_CPP}")
string(REPLACE "    m_water_contact = false;\n\n    for (NodeNum_t i = 0; i < ar_num_nodes; i++)" "    m_water_contact = false;\n    const auto _ror_terr_keep = App::GetGameContext()->GetTerrain();\n    RoR::Collisions* const _ror_col = _ror_terr_keep->GetCollisions();\n\n    for (NodeNum_t i = 0; i < ar_num_nodes; i++)" _AFE_CPP "${_AFE_CPP}")
string(REPLACE "App::GetGameContext()->GetTerrain()->GetCollisions()->groundCollision(&ar_nodes[i], PHYSICS_DT)" "_ror_col->groundCollision(&ar_nodes[i], PHYSICS_DT)" _AFE_CPP "${_AFE_CPP}")
string(REPLACE "App::GetGameContext()->GetTerrain()->GetCollisions()->nodeCollision(&ar_nodes[i], PHYSICS_DT)" "_ror_col->nodeCollision(&ar_nodes[i], PHYSICS_DT)" _AFE_CPP "${_AFE_CPP}")
string(REPLACE "Vector3(frand_11(), frand_11(), frand_11())" "Vector3(_ror_tl_frand11(), _ror_tl_frand11(), _ror_tl_frand11())" _AFE_CPP "${_AFE_CPP}")
file(WRITE ${CMAKE_BINARY_DIR}/gen_col/ActorForcesEuler.cpp "#include <stdint.h>\nstatic inline float _ror_tl_frand11() { static thread_local uint32_t s = 0x9E3779B9u; if (s == 0x9E3779B9u) s ^= (uint32_t)(uintptr_t)&s; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s >> 8) * (2.0f / 16777216.0f) - 1.0f; }\n${_AFE_CPP}")

set(ROR_ORIG_PHYSICS_SRCS
  ${ROR_MAIN}/physics/SimData.cpp
  ${ROR_MAIN}/physics/Differentials.cpp
  ${ROR_MAIN}/physics/CmdKeyInertia.cpp
  ${ROR_MAIN}/physics/SlideNode.cpp
  ${ROR_MAIN}/physics/collision/PointColDetector.cpp
  ${ROR_MAIN}/physics/collision/DynamicCollisions.cpp
  ${CMAKE_BINARY_DIR}/gen_col/Collisions.cpp
  ${ROR_MAIN}/physics/air/AirBrake.cpp
  ${ROR_MAIN}/physics/air/Airfoil.cpp
  ${ROR_MAIN}/physics/air/TurboJet.cpp
  ${ROR_MAIN}/physics/air/TurboProp.cpp
  ${ROR_MAIN}/physics/water/Buoyance.cpp
  ${ROR_MAIN}/physics/water/ScrewProp.cpp
  ${ROR_MAIN}/physics/water/Wavefield.cpp
  ${ROR_MAIN}/physics/ActorSlideNode.cpp
  ${CMAKE_BINARY_DIR}/gen_col/ActorForcesEuler.cpp
  ${ROR_MAIN}/physics/Actor.cpp
  ${CMAKE_BINARY_DIR}/gen_col/ActorSpawner.cpp
  ${ROR_MAIN}/physics/ActorSpawnerFlow.cpp
  ${ROR_MAIN}/physics/flex/FlexObj.cpp
  ${ROR_MAIN}/physics/flex/FlexMesh.cpp
  ${ROR_MAIN}/physics/flex/FlexMeshWheel.cpp
  ${ROR_MAIN}/physics/flex/FlexAirfoil.cpp
  ${ROR_MAIN}/physics/flex/FlexBody.cpp
  ${PARSER_DIR}/ror_phys_shim/FlexFactory_stub.cpp
  ${ROR_MAIN}/gameplay/TorqueCurve.cpp
  ${ROR_MAIN}/gameplay/Engine.cpp
  ${ROR_MAIN}/gameplay/AutoPilot.cpp
  ${ROR_MAIN}/gameplay/CruiseControl.cpp
  ${ROR_MAIN}/gameplay/Landusemap.cpp
  ${ROR_MAIN}/gfx/GfxData.cpp
  ${ROR_MAIN}/resources/tuneup_fileformat/TuneupFileFormat.cpp
  ${ROR_MAIN}/resources/addonpart_fileformat/AddonPartFileFormat.cpp
  ${ROR_MAIN}/utils/GenericFileFormat.cpp
  ${PARSER_DIR}/ror_phys_shim/stubs_orig.cpp
  ${PARSER_DIR}/ror_phys_shim/ogre_phys_min.cpp
  ${PARSER_DIR}/ror_phys_bridge/ror_orig_backend.cpp
)

add_library(native_app_glue STATIC ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(native_app_glue PUBLIC ${ANDROID_NDK}/sources/android/native_app_glue)

add_library(miniz STATIC third_party/miniz.c)
target_compile_options(miniz PRIVATE -w)

add_library(ror_drive SHARED
  android_main.cpp game.cpp mods.cpp
  ${PARSER_DIR}/rig_loader.cpp ${PARSER_DIR}/mini_spawner.cpp
  ${KEYWORD_CPP}
  ${RD}/RigDef_Parser.cpp ${RD}/RigDef_File.cpp ${RD}/RigDef_Node.cpp
  ${RD}/RigDef_SequentialImporter.cpp ${RD}/RigDef_Validator.cpp
  ${ROR_ORIG_PHYSICS_SRCS})

target_include_directories(ror_drive PRIVATE
  ${CMAKE_BINARY_DIR}/gen_col ${PARSER_DIR}/ror_phys_shim ${ROR_INCLUDES} ${ROR_SRC}/external/header_only
  ${STAGE_INC} ${STAGE_INC}/OGRE ${STAGE_INC}/OIS
  ${PARSER_DIR} ${CMAKE_SOURCE_DIR})

set(APP_VER_CODE 1001 CACHE STRING "Version code")
set(APP_VER_NAME "0.1001" CACHE STRING "Version name")
target_compile_definitions(ror_drive PRIVATE FMT_HEADER_ONLY=1 ROR_USE_ORIG_PHYSICS=1 APP_VER_CODE=${APP_VER_CODE} APP_VER_NAME="${APP_VER_NAME}")
target_compile_options(ror_drive PRIVATE -w -O3 -flto=thin -fno-math-errno -fno-trapping-math -include "${PARSER_DIR}/ror_phys_shim/as_stub.h")
set_target_properties(ror_drive PROPERTIES LINK_FLAGS "-u ANativeActivity_onCreate -flto=thin")
target_link_libraries(ror_drive native_app_glue miniz android log EGL GLESv2 OpenSLES)
