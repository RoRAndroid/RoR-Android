#pragma once
#include "ForwardDeclarations.h"
#include "RefCountingObject.h"
#include "Language.h"
#include "GameContext.h"
#include <cstdint>
#include <mutex>
#include <unordered_map>
namespace RoR {
enum SoundTriggers {
    SS_TRIG_NONE = -1,
    SS_TRIG_ENGINE = 0,
    SS_TRIG_AEROENGINE1,
    SS_TRIG_AEROENGINE2,
    SS_TRIG_AEROENGINE3,
    SS_TRIG_AEROENGINE4,
    SS_TRIG_HORN,
    SS_TRIG_BRAKE,
    SS_TRIG_PUMP,
    SS_TRIG_STARTER,
    SS_TRIG_TURBOBOV,
    SS_TRIG_TURBOWASTEGATE,
    SS_TRIG_TURBOBACKFIRE,
    SS_TRIG_ALWAYSON,
    SS_TRIG_REPAIR,
    SS_TRIG_AIR,
    SS_TRIG_GPWS_APDISCONNECT,
    SS_TRIG_GPWS_10,
    SS_TRIG_GPWS_20,
    SS_TRIG_GPWS_30,
    SS_TRIG_GPWS_40,
    SS_TRIG_GPWS_50,
    SS_TRIG_GPWS_100,
    SS_TRIG_GPWS_PULLUP,
    SS_TRIG_GPWS_MINIMUMS,
    SS_TRIG_AIR_PURGE,
    SS_TRIG_SHIFT,
    SS_TRIG_GEARSLIDE,
    SS_TRIG_CREAK,
    SS_TRIG_BREAK,
    SS_TRIG_SCREETCH,
    SS_TRIG_PARK,
    SS_TRIG_AFTERBURNER1,
    SS_TRIG_AFTERBURNER2,
    SS_TRIG_AFTERBURNER3,
    SS_TRIG_AFTERBURNER4,
    SS_TRIG_AFTERBURNER5,
    SS_TRIG_AFTERBURNER6,
    SS_TRIG_AFTERBURNER7,
    SS_TRIG_AFTERBURNER8,
    SS_TRIG_AEROENGINE5,
    SS_TRIG_AEROENGINE6,
    SS_TRIG_AEROENGINE7,
    SS_TRIG_AEROENGINE8,
    SS_TRIG_AOA,
    SS_TRIG_IGNITION,
    SS_TRIG_REVERSE_GEAR,
    SS_TRIG_TURN_SIGNAL,
    SS_TRIG_TURN_SIGNAL_TICK,
    SS_TRIG_TURN_SIGNAL_WARN_TICK,
    SS_TRIG_ALB_ACTIVE,
    SS_TRIG_TC_ACTIVE,
    SS_TRIG_AVICHAT01,
    SS_TRIG_AVICHAT02,
    SS_TRIG_AVICHAT03,
    SS_TRIG_AVICHAT04,
    SS_TRIG_AVICHAT05,
    SS_TRIG_AVICHAT06,
    SS_TRIG_AVICHAT07,
    SS_TRIG_AVICHAT08,
    SS_TRIG_AVICHAT09,
    SS_TRIG_AVICHAT10,
    SS_TRIG_AVICHAT11,
    SS_TRIG_AVICHAT12,
    SS_TRIG_AVICHAT13,
    SS_TRIG_LINKED_COMMAND,
    SS_TRIG_MAIN_MENU,
    SS_MAX_TRIG
};
enum ModulationSources {
    SS_MOD_NONE,
    SS_MOD_ENGINE,
    SS_MOD_TURBO,
    SS_MOD_AEROENGINE1,
    SS_MOD_AEROENGINE2,
    SS_MOD_AEROENGINE3,
    SS_MOD_AEROENGINE4,
    SS_MOD_WHEELSPEED,
    SS_MOD_INJECTOR,
    SS_MOD_TORQUE,
    SS_MOD_GEARBOX,
    SS_MOD_CREAK,
    SS_MOD_BREAK,
    SS_MOD_SCREETCH,
    SS_MOD_PUMP,
    SS_MOD_THROTTLE1,
    SS_MOD_THROTTLE2,
    SS_MOD_THROTTLE3,
    SS_MOD_THROTTLE4,
    SS_MOD_THROTTLE5,
    SS_MOD_THROTTLE6,
    SS_MOD_THROTTLE7,
    SS_MOD_THROTTLE8,
    SS_MOD_AEROENGINE5,
    SS_MOD_AEROENGINE6,
    SS_MOD_AEROENGINE7,
    SS_MOD_AEROENGINE8,
    SS_MOD_AIRSPEED,
    SS_MOD_AOA,
    SS_MOD_LINKED_COMMANDRATE,
    SS_MOD_MUSIC_VOLUME,
    SS_MAX_MOD
};
class SoundScriptInstance : public RefCountingObject<SoundScriptInstance> {
public:
    void setEnabled(bool) {}
    void setGain(float) {}
    void setPitch(float) {}
};
struct ActorSoundCapture {
    uint32_t onceMask = 0;
    float pumpWork = 0.0f;
    float creakVal = 0.0f;
    float breakVal = 0.0f;
};
class SoundScriptManager {
public:
    std::mutex m_mtx;
    std::unordered_map<int, ActorSoundCapture> m_cap;
    void recordTrig(int id, int trig) {
        if (id <= 0) return;
        std::lock_guard<std::mutex> lk(m_mtx);
        auto& c = m_cap[id];
        if (trig == SS_TRIG_SHIFT) c.onceMask |= (1u << 0);
        else if (trig == SS_TRIG_GEARSLIDE) c.onceMask |= (1u << 1);
        else if (trig == SS_TRIG_AIR_PURGE) c.onceMask |= (1u << 2);
        else if (trig == SS_TRIG_TURBOBOV) c.onceMask |= (1u << 3);
        else if (trig == SS_TRIG_TURBOWASTEGATE) c.onceMask |= (1u << 4);
        else if (trig == SS_TRIG_TURBOBACKFIRE) c.onceMask |= (1u << 5);
        else if (trig == SS_TRIG_BREAK) c.onceMask |= (1u << 6);
    }
    void trigOnce(ActorPtr, int t, int = 0) {}
    void trigOnce(int id, int t, int = 0) { recordTrig(id, t); }
    void trigStart(ActorPtr, int, int = 0) {}
    void trigStart(int id, int t, int = 0) {
        if (t == SS_TRIG_TURBOBOV || t == SS_TRIG_TURBOWASTEGATE || t == SS_TRIG_TURBOBACKFIRE || t == SS_TRIG_SHIFT)
            recordTrig(id, t);
    }
    void trigStop(ActorPtr, int, int = 0) {}
    void trigStop(int id, int t, int = 0) { if (id > 0 && t == SS_TRIG_PUMP) { std::lock_guard<std::mutex> lk(m_mtx); m_cap[id].pumpWork = 0.0f; } }
    void trigToggle(ActorPtr, int, int = 0) {}
    void trigKill(int, int, int = 0) {}
    void trigKill(ActorPtr, int, int = 0) {}
    void modulate(ActorPtr, int, float, int = 0) {}
    void modulate(int id, int m, float v, int = 0) {
        if (id <= 0) return;
        std::lock_guard<std::mutex> lk(m_mtx);
        auto& c = m_cap[id];
        if (m == SS_MOD_PUMP) c.pumpWork = std::max(c.pumpWork, v);
        else if (m == SS_MOD_CREAK) c.creakVal = std::max(c.creakVal, v);
        else if (m == SS_MOD_BREAK) c.breakVal = std::max(c.breakVal, v);
    }
    bool getTrigState(int, int, int = 0) { return false; }
    bool getTrigState(ActorPtr, int, int = 0) { return false; }
    void setCamera(Ogre::Vector3, Ogre::Vector3, Ogre::Vector3, Ogre::Vector3) {}
    void setEnabled(bool) {}
    void removeInstance(SoundScriptInstancePtr) {}
    ActorSoundCapture consume(int id) {
        std::lock_guard<std::mutex> lk(m_mtx);
        auto it = m_cap.find(id);
        if (it == m_cap.end()) return ActorSoundCapture{};
        ActorSoundCapture res = it->second;
        it->second = ActorSoundCapture{};
        return res;
    }
    void eraseActor(int id) { std::lock_guard<std::mutex> lk(m_mtx); m_cap.erase(id); }
};
}
#define SOUND_PLAY_ONCE(a, s) do { if (RoR::App::GetSoundScriptManager()) RoR::App::GetSoundScriptManager()->trigOnce((a), (s)); } while(0)
#define SOUND_START(a, s)     do { if (RoR::App::GetSoundScriptManager()) RoR::App::GetSoundScriptManager()->trigStart((a), (s)); } while(0)
#define SOUND_STOP(a, s)      do { if (RoR::App::GetSoundScriptManager()) RoR::App::GetSoundScriptManager()->trigStop((a), (s)); } while(0)
#define SOUND_KILL(a, s)      ((void)0)
#define SOUND_MODULATE(a, s, v) do { if (RoR::App::GetSoundScriptManager()) RoR::App::GetSoundScriptManager()->modulate((a), (s), (float)(v)); } while(0)
#define SOUND_RESTART_ONCE(a, s) SOUND_PLAY_ONCE(a, s)
