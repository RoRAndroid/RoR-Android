#include "GUIManager.h"
#include "Actor.h"
#include "Application.h"
#include "CVar.h"
#include "Console.h"
#include "GameContext.h"
#include "GfxScene.h"
#include "SoundScriptManager.h"
#include "ScriptEngine.h"
#include "InputEngine.h"
#include "CacheSystem.h"
#include "AppContext.h"
#include "CameraManager.h"
#include <OgreString.h>
#include <cstdarg>
#include <cstdio>

namespace RoR {
std::string CVar::convertStr(float v) { return std::to_string(v); }
void CVar::logUpdate(std::string const&) {}
void Log(const char* m) { if (m) std::fprintf(stderr, "[RoR] %s\n", m); }
void LogFormat(const char* fmt, ...) {
    char buf[2048]; va_list ap; va_start(ap, fmt); std::vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap); Log(buf);
}
void HandleGenericException(const std::string& f, BitMask_t) { Log(("EXC: " + f).c_str()); }
void HandleMsgQueueException(MsgType) {}
void Console::putMessage(MessageArea, MessageType, std::string const& m, std::string) { Log(m.c_str()); }
ActorPtr GameContext::GetPlayerActor() { return nullptr; }
namespace App {
#define DEF_CVAR(name) static CVar s_##name(#name, #name, 0); CVar* name = &s_##name;
DEF_CVAR(app_async_physics) DEF_CVAR(diag_actor_dump) DEF_CVAR(diag_log_beam_break)
DEF_CVAR(diag_log_beam_deform) DEF_CVAR(diag_log_beam_trigger) DEF_CVAR(diag_simple_materials)
DEF_CVAR(diag_truck_mass) DEF_CVAR(diag_videocameras) DEF_CVAR(diag_rig_log_node_stats)
DEF_CVAR(diag_rig_log_node_import) DEF_CVAR(flexbody_defrag_const_penalty) DEF_CVAR(flexbody_defrag_invert_lookup)
DEF_CVAR(flexbody_defrag_prog_down_penalty) DEF_CVAR(flexbody_defrag_reorder_indices) DEF_CVAR(flexbody_defrag_reorder_texcoords)
DEF_CVAR(gfx_alt_actor_materials) DEF_CVAR(gfx_enable_videocams) DEF_CVAR(gfx_flares_mode)
DEF_CVAR(gfx_flexbody_cache) DEF_CVAR(gfx_particles_mode) DEF_CVAR(gfx_reduce_shadows)
DEF_CVAR(gfx_skidmarks_mode) DEF_CVAR(gfx_sky_mode) DEF_CVAR(gfx_water_waves) DEF_CVAR(gfx_window_videocams)
DEF_CVAR(io_analog_sensitivity) DEF_CVAR(io_analog_smoothing) DEF_CVAR(io_blink_lock_range)
DEF_CVAR(mp_cyclethru_net_actors) DEF_CVAR(mp_hide_net_labels) DEF_CVAR(mp_hide_own_net_label)
DEF_CVAR(mp_pseudo_collisions) DEF_CVAR(mp_state) DEF_CVAR(sim_gearbox_mode)
DEF_CVAR(sim_live_repair_interval) DEF_CVAR(sim_no_collisions) DEF_CVAR(sim_no_self_collisions)
DEF_CVAR(sim_quickload_dialog) DEF_CVAR(sim_realistic_commands) DEF_CVAR(sim_replay_enabled)
DEF_CVAR(sim_replay_length) DEF_CVAR(sim_replay_stepping) DEF_CVAR(sim_soft_reset_mode)
DEF_CVAR(sim_spawn_running) DEF_CVAR(sim_state) DEF_CVAR(sim_terrain_name)
DEF_CVAR(sys_cache_dir) DEF_CVAR(sys_config_dir) DEF_CVAR(ui_default_airplane_dash)
DEF_CVAR(ui_default_boat_dash) DEF_CVAR(ui_default_train_dash) DEF_CVAR(ui_default_truck_dash)
DEF_CVAR(ui_legacy_truck_renderdash)
static GameContext g_gc; static GfxScene g_gs; static SoundScriptManager g_ss;
static ScriptEngine g_se; static InputEngine g_ie; static CacheSystem g_cs;
static Console g_co; static AppContext g_ac; static CameraManager g_cm;
GameContext* GetGameContext() { return &g_gc; }
GfxScene* GetGfxScene() { return &g_gs; }
SoundScriptManager* GetSoundScriptManager() { return &g_ss; }
ScriptEngine* GetScriptEngine() { return &g_se; }
InputEngine* GetInputEngine() { return &g_ie; }
CacheSystem* GetCacheSystem() { return &g_cs; }
Console* GetConsole() { return &g_co; }
AppContext* GetAppContext() { return &g_ac; }
CameraManager* GetCameraManager() { return &g_cm; }
OverlayWrapper* GetOverlayWrapper() { return nullptr; }
static GUIManager g_gui;
GUIManager* GetGuiManager() { return &g_gui; }
Network* GetNetwork() { return nullptr; }
} // namespace App
} // namespace RoR

// --- Temporary host/link stubs (will connect to terrain.h & actor manager in Layer 4) ---
namespace RoR {
std::string ToLocalizedString(SimGearboxMode) { return "AUTO"; }
bool ActorManager::AreActorsDirectlyLinked(const ActorPtr& a1, const ActorPtr& a2) {
    for (auto& entry : inter_actor_links) {
        auto& p = entry.second;
        if ((p.first == a1 && p.second == a2) || (p.first == a2 && p.second == a1)) return true;
    }
    return false;
}
const ActorPtr& ActorManager::GetActorById(int id) { static ActorPtr s_null; for (const ActorPtr& a : m_actors) { if (a && a->ar_instance_id == id) return a; } return s_null; }
int ActorManager::GetNetTimeOffset(int) { return 0; }
void ActorManager::UpdateNetTimeOffset(int, int) {}
}

namespace RoR { int g_warn = 0, g_err = 0; std::string g_parser_log; }
