#pragma once
#ifndef ROR_SHIM_AS_DEFINED
#define ROR_SHIM_AS_DEFINED
namespace AngelScript {
class asIScriptFunction; class asIScriptEngine; class asIScriptObject;
struct asIScriptContext { void SetException(const char*) {} };
inline asIScriptContext* asGetActiveContext() { return nullptr; }
}
#endif
