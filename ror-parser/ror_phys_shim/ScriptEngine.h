#pragma once
#include "ScriptEvents.h"
#include "ForwardDeclarations.h"
#include <string>
#ifndef ROR_SHIM_AS_DEFINED
#define ROR_SHIM_AS_DEFINED
namespace AngelScript {
class asIScriptFunction; class asIScriptEngine; class asIScriptObject;
struct asIScriptContext { void SetException(const char*) {} };
inline asIScriptContext* asGetActiveContext() { return nullptr; }
}
#endif
namespace RoR {
struct eventsource_t;
enum class ScriptCategory { INVALID = 0, ACTOR, TERRAIN, CUSTOM };
struct LoadScriptRequest {
    std::string lsr_filename;
    std::string lsr_buffer;
    ScriptCategory lsr_category = ScriptCategory::INVALID;
    int lsr_associated_actor = -1;
};
struct ScriptCallbackArgs {
    eventsource_t* eventsource = nullptr;
    NodeNum_t node = -1;
    ActorPtr actor;
    ScriptCallbackArgs() = default;
    ScriptCallbackArgs(eventsource_t* e, NodeNum_t n) : eventsource(e), node(n) {}
};
class ScriptEngine {
public:
    void triggerEvent(scriptEvents, int=0, int=0, int=0, int=0, std::string="", std::string="", std::string="", std::string="") {}
};
}
#define TRIGGER_EVENT(ev, ...) ((void)0)
#define TRIGGER_EVENT_ASYNC(ev, ...) ((void)0)
