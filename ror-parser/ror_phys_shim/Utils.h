#ifndef ROR_SHIM_AS_DEFINED
#define ROR_SHIM_AS_DEFINED
namespace AngelScript {
class asIScriptFunction; class asIScriptEngine; class asIScriptObject;
struct asIScriptContext { void SetException(const char*) {} };
inline asIScriptContext* asGetActiveContext() { return nullptr; }
}
#endif
#include "Language.h"
#pragma once
#include <Ogre.h>
#include <cmath>
#include <cstdint>
#include <string>
#include "utf8/checked.h"
#include "utf8/unchecked.h"
namespace RoR {
inline std::string SanitizeUtf8String(std::string const& s) { return s; }
inline Ogre::String tryConvertUTF(const char* s) { return s ? s : ""; }
inline std::string formatBytes(uint64_t b) { return std::to_string(b); }
inline bool fileExists(std::string const&) { return false; }
inline std::string PrintMeshInfo(std::string const&, Ogre::MeshPtr) { return ""; }
inline bool folderExists(std::string const&) { return false; }
}
inline float Round(float v, unsigned short p = 0) { float m = 1.f; while (p--) m *= 10.f; return std::round(v*m)/m; }
inline int FastRound(float v) { return (int)(v + (v >= 0.f ? 0.5f : -0.5f)); }
