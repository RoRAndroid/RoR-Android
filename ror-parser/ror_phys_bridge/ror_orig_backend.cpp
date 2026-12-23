// Bridge connecting mini::RigSim / mini::TerrainField to the authentic Rigs of Rods physics core.
#include "ror_orig_backend.h"
#include "mini_rig.h"

#include "Actor.h"
#include "SoundScriptManager.h"
#include "PointColDetector.h"
#include "DynamicCollisions.h"
#include "AeroEngine.h"
#include "TurboJet.h"
#include "TurboProp.h"
#include "ScrewProp.h"
#include "Buoyance.h"
#include "AutoPilot.h"
#include "FlexAirfoil.h"
#include "ActorSpawner.h"
#include "Application.h"
#include "CacheSystem.h"
#include "Collisions.h"
#include "Engine.h"
#include "GameContext.h"
#include "RigDef_File.h"
#include "RigDef_Parser.h"
#include "Terrain.h"
#include "Wavefield.h"
#include "ogre_min.h"

#include <Ogre.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#ifdef __ANDROID__
#include <android/log.h>
#define ROR_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "RoRPhys", __VA_ARGS__)
#define ROR_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "RoRPhys", __VA_ARGS__)
#else
#define ROR_LOGI(...) do { std::fprintf(stderr, "[RoRPhys] " __VA_ARGS__); std::fprintf(stderr, "\n"); } while (0)
#define ROR_LOGE(...) do { std::fprintf(stderr, "[RoRPhys ERR] " __VA_ARGS__); std::fprintf(stderr, "\n"); } while (0)
#endif


static thread_local RoR::Actor* g_step_actor = nullptr;
static thread_local bool g_step_do_update = false;
static RoR::Actor* g_pp_actor = nullptr;
static std::string g_pp_submesh_gm;
static int g_pp_first_wheel = 0;
static int g_pp_anim_cnt = 0;
static thread_local RoR::Actor* g_meta_actor = nullptr;
static thread_local std::vector<uint8_t> g_meta_anim_bits;
namespace RoR {
ActorManager::ActorManager() {}
ActorManager::~ActorManager() {}
void ActorManager::UpdatePhysicsSimulation() {
    if (g_meta_actor) {
        int akc = (int)g_meta_actor->m_prop_anim_key_states.size();
        g_meta_anim_bits.assign((size_t)(akc / 8 + (akc % 8 != 0 ? 1 : 0)), 0);
        for (int i = 0; i < akc; i++) {
            if (g_meta_actor->m_prop_anim_key_states[(size_t)i].anim_active) {
                g_meta_anim_bits[(size_t)(i / 8)] |= (uint8_t)(1u << (7 - (i % 8)));
            }
        }
        return;
    }
    if (g_step_actor && (g_step_actor->ar_update_physics = g_step_actor->CalcForcesEulerPrepare(g_step_do_update))) {
        g_step_actor->CalcForcesEulerCompute(g_step_do_update, 33);
    }
}
} // namespace RoR
namespace RoR {
void ActorManager::DeleteActorInternal(ActorPtr actor) {
    if (!actor) return;
    for (size_t i = 0; i < m_actors.size(); i++) {
        if (m_actors[i].GetRef() == actor.GetRef()) { m_actors.erase(m_actors.begin() + (ptrdiff_t)i); break; }
    }
    for (auto it = inter_actor_links.begin(); it != inter_actor_links.end(); ) {
        if (it->second.first.GetRef() == actor.GetRef() || it->second.second.GetRef() == actor.GetRef()) {
            it = inter_actor_links.erase(it);
        } else {
            ++it;
        }
    }
    if (RoR::App::GetSoundScriptManager()) {
        RoR::App::GetSoundScriptManager()->eraseActor(actor->ar_instance_id);
    }
    if (actor->ar_state != RoR::ActorState::DISPOSED) {
        actor->m_deletion_scene_nodes.clear();
        actor->m_deletion_entities.clear();
        actor->ar_flares.clear();
        for (int i = 0; i < actor->ar_num_wings; i++) actor->ar_wings[i].cnode = nullptr;
        actor->dispose();
    }
}

void ActorManager::WakeUpAllActors() {
    Actor* actor = g_pp_actor;
    if (!actor || !actor->ar_nodes || !actor->ar_beams || actor->ar_num_nodes <= 0) return;

    actor->ar_initial_node_positions.resize(actor->ar_num_nodes);
    actor->ar_initial_beam_defaults.resize(actor->ar_num_beams);
    actor->ar_initial_node_masses.resize(actor->ar_num_nodes);
    for (int i = 0; i < actor->ar_num_nodes; i++) {
        actor->ar_initial_node_positions[i] = actor->ar_nodes[i].AbsPosition;
    }

    actor->recalculateNodeMasses();
    actor->ar_initial_total_mass = actor->ar_total_mass;
    actor->ar_original_dry_mass = actor->ar_dry_mass;
    actor->ar_original_load_mass = actor->ar_load_mass;
    actor->ar_orig_minimass = actor->ar_minimass;
    for (int i = 0; i < actor->ar_num_nodes; i++) {
        actor->ar_initial_node_masses[i] = actor->ar_nodes[i].mass;
    }

    actor->calcNodeConnectivityGraph();
    actor->UpdateBoundingBoxes();
    actor->calculateAveragePosition();
    actor->m_min_camera_radius = 0.0f;
    for (int i = 0; i < actor->ar_num_nodes; i++) {
        float dist = actor->ar_nodes[i].AbsPosition.squaredDistance(actor->m_avg_node_position);
        if (dist > actor->m_min_camera_radius) actor->m_min_camera_radius = dist;
    }
    actor->m_min_camera_radius = std::sqrt(actor->m_min_camera_radius) * 1.2f;

    auto* col = App::GetGameContext()->GetTerrain()->GetCollisions();
    if (!g_pp_submesh_gm.empty() && col) {
        actor->ar_submesh_ground_model = col->getGroundModelByString(g_pp_submesh_gm);
    }
    if (!actor->ar_submesh_ground_model && col) {
        actor->ar_submesh_ground_model = col->defaultgm;
    }

    for (int i = 0; i < actor->ar_num_beams; i++) {
        actor->ar_beams[i].initial_beam_strength = actor->ar_beams[i].strength;
        actor->ar_beams[i].default_beam_deform   = actor->ar_beams[i].minmaxposnegstress;
        actor->ar_initial_beam_defaults[i]       = std::make_pair(actor->ar_beams[i].k, actor->ar_beams[i].d);
    }

    actor->m_spawn_rotation = actor->getRotation();

    actor->m_wheel_node_count = 0;
    actor->m_net_first_wheel_node = actor->ar_num_nodes;
    for (int i = 0; i < actor->ar_num_nodes; i++) {
        if (actor->ar_nodes[i].nd_tyre_node) actor->m_wheel_node_count++;
    }
    for (int i = 0; i < actor->ar_num_nodes; i++) {
        if (actor->ar_nodes[i].nd_tyre_node || actor->ar_nodes[i].nd_rim_node) {
            actor->m_net_first_wheel_node = i;
            break;
        }
    }
    g_pp_first_wheel = actor->m_net_first_wheel_node;
    g_pp_anim_cnt = (int)actor->m_prop_anim_key_states.size();
}
void ActorManager::SyncWithSimThread() {
    if (m_actors.size() < 2) return;
    for (auto& actor : m_actors) {
        if (!actor || !actor->ar_update_physics || actor->ar_num_nodes <= 0) continue;
        Ogre::Vector3 mn = actor->ar_nodes[0].AbsPosition, mx = mn;
        for (int i = 1; i < actor->ar_num_nodes; i++) {
            const Ogre::Vector3& p = actor->ar_nodes[i].AbsPosition;
            if (p.x < mn.x) mn.x = p.x; else if (p.x > mx.x) mx.x = p.x;
            if (p.y < mn.y) mn.y = p.y; else if (p.y > mx.y) mx.y = p.y;
            if (p.z < mn.z) mn.z = p.z; else if (p.z > mx.z) mx.z = p.z;
        }
        const Ogre::Vector3 pad(0.15f, 0.15f, 0.15f);
        actor->ar_bounding_box.setMinimum(mn - pad);
        actor->ar_bounding_box.setMaximum(mx + pad);
    }
    const size_t nAct = m_actors.size();
    for (auto& actor : m_actors) {
        if (!actor || !actor->ar_update_physics) continue;
        if (!actor->ar_inter_beams.empty()) actor->CalcBeamsInterActor();
    }
    for (size_t i = 0; i < nAct; i++) {
        auto& actor = m_actors[i];
        if (!actor || !actor->ar_update_physics || !actor->m_inter_point_col_detector || !actor->ar_submesh_ground_model) continue;
        bool ov = false;
        for (size_t j = 0; j < nAct; j++) {
            if (i == j) continue;
            const auto& other = m_actors[j];
            if (!other || !other->ar_update_physics) continue;
            if (actor->ar_bounding_box.intersects(other->ar_bounding_box)) { ov = true; break; }
        }
        if (!ov && !actor->ar_collision_relevant) continue;
        actor->m_inter_point_col_detector->UpdateInterPoint();
        if (actor->ar_collision_relevant) {
            ResolveInterActorCollisions(
                PHYSICS_DT,
                *actor->m_inter_point_col_detector,
                actor->ar_num_collcabs,
                actor->ar_collcabs,
                actor->ar_cabs,
                actor->ar_inter_collcabrate,
                actor->ar_nodes,
                actor->ar_collision_range,
                *actor->ar_submesh_ground_model);
        }
    }
}
} // namespace RoR
static RoR::ActorManager g_step_mgr;

namespace ror_orig {

static const mini::TerrainField* g_tf = nullptr;
static RoR::TerrainPtr g_terrain;
static std::unique_ptr<RoR::Collisions> g_col;
static std::unique_ptr<RoR::Wavefield> g_wave;
static bool g_defaults_init = false;
static RoR::ActorInstanceID_t g_next_id = 1;

struct TerrainKey {
    const mini::TerrainField* ptr = nullptr;
    size_t colCount = 0;
    size_t hCount = 0;
    float waterY = 0.0f;
    bool hasWater = false;
    float wx = 0.0f, wz = 0.0f;
    bool operator==(const TerrainKey& o) const {
        return ptr == o.ptr && colCount == o.colCount && hCount == o.hCount &&
               waterY == o.waterY && hasWater == o.hasWater && wx == o.wx && wz == o.wz;
    }
};
static TerrainKey g_tkey;


static void EnsureRoRDefaults() {
    if (g_defaults_init) return;
    g_defaults_init = true;
    RoR::App::io_analog_smoothing->setVal(1.0f);
    RoR::App::io_analog_sensitivity->setVal(1.0f);
    RoR::App::io_blink_lock_range->setVal(0.4f);
    RoR::App::sim_spawn_running->setVal(1);
    RoR::App::sim_gearbox_mode->setVal(0);
    RoR::App::sim_no_collisions->setVal(0);
    RoR::App::sim_no_self_collisions->setVal(0);
    RoR::App::gfx_water_waves->setVal(0);
    RoR::App::gfx_flares_mode->setVal(0);       // GfxFlaresMode::NONE (GLES2 draws flares)
    RoR::App::gfx_enable_videocams->setVal(0);  // GLES2 handles videocams
    RoR::App::gfx_window_videocams->setVal(0);
    RoR::App::diag_videocameras->setVal(0);
    RoR::App::gfx_particles_mode->setVal(0);
    RoR::App::mp_state->setVal(0);
    RoR::App::sim_soft_reset_mode->setVal(1);
    RoR::App::sim_live_repair_interval->setVal(0.5f);
    RoR::App::sim_realistic_commands->setVal(0);
}

static void AddGM(RoR::Collisions& col, const char* name, int fxType, float va, float ms, float mc,
                  float t2, float vs, float alpha, float strength, float solidLvl,
                  float fluidDens = 0.0f, float flowK = 0.0f, float flowN = 1.0f) {
    RoR::ground_model_t gm;
    std::memset(&gm, 0, sizeof(gm));
    gm.fx_type = fxType;
    gm.fx_colour = Ogre::ColourValue::White;
    gm.va = va; gm.ms = ms; gm.mc = mc; gm.t2 = t2; gm.vs = vs; gm.alpha = alpha;
    gm.strength = strength; gm.solid_ground_level = solidLvl;
    gm.fluid_density = fluidDens; gm.flow_consistency_index = flowK;
    gm.flow_behavior_index = flowN; gm.drag_anisotropy = 1.0f;
    std::strncpy(gm.name, name, sizeof(gm.name) - 1);
    std::strncpy(gm.basename, name, sizeof(gm.basename) - 1);
    auto& gmMap = *col.getGroundModels();
    if (gmMap.find(name) == gmMap.end()) gmMap[name] = gm;
}

static void PopulateGroundModels(RoR::Collisions& col) {
    AddGM(col, "concrete", RoR::Collisions::FX_HARD,   3.0f, 1.20f, 0.75f, 0.010f, 6.0f, 2.0f, 1.0f, 0.00f);
    AddGM(col, "asphalt",  RoR::Collisions::FX_HARD,   3.0f, 1.25f, 0.80f, 0.010f, 6.0f, 2.0f, 1.0f, 0.00f);
    AddGM(col, "gravel",   RoR::Collisions::FX_DUSTY,  2.0f, 0.75f, 0.55f, 0.015f, 4.0f, 2.0f, 0.9f, 0.00f);
    AddGM(col, "grass",    RoR::Collisions::FX_DUSTY,  2.0f, 0.65f, 0.45f, 0.020f, 3.5f, 2.0f, 0.8f, 0.02f);
    AddGM(col, "mud",      RoR::Collisions::FX_DUSTY,  1.0f, 0.50f, 0.35f, 0.100f, 2.5f, 2.0f, 0.4f, 0.25f);
    AddGM(col, "sand",     RoR::Collisions::FX_DUSTY,  1.0f, 0.60f, 0.45f, 0.050f, 3.0f, 2.0f, 0.5f, 0.15f);
    AddGM(col, "ice",      RoR::Collisions::FX_NONE,   0.2f, 0.15f, 0.10f, 0.005f, 1.0f, 2.0f, 1.0f, 0.00f);
    AddGM(col, "snow",     RoR::Collisions::FX_CLUMPY, 0.5f, 0.35f, 0.25f, 0.020f, 2.0f, 2.0f, 0.6f, 0.10f);
    AddGM(col, "rock",     RoR::Collisions::FX_HARD,   3.0f, 1.10f, 0.70f, 0.010f, 5.0f, 2.0f, 1.0f, 0.00f);
    AddGM(col, "metal",    RoR::Collisions::FX_HARD,   3.0f, 0.90f, 0.60f, 0.010f, 5.0f, 2.0f, 1.0f, 0.00f);
    AddGM(col, "water",    RoR::Collisions::FX_NONE,   0.1f, 0.10f, 0.10f, 0.000f, 1.0f, 1.0f, 0.1f, 0.00f, 1000.0f, 100.0f, 1.0f);
    auto& gms = *col.getGroundModels();
    if (gms.count("concrete")) col.defaultgm = &gms["concrete"];
    if (gms.count("gravel"))   col.defaultgroundgm = &gms["gravel"];
}

static std::vector<RoR::ground_model_t*> g_tfGmPtrs;

void ClearTerrain() {
    g_tfGmPtrs.clear();
    g_col.reset();
    g_wave.reset();
    if (g_terrain) {
        g_terrain->m_collisions = nullptr;
        g_terrain->m_wavefield = nullptr;
    }
    g_tf = nullptr;
    g_tkey = TerrainKey{};
}

void SyncTerrain(const mini::TerrainField* tf) {
    EnsureRoRDefaults();
    TerrainKey k;
    if (tf && tf->active) {
        k.ptr = tf; k.colCount = tf->colTris.size(); k.hCount = tf->heights.size();
        k.waterY = tf->waterY; k.hasWater = tf->hasWater; k.wx = tf->worldX; k.wz = tf->worldZ;
    }
    if (g_terrain && g_col && k == g_tkey) return;
    g_tkey = k;
    g_tf = (tf && tf->active) ? tf : nullptr;

    float wx = g_tf ? std::max(100.0f, g_tf->worldX) : 3000.0f;
    float wz = g_tf ? std::max(100.0f, g_tf->worldZ) : 3000.0f;
    float wy = 500.0f;
    if (g_tf) {
        float mh = 0.0f;
        for (float h : g_tf->heights) if (std::isfinite(h) && h > mh) mh = h;
        for (const auto& t : g_tf->colTris) {
            mh = std::max(mh, std::max(t.a.y, std::max(t.b.y, t.c.y)));
        }
        wy = std::max(500.0f, mh + 250.0f);
    }
    size_t totalTris = g_tf ? g_tf->colTris.size() : (size_t)0;

    ROR_LOGI("SyncTerrain START: %.0fx%.0fx%.0f tris=%zu (100%% lossless, CELL_SIZE=8)", wx, wy, wz, totalTris);

    g_col.reset();
    g_col = std::make_unique<RoR::Collisions>(Ogre::Vector3(wx, wy, wz));
    PopulateGroundModels(*g_col);

    // Register terrain-loaded ground models (ground_models.cfg / .odef frictionconfig)
    g_tfGmPtrs.clear();
    if (g_tf && !g_tf->groundModels.empty() && g_tf->groundModels.size() == g_tf->groundModelNames.size()) {
        auto& gmMap = *g_col->getGroundModels();
        g_tfGmPtrs.resize(g_tf->groundModels.size(), g_col->defaultgm);
        for (size_t gi = 0; gi < g_tf->groundModels.size(); gi++) {
            const std::string& nm = g_tf->groundModelNames[gi];
            const mini::GroundModel& src = g_tf->groundModels[gi];
            if (nm.empty()) continue;
            auto it = gmMap.find(nm);
            if (it == gmMap.end()) {
                RoR::ground_model_t gm;
                std::memset(&gm, 0, sizeof(gm));
                std::strncpy(gm.name, nm.c_str(), sizeof(gm.name) - 1);
                gm.fx_type = RoR::Collisions::FX_HARD;
                if (nm.find("grass") != std::string::npos || nm.find("gravel") != std::string::npos ||
                    nm.find("dirt") != std::string::npos || nm.find("sand") != std::string::npos ||
                    nm.find("mud") != std::string::npos) gm.fx_type = RoR::Collisions::FX_DUSTY;
                else if (nm.find("snow") != std::string::npos) gm.fx_type = RoR::Collisions::FX_CLUMPY;
                else if (nm.find("ice") != std::string::npos || nm.find("water") != std::string::npos) gm.fx_type = RoR::Collisions::FX_NONE;
                gm.va = src.va; gm.ms = src.ms; gm.mc = src.mc; gm.t2 = src.t2; gm.vs = src.vs;
                gm.alpha = src.alpha; gm.strength = src.strength; gm.solid_ground_level = src.solid_ground_level;
                gm.fluid_density = src.fluid_density; gm.flow_consistency_index = src.flow_consistency_index;
                gm.flow_behavior_index = src.flow_behavior_index; gm.drag_anisotropy = src.drag_anisotropy;
                gm.fx_particle_amount = 20.0f; gm.fx_particle_min_velo = 5.0f; gm.fx_particle_max_velo = 99999.0f;
                gm.fx_particle_fade = -1.0f; gm.fx_particle_timedelta = 1.0f; gm.fx_particle_velo_factor = 0.7f;
                gm.fx_colour = Ogre::ColourValue(0.8f, 0.7f, 0.5f, 1.0f);
                gmMap[nm] = gm;
                it = gmMap.find(nm);
            }
            g_tfGmPtrs[gi] = &it->second;
        }
    }

    size_t added = 0;
    if (g_tf && totalTris > 0) {
        for (const auto& t : g_tf->colTris) {
            Ogre::Vector3 a(t.a.x, t.a.y, t.a.z), b(t.b.x, t.b.y, t.b.z), c(t.c.x, t.c.y, t.c.z);
            if ((b - a).crossProduct(c - a).squaredLength() < 1e-10f) continue;
            RoR::ground_model_t* gm = (t.gmIdx < g_tfGmPtrs.size() && g_tfGmPtrs[t.gmIdx]) ? g_tfGmPtrs[t.gmIdx] : g_col->defaultgm;
            g_col->addCollisionTri(a, b, c, gm);
            added++;
        }
    }
    g_col->finishLoadingTerrain();

    g_wave.reset();
    g_wave = std::make_unique<RoR::Wavefield>(Ogre::Vector3(wx, wy, wz));
    float waterLvl = (g_tf && g_tf->hasWater) ? g_tf->waterY : -9999.0f;
    g_wave->SetStaticWaterHeight(waterLvl);
    g_wave->SetWavesHeight(0.0f);

    if (!g_terrain) g_terrain = new RoR::Terrain();
    g_terrain->m_collisions = g_col.get();
    g_terrain->m_wavefield = g_wave.get();
    g_terrain->m_water_height = waterLvl;
    g_terrain->m_cur_gravity = (g_tf && std::isfinite(g_tf->gravity) && std::fabs(g_tf->gravity) > 0.01f) ? g_tf->gravity : DEFAULT_GRAVITY;
    ROR_LOGI("SyncTerrain DONE: added=%zu/%zu water=%.2f", added, totalTris, waterLvl);
}

void SyncTerrainAt(const mini::TerrainField* tf, float, float) {
    SyncTerrain(tf);
}

struct OrigActorHandle {
    RoR::ActorPtr actor;
    std::vector<Ogre::Vector3> restLocal;
    std::vector<float> restL, restStr, restDef, restMaxP, restMaxN, restMM;
    int stepCount = 0;
    int netFirstWheelNode = 0;
    int netAnimKeyCount = 0;
    int lastMode = 1;
    int prevBroken = 0;
    int prevAirbrake = -1;
    bool prevStarter = false;
    bool valid = false;
    bool hasWarnedMismatch = false;
    float lastGrabForce = 0.0f;
    std::vector<uint8_t> contacted;
    std::vector<float> wingCtrl;
};

static void PlaceActorNodes(OrigActorHandle* h, const mini::TerrainField* tf,
                            float spawnX, float spawnY, float spawnZ, float yawDeg,
                            float extraClear = 0.0f) {
    RoR::Actor* a = h->actor.GetRef();
    if (!a || a->ar_num_nodes <= 0) return;

    float rad = yawDeg * 3.14159265359f / 180.0f;
    float cs = std::cos(rad), sn = std::sin(rad);
    float minY = 1e9f, maxY = -1e9f;

    for (int i = 0; i < a->ar_num_nodes; i++) {
        Ogre::Vector3 p = h->restLocal[i];
        float rx = p.x * cs + p.z * sn;
        float rz = -p.x * sn + p.z * cs;
        a->ar_nodes[i].RelPosition = Ogre::Vector3(rx, p.y, rz);
        if (!a->ar_nodes[i].nd_no_ground_contact) {
            minY = std::min(minY, p.y);
            maxY = std::max(maxY, p.y);
        }
    }
    if (minY > 1e8f) { minY = 0.0f; maxY = 1.0f; }

    float verticalOffset = 0.06f - minY;
    if (tf && tf->active) {
        float gy0 = 0.0f; mini::V3 gn0{0,1,0}; tf->sample(spawnX, spawnZ, gy0, gn0);
        float topLim = (spawnY > gy0 + 0.5f) ? (spawnY + 3.0f) : (tf->sampleTop(spawnX, spawnZ, 250.0f) + 0.5f);
        float baseGround = tf->sampleSurfaceBelow(spawnX, spawnZ, topLim, true);
        if (g_col) {
            float cg = g_col->getSurfaceHeightBelow(spawnX, spawnZ, topLim);
            if (std::isfinite(cg) && cg <= topLim && cg > baseGround) baseGround = cg;
        }
        verticalOffset = (baseGround + 0.08f + extraClear) - minY;
        if (tf->hasWater) verticalOffset = std::max(verticalOffset, (tf->waterY + 0.08f + extraClear) - minY);

        float maxLim = maxY + verticalOffset + 1.5f;
        for (int i = 0; i < a->ar_num_nodes; i++) {
            if (a->ar_nodes[i].nd_no_ground_contact) continue;
            float wx = spawnX + a->ar_nodes[i].RelPosition.x;
            float wz = spawnZ + a->ar_nodes[i].RelPosition.z;
            float gy = tf->sampleSurfaceBelow(wx, wz, maxLim, false);
            if (g_col) {
                float cgy = g_col->getSurfaceHeightBelow(wx, wz, maxLim);
                if (std::isfinite(cgy) && cgy <= maxLim && cgy > gy) gy = cgy;
            }
            float need = (gy + 0.06f + extraClear) - (a->ar_nodes[i].RelPosition.y + verticalOffset);
            if (need > 0.0f) verticalOffset += need;
        }
    }

    a->ar_origin = Ogre::Vector3::ZERO;
    for (int i = 0; i < a->ar_num_nodes; i++) {
        auto& nd = a->ar_nodes[i];
        nd.RelPosition.x += spawnX;
        nd.RelPosition.y += verticalOffset;
        nd.RelPosition.z += spawnZ;
        nd.AbsPosition = nd.RelPosition;
        nd.Velocity = Ogre::Vector3::ZERO;
        nd.Forces = Ogre::Vector3::ZERO;
        nd.nd_has_ground_contact = false;
        nd.nd_has_mesh_contact = false;
        nd.nd_avg_collision_slip = 0.0f;
        nd.nd_last_collision_slip = Ogre::Vector3::ZERO;
        nd.nd_last_collision_gm = nullptr;
    }
}

OrigActorHandle* CreateActor(const std::string& name, const std::string& truckText,
                             const std::string& sectionConfig,
                             const mini::TerrainField* tf,
                             float spawnX, float spawnY, float spawnZ,
                             float yawDeg, bool startEngine) {
    if (truckText.empty()) return nullptr;
    SyncTerrainAt(tf, spawnX, spawnZ);

    try {
        MemStream stream(name, truckText.data(), truckText.size());
        RigDef::Parser parser;
        parser.Prepare();
        parser.ProcessOgreStream(&stream, "General");
        parser.Finalize();
        auto doc = parser.GetFile();
        if (!doc || !doc->root_module || doc->root_module->nodes.empty()) {
            ROR_LOGE("CreateActor(%s): empty RigDef doc", name.c_str());
            return nullptr;
        }

        RoR::CacheEntryPtr entry = new RoR::CacheEntry();
        entry->fname = name;
        entry->dname = name;
        entry->resource_group = "General";
        entry->actor_def = doc;

        RoR::ActorSpawnRequest rq;
        rq.asr_cache_entry = entry;
        rq.asr_config = sectionConfig;
        rq.asr_position = Ogre::Vector3::ZERO;
        rq.asr_rotation = Ogre::Quaternion::IDENTITY;
        rq.asr_enter = true;

        RoR::ActorPtr actor = new RoR::Actor(g_next_id++, 0, doc, rq);
        auto spawner = std::make_unique<RoR::ActorSpawner>();
        spawner->ConfigureSections(sectionConfig, doc);
        spawner->ProcessNewActor(actor, rq, doc);

        if (!actor->ar_nodes || actor->ar_num_nodes <= 0 || !actor->ar_beams) {
            ROR_LOGE("CreateActor(%s): spawner produced no nodes/beams", name.c_str());
            return nullptr;
        }

        auto* h = new OrigActorHandle();
        h->actor = actor;
        h->restLocal.resize(actor->ar_num_nodes);
        for (int i = 0; i < actor->ar_num_nodes; i++) h->restLocal[i] = actor->ar_nodes[i].RelPosition;

        h->restL.resize(actor->ar_num_beams);
        h->restStr.resize(actor->ar_num_beams);
        h->restDef.resize(actor->ar_num_beams);
        h->restMaxP.resize(actor->ar_num_beams);
        h->restMaxN.resize(actor->ar_num_beams);
        h->restMM.resize(actor->ar_num_beams);
        for (int i = 0; i < actor->ar_num_beams; i++) {
            const auto& b = actor->ar_beams[i];
            h->restL[i] = b.L; h->restStr[i] = b.strength; h->restDef[i] = b.default_beam_deform;
            h->restMaxP[i] = b.maxposstress; h->restMaxN[i] = b.maxnegstress; h->restMM[i] = b.minmaxposnegstress;
        }

        PlaceActorNodes(h, tf, spawnX, spawnY, spawnZ, yawDeg);
        g_pp_actor = actor.GetRef();
        g_pp_submesh_gm = spawner->GetSubmeshGroundmodelName();
        g_step_mgr.WakeUpAllActors();
        h->netFirstWheelNode = g_pp_first_wheel;
        h->netAnimKeyCount = g_pp_anim_cnt;
        g_pp_actor = nullptr;
        g_pp_submesh_gm.clear();
        actor->ar_state = RoR::ActorState::LOCAL_SIMULATED;
        actor->ar_physics_paused = false;
        actor->m_ongoing_reset = false;
        if (actor->ar_engine) {
            if (startEngine) actor->ar_engine->startEngine();
            else actor->ar_engine->offStart();
        }
        if (startEngine) {
            for (int i = 0; i < actor->ar_num_aeroengines; i++) {
                if (actor->ar_aeroengines[i]) actor->ar_aeroengines[i]->setIgnition(true);
            }
        }
        h->valid = true;
        ROR_LOGI("CreateActor(%s): OK nodes=%d beams=%d wheels=%d eng=%d",
                 name.c_str(), actor->ar_num_nodes, actor->ar_num_beams, actor->ar_num_wheels, actor->ar_engine ? 1 : 0);
        g_step_mgr.GetActors().push_back(actor);
        return h;
    } catch (const std::exception& e) {
        ROR_LOGE("CreateActor(%s) exception: %s", name.c_str(), e.what());
        return nullptr;
    } catch (...) {
        ROR_LOGE("CreateActor(%s) unknown exception", name.c_str());
        return nullptr;
    }
}

void DestroyActor(OrigActorHandle* h) {
    if (h && h->actor) {
        g_step_mgr.DeleteActorInternal(h->actor);
    }
    delete h;
}

bool IsActive(const OrigActorHandle* h) {
    return h && h->valid && h->actor != nullptr;
}

void SyncFromActor(OrigActorHandle* h, mini::RigSim& sim) {
    if (!IsActive(h)) return;
    RoR::Actor* a = h->actor.GetRef();
    if (!std::isfinite(a->ar_nodes[0].AbsPosition.y) || !std::isfinite(a->ar_nodes[0].RelPosition.x)) {
        h->valid = false;
        ROR_LOGE("Actor NaN detected, marking unstable");
        return;
    }

    auto& sn = sim.nodesMut();
    size_t nc = std::min((size_t)a->ar_num_nodes, sn.size());
    if ((size_t)a->ar_num_nodes != sn.size() && !h->hasWarnedMismatch) {
        h->hasWarnedMismatch = true;
        ROR_LOGI("Node count delta: orig=%d mini=%zu", a->ar_num_nodes, sn.size());
    }
    for (size_t i = 0; i < nc; i++) {
        const auto& nd = a->ar_nodes[i];
        Ogre::Vector3 wp = a->ar_origin + nd.RelPosition;
        sn[i].pos = {wp.x, wp.y, wp.z};
        sn[i].vel = {nd.Velocity.x, nd.Velocity.y, nd.Velocity.z};
        sn[i].force = {nd.Forces.x, nd.Forces.y, nd.Forces.z};
        if (nd.nd_has_ground_contact || nd.nd_has_mesh_contact || (i < h->contacted.size() && h->contacted[i])) sim.markNodeContact(i);
    }
    sim.setLastGrabForce(h->lastGrabForce);

    auto& sb = sim.beamsMut();
    size_t bc = std::min((size_t)a->ar_num_beams, sb.size());
    int brk = 0;
    for (size_t i = 0; i < bc; i++) {
        const auto& bm = a->ar_beams[i];
        if (bm.bm_broken) brk++;
        sb[i].broken = bm.bm_broken;
        sb[i].disabled = bm.bm_disabled;
        sb[i].stress = bm.stress;
        sb[i].L = bm.L;
    }
    for (int i = (int)bc; i < a->ar_num_beams; i++) if (a->ar_beams[i].bm_broken) brk++;
    // Authentic RoR break sound is emitted directly by ActorForcesEuler via SoundScriptManager
    h->prevBroken = brk;
    sim.setBrokenCount(brk);

    auto& sw = sim.wheelsMut();
    size_t wc = std::min((size_t)a->ar_num_wheels, sw.size());
    float maxTyreSlip = 0.0f;
    for (int i = 0; i < a->ar_num_wheels; i++) {
        const auto& wl = a->ar_wheels[i];
        bool hasW = ((size_t)i < wc);
        if (hasW) {
            sw[i].speed = wl.wh_speed;
            sw[i].avg_speed = wl.wh_avg_speed;
            sw[i].detached = wl.wh_is_detached;
            sw[i].net_rp = wl.wh_net_rp;
            sw[i].skid_active = false;
        }
        if (wl.wh_is_detached) continue;
        bool needSkid = hasW && wl.wh_axis_node_0 && wl.wh_axis_node_1;
        for (int j = 0; j < wl.wh_num_nodes; j++) {
            const auto* wn = wl.wh_nodes[j];
            if (!wn || (!wn->nd_has_ground_contact && !wn->nd_has_mesh_contact)) continue;
            if (wn->nd_avg_collision_slip > maxTyreSlip) maxTyreSlip = wn->nd_avg_collision_slip;
            if (needSkid && !sw[i].skid_active && wn->nd_last_collision_gm &&
                wn->nd_avg_collision_slip > 3.5f && wn->nd_last_collision_slip.squaredLength() > 6.25f) {
                uint8_t k = 0;
                if (wn->nd_last_collision_gm->fx_type == RoR::Collisions::FX_HARD) k = 1;
                else if (wn->nd_last_collision_gm->fx_type == RoR::Collisions::FX_DUSTY) k = 2;
                else if (wn->nd_last_collision_gm->fx_type == RoR::Collisions::FX_CLUMPY) k = 3;
                if (!k) continue;
                Ogre::Vector3 ax = wl.wh_axis_node_1->RelPosition - wl.wh_axis_node_0->RelPosition;
                Ogre::Vector3 wp = a->ar_origin + wn->RelPosition;
                sw[i].skid_active = true;
                sw[i].skid_kind = k;
                sw[i].skid_node_parity = (uint8_t)(j & 1);
                sw[i].skid_slip = wn->nd_avg_collision_slip;
                sw[i].skid_width = std::max(0.20f, wl.wh_width);
                sw[i].skid_pos = {wp.x, wp.y, wp.z};
                sw[i].skid_axis = {ax.x, ax.y, ax.z};
            }
        }
    }
    sim.syncTelemetryFromOrig(a->ar_hydro_dir_state, a->ar_wheel_speed,
                              a->alb_pulse_state, a->tc_pulse_state,
                              a->getCruiseControl(), maxTyreSlip);
    if (RoR::App::GetSoundScriptManager()) {
        auto sc = RoR::App::GetSoundScriptManager()->consume(a->ar_instance_id);
        sim.syncSoundCaptureFromOrig(sc.onceMask, sc.pumpWork, sc.creakVal, sc.breakVal);
    }
    sim.syncAeroHydrosFromOrig(a->ar_hydro_aileron_state, a->ar_hydro_rudder_state, a->ar_hydro_elevator_state);
    if (a->ar_num_wings > 0) {
        auto& ws = sim.wingsMut();
        size_t wcnt = std::min((size_t)a->ar_num_wings, ws.size());
        for (size_t i = 0; i < wcnt; i++) {
            auto* fa = a->ar_wings[i].fa;
            if (!fa) continue;
            ws[i].aoa = fa->aoa;
            ws[i].broken = fa->broken;
            if (i < h->wingCtrl.size()) {
                float c = h->wingCtrl[i];
                ws[i].deflection = (c < 0.0f) ? (-c * ws[i].def.min_def) : (c * ws[i].def.max_def);
            }
        }
    }
    if (a->ar_num_aeroengines > 0) {
        auto& aps = sim.aeroPropsMut();
        auto& tjs = sim.turbojetsMut();
        size_t apIdx = 0, tjIdx = 0;
        if (a->getCruiseControl()) {
        a->UpdateCruiseControl(PHYSICS_DT);
    }
    for (int i = 0; i < a->ar_num_aeroengines; i++) {
            auto& ae = a->ar_aeroengines[i];
            if (!ae) continue;
            if (ae->getType() == RoR::AeroEngineType::AE_TURBOJET) {
                if (tjIdx < tjs.size()) {
                    auto* tj = static_cast<RoR::Turbojet*>(ae.GetRef());
                    tjs[tjIdx].rpm_pc = ae->getRPMpc();
                    tjs[tjIdx].ignition = ae->getIgnition();
                    tjs[tjIdx].failed = ae->isFailed();
                    tjs[tjIdx].reverse = ae->getReverse();
                    tjs[tjIdx].afterburner = tj ? (tj->getAfterburner() > 0.5f) : false;
                }
                tjIdx++;
            } else {
                if (apIdx < aps.size()) {
                    aps[apIdx].rpm = ae->getRPM();
                    aps[apIdx].ignition = ae->getIgnition();
                    aps[apIdx].failed = ae->isFailed();
                    aps[apIdx].reverse = ae->getReverse();
                }
                apIdx++;
            }
        }
    }
    if (!sim.airbrakesMut().empty()) {
        float abRatio = std::max(0.0f, std::min(1.0f, (float)a->ar_airbrake_intensity / 5.0f));
        for (auto& ab : sim.airbrakesMut()) ab.ratio = abRatio;
    }
    if (a->ar_engine) {
        int gbMode = 0;
        auto am = a->ar_engine->getAutoMode();
        if (am == RoR::SimGearboxMode::SEMI_AUTO) gbMode = 1;
        else if (am != RoR::SimGearboxMode::AUTO) gbMode = 2;
        sim.syncEngineFromOrig(
            a->ar_engine->getRPM(),
            a->ar_engine->getGear(),
            a->ar_engine->getClutch(),
            a->ar_engine->getTorque(),
            a->ar_engine->isRunning(),
            a->ar_engine->hasContact(),
            sim.controls.throttle,
            a->ar_engine->getTurboPSI(),
            gbMode);
    }
    {
        float aeroRpm = 0.0f;
        if (a->ar_num_aeroengines > 0 && a->ar_aeroengines[0]) aeroRpm = a->ar_aeroengines[0]->getRPM();
        if (h->netAnimKeyCount > 0) {
            g_meta_actor = a;
            g_step_mgr.UpdatePhysicsSimulation();
            g_meta_actor = nullptr;
        } else {
            g_meta_anim_bits.clear();
        }
        sim.syncNetMetaFromOrig(h->netFirstWheelNode, h->netAnimKeyCount, g_meta_anim_bits, aeroRpm);
    }
    sim.updateBounds();
}

bool StepActor(OrigActorHandle* h, mini::RigSim& sim) {
    if (!IsActive(h)) return false;
    RoR::Actor* a = h->actor.GetRef();

    // Forward controls from UI / AI into authentic RoR::Actor
    int mode = sim.controls.neutral ? 0 : (sim.controls.reverse ? -1 : 1);
    if (a->ar_engine) {
        if (mode != h->lastMode && a->ar_engine->getAutoMode() == RoR::SimGearboxMode::AUTO) {
            a->ar_engine->autoShiftSet(mode == 0 ? RoR::Engine::NEUTRAL
                                     : (mode < 0 ? RoR::Engine::REAR : RoR::Engine::DRIVE));
            h->lastMode = mode;
        }
        a->ar_engine->autoSetAcc(sim.controls.throttle);
        a->ar_engine->setAcc(sim.controls.throttle);
    }
    a->ar_brake = sim.controls.brake;
    a->ar_parking_brake = sim.controls.handbrake;
    a->ar_hydro_dir_command = std::max(-1.0f, std::min(1.0f, sim.controls.steer));
    float clAil = std::max(-1.0f, std::min(1.0f, sim.controls.aileron));
    float clRud = std::max(-1.0f, std::min(1.0f, sim.controls.rudder));
    float clElv = std::max(-1.0f, std::min(1.0f, sim.controls.elevator));
    a->ar_aileron = clAil;
    a->ar_rudder = clRud;
    a->ar_elevator = clElv;
    a->ar_hydro_aileron_command = clAil;
    a->ar_hydro_rudder_command = clRud;
    a->ar_hydro_elevator_command = clElv;
    a->ar_aerial_flap = std::max(0, std::min(5, sim.controls.flap_step));
    int abInt = (int)std::round(std::max(0.0f, std::min(1.0f, sim.controls.airbrake)) * 5.0f);
    if (abInt != h->prevAirbrake) {
        h->prevAirbrake = abInt;
        a->setAirbrakeIntensity((float)abInt);
    }
    if (a->ar_num_wings > 0) {
        float flapAng = FLAP_ANGLES[a->ar_aerial_flap];
        for (int i = 0; i < a->ar_num_wings; i++) {
            auto* fa = a->ar_wings[i].fa;
            if (!fa) continue;
            float ctrl = 0.0f;
            bool hasCtrl = true;
            switch (fa->type) {
            case 'a': ctrl = clAil; break;
            case 'b': ctrl = -clAil; break;
            case 'r': ctrl = clRud; break;
            case 'e': case 'S': case 'T': ctrl = clElv; break;
            case 'f': ctrl = flapAng; break;
            case 'c': case 'V': ctrl = (clAil + clElv) * 0.5f; break;
            case 'd': case 'U': ctrl = (-clAil + clElv) * 0.5f; break;
            case 'g': ctrl = (clAil + flapAng) * 0.5f; break;
            case 'h': ctrl = (-clAil + flapAng) * 0.5f; break;
            case 'i': ctrl = (-clElv + clRud) * 0.5f; break;
            case 'j': ctrl = (clElv + clRud) * 0.5f; break;
            default: hasCtrl = false; break;
            }
            if (hasCtrl) fa->setControlDeflection(ctrl);
            fa->updateVerticesPhysics();
            if (h->wingCtrl.size() < (size_t)a->ar_num_wings) h->wingCtrl.assign((size_t)a->ar_num_wings, 0.0f);
            h->wingCtrl[(size_t)i] = ctrl;
        }
    }
    {
        float boatThr = sim.controls.throttle - sim.controls.brake;
        if (sim.controls.reverse) boatThr = -sim.controls.throttle;
        for (int i = 0; i < a->ar_num_screwprops; i++) {
            if (a->ar_screwprops[i]) {
                a->ar_screwprops[i]->setThrottle(boatThr);
                a->ar_screwprops[i]->setRudder(sim.controls.rudder);
            }
        }
    }
    for (int i = 0; i < a->ar_num_aeroengines; i++) {
        if (a->ar_aeroengines[i]) {
            a->ar_aeroengines[i]->setThrottle(sim.controls.aero_throttle);
            a->ar_aeroengines[i]->setReverse(sim.controls.reverser);
        }
    }

    // RoR CalcCommands() reads playerInputValue (it overwrites commandValue every tick!)
    const float* cmdIn = sim.cmdKeyInputs();
    for (int k = 1; k <= MAX_COMMANDS; k++) {
        a->ar_command_key[k].playerInputValue = cmdIn[k];
    }

    // Apply Node Grabber (active grab + pinned grabs) directly to authentic RoR::Actor node forces
    auto applyGrabOrig = [&](const mini::GrabPin& g) -> float {
        if (g.node < 0 || g.node >= a->ar_num_nodes) return 0.0f;
        RoR::node_t& nd = a->ar_nodes[g.node];
        if (nd.nd_immovable || nd.mass <= 1e-4f) return 0.0f;
        float totalM = std::max(1.0f, a->ar_total_mass);
        float k_want = std::fmax(18000.0f, totalM * 18.0f) * g.power;
        float k = std::fmin(k_want, 12000.0f * nd.mass);
        float c = 1.8f * std::sqrt(k * nd.mass);
        Ogre::Vector3 wp = a->ar_origin + nd.RelPosition;
        Ogre::Vector3 tgt(g.target.x, g.target.y, g.target.z);
        Ogre::Vector3 f = (tgt - wp) * k - nd.Velocity * c;
        float maxF = std::fmin(std::fmax(2000.0f, totalM * 28.0f * g.power),
                               std::fmax(400.0f, nd.mass * 1600.0f * g.power));
        float fl = f.length();
        if (fl > maxF && fl > 1e-6f) { f *= (maxF / fl); fl = maxF; }
        nd.Forces += f;
        return fl;
    };
    for (const auto& pg : sim.pinned_grabs) applyGrabOrig(pg);
    h->lastGrabForce = applyGrabOrig(sim.active_grab);

    bool doUpdate = (h->stepCount % 33) == 0;
    try {
        g_step_actor = a; g_step_do_update = doUpdate;
        g_step_mgr.UpdatePhysicsSimulation();
        g_step_actor = nullptr;
    } catch (...) {
        h->valid = false;
        ROR_LOGE("StepActor exception, disabling orig handle");
        return false;
    }
    if (doUpdate) {
        if (h->contacted.size() < (size_t)a->ar_num_nodes) h->contacted.assign((size_t)a->ar_num_nodes, 0);
        for (int i = 0; i < a->ar_num_nodes; i++) {
            const auto& nd = a->ar_nodes[i];
            if (nd.nd_has_ground_contact || nd.nd_has_mesh_contact) h->contacted[(size_t)i] = 1;
        }
    }
    if (!std::isfinite(a->ar_nodes[0].AbsPosition.y) || !std::isfinite(a->ar_nodes[0].RelPosition.x)) {
        h->valid = false;
        ROR_LOGE("Actor NaN detected in StepActor");
    }
    h->stepCount++;
    return h->valid;
}

void TranslateActor(OrigActorHandle* h, float dx, float dy, float dz) {
    if (!IsActive(h)) return;
    RoR::Actor* a = h->actor.GetRef();
    Ogre::Vector3 d(dx, dy, dz);
    for (int i = 0; i < a->ar_num_nodes; i++) {
        a->ar_nodes[i].RelPosition += d;
        a->ar_nodes[i].AbsPosition = a->ar_origin + a->ar_nodes[i].RelPosition;
    }
}

void RotateActorYaw(OrigActorHandle* h, float rad, float cx, float cy, float cz) {
    if (!IsActive(h)) return;
    RoR::Actor* a = h->actor.GetRef();
    float cs = std::cos(rad), sn = std::sin(rad);
    for (int i = 0; i < a->ar_num_nodes; i++) {
        Ogre::Vector3 wp = a->ar_origin + a->ar_nodes[i].RelPosition;
        float dx = wp.x - cx, dz = wp.z - cz;
        wp.x = cx + dx * cs + dz * sn;
        wp.z = cz - dx * sn + dz * cs;
        a->ar_nodes[i].RelPosition = wp - a->ar_origin;
        a->ar_nodes[i].AbsPosition = wp;
    }
}

void ZeroActorMotion(OrigActorHandle* h) {
    if (!IsActive(h)) return;
    RoR::Actor* a = h->actor.GetRef();
    for (int i = 0; i < a->ar_num_nodes; i++) {
        a->ar_nodes[i].Velocity = Ogre::Vector3::ZERO;
        a->ar_nodes[i].Forces = Ogre::Vector3::ZERO;
    }
}

void ResetActorInPlace(OrigActorHandle* h, mini::RigSim& sim, bool startEngine) {
    if (!h || !h->actor) return;
    RoR::Actor* a = h->actor.GetRef();
    mini::Stats st = sim.stats();
    float fx = -1.0f, fz = 0.0f; sim.forward(fx, fz);
    float yawDeg = 0.0f;
    if (std::isfinite(fx) && std::isfinite(fz) && (fx * fx + fz * fz) > 1e-4f)
        yawDeg = std::atan2(fz, -fx) * 57.2957795f;

    // Mirror authentic Actor::SyncReset() public state resets
    a->ar_hydro_dir_state = 0.0f;
    a->ar_hydro_aileron_state = 0.0f;
    a->ar_hydro_rudder_state = 0.0f;
    a->ar_hydro_elevator_state = 0.0f;
    a->ar_hydro_dir_wheel_display = 0.0f;
    a->ar_hydro_dir_command = 0.0f;
    a->ar_hydro_aileron_command = 0.0f;
    a->ar_hydro_rudder_command = 0.0f;
    a->ar_hydro_elevator_command = 0.0f;
    a->ar_aileron = 0.0f;
    a->ar_rudder = 0.0f;
    a->ar_elevator = 0.0f;
    a->ar_aerial_flap = 0;
    a->ar_brake = 0.0f;
    a->ar_fusedrag = Ogre::Vector3::ZERO;
    a->setBlinkType(RoR::BlinkType::BLINK_NONE);
    a->ar_parking_brake = false;
    a->ar_trailer_parking_brake = false;
    a->cc_mode = false;
    a->ar_avg_wheel_speed = 0.0f;
    a->ar_wheel_speed = 0.0f;
    a->ar_wheel_spin = 0.0f;
    a->setAirbrakeIntensity(0.0f);

    for (int i = 0; i < a->ar_num_beams && i < (int)h->restL.size(); i++) {
        auto& b = a->ar_beams[i];
        b.L = h->restL[i]; b.strength = h->restStr[i];
        b.default_beam_deform = h->restDef[i];
        b.maxposstress = h->restMaxP[i]; b.maxnegstress = h->restMaxN[i];
        b.minmaxposnegstress = h->restMM[i];
        b.bm_broken = false; b.bm_disabled = false; b.stress = 0.0f;
        b.debug_v = 0.0f;
    }
    for (auto& hk : a->ar_hooks) {
        if (hk.hk_beam) hk.hk_beam->bm_disabled = true;
    }
    for (auto& ti : a->ar_ties) {
        ti.ti_locked_ropable = nullptr;
        if (ti.ti_beam) ti.ti_beam->bm_disabled = true;
    }
    for (auto& rp : a->ar_ropables) {
        rp.attached_ties = 0;
        rp.attached_ropes = 0;
    }
    for (int i = 0; i < a->ar_num_wheels; i++) {
        auto& wl = a->ar_wheels[i];
        wl.wh_is_detached = false;
        wl.wh_speed = 0.0f; wl.wh_avg_speed = 0.0f;
        wl.wh_torque = 0.0f; wl.wh_last_retorque = 0.0f; wl.wh_net_rp = 0.0f;
    }
    for (int i = 0; i < a->ar_num_aeroengines; i++) if (a->ar_aeroengines[i]) a->ar_aeroengines[i]->reset();
    for (int i = 0; i < a->ar_num_screwprops; i++) if (a->ar_screwprops[i]) a->ar_screwprops[i]->reset();
    for (int i = 0; i < a->ar_num_rotators; i++) a->ar_rotators[i].angle = 0.0f;
    for (int i = 0; i < a->ar_num_wings; i++) {
        if (a->ar_wings[i].fa) { a->ar_wings[i].fa->broken = false; a->ar_wings[i].fa->aoa = 0.0f; }
    }
    if (a->ar_autopilot) a->ar_autopilot->reset();
    if (a->m_buoyance) a->m_buoyance->sink = false;
    for (auto& hb : a->ar_hydros) hb.hb_inertia.ResetCmdKeyDelay();
    for (int i = 1; i <= MAX_COMMANDS; i++) {
        a->ar_command_key[i].commandValue = 0.0f;
        a->ar_command_key[i].triggerInputValue = 0.0f;
        a->ar_command_key[i].playerInputValue = 0.0f;
        for (auto& cb : a->ar_command_key[i].beams) {
            if (cb.cmb_state) { cb.cmb_state->auto_moving_mode = 0; cb.cmb_state->pressed_center_mode = false; }
        }
    }
    a->resetSlideNodes();

    // Reposition ABOVE ground and water BEFORE resetting/starting the engine
    h->prevBroken = 0;
    h->lastMode = 1;
    h->prevAirbrake = -1;
    h->prevStarter = false;
    std::fill(h->contacted.begin(), h->contacted.end(), 0);
    std::fill(h->wingCtrl.begin(), h->wingCtrl.end(), 0.0f);
    h->lastGrabForce = 0.0f;
    sim.clearNodeContacts();
    PlaceActorNodes(h, sim.terrain, st.com_x, st.max_y + 1.0f, st.com_z, yawDeg, 0.08f);

    // Reset & restart (or dry/offStart) engine strictly matching authentic Actor::SyncReset()
    if (a->ar_engine) {
        a->ar_engine->setWheelSpin(0.0f);
        a->ar_engine->setHydroPump(0.0f);
        a->ar_engine->setPrime(0.0f);
        if (startEngine) a->ar_engine->startEngine();
        else a->ar_engine->offStart();
    }
    if (RoR::App::GetSoundScriptManager()) {
        RoR::App::GetSoundScriptManager()->consume(a->ar_instance_id);
    }

    a->UpdateBoundingBoxes();
    a->calculateAveragePosition();
    a->ar_state = RoR::ActorState::LOCAL_SIMULATED;
    a->ar_physics_paused = false;
    a->m_ongoing_reset = false;
    h->valid = true;
    SyncFromActor(h, sim);
}

void TeleportActorTo(OrigActorHandle* h, float wx, float wz, mini::RigSim& sim) {
    if (!h || !h->actor) return;
    RoR::Actor* a = h->actor.GetRef();
    if (!a->ar_nodes || a->ar_num_nodes <= 0) return;

    double cx = 0.0, cz = 0.0;
    float minY = 1e9f, maxY = -1e9f;
    for (int i = 0; i < a->ar_num_nodes; i++) {
        Ogre::Vector3 wp = a->ar_origin + a->ar_nodes[i].RelPosition;
        cx += wp.x; cz += wp.z;
        if (!a->ar_nodes[i].nd_no_ground_contact) {
            minY = std::min(minY, wp.y);
            maxY = std::max(maxY, wp.y);
        }
    }
    cx /= (double)a->ar_num_nodes;
    cz /= (double)a->ar_num_nodes;
    if (minY > 1e8f) { minY = 0.0f; maxY = 1.0f; }

    float dx = wx - (float)cx;
    float dz = wz - (float)cz;

    const mini::TerrainField* tf = sim.terrain;
    if (tf && tf->active) SyncTerrainAt(tf, wx, wz);
    float maxTargetY = 0.0f;
    if (tf && tf->active) {
        float baseTarget = tf->sampleTop(wx, wz, 250.0f);
        if (g_col) {
            float cg = g_col->getSurfaceHeight(wx, wz);
            if (std::isfinite(cg) && cg > baseTarget && cg < baseTarget + 250.0f) baseTarget = cg;
        }
        float maxLim = baseTarget + (maxY - minY) + 2.0f;
        maxTargetY = baseTarget;
        for (int i = 0; i < a->ar_num_nodes; i++) {
            if (a->ar_nodes[i].nd_no_ground_contact) continue;
            Ogre::Vector3 wp = a->ar_origin + a->ar_nodes[i].RelPosition;
            float nx = wp.x + dx, nz = wp.z + dz;
            float surfY = tf->sampleSurfaceBelow(nx, nz, maxLim, true);
            if (g_col) {
                float csy = g_col->getSurfaceHeightBelow(nx, nz, maxLim);
                if (std::isfinite(csy) && csy <= maxLim && csy > surfY) surfY = csy;
            }
            float relY = wp.y - minY;
            maxTargetY = std::max(maxTargetY, surfY - relY);
        }
        if (tf->hasWater) maxTargetY = std::max(maxTargetY, tf->waterY);
    }
    float dy = (maxTargetY + 0.14f) - minY;

    for (int i = 0; i < a->ar_num_nodes; i++) {
        auto& nd = a->ar_nodes[i];
        Ogre::Vector3 wp = a->ar_origin + nd.RelPosition;
        if (!nd.nd_immovable) {
            wp.x += dx; wp.y += dy; wp.z += dz;
        }
        nd.RelPosition = wp;
        nd.AbsPosition = wp;
        nd.Velocity = Ogre::Vector3::ZERO;
        nd.Forces = Ogre::Vector3::ZERO;
        nd.nd_has_ground_contact = false;
        nd.nd_has_mesh_contact = false;
    }
    a->ar_origin = Ogre::Vector3::ZERO;
    for (int i = 0; i < a->ar_num_wheels; i++) {
        auto& wl = a->ar_wheels[i];
        wl.wh_speed = 0.0f; wl.wh_avg_speed = 0.0f;
        wl.wh_torque = 0.0f; wl.wh_last_retorque = 0.0f; wl.wh_net_rp = 0.0f;
    }
    h->valid = true;
    SyncFromActor(h, sim);
    ROR_LOGI("TeleportActorTo(%.1f, %.1f) dy=%.2f", wx, wz, dy);
}

void ApplySaveState(OrigActorHandle* h,
                    const std::vector<float>& npos,
                    const std::vector<float>& bL,
                    const std::vector<int>& bBrk,
                    const std::vector<int>& bDis,
                    bool engContact, bool engRunning,
                    float engRpm, int engGear, int gearboxMode,
                    mini::RigSim& sim) {
    if (!h || !h->actor) return;
    RoR::Actor* a = h->actor.GetRef();
    a->ar_origin = Ogre::Vector3::ZERO;
    for (int i = 0; i < a->ar_num_nodes && (size_t)i * 6 + 5 < npos.size(); i++) {
        auto& nd = a->ar_nodes[i];
        nd.RelPosition = Ogre::Vector3(npos[i * 6 + 0], npos[i * 6 + 1], npos[i * 6 + 2]);
        nd.AbsPosition = nd.RelPosition;
        nd.Velocity    = Ogre::Vector3(npos[i * 6 + 3], npos[i * 6 + 4], npos[i * 6 + 5]);
        nd.Forces      = Ogre::Vector3::ZERO;
        nd.nd_has_ground_contact = false;
        nd.nd_has_mesh_contact = false;
    }
    int brk = 0;
    for (int i = 0; i < a->ar_num_beams && (size_t)i < bL.size(); i++) {
        auto& b = a->ar_beams[i];
        b.L = bL[i];
        b.bm_broken = ((size_t)i < bBrk.size() && bBrk[i] != 0);
        b.bm_disabled = ((size_t)i < bDis.size() && bDis[i] != 0);
        b.stress = 0.0f;
        if (b.bm_broken) brk++;
    }
    for (int i = 0; i < a->ar_num_wheels; i++) {
        auto& wl = a->ar_wheels[i];
        wl.wh_speed = 0.0f; wl.wh_avg_speed = 0.0f;
        wl.wh_torque = 0.0f; wl.wh_last_retorque = 0.0f; wl.wh_net_rp = 0.0f;
    }
    if (a->ar_engine) {
        char am = (gearboxMode == 1) ? 1 : (gearboxMode >= 2 ? 2 : 0);
        char asel = (am == 0) ? (engGear < 0 ? (char)RoR::Engine::REAR : (engGear == 0 ? (char)RoR::Engine::NEUTRAL : (char)RoR::Engine::DRIVE))
                              : (char)RoR::Engine::MANUALMODE;
        a->ar_engine->pushNetworkState(engRpm, 0.0f, 0.0f, engGear, engRunning, engContact, am, asel);
        h->lastMode = (engGear < 0) ? -1 : (engGear == 0 ? 0 : 1);
    }
    h->prevBroken = brk;
    h->valid = true;
    SyncFromActor(h, sim);
}

void ToggleContact(OrigActorHandle* h) {
    if (IsActive(h) && h->actor->ar_engine) h->actor->ar_engine->toggleContact();
}
void QuickStartEngine(OrigActorHandle* h) {
    if (IsActive(h) && h->actor->ar_engine && !h->actor->ar_engine->isRunning()) h->actor->ar_engine->startEngine();
}
void SetStarter(OrigActorHandle* h, bool on) {
    if (!IsActive(h) || !h->actor->ar_engine) return;
    if (on && !h->prevStarter && h->actor->ar_engine->hasContact() && !h->actor->ar_engine->isRunning()) {
        h->actor->ar_engine->startEngine();
    }
    h->prevStarter = on;
}
void ShiftGear(OrigActorHandle* h, int delta) {
    if (IsActive(h) && h->actor->ar_engine) h->actor->ar_engine->shift(delta);
}
void ToggleGearboxMode(OrigActorHandle* h) {
    if (IsActive(h) && h->actor->ar_engine) h->actor->ar_engine->toggleAutoMode();
}
void SetManualClutch(OrigActorHandle* h, float val) {
    if (IsActive(h) && h->actor->ar_engine) h->actor->ar_engine->setManualClutch(val);
}
void ToggleWheelDiff(OrigActorHandle* h) {
    if (IsActive(h)) h->actor->toggleWheelDiffMode();
}
void ToggleAxleDiff(OrigActorHandle* h) {
    if (IsActive(h)) h->actor->toggleAxleDiffMode();
}
void SetAeroIgnition(OrigActorHandle* h, bool on) {
    if (!IsActive(h)) return;
    for (int i = 0; i < h->actor->ar_num_aeroengines; i++) {
        if (h->actor->ar_aeroengines[i]) h->actor->ar_aeroengines[i]->setIgnition(on);
    }
}

void StepInterActorPhysics() {
    g_step_mgr.SyncWithSimThread();
}

void StepWave(int steps) {
    if (g_wave && g_tf && g_tf->hasWater && steps > 0) {
        g_wave->FrameStepWaveField(PHYSICS_DT * (float)steps);
    }
}

bool HasInterActorLinks() {
    for (const auto& a : g_step_mgr.GetActors()) {
        if (!a) continue;
        if (a->isLocked() || a->isTied() || !a->ar_ropes.empty()) return true;
    }
    return false;
}

void ToggleCruiseControl(OrigActorHandle* h) {
    if (IsActive(h)) h->actor->cruisecontrolToggle();
}
void ToggleTransferCaseMode(OrigActorHandle* h) {
    if (IsActive(h)) h->actor->toggleTransferCaseMode();
}
void ToggleTransferCaseRatio(OrigActorHandle* h) {
    if (IsActive(h)) h->actor->toggleTransferCaseGearRatio();
}
std::string GetTransferCaseName(const OrigActorHandle* h) {
    if (!IsActive(h)) return "";
    return h->actor->getTransferCaseName();
}
bool ToggleHooks(OrigActorHandle* h, int group) {
    if (!IsActive(h)) return false;
    h->actor->hookToggle(group, RoR::ActorLinkingRequestType::HOOK_TOGGLE, RoR::NODENUM_INVALID);
    return h->actor->isLocked();
}
bool ToggleTies(OrigActorHandle* h, int group) {
    if (!IsActive(h)) return false;
    h->actor->tieToggle(group, RoR::ActorLinkingRequestType::TIE_TOGGLE);
    return h->actor->isTied();
}
bool ToggleRopes(OrigActorHandle* h, int group) {
    if (!IsActive(h)) return false;
    h->actor->ropeToggle(group, RoR::ActorLinkingRequestType::ROPE_TOGGLE);
    return true;
}

} // namespace ror_orig

// --- RoR::GameContext / RoR::Terrain implementations backed by mini::TerrainField ---
namespace RoR {
ActorManager* GameContext::GetActorManager() { return &::g_step_mgr; }
TerrainPtr GameContext::GetTerrain() {
    if (!ror_orig::g_terrain) ror_orig::SyncTerrain(nullptr);
    return ror_orig::g_terrain;
}
extern "C" float ror_fast_height(float x, float z) {
    if (!ror_orig::g_tf || !ror_orig::g_tf->active) return 0.0f;
    return ror_orig::g_tf->sampleHeightOnly(x, z);
}
extern "C" void ror_fast_normal(float x, float z, float* out3) {
    if (!ror_orig::g_tf || !ror_orig::g_tf->active) { out3[0] = 0.0f; out3[1] = 1.0f; out3[2] = 0.0f; return; }
    float y = 0.0f; mini::V3 n{0, 1, 0};
    ror_orig::g_tf->sample(x, z, y, n);
    out3[0] = n.x; out3[1] = n.y; out3[2] = n.z;
}
extern "C" void* ror_fast_ground_model(float x, float z) {
    if (!ror_orig::g_col) return nullptr;
    const mini::TerrainField* tf = ror_orig::g_tf;
    if (tf && tf->active && tf->landuseW > 0 && tf->landuseH > 0 && !tf->landuseIdx.empty() && !ror_orig::g_tfGmPtrs.empty()) {
        int ix = std::max(0, std::min(tf->landuseW - 1, (int)(x / std::fmax(1.0f, tf->worldX) * (float)tf->landuseW)));
        int iz = std::max(0, std::min(tf->landuseH - 1, (int)(z / std::fmax(1.0f, tf->worldZ) * (float)tf->landuseH)));
        uint8_t gi = tf->landuseIdx[(size_t)iz * (size_t)tf->landuseW + (size_t)ix];
        if (gi < ror_orig::g_tfGmPtrs.size() && ror_orig::g_tfGmPtrs[gi])
            return ror_orig::g_tfGmPtrs[gi];
    }
    return ror_orig::g_col->defaultgroundgm;
}
float Terrain::getHeightAt(float x, float z) {
    return ror_fast_height(x, z);
}
Ogre::Vector3 Terrain::GetNormalAt(float x, float, float z) {
    if (!ror_orig::g_tf || !ror_orig::g_tf->active) return Ogre::Vector3::UNIT_Y;
    float y = 0.0f; mini::V3 n{0, 1, 0};
    ror_orig::g_tf->sample(x, z, y, n);
    return Ogre::Vector3(n.x, n.y, n.z);
}
Ogre::Vector3 Terrain::getMaxTerrainSize() {
    if (!ror_orig::g_tf || !ror_orig::g_tf->active) return Ogre::Vector3(3000.0f, 500.0f, 3000.0f);
    return Ogre::Vector3(ror_orig::g_tf->worldX, ror_orig::g_col ? 2000.0f : 500.0f, ror_orig::g_tf->worldZ);
}
} // namespace RoR
