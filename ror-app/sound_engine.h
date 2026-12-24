#include <chrono>
/*
    This file is part of RoR Android (Android port of Rigs of Rods).
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2013-2026 Petr Ohlidal & Rigs of Rods Contributors
    Copyright 2025-2026 RoR Android Contributors
    Modified / ported for Android (C++17 / OpenGL ES 2.0 / NDK), 2025-2026.

    RoR Android is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    RoR Android is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with RoR Android. If not, see <https://www.gnu.org/licenses/>.
*/

// sound_engine.h — звуковая подсистема на базе AAudio + RoR .soundscript парсер/микшер 1-в-1 с SoundScriptManager.cpp
#pragma once

#include "mods.h"
#include "mini_rig.h"
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <android/asset_manager.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include <string>
#include <vector>

namespace sound {

inline std::string LowerStr(std::string s)
{
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

inline std::string TrimStr(const std::string& s)
{
    size_t a = 0;
    while (a < s.size() && (unsigned char)s[a] <= ' ') a++;
    size_t b = s.size();
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return s.substr(a, b - a);
}

enum TriggerType
{
    TRIG_NONE = -1,
    TRIG_ENGINE = 0,
    TRIG_HORN,
    TRIG_BRAKE,
    TRIG_STARTER,
    TRIG_ALWAYSON,
    TRIG_SHIFT,
    TRIG_GEARSLIDE,
    TRIG_CREAK,
    TRIG_BREAK,
    TRIG_SCREETCH,
    TRIG_PARK,
    TRIG_REVERSE_GEAR,
    TRIG_TURN_SIGNAL,
    TRIG_ALB_ACTIVE,
    TRIG_TC_ACTIVE,
    TRIG_TURBOBOV,
    TRIG_TURBOWASTEGATE,
    TRIG_TURBOBACKFIRE,
    TRIG_AIR,
    TRIG_AIR_PURGE,
    TRIG_PUMP,
    TRIG_IGNITION,
    TRIG_AEROENGINE1, TRIG_AEROENGINE2, TRIG_AEROENGINE3, TRIG_AEROENGINE4,
    TRIG_AEROENGINE5, TRIG_AEROENGINE6, TRIG_AEROENGINE7, TRIG_AEROENGINE8,
    TRIG_AFTERBURNER1, TRIG_AFTERBURNER2, TRIG_AFTERBURNER3, TRIG_AFTERBURNER4,
    TRIG_AFTERBURNER5, TRIG_AFTERBURNER6, TRIG_AFTERBURNER7, TRIG_AFTERBURNER8,
    TRIG_AOA,
    TRIG_MAX
};

enum ModType
{
    MOD_NONE = 0,
    MOD_ENGINE,
    MOD_TURBO,
    MOD_WHEELSPEED,
    MOD_INJECTOR,
    MOD_TORQUE,
    MOD_GEARBOX,
    MOD_CREAK,
    MOD_BREAK,
    MOD_SCREETCH,
    MOD_AIRSPEED,
    MOD_PUMP,
    MOD_AEROENGINE1, MOD_AEROENGINE2, MOD_AEROENGINE3, MOD_AEROENGINE4,
    MOD_AEROENGINE5, MOD_AEROENGINE6, MOD_AEROENGINE7, MOD_AEROENGINE8,
    MOD_THROTTLE1, MOD_THROTTLE2, MOD_THROTTLE3, MOD_THROTTLE4,
    MOD_THROTTLE5, MOD_THROTTLE6, MOD_THROTTLE7, MOD_THROTTLE8,
    MOD_MAX
};

struct WavClip
{
    int sampleRate = 44100;
    std::vector<int16_t> samples; // моно PCM16
};

inline bool DecodeWavPCM(const void* data, size_t size, WavClip& out)
{
    if (!data || size < 44) return false;
    const uint8_t* p = (const uint8_t*)data;
    if (std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0) return false;

    auto rd16 = [](const uint8_t* q) -> uint16_t { return (uint16_t)q[0] | ((uint16_t)q[1] << 8); };
    auto rd32 = [](const uint8_t* q) -> uint32_t { return (uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16) | ((uint32_t)q[3] << 24); };

    uint16_t audioFmt = 0, ch = 0, bps = 0;
    uint32_t sr = 0;
    const uint8_t* pcmPtr = nullptr;
    uint32_t pcmBytes = 0;

    size_t pos = 12;
    while (pos + 8 <= size)
    {
        const uint8_t* cid = p + pos;
        uint32_t clen = rd32(p + pos + 4);
        size_t dpos = pos + 8;
        if (dpos + clen > size) clen = (uint32_t)(size - dpos);

        if (std::memcmp(cid, "fmt ", 4) == 0 && clen >= 16)
        {
            audioFmt = rd16(p + dpos);
            ch = rd16(p + dpos + 2);
            sr = rd32(p + dpos + 4);
            bps = rd16(p + dpos + 14);
        }
        else if (std::memcmp(cid, "data", 4) == 0)
        {
            pcmPtr = p + dpos;
            pcmBytes = clen;
        }
        pos = dpos + clen + (clen & 1u);
    }

    if (audioFmt != 1 || !pcmPtr || pcmBytes == 0 || (ch != 1 && ch != 2) || (bps != 8 && bps != 16) || sr < 2000 || sr > 192000)
        return false;

    size_t frameBytes = (size_t)ch * (bps / 8);
    size_t numFrames = pcmBytes / frameBytes;
    if (numFrames == 0) return false;

    out.sampleRate = (int)sr;
    out.samples.resize(numFrames);
    for (size_t i = 0; i < numFrames; i++)
    {
        const uint8_t* fp = pcmPtr + i * frameBytes;
        int sum = 0;
        for (int c = 0; c < ch; c++)
        {
            if (bps == 8)
                sum += ((int)fp[c] - 128) * 256;
            else
            {
                int16_t v = (int16_t)((uint16_t)fp[c * 2] | ((uint16_t)fp[c * 2 + 1] << 8));
                sum += (int)v;
            }
        }
        out.samples[i] = (int16_t)(sum / ch);
    }
    return true;
}

struct SoundScriptTemplate
{
    std::string name;
    TriggerType trig = TRIG_NONE;
    ModType gainSrc = MOD_NONE;
    ModType pitchSrc = MOD_NONE;
    float gainOff = 0.0f, gainMult = 1.0f, gainSq = 0.0f;
    float pitchOff = 0.0f, pitchMult = 1.0f, pitchSq = 0.0f;

    bool hasStart = false, hasStop = false;
    std::string startName, stopName;
    float startPitch = 0.0f, stopPitch = 0.0f;

    struct Layer { float refPitch = 0.0f; std::string file; };
    std::vector<Layer> layers;
    bool unpitchable = false;
};

inline TriggerType ParseTriggerName(const std::string& s)
{
    std::string l = LowerStr(s);
    if (l == "engine") return TRIG_ENGINE;
    if (l == "horn") return TRIG_HORN;
    if (l == "brake") return TRIG_BRAKE;
    if (l == "starter") return TRIG_STARTER;
    if (l == "always_on") return TRIG_ALWAYSON;
    if (l == "shift") return TRIG_SHIFT;
    if (l == "gear_slide") return TRIG_GEARSLIDE;
    if (l == "creak") return TRIG_CREAK;
    if (l == "break") return TRIG_BREAK;
    if (l == "screetch") return TRIG_SCREETCH;
    if (l == "parking_brake") return TRIG_PARK;
    if (l == "reverse_gear") return TRIG_REVERSE_GEAR;
    if (l == "turn_signal") return TRIG_TURN_SIGNAL;
    if (l == "antilock") return TRIG_ALB_ACTIVE;
    if (l == "tractioncontrol") return TRIG_TC_ACTIVE;
    if (l == "turbo_bov") return TRIG_TURBOBOV;
    if (l == "turbo_waste_gate") return TRIG_TURBOWASTEGATE;
    if (l == "turbo_back_fire") return TRIG_TURBOBACKFIRE;
    if (l == "air") return TRIG_AIR;
    if (l == "air_purge") return TRIG_AIR_PURGE;
    if (l == "pump") return TRIG_PUMP;
    if (l == "ignition") return TRIG_IGNITION;
    if (l == "aoa_horn") return TRIG_AOA;
    for (int i = 1; i <= 8; i++)
    {
        if (l == "aeroengine" + std::to_string(i)) return (TriggerType)(TRIG_AEROENGINE1 + (i - 1));
        if (l == "afterburner" + std::to_string(i)) return (TriggerType)(TRIG_AFTERBURNER1 + (i - 1));
    }
    return TRIG_NONE;
}

inline ModType ParseModName(const std::string& s)
{
    std::string l = LowerStr(s);
    if (l == "engine_rpm") return MOD_ENGINE;
    if (l == "turbo_rpm") return MOD_TURBO;
    if (l == "wheel_speed_kmph") return MOD_WHEELSPEED;
    if (l == "injector_ratio") return MOD_INJECTOR;
    if (l == "torque_nm") return MOD_TORQUE;
    if (l == "gearbox_rpm") return MOD_GEARBOX;
    if (l == "creak") return MOD_CREAK;
    if (l == "break") return MOD_BREAK;
    if (l == "screetch") return MOD_SCREETCH;
    if (l == "air_speed_knots") return MOD_AIRSPEED;
    if (l == "pump_rpm") return MOD_PUMP;
    for (int i = 1; i <= 8; i++)
    {
        if (l == "aeroengine" + std::to_string(i) + "_rpm") return (ModType)(MOD_AEROENGINE1 + (i - 1));
        if (l == "aeroengine" + std::to_string(i) + "_throttle") return (ModType)(MOD_THROTTLE1 + (i - 1));
    }
    return MOD_NONE;
}

inline void ParseSoundScript(const std::string& script, std::map<std::string, SoundScriptTemplate>& out)
{
    std::istringstream iss(script);
    std::string rawLine;
    bool inBlock = false;
    bool waitOpen = false;
    SoundScriptTemplate cur;

    while (std::getline(iss, rawLine))
    {
        size_t cmt = rawLine.find("//");
        if (cmt != std::string::npos) rawLine.resize(cmt);
        std::string t = TrimStr(rawLine);
        if (t.empty()) continue;

        if (!inBlock && !waitOpen)
        {
            size_t ob = t.find('{');
            cur = SoundScriptTemplate();
            if (ob != std::string::npos)
            {
                cur.name = TrimStr(t.substr(0, ob));
                inBlock = !cur.name.empty();
            }
            else
            {
                cur.name = t;
                waitOpen = !cur.name.empty();
            }
            continue;
        }
        if (waitOpen)
        {
            if (t[0] == '{') { waitOpen = false; inBlock = true; }
            continue;
        }
        if (t[0] == '}')
        {
            if (inBlock && cur.trig != TRIG_NONE)
                out[LowerStr(cur.name)] = cur;
            inBlock = false;
            continue;
        }

        std::istringstream lss(t);
        std::vector<std::string> vec;
        std::string tok;
        while (lss >> tok) vec.push_back(tok);
        if (vec.empty()) continue;
        std::string kw = LowerStr(vec[0]);
        auto parseP = [](const std::string& s) -> float {
            if (LowerStr(s) == "unpitched") return 0.0f;
            return (float)std::atof(s.c_str());
        };

        if (kw == "trigger_source" && vec.size() >= 2)
            cur.trig = ParseTriggerName(vec[1]);
        else if (kw == "pitch_source" && vec.size() >= 2)
            cur.pitchSrc = ParseModName(vec[1]);
        else if (kw == "gain_source" && vec.size() >= 2)
            cur.gainSrc = ParseModName(vec[1]);
        else if (kw == "pitch_factors" && vec.size() >= 3)
        {
            cur.pitchOff = (float)std::atof(vec[1].c_str());
            cur.pitchMult = (float)std::atof(vec[2].c_str());
            if (vec.size() >= 4) cur.pitchSq = (float)std::atof(vec[3].c_str());
        }
        else if (kw == "gain_factors" && vec.size() >= 3)
        {
            cur.gainOff = (float)std::atof(vec[1].c_str());
            cur.gainMult = (float)std::atof(vec[2].c_str());
            if (vec.size() >= 4) cur.gainSq = (float)std::atof(vec[3].c_str());
        }
        else if (kw == "start_sound" && vec.size() >= 3)
        {
            cur.hasStart = true;
            cur.startPitch = parseP(vec[1]);
            cur.startName = vec[2];
        }
        else if (kw == "stop_sound" && vec.size() >= 3)
        {
            cur.hasStop = true;
            cur.stopPitch = parseP(vec[1]);
            cur.stopName = vec[2];
        }
        else if (kw == "sound" && vec.size() >= 3 && cur.layers.size() < 16)
        {
            float p = parseP(vec[1]);
            if (p <= 0.0f) cur.unpitchable = true;
            if (!cur.layers.empty() && !cur.unpitchable && p <= cur.layers.back().refPitch) continue;
            cur.layers.push_back({p, vec[2]});
        }
    }
}

class SoundEngine
{
public:
    struct Voice
    {
        int actorId = -1;
        std::shared_ptr<const WavClip> clip;
        double phase = 0.0;
        double phaseInc = 1.0;
        double curPhaseInc = 1.0;
        float gainL = 0.0f, gainR = 0.0f;
        float curGainL = 0.0f, curGainR = 0.0f;
        bool loop = false;
        bool playing = false;
    };

    struct ScriptInst
    {
        SoundScriptTemplate tmpl;
        int startVoice = -1;
        int stopVoice = -1;
        std::vector<int> layerVoices;
        float startPG = 1.0f, stopPG = 1.0f;
        std::vector<float> layerPG;
        float startPitch = 1.0f, stopPitch = 1.0f;
        std::vector<float> layerPitch;
        float lastGain = 1.0f;
        bool trigActive = false;
    };

    struct ActorAudio
    {
        int id = -1;
        std::vector<ScriptInst> insts;
        bool trigState[TRIG_MAX]{};
        float distGain = 1.0f;
        float pan = 0.0f; // -1 left .. +1 right
    };

    ~SoundEngine() { shutdown(); }

    void init(AAssetManager* mgr)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (assetMgr_ == mgr && slPlayerObj_) return;
        assetMgr_ = mgr;
        if (assetMgr_ && baseTemplates_.empty())
        {
            std::string txt;
            if (readAssetFile("sounds/defaults.soundscript", txt))
                ParseSoundScript(txt, baseTemplates_);
        }
        if (assetMgr_ && !menuMusicClip_)
        {
            std::string mraw;
            if (readAssetFile("sounds/main_menu_tune.wav", mraw))
            {
                auto clip = std::make_shared<WavClip>();
                if (DecodeWavPCM(mraw.data(), mraw.size(), *clip))
                {
                    menuMusicClip_ = clip;
                    menuMusicVoice_.clip = clip;
                    menuMusicVoice_.phase = 0.0;
                    menuMusicVoice_.phaseInc = (double)clip->sampleRate / (double)outSampleRate_;
                    menuMusicVoice_.curPhaseInc = menuMusicVoice_.phaseInc;
                    menuMusicVoice_.gainL = menuMusicVoice_.gainR = 0.24f;
                    menuMusicVoice_.curGainL = menuMusicVoice_.curGainR = 0.24f;
                    menuMusicVoice_.loop = true;
                    menuMusicVoice_.playing = true;
                }
            }
        }
        { std::lock_guard<std::mutex> slk(streamMtx_); if (!slPlayerObj_ || !streamOk_.load()) openStream(); }
    }

    static int64_t nowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    void closeStreamLocked()
    {
        shuttingDown_.store(true);
        streamOk_.store(false);
        SLObjectItf player = slPlayerObj_; slPlayerObj_ = nullptr;
        SLObjectItf mixObj = slOutputMixObj_; slOutputMixObj_ = nullptr;
        SLObjectItf engObj = slEngineObj_; slEngineObj_ = nullptr;
        SLPlayItf playItf = slPlayerPlay_; slPlayerPlay_ = nullptr;
        SLAndroidSimpleBufferQueueItf bqItf = slBufferQueue_; slBufferQueue_ = nullptr;
        slEngine_ = nullptr;
        if (playItf) (*playItf)->SetPlayState(playItf, SL_PLAYSTATE_STOPPED);
        if (bqItf) (*bqItf)->Clear(bqItf);
        if (player) (*player)->Destroy(player);
        if (mixObj) (*mixObj)->Destroy(mixObj);
        if (engObj) (*engObj)->Destroy(engObj);
    }

    void closeStream()
    {
        std::lock_guard<std::mutex> slk(streamMtx_);
        closeStreamLocked();
    }

    void reopenStream()
    {
        std::lock_guard<std::mutex> slk(streamMtx_);
        closeStreamLocked();
        if (!paused_.load()) openStream();
    }

    void ensureStreamAlive()
    {
        if (paused_.load() || !enabled_.load() || !assetMgr_) return;
        int64_t t = nowMs();
        bool ok = streamOk_.load();
        int64_t lastCb = lastCbMs_.load();
        if (ok && (t - lastCb) < 1500) return;
        int64_t prevTry = lastOpenAttemptMs_.load();
        if ((t - prevTry) < 1200) return;
        if (!lastOpenAttemptMs_.compare_exchange_strong(prevTry, t)) return;
        reopenStream();
    }

    void shutdown()
    {
        closeStream();
        std::lock_guard<std::mutex> lk(mtx_);
        actors_.clear();
        voices_.clear();
    }

    void setEnabled(bool en)
    {
        enabled_.store(en);
        if (en && !paused_.load()) ensureStreamAlive();
    }

    void setPaused(bool p)
    {
        bool prev = paused_.exchange(p);
        if (p)
        {
            std::lock_guard<std::mutex> slk(streamMtx_);
            if (slPlayerPlay_) (*slPlayerPlay_)->SetPlayState(slPlayerPlay_, SL_PLAYSTATE_PAUSED);
        }
        else
        {
            bool needReopen = prev || !streamOk_.load();
            if (!needReopen)
            {
                std::lock_guard<std::mutex> slk(streamMtx_);
                SLuint32 st = SL_PLAYSTATE_STOPPED;
                if (!slPlayerPlay_ || (*slPlayerPlay_)->GetPlayState(slPlayerPlay_, &st) != SL_RESULT_SUCCESS || st != SL_PLAYSTATE_PLAYING)
                    needReopen = true;
            }
            if (needReopen)
            {
                lastOpenAttemptMs_.store(nowMs());
                reopenStream();
            }
        }
    }

    void setDriveActive(bool act)
    {
        driveActive_.store(act);
        if (!paused_.load() && enabled_.load()) ensureStreamAlive();
    }

    void setEngineVolume(float v)
    {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        engineVol_.store(v);
    }
    void setImpactVolume(float v)
    {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        impactVol_.store(v);
    }
    void setMenuMusicEnabled(bool en)
    {
        menuMusicEnabled_.store(en);
    }

    int registerActor(const ModEntry& entry, const mini::RigModel& model)
    {
        std::map<std::string, SoundScriptTemplate> modTemplates;
        {
            std::vector<std::string> scripts;
            ReadModSoundScripts(entry, scripts);
            for (const std::string& sc : scripts) ParseSoundScript(sc, modTemplates);
        }

        // Собираем список имён скриптов: сначала звуки из .truck, затем дефолтные RoR для недостающих триггеров
        std::vector<std::string> names;
        bool hasTrig[TRIG_MAX]{};
        auto findTmpl = [&](const std::string& tname) -> const SoundScriptTemplate* {
            std::string k = LowerStr(tname);
            auto it = modTemplates.find(k);
            if (it != modTemplates.end()) return &it->second;
            auto it2 = baseTemplates_.find(k);
            if (it2 != baseTemplates_.end()) return &it2->second;
            return nullptr;
        };

        for (const auto& ss : model.soundsources)
        {
            names.push_back(ss.template_name);
            if (const SoundScriptTemplate* t = findTmpl(ss.template_name))
                if (t->trig >= 0 && t->trig < TRIG_MAX) hasTrig[t->trig] = true;
        }

        if (!model.disable_default_sounds)
        {
            auto addDef = [&](TriggerType tr, const char* nm) {
                if (!hasTrig[tr]) { names.push_back(nm); hasTrig[tr] = true; }
            };
            if (model.engine.present)
            {
                if (model.engine.type == 't')
                {
                    if (!hasTrig[TRIG_ENGINE])
                    {
                        names.push_back("tracks/default_diesel");
                        names.push_back("tracks/default_force");
                        hasTrig[TRIG_ENGINE] = true;
                    }
                    addDef(TRIG_BRAKE, "tracks/default_brakes");
                    addDef(TRIG_PARK, "tracks/default_parkbrakes");
                    addDef(TRIG_REVERSE_GEAR, "tracks/default_reverse_beep");
                }
                else if (model.engine.type == 'c')
                {
                    addDef(TRIG_ENGINE, "tracks/default_car");
                }
                addDef(TRIG_STARTER, "tracks/default_starter");
                addDef(TRIG_SHIFT, "tracks/default_shift");
                addDef(TRIG_GEARSLIDE, "tracks/default_gearslide");
                addDef(TRIG_IGNITION, "tracks/default_ignition");
                addDef(TRIG_TURN_SIGNAL, "tracks/default_turn_signal");
                if (model.engine.type == 't') addDef(TRIG_AIR_PURGE, "tracks/default_air_purge");
            }
            if (!model.command_pairs.empty()) addDef(TRIG_PUMP, "tracks/default_pump");
            if (model.is_police) addDef(TRIG_HORN, "tracks/default_police");
            else addDef(TRIG_HORN, "tracks/default_horn");
            if (model.alb_on) addDef(TRIG_ALB_ACTIVE, "tracks/default_antilock");
            if (model.tc_on) addDef(TRIG_TC_ACTIVE, "tracks/default_tractioncontrol");
            if (model.wheels > 0) addDef(TRIG_SCREETCH, "tracks/default_screetch");
            addDef(TRIG_BREAK, "tracks/default_break");
            addDef(TRIG_CREAK, "tracks/default_creak");
            addDef(TRIG_PARK, "tracks/default_parkbrakes");

            if (!model.screwprops.empty() && !model.engine.present)
            {
                addDef(TRIG_ENGINE, (model.dry_mass + model.cargo_mass > 50000.0f)
                    ? "tracks/default_marine_large" : "tracks/default_marine_small");
            }
            int aeroIdx = 0;
            for (const auto& ap : model.aeroprops)
            {
                if (aeroIdx >= 8) break;
                std::string is = std::to_string(aeroIdx + 1);
                const char* pfx = ap.is_piston ? "tracks/default_pistonprop_" : "tracks/default_turboprop_";
                names.push_back(std::string(pfx) + "start" + is);
                names.push_back(std::string(pfx) + "lopower" + is);
                names.push_back(std::string(pfx) + "hipower" + is);
                aeroIdx++;
            }
            for (const auto& tj : model.turbojets)
            {
                if (aeroIdx >= 8) break;
                std::string is = std::to_string(aeroIdx + 1);
                names.push_back("tracks/default_turbojet_start" + is);
                names.push_back("tracks/default_turbojet_lopower" + is);
                names.push_back("tracks/default_turbojet_hipower" + is);
                if (tj.wet_thrust > 0.0f) names.push_back("tracks/default_turbojet_afterburner" + is);
                aeroIdx++;
            }
            if (aeroIdx > 0 || !model.wings.empty())
                addDef(TRIG_AOA, "tracks/default_aoa_warning");
        }

        // Предзагружаем WAV вне аудио-потока
        struct PendingInst { SoundScriptTemplate tmpl; std::shared_ptr<const WavClip> startC, stopC; std::vector<std::shared_ptr<const WavClip>> layerC; };
        std::vector<PendingInst> prepared;
        for (const std::string& nm : names)
        {
            const SoundScriptTemplate* tp = findTmpl(nm);
            if (!tp || tp->trig == TRIG_NONE) continue;
            PendingInst pi;
            pi.tmpl = *tp;
            if (tp->hasStart) pi.startC = loadWav(entry, tp->startName);
            if (tp->hasStop)  pi.stopC  = loadWav(entry, tp->stopName);
            for (const auto& ly : tp->layers)
                pi.layerC.push_back(loadWav(entry, ly.file));
            prepared.push_back(std::move(pi));
        }

        std::lock_guard<std::mutex> lk(mtx_);
        int id = nextActorId_++;
        ActorAudio aa;
        aa.id = id;
        for (auto& pi : prepared)
        {
            ScriptInst si;
            si.tmpl = pi.tmpl;
            if (pi.startC) si.startVoice = allocVoiceLocked(id, pi.startC, false);
            if (pi.stopC)  si.stopVoice  = allocVoiceLocked(id, pi.stopC, false);
            si.layerVoices.assign(pi.layerC.size(), -1);
            si.layerPG.assign(pi.layerC.size(), 1.0f);
            si.layerPitch.assign(pi.layerC.size(), 1.0f);
            for (size_t i = 0; i < pi.layerC.size(); i++)
                if (pi.layerC[i]) si.layerVoices[i] = allocVoiceLocked(id, pi.layerC[i], true);

            applyInstPitch(si, 0.0f);
            applyInstGain(si, aa, 1.0f);
            if (si.tmpl.trig == TRIG_ALWAYSON)
            {
                aa.trigState[TRIG_ALWAYSON] = true;
                startInstLocked(si);
            }
            aa.insts.push_back(std::move(si));
        }
        actors_.push_back(std::move(aa));
        CloseModZipCache();
        return id;
    }

    void unregisterActor(int actorId)
    {
        if (actorId < 0) return;
        std::lock_guard<std::mutex> lk(mtx_);
        for (size_t i = 0; i < actors_.size(); i++)
        {
            if (actors_[i].id == actorId)
            {
                actors_.erase(actors_.begin() + i);
                break;
            }
        }
        for (Voice& v : voices_)
        {
            if (v.actorId == actorId)
            {
                v.playing = false;
                v.actorId = -1;
                v.clip.reset();
            }
        }
    }

    static constexpr int kTerrainAudioId = -100;
    struct TerrSoundSpec { float x = 0, y = 0, z = 0; std::string name; };
    struct TerrVoice { int voiceIdx = -1; float x = 0, y = 0, z = 0; float baseGain = 0.6f; };
    std::vector<TerrVoice> terrVoices_;

    void clearTerrainSounds()
    {
        std::lock_guard<std::mutex> lk(mtx_);
        terrVoices_.clear();
        for (Voice& v : voices_)
        {
            if (v.actorId == kTerrainAudioId)
            {
                v.playing = false;
                v.actorId = -1;
                v.clip.reset();
            }
        }
    }

    void registerTerrainSounds(const ModEntry& mapEntry, const std::vector<TerrSoundSpec>& specs)
    {
        clearTerrainSounds();
        if (specs.empty()) return;
        std::map<std::string, SoundScriptTemplate> tmpls;
        std::string defScr;
        if (readAssetFile("sounds/defaults.soundscript", defScr)) ParseSoundScript(defScr, tmpls);
        std::vector<std::string> modScr;
        ReadModSoundScripts(mapEntry, modScr);
        for (const std::string& sc : modScr) ParseSoundScript(sc, tmpls);

        std::lock_guard<std::mutex> lk(mtx_);
        int added = 0;
        for (const auto& sp : specs)
        {
            if (added >= 8) break;
            std::string key = LowerStr(sp.name);
            std::string wavFile;
            float baseGain = 0.55f;
            auto it = tmpls.find(key);
            if (it != tmpls.end())
            {
                if (!it->second.layers.empty()) wavFile = it->second.layers[0].file;
                else if (!it->second.startName.empty()) wavFile = it->second.startName;
                baseGain = std::max(0.15f, std::min(1.0f, it->second.gainMult * 0.55f));
            }
            else if (key.find(".wav") != std::string::npos)
            {
                wavFile = sp.name;
            }
            if (wavFile.empty()) continue;

            std::string raw;
            bool ok = ReadModAsset(mapEntry, wavFile, raw);
            if (!ok) ok = readAssetFile("sounds/" + wavFile, raw);
            if (!ok || raw.empty()) continue;
            auto clip = std::make_shared<WavClip>();
            if (!DecodeWavPCM(raw.data(), raw.size(), *clip) || clip->samples.empty()) continue;

            int vi = allocVoiceLocked(kTerrainAudioId, clip, true);
            voices_[vi].gainL = voices_[vi].gainR = 0.0f;
            voices_[vi].curGainL = voices_[vi].curGainR = 0.0f;
            voices_[vi].playing = true;
            terrVoices_.push_back({vi, sp.x, sp.y, sp.z, baseGain});
            added++;
        }
    }

    void updateTerrainSounds(float cx, float cy, float cz, float rx, float rz)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (terrVoices_.empty()) return;
        float master = enabled_ && !paused_ ? (0.45f * impactVol_) : 0.0f;
        for (const auto& tv : terrVoices_)
        {
            if (tv.voiceIdx < 0 || tv.voiceIdx >= (int)voices_.size()) continue;
            Voice& v = voices_[tv.voiceIdx];
            if (v.actorId != kTerrainAudioId || !v.playing) continue;
            float dx = tv.x - cx, dy = tv.y - cy, dz = tv.z - cz;
            float d2 = dx*dx + dy*dy + dz*dz;
            if (d2 > 140.0f * 140.0f || master <= 0.001f)
            {
                v.gainL = v.gainR = 0.0f;
                continue;
            }
            float d = std::sqrt(d2);
            float att = tv.baseGain * master / (1.0f + std::max(0.0f, d - 3.0f) * 0.07f);
            float pan = (d > 0.5f) ? std::max(-0.85f, std::min(0.85f, (dx * rx + dz * rz) / d)) : 0.0f;
            v.gainL = att * (1.0f - std::max(0.0f, pan) * 0.65f);
            v.gainR = att * (1.0f + std::min(0.0f, pan) * 0.65f);
        }
    }

    void setActorSpatial(int actorId, float distToCam, float pan)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        ActorAudio* aa = findActorLocked(actorId);
        if (!aa) return;
        aa->distGain = 1.0f / (1.0f + std::max(0.0f, distToCam - 4.0f) * 0.08f);
        aa->pan = std::max(-0.85f, std::min(0.85f, pan));
    }

    void trigStart(int actorId, TriggerType trig)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        ActorAudio* aa = findActorLocked(actorId);
        if (!aa || trig < 0 || trig >= TRIG_MAX || aa->trigState[trig]) return;
        aa->trigState[trig] = true;
        for (ScriptInst& si : aa->insts)
            if (si.tmpl.trig == trig) startInstLocked(si);
    }

    void trigStop(int actorId, TriggerType trig)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        ActorAudio* aa = findActorLocked(actorId);
        if (!aa || trig < 0 || trig >= TRIG_MAX || !aa->trigState[trig]) return;
        aa->trigState[trig] = false;
        for (ScriptInst& si : aa->insts)
            if (si.tmpl.trig == trig) stopInstLocked(si);
    }

    void trigOnce(int actorId, TriggerType trig, bool restart = false)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        ActorAudio* aa = findActorLocked(actorId);
        if (!aa || trig < 0 || trig >= TRIG_MAX) return;
        for (ScriptInst& si : aa->insts)
        {
            if (si.tmpl.trig != trig) continue;
            auto fire = [&](int vi) {
                if (vi < 0 || vi >= (int)voices_.size()) return;
                Voice& v = voices_[vi];
                if (!restart && v.playing) return;
                v.loop = false;
                v.phase = 0.0;
                v.playing = true;
            };
            fire(si.startVoice);
            for (int vi : si.layerVoices) fire(vi);
            fire(si.stopVoice);
        }
    }

    struct FrameAudioCmd
    {
        float dist = 0.0f, pan = 0.0f;
        bool starter = false, engine = false, ignition = false, rev = false;
        bool hasEng = false;
        float rpm = 0.0f, inj = 0.0f, torque = 0.0f, turbo = 0.0f;
        bool shiftOnce = false, gearSlideOnce = false, airPurgeOnce = false;
        bool bovOnce = false, wgOnce = false, backfireOnce = false;
        float pumpVal = 0.0f;
        float airKts = 0.0f, wheelKmh = 0.0f;
        bool park = false, hasParkEvt = false;
        bool brake = false, hasBrakeEvt = false;
        bool alb = false, tc = false, horn = false, turnSignal = false;
        float screechVal = -1.0f;
        float creakVal = 0.0f, breakVal = 0.0f;
        bool isBoat = false;
        float boatThrottle = 0.0f;
        int numAero = 0;
        bool aeroIgn[8]{};
        bool aeroAb[8]{};
        float aeroRpm[8]{};
        float aeroThr[8]{};
    };

    void applyActorFrame(int actorId, const FrameAudioCmd& c)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        ActorAudio* aa = findActorLocked(actorId);
        if (!aa) return;

        float sDist = std::isfinite(c.dist) ? c.dist : 0.0f;
        float sPan  = std::isfinite(c.pan)  ? c.pan  : 0.0f;
        aa->distGain = 1.0f / (1.0f + std::max(0.0f, sDist - 4.0f) * 0.08f);
        aa->pan = std::max(-0.85f, std::min(0.85f, sPan));

        auto setTrig = [&](TriggerType tr, bool on) {
            if (tr < 0 || tr >= TRIG_MAX || aa->trigState[tr] == on) return;
            aa->trigState[tr] = on;
            for (ScriptInst& si : aa->insts)
                if (si.tmpl.trig == tr) { if (on) startInstLocked(si); else stopInstLocked(si); }
        };
        auto fireOnce = [&](TriggerType tr, bool restart) {
            for (ScriptInst& si : aa->insts)
            {
                if (si.tmpl.trig != tr) continue;
                if (si.startVoice >= 0 && si.startVoice < (int)voices_.size()) {
                    Voice& v = voices_[si.startVoice];
                    if (!restart && v.playing) continue; // exact RoR SoundScriptInstance::runOnce()
                    v.loop = false; v.phase = 0.0; v.playing = true;
                }
                for (int vi : si.layerVoices) {
                    if (vi < 0 || vi >= (int)voices_.size()) continue;
                    Voice& v = voices_[vi];
                    if (!restart && v.playing) continue;
                    v.loop = false; v.phase = 0.0; v.playing = true;
                }
            }
        };
        auto modVal = [&](ModType mod, float value) {
            if (!std::isfinite(value)) value = 0.0f;
            for (ScriptInst& si : aa->insts)
            {
                if (si.tmpl.gainSrc == mod)
                {
                    float g = value * value * si.tmpl.gainSq + value * si.tmpl.gainMult + si.tmpl.gainOff;
                    applyInstGain(si, *aa, std::max(0.0f, std::min(1.0f, g)));
                }
                if (si.tmpl.pitchSrc == mod)
                {
                    float p = value * value * si.tmpl.pitchSq + value * si.tmpl.pitchMult + si.tmpl.pitchOff;
                    applyInstPitch(si, std::max(0.0f, p));
                    applyInstGain(si, *aa, si.lastGain);
                }
            }
        };

        setTrig(TRIG_IGNITION, c.ignition);
        setTrig(TRIG_STARTER, c.starter);
        if (c.isBoat && !c.hasEng)
        {
            setTrig(TRIG_ENGINE, true);
            modVal(MOD_ENGINE, (0.5f + std::fabs(c.boatThrottle) * 0.5f) * 100.0f);
        }
        else
        {
            setTrig(TRIG_ENGINE, c.engine);
        }
        for (int ai = 0; ai < c.numAero && ai < 8; ai++)
        {
            setTrig((TriggerType)(TRIG_AEROENGINE1 + ai), c.aeroIgn[ai]);
            setTrig((TriggerType)(TRIG_AFTERBURNER1 + ai), c.aeroAb[ai]);
            modVal((ModType)(MOD_AEROENGINE1 + ai), c.aeroIgn[ai] ? c.aeroRpm[ai] : 0.0f);
            modVal((ModType)(MOD_THROTTLE1 + ai), c.aeroIgn[ai] ? c.aeroThr[ai] : 0.0f);
        }
        if (c.hasEng)
        {
            modVal(MOD_ENGINE, c.rpm);
            modVal(MOD_INJECTOR, c.inj);
            modVal(MOD_TORQUE, c.torque);
            modVal(MOD_TURBO, c.turbo);
            if (c.shiftOnce) fireOnce(TRIG_SHIFT, false);
            if (c.gearSlideOnce) fireOnce(TRIG_GEARSLIDE, false);
            if (c.airPurgeOnce) fireOnce(TRIG_AIR_PURGE, false);
            if (c.bovOnce) fireOnce(TRIG_TURBOBOV, false);
            if (c.wgOnce) fireOnce(TRIG_TURBOWASTEGATE, false);
            if (c.backfireOnce) fireOnce(TRIG_TURBOBACKFIRE, false);
            setTrig(TRIG_REVERSE_GEAR, c.rev);
        }
        if (c.pumpVal > 0.0f) { setTrig(TRIG_PUMP, true); modVal(MOD_PUMP, c.pumpVal); }
        else setTrig(TRIG_PUMP, false);
        modVal(MOD_AIRSPEED, c.airKts);
        modVal(MOD_WHEELSPEED, c.wheelKmh);
        if (c.hasParkEvt) setTrig(TRIG_PARK, c.park);
        if (c.hasBrakeEvt) setTrig(TRIG_BRAKE, c.brake);
        setTrig(TRIG_ALB_ACTIVE, c.alb);
        setTrig(TRIG_TC_ACTIVE, c.tc);
        setTrig(TRIG_HORN, c.horn);
        setTrig(TRIG_TURN_SIGNAL, c.turnSignal);
        if (c.screechVal > 0.0f) { modVal(MOD_SCREETCH, std::min(1.0f, c.screechVal)); fireOnce(TRIG_SCREETCH, false); }
        else { modVal(MOD_SCREETCH, 0.0f); setTrig(TRIG_SCREETCH, false); }
        float iv = impactVol_.load();
        if (iv > 0.005f) {
            if (c.breakVal > 0.0f) {
                float bNorm = (c.breakVal > 1.0f) ? std::min(0.45f, std::log10(c.breakVal) * 0.10f) : c.breakVal * 0.45f;
                for (ScriptInst& si : aa->insts) {
                    if (si.tmpl.trig == TRIG_BREAK) {
                        if (si.tmpl.pitchSrc == MOD_BREAK) applyInstPitch(si, 1.0f + bNorm);
                        applyInstGain(si, *aa, iv);
                    }
                }
                fireOnce(TRIG_BREAK, false); // never restart/layer while playing (RoR runOnce)
            }
            if (c.creakVal > 0.08f) {
                float cNorm = std::min(1.0f, c.creakVal);
                modVal(MOD_CREAK, cNorm);
                for (ScriptInst& si : aa->insts) {
                    if (si.tmpl.trig == TRIG_CREAK) applyInstGain(si, *aa, si.lastGain * iv);
                }
                fireOnce(TRIG_CREAK, false);
            }
        }
    }

    void modulate(int actorId, ModType mod, float value)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        ActorAudio* aa = findActorLocked(actorId);
        if (!aa || mod <= MOD_NONE || mod >= MOD_MAX) return;
        for (ScriptInst& si : aa->insts)
        {
            if (si.tmpl.gainSrc == mod)
            {
                float g = value * value * si.tmpl.gainSq + value * si.tmpl.gainMult + si.tmpl.gainOff;
                g = std::max(0.0f, std::min(1.0f, g));
                applyInstGain(si, *aa, g);
            }
            if (si.tmpl.pitchSrc == mod)
            {
                float p = value * value * si.tmpl.pitchSq + value * si.tmpl.pitchMult + si.tmpl.pitchOff;
                p = std::max(0.0f, p);
                applyInstPitch(si, p);
                applyInstGain(si, *aa, si.lastGain);
            }
        }
    }

private:
    AAssetManager* assetMgr_ = nullptr;
    SLObjectItf slEngineObj_ = nullptr;
    SLEngineItf slEngine_ = nullptr;
    SLObjectItf slOutputMixObj_ = nullptr;
    SLObjectItf slPlayerObj_ = nullptr;
    SLPlayItf slPlayerPlay_ = nullptr;
    SLAndroidSimpleBufferQueueItf slBufferQueue_ = nullptr;
    static constexpr int kBufFrames = 1024;
    int16_t slBufs_[2][kBufFrames * 2]{};
    int curSlBuf_ = 0;
    int outSampleRate_ = 44100;
    std::mutex streamMtx_;
    std::atomic<bool> shuttingDown_{false};
    std::atomic<bool> streamOk_{false};
    std::atomic<int64_t> lastCbMs_{0};
    std::atomic<int64_t> lastOpenAttemptMs_{0};
    std::atomic<bool> enabled_{true};
    std::atomic<bool> paused_{false};
    std::atomic<bool> driveActive_{false};
    std::atomic<bool> menuMusicEnabled_{true};
    std::atomic<float> engineVol_{1.0f};
    std::atomic<float> impactVol_{1.0f};
    std::chrono::steady_clock::time_point lastBreakSound_{};
    std::chrono::steady_clock::time_point lastCreakSound_{};
    std::shared_ptr<const WavClip> menuMusicClip_;
    Voice menuMusicVoice_;

    std::mutex mtx_;
    int nextActorId_ = 1;
    std::map<std::string, SoundScriptTemplate> baseTemplates_;
    std::map<std::string, std::shared_ptr<const WavClip>> baseWavCache_;
    std::vector<Voice> voices_;
    std::vector<ActorAudio> actors_;

    ActorAudio* findActorLocked(int id)
    {
        for (ActorAudio& a : actors_) if (a.id == id) return &a;
        return nullptr;
    }

    void silenceAll()
    {
        std::lock_guard<std::mutex> lk(mtx_);
        for (Voice& v : voices_) { v.curGainL = 0; v.curGainR = 0; }
    }

    bool readAssetFile(const std::string& path, std::string& out)
    {
        out.clear();
        if (!assetMgr_) return false;
        AAsset* a = AAssetManager_open(assetMgr_, path.c_str(), AASSET_MODE_BUFFER);
        if (!a) return false;
        off_t len = AAsset_getLength(a);
        if (len > 0)
        {
            out.resize((size_t)len);
            AAsset_read(a, &out[0], (size_t)len);
        }
        AAsset_close(a);
        return !out.empty();
    }

    std::shared_ptr<const WavClip> loadWav(const ModEntry& entry, const std::string& filename)
    {
        if (filename.empty()) return nullptr;
        std::string key = LowerStr(filename);
        std::string raw;
        if (ReadModAsset(entry, filename, raw))
        {
            auto clip = std::make_shared<WavClip>();
            if (DecodeWavPCM(raw.data(), raw.size(), *clip)) return clip;
        }
        auto it = baseWavCache_.find(key);
        if (it != baseWavCache_.end()) return it->second;

        std::shared_ptr<const WavClip> res;
        if (readAssetFile("sounds/" + filename, raw) || readAssetFile("sounds/" + key, raw))
        {
            auto clip = std::make_shared<WavClip>();
            if (DecodeWavPCM(raw.data(), raw.size(), *clip)) res = clip;
        }
        baseWavCache_[key] = res;
        return res;
    }

    int allocVoiceLocked(int actorId, const std::shared_ptr<const WavClip>& clip, bool loop)
    {
        for (size_t i = 0; i < voices_.size(); i++)
        {
            if (voices_[i].actorId == -1)
            {
                voices_[i] = Voice{actorId, clip, 0.0, (double)clip->sampleRate / outSampleRate_, (double)clip->sampleRate / outSampleRate_, 0, 0, 0, 0, loop, false};
                return (int)i;
            }
        }
        voices_.push_back(Voice{actorId, clip, 0.0, (double)clip->sampleRate / outSampleRate_, (double)clip->sampleRate / outSampleRate_, 0, 0, 0, 0, loop, false});
        return (int)voices_.size() - 1;
    }

    static float pitchgainCutoff(float srcP, float tgtP)
    {
        if (srcP <= 0.0f) return 1.0f;
        if (tgtP > srcP / 3.0f) return 1.0f;
        if (tgtP < srcP / 5.0f) return 0.0f;
        return (tgtP - srcP / 5.0f) / (srcP / 3.0f - srcP / 5.0f);
    }

    void applyInstPitch(ScriptInst& si, float value)
    {
        if (si.tmpl.hasStart)
        {
            si.startPG = pitchgainCutoff(si.tmpl.startPitch, value);
            if (si.startPG > 0.0f && si.tmpl.startPitch > 0.0f)
                si.startPitch = std::max(0.15f, std::min(4.0f, value / si.tmpl.startPitch));
            else si.startPitch = 1.0f;
        }
        if (si.tmpl.hasStop)
        {
            si.stopPG = pitchgainCutoff(si.tmpl.stopPitch, value);
            if (si.stopPG > 0.0f && si.tmpl.stopPitch > 0.0f)
                si.stopPitch = std::max(0.15f, std::min(4.0f, value / si.tmpl.stopPitch));
            else si.stopPitch = 1.0f;
        }
        int n = (int)si.tmpl.layers.size();
        if (n <= 0) return;

        int up = 0;
        for (; up < n; up++)
            if (si.tmpl.layers[up].refPitch > value) break;

        for (int i = 0; i < n; i++)
        {
            if (si.tmpl.layers[i].refPitch <= 0.0f) { si.layerPG[i] = 1.0f; si.layerPitch[i] = 1.0f; }
            else si.layerPG[i] = 0.0f;
        }
        if (up == 0)
        {
            float rp = si.tmpl.layers[0].refPitch;
            si.layerPG[0] = pitchgainCutoff(rp, value);
            if (rp > 0.0f) si.layerPitch[0] = std::max(0.15f, std::min(4.0f, value / rp));
        }
        else if (up == n)
        {
            float rp = si.tmpl.layers[n - 1].refPitch;
            si.layerPG[n - 1] = 1.0f;
            if (rp > 0.0f) si.layerPitch[n - 1] = std::max(0.15f, std::min(4.0f, value / rp));
        }
        else
        {
            int low = up - 1;
            float rpl = si.tmpl.layers[low].refPitch;
            float rpu = si.tmpl.layers[up].refPitch;
            if (rpl > 0.0f && rpu > rpl)
            {
                si.layerPG[low] = (rpu - value) / (rpu - rpl);
                si.layerPitch[low] = std::max(0.15f, std::min(4.0f, value / rpl));
            }
            if (rpu > 0.0f && rpu > rpl)
            {
                si.layerPG[up] = (value - rpl) / (rpu - rpl);
                si.layerPitch[up] = std::max(0.15f, std::min(4.0f, value / rpu));
            }
        }
    }

    void applyInstGain(ScriptInst& si, const ActorAudio& aa, float g)
    {
        si.lastGain = g;
        float catScale = (si.tmpl.trig == TRIG_BREAK || si.tmpl.trig == TRIG_CREAK) ? 1.0f : engineVol_.load();
        float baseG = g * aa.distGain * 0.72f * catScale;
        float panL = std::sqrt(0.5f * (1.0f - aa.pan));
        float panR = std::sqrt(0.5f * (1.0f + aa.pan));

        auto upd = [&](int vi, float pg, float pMul) {
            if (vi < 0 || vi >= (int)voices_.size()) return;
            Voice& v = voices_[vi];
            float tot = std::max(0.0f, std::min(1.5f, baseG * pg));
            v.gainL = tot * panL;
            v.gainR = tot * panR;
            if (v.clip) v.phaseInc = ((double)v.clip->sampleRate / (double)outSampleRate_) * (double)pMul;
        };
        upd(si.startVoice, si.startPG, si.startPitch);
        upd(si.stopVoice,  si.stopPG,  si.stopPitch);
        for (size_t i = 0; i < si.layerVoices.size(); i++)
            upd(si.layerVoices[i], si.layerPG[i], si.layerPitch[i]);
    }

    void startInstLocked(ScriptInst& si)
    {
        si.trigActive = true;
        if (si.startVoice >= 0 && si.startVoice < (int)voices_.size())
        {
            voices_[si.startVoice].phase = 0.0;
            voices_[si.startVoice].loop = false;
            voices_[si.startVoice].playing = true;
        }
        for (int vi : si.layerVoices)
        {
            if (vi >= 0 && vi < (int)voices_.size())
            {
                voices_[vi].loop = true;
                if (!voices_[vi].playing) { voices_[vi].phase = 0.0; voices_[vi].playing = true; }
            }
        }
    }

    void stopInstLocked(ScriptInst& si)
    {
        si.trigActive = false;
        for (int vi : si.layerVoices)
            if (vi >= 0 && vi < (int)voices_.size()) voices_[vi].playing = false;
        if (si.stopVoice >= 0 && si.stopVoice < (int)voices_.size())
        {
            voices_[si.stopVoice].phase = 0.0;
            voices_[si.stopVoice].loop = false;
            voices_[si.stopVoice].playing = true;
        }
    }

    void openStream()
    {
        shuttingDown_.store(false);
        streamOk_.store(false);
        outSampleRate_ = 44100;
        auto fail = [&](const char* step, SLresult r) {
            (void)step; (void)r;
#ifdef __ANDROID__
            __android_log_print(ANDROID_LOG_ERROR, "RoRSound", "openStream failed at %s: %u", step, (unsigned)r);
#endif
            closeStreamLocked();
        };
        SLresult res;
        if ((res = slCreateEngine(&slEngineObj_, 0, nullptr, 0, nullptr, nullptr)) != SL_RESULT_SUCCESS) { fail("createEngine", res); return; }
        if ((res = (*slEngineObj_)->Realize(slEngineObj_, SL_BOOLEAN_FALSE)) != SL_RESULT_SUCCESS) { fail("realizeEngine", res); return; }
        if ((res = (*slEngineObj_)->GetInterface(slEngineObj_, SL_IID_ENGINE, &slEngine_)) != SL_RESULT_SUCCESS) { fail("getEngineItf", res); return; }
        if ((res = (*slEngine_)->CreateOutputMix(slEngine_, &slOutputMixObj_, 0, nullptr, nullptr)) != SL_RESULT_SUCCESS) { fail("createMix", res); return; }
        if ((res = (*slOutputMixObj_)->Realize(slOutputMixObj_, SL_BOOLEAN_FALSE)) != SL_RESULT_SUCCESS) { fail("realizeMix", res); return; }

        SLDataLocator_AndroidSimpleBufferQueue locBq = {SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, 2};
        SLDataFormat_PCM fmtPcm = {
            SL_DATAFORMAT_PCM, 2, SL_SAMPLINGRATE_44_1,
            SL_PCMSAMPLEFORMAT_FIXED_16, SL_PCMSAMPLEFORMAT_FIXED_16,
            SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT, SL_BYTEORDER_LITTLEENDIAN
        };
        SLDataSource audioSrc = {&locBq, &fmtPcm};
        SLDataLocator_OutputMix locMix = {SL_DATALOCATOR_OUTPUTMIX, slOutputMixObj_};
        SLDataSink audioSnk = {&locMix, nullptr};
        const SLInterfaceID ids[1] = {SL_IID_BUFFERQUEUE};
        const SLboolean req[1] = {SL_BOOLEAN_TRUE};

        if ((res = (*slEngine_)->CreateAudioPlayer(slEngine_, &slPlayerObj_, &audioSrc, &audioSnk, 1, ids, req)) != SL_RESULT_SUCCESS) { fail("createPlayer", res); return; }
        if ((res = (*slPlayerObj_)->Realize(slPlayerObj_, SL_BOOLEAN_FALSE)) != SL_RESULT_SUCCESS) { fail("realizePlayer", res); return; }
        if ((res = (*slPlayerObj_)->GetInterface(slPlayerObj_, SL_IID_PLAY, &slPlayerPlay_)) != SL_RESULT_SUCCESS) { fail("getPlay", res); return; }
        if ((res = (*slPlayerObj_)->GetInterface(slPlayerObj_, SL_IID_BUFFERQUEUE, &slBufferQueue_)) != SL_RESULT_SUCCESS) { fail("getBQ", res); return; }
        if ((res = (*slBufferQueue_)->RegisterCallback(slBufferQueue_, bqCallback, this)) != SL_RESULT_SUCCESS) { fail("regCb", res); return; }

        std::memset(slBufs_, 0, sizeof(slBufs_));
        curSlBuf_ = 0;
        lastCbMs_.store(nowMs());
        if ((res = (*slBufferQueue_)->Enqueue(slBufferQueue_, slBufs_[0], sizeof(slBufs_[0]))) != SL_RESULT_SUCCESS) { fail("enq0", res); return; }
        if ((res = (*slBufferQueue_)->Enqueue(slBufferQueue_, slBufs_[1], sizeof(slBufs_[1]))) != SL_RESULT_SUCCESS) { fail("enq1", res); return; }
        if ((res = (*slPlayerPlay_)->SetPlayState(slPlayerPlay_, SL_PLAYSTATE_PLAYING)) != SL_RESULT_SUCCESS) { fail("setPlaying", res); return; }
        streamOk_.store(true);
    }

    static void bqCallback(SLAndroidSimpleBufferQueueItf bq, void* context)
    {
        auto* self = static_cast<SoundEngine*>(context);
        if (!self || self->shuttingDown_.load()) return;
        self->lastCbMs_.store(nowMs());
        int idx = self->curSlBuf_;
        self->curSlBuf_ ^= 1;
        self->mix(self->slBufs_[idx], kBufFrames);
        if ((*bq)->Enqueue(bq, self->slBufs_[idx], sizeof(self->slBufs_[idx])) != SL_RESULT_SUCCESS)
            self->streamOk_.store(false);
    }

    void mix(int16_t* out, int32_t numFrames)
    {
        std::memset(out, 0, (size_t)numFrames * 2 * sizeof(int16_t));
        if (shuttingDown_.load() || !enabled_.load() || paused_.load())
            return;
        if (!driveActive_.load())
        {
            if (!menuMusicEnabled_.load() || !menuMusicClip_ || menuMusicClip_->samples.empty())
                return;
            const auto& smp = menuMusicClip_->samples;
            const size_t len = smp.size();
            for (int32_t i = 0; i < numFrames; i++)
            {
                size_t idx0 = (size_t)menuMusicVoice_.phase;
                if (idx0 >= len) { menuMusicVoice_.phase = std::fmod(menuMusicVoice_.phase, (double)len); idx0 = (size_t)menuMusicVoice_.phase; }
                size_t idx1 = (idx0 + 1 < len) ? (idx0 + 1) : 0;
                float frac = (float)(menuMusicVoice_.phase - (double)idx0);
                float s = ((float)smp[idx0] * (1.0f - frac) + (float)smp[idx1] * frac) * 0.24f;
                int iv = (int)s;
                if (iv > 32767) iv = 32767; else if (iv < -32767) iv = -32767;
                out[i * 2 + 0] = (int16_t)iv;
                out[i * 2 + 1] = (int16_t)iv;
                menuMusicVoice_.phase += menuMusicVoice_.phaseInc;
            }
            return;
        }

        std::unique_lock<std::mutex> lk(mtx_, std::try_to_lock);
        if (!lk.owns_lock()) return;

        const size_t nf = (size_t)numFrames;
        if (mixBuf_.size() < nf * 2) mixBuf_.assign(nf * 2, 0.0f);
        else std::fill(mixBuf_.begin(), mixBuf_.begin() + nf * 2, 0.0f);

        for (Voice& v : voices_)
        {
            if (!v.playing || !v.clip || v.clip->samples.empty()) continue;
            const auto& smp = v.clip->samples;
            const size_t len = smp.size();
            if (v.gainL < 1e-4f && v.gainR < 1e-4f && v.curGainL < 1e-4f && v.curGainR < 1e-4f)
            {
                if (!v.loop)
                {
                    v.phase += v.phaseInc * (double)nf;
                    if (v.phase >= (double)len) v.playing = false;
                }
                else
                {
                    v.phase = std::fmod(v.phase + v.phaseInc * (double)nf, (double)len);
                }
                continue;
            }

            for (size_t i = 0; i < nf; i++)
            {
                v.curGainL += (v.gainL - v.curGainL) * 0.008f;
                v.curGainR += (v.gainR - v.curGainR) * 0.008f;
                v.curPhaseInc += (v.phaseInc - v.curPhaseInc) * 0.015;

                if (!std::isfinite(v.phaseInc) || v.phaseInc <= 0.0) v.phaseInc = 1.0;
                if (!std::isfinite(v.phase) || !std::isfinite(v.curPhaseInc) || v.phase < 0.0) { v.phase = 0.0; v.curPhaseInc = v.phaseInc; }
                size_t idx0 = (size_t)v.phase;
                if (idx0 >= len)
                {
                    if (v.loop) { v.phase = std::fmod(v.phase, (double)len); idx0 = (size_t)v.phase; }
                    else { v.playing = false; break; }
                }
                size_t idx1 = idx0 + 1;
                if (idx1 >= len) idx1 = v.loop ? 0 : (len - 1);
                float frac = (float)(v.phase - (double)idx0);
                float s = ((float)smp[idx0] * (1.0f - frac) + (float)smp[idx1] * frac) * (1.0f / 32768.0f);

                mixBuf_[i * 2 + 0] += s * v.curGainL;
                mixBuf_[i * 2 + 1] += s * v.curGainR;
                v.phase += v.curPhaseInc;
            }
        }

        for (size_t i = 0; i < nf * 2; i++)
        {
            float s = mixBuf_[i];
            if (s > 1.0f || s < -1.0f) s = std::tanh(s);
            int iv = (int)(s * 32767.0f);
            if (iv > 32767) iv = 32767;
            if (iv < -32767) iv = -32767;
            out[i] = (int16_t)iv;
        }
            }

    std::vector<float> mixBuf_;
};

} // namespace sound
