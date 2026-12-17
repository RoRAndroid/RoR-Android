// mini_rig.h
// Ядро физики Rigs of Rods: узлы/балки, колёса, трансмиссия, граббер, рельеф+вода, столкновения машин и анимации.
// Лицензия: GPLv3.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include "mini_drive.h"

namespace mini {

static const float kPhysicsDt = 0.0005f;
static const float GRAVITY = -9.807f;
static const float DEFAULT_DRAG = 0.05f;

struct V3 { float x, y, z; };
static inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline V3& operator+=(V3& a, V3 b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
static inline V3& operator-=(V3& a, V3 b) { a.x -= b.x; a.y -= b.y; a.z -= b.z; return a; }
static inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline V3 norm(V3 a) { float l = std::sqrt(dot(a, a)); return l > 1e-6f ? a * (1.0f / l) : V3{0, 0, 0}; }

struct ColTri
{
    V3 a, b, c, n;
    float minX, maxX, minY, maxY, minZ, maxZ;
};

static inline V3 closestPointTri(V3 p, V3 a, V3 b, V3 c)
{
    V3 ab = b - a, ac = c - a, ap = p - a;
    float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    V3 bp = p - b;
    float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return b;
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return a + ab * (d1 / (d1 - d3));
    V3 cp = p - c;
    float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return c;
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return a + ac * (d2 / (d2 - d6));
    float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    float denom = 1.0f / (va + vb + vc);
    float v = vb * denom, w = vc * denom;
    return a + ab * v + ac * w;
}

struct TerrainField
{
    bool active = false;
    int gridW = 0, gridH = 0;
    float worldX = 2000.0f, worldZ = 2000.0f;
    bool hasWater = false;
    float waterY = 0.0f;
    std::vector<float> heights;

    // 2D-сетка статических коллизий (.odef меши и боксы)
    std::vector<ColTri> colTris;
    float colMinX = 0, colMinZ = 0, colCell = 10.0f;
    int colW = 0, colH = 0;
    std::vector<int> colStart, colItems;

    void buildColGrid()
    {
        colStart.clear(); colItems.clear(); colW = colH = 0;
        if (colTris.empty()) return;
        float x0 = 1e9f, z0 = 1e9f, x1 = -1e9f, z1 = -1e9f;
        for (const ColTri& t : colTris)
        {
            x0 = std::fmin(x0, t.minX); z0 = std::fmin(z0, t.minZ);
            x1 = std::fmax(x1, t.maxX); z1 = std::fmax(z1, t.maxZ);
        }
        colMinX = x0 - 1.0f; colMinZ = z0 - 1.0f;
        float span = std::fmax(x1 - colMinX, z1 - colMinZ) + 2.0f;
        colCell = std::fmax(8.0f, span / 256.0f);
        colW = std::min(512, std::max(1, (int)std::ceil((x1 - colMinX + 2.0f) / colCell)));
        colH = std::min(512, std::max(1, (int)std::ceil((z1 - colMinZ + 2.0f) / colCell)));
        int totalCells = colW * colH;
        colStart.assign((size_t)totalCells + 1, 0);
        for (const ColTri& t : colTris)
        {
            int cx0 = std::max(0, std::min(colW - 1, (int)std::floor((t.minX - colMinX) / colCell)));
            int cx1 = std::max(0, std::min(colW - 1, (int)std::floor((t.maxX - colMinX) / colCell)));
            int cz0 = std::max(0, std::min(colH - 1, (int)std::floor((t.minZ - colMinZ) / colCell)));
            int cz1 = std::max(0, std::min(colH - 1, (int)std::floor((t.maxZ - colMinZ) / colCell)));
            for (int z = cz0; z <= cz1; z++)
                for (int x = cx0; x <= cx1; x++)
                    colStart[(size_t)z * colW + x + 1]++;
        }
        for (int i = 1; i <= totalCells; i++) colStart[i] += colStart[i - 1];
        colItems.assign((size_t)colStart[totalCells], 0);
        std::vector<int> cur = colStart;
        for (int ti = 0; ti < (int)colTris.size(); ti++)
        {
            const ColTri& t = colTris[ti];
            int cx0 = std::max(0, std::min(colW - 1, (int)std::floor((t.minX - colMinX) / colCell)));
            int cx1 = std::max(0, std::min(colW - 1, (int)std::floor((t.maxX - colMinX) / colCell)));
            int cz0 = std::max(0, std::min(colH - 1, (int)std::floor((t.minZ - colMinZ) / colCell)));
            int cz1 = std::max(0, std::min(colH - 1, (int)std::floor((t.maxZ - colMinZ) / colCell)));
            for (int z = cz0; z <= cz1; z++)
                for (int x = cx0; x <= cx1; x++)
                    colItems[cur[(size_t)z * colW + x]++] = ti;
        }
    }

    float sampleSurface(float x, float z, float maxAboveTerrain) const
    {
        float y = 0.0f; V3 n{0, 1, 0};
        sample(x, z, y, n);
        if (hasWater && y < waterY) y = waterY;
        float topLimit = y + maxAboveTerrain;
        if (colW > 0 && colH > 0)
        {
            int cx = (int)std::floor((x - colMinX) / colCell);
            int cz = (int)std::floor((z - colMinZ) / colCell);
            if (cx >= 0 && cx < colW && cz >= 0 && cz < colH)
            {
                int c = cz * colW + cx;
                for (int i = colStart[c]; i < colStart[c + 1]; i++)
                {
                    const ColTri& t = colTris[colItems[i]];
                    if (t.maxY > topLimit || std::fabs(t.n.y) < 0.25f) continue;
                    if (x < t.minX || x > t.maxX || z < t.minZ || z > t.maxZ) continue;
                    float v0x = t.c.x - t.a.x, v0z = t.c.z - t.a.z;
                    float v1x = t.b.x - t.a.x, v1z = t.b.z - t.a.z;
                    float v2x = x - t.a.x,     v2z = z - t.a.z;
                    float dot00 = v0x * v0x + v0z * v0z;
                    float dot01 = v0x * v1x + v0z * v1z;
                    float dot02 = v0x * v2x + v0z * v2z;
                    float dot11 = v1x * v1x + v1z * v1z;
                    float dot12 = v1x * v2x + v1z * v2z;
                    float denom = dot00 * dot11 - dot01 * dot01;
                    if (std::fabs(denom) < 1e-8f) continue;
                    float invD = 1.0f / denom;
                    float u = (dot11 * dot02 - dot01 * dot12) * invD;
                    float v = (dot00 * dot12 - dot01 * dot02) * invD;
                    if (u >= -0.02f && v >= -0.02f && (u + v) <= 1.02f)
                    {
                        float hy = t.a.y + u * (t.c.y - t.a.y) + v * (t.b.y - t.a.y);
                        if (hy <= topLimit && hy > y) y = hy;
                    }
                }
            }
        }
        return y;
    }

    float sampleTop(float x, float z, float maxAboveTerrain) const
    {
        float y = 0.0f; V3 n{0, 1, 0};
        sample(x, z, y, n);
        if (hasWater && y < waterY) y = waterY;
        float topLimit = y + maxAboveTerrain;
        if (colW > 0 && colH > 0)
        {
            int cx = (int)std::floor((x - colMinX) / colCell);
            int cz = (int)std::floor((z - colMinZ) / colCell);
            if (cx >= 0 && cx < colW && cz >= 0 && cz < colH)
            {
                int c = cz * colW + cx;
                for (int i = colStart[c]; i < colStart[c + 1]; i++)
                {
                    const ColTri& t = colTris[colItems[i]];
                    if (t.maxY > topLimit || t.n.y < 0.25f) continue;
                    if (x < t.minX || x > t.maxX || z < t.minZ || z > t.maxZ) continue;
                    if (t.maxY > y) y = t.maxY;
                }
            }
        }
        return y;
    }

    void sample(float x, float z, float& outY, V3& outNorm) const
    {
        if (!active || gridW < 2 || gridH < 2 || heights.empty())
        {
            outY = 0.0f; outNorm = {0, 1, 0}; return;
        }
        float gx = std::fmin(std::fmax(x / worldX, 0.0f), 1.0f) * (float)(gridW - 1);
        float gz = std::fmin(std::fmax(z / worldZ, 0.0f), 1.0f) * (float)(gridH - 1);
        int ix = std::min((int)gx, gridW - 2);
        int iz = std::min((int)gz, gridH - 2);
        float fx = gx - (float)ix;
        float fz = gz - (float)iz;

        float h00 = heights[(size_t)iz * (size_t)gridW + (size_t)ix];
        float h10 = heights[(size_t)iz * (size_t)gridW + (size_t)(ix + 1)];
        float h01 = heights[(size_t)(iz + 1) * (size_t)gridW + (size_t)ix];
        float h11 = heights[(size_t)(iz + 1) * (size_t)gridW + (size_t)(ix + 1)];

        float h0 = h00 + (h10 - h00) * fx;
        float h1 = h01 + (h11 - h01) * fx;
        outY = h0 + (h1 - h0) * fz;

        float dx = worldX / (float)(gridW - 1);
        float dz = worldZ / (float)(gridH - 1);
        float dhdx = ((h10 - h00) * (1.0f - fz) + (h11 - h01) * fz) / std::fmax(dx, 1e-4f);
        float dhdz = ((h01 - h00) * (1.0f - fx) + (h11 - h10) * fx) / std::fmax(dz, 1e-4f);
        outNorm = norm(V3{-dhdx, 1.0f, -dhdz});
    }
};

struct SimNode
{
    float x = 0, y = 0, z = 0;
    float mass = 0;
    bool tyre = false;
    bool rim = false;
    bool immovable = false;
    bool no_ground_contact = false;
    bool is_cinecam = false;
    float cinecam_mass = 20.0f;
    bool loaded = false;
    bool override_mass = false;
    float friction = 1.0f;
    float override_weight = 0;
    float minimass = 50.0f;
    int lockgroup = -1;
    std::string name;
};

struct SimBeam
{
    int n1 = 0, n2 = 0;
    float k = 0, d = 0, L = 0, strength = 1e9f;
    bool deformable = false;
    float deform = 1e30f;
    float plastic = 0.0f;
    bool is_virtual = false;
    bool is_rope = false;
    bool is_support = false;
    int shock_kind = 0; // 0=none, 1=SHOCK1, 2=SHOCK2, 3=SHOCK3
    int shock_idx = -1;
    float shortbound = 0.0f;
    float longbound = 4.0f;
    bool hydro = false;
    bool hydro_dir = false;
    bool hydro_speed_coupled = false;
    float hydro_speed = 0;
};

struct SimShock
{
    float sbd_spring = 9000000.0f;
    float sbd_damp = 12000.0f;
    bool soft_bump = false;
    float spring_in = 0.0f, damp_in = 0.0f, sprog_in = 0.0f, dprog_in = 0.0f;
    float spring_out = 0.0f, damp_out = 0.0f, sprog_out = 0.0f, dprog_out = 0.0f;
    float split_in = 0.0f, dslow_in = 1.0f, dfast_in = 1.0f;
    float split_out = 0.0f, dslow_out = 1.0f, dfast_out = 1.0f;
};

struct SimRailGroup
{
    unsigned int id = 0;
    std::vector<int> beam_indices;
    bool is_loop = false;
};

struct SimSlideNode
{
    int slide_node = -1;
    int rail_idx = -1;
    float spring_rate = 9000000.0f;
    float break_force = 1e30f;
    float tolerance = 0.0f;
    float attach_rate = 1.0f;
    float attach_dist = 0.1f;
};

struct SimMaterialFlare
{
    int flare_idx = 0;
    std::string material_name;
};

struct SimTri
{
    int n0 = 0, n1 = 0, n2 = 0;
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0, u2 = 0, v2 = 0;
    bool backmesh = false;
};

struct SimWheel
{
    int axis1 = 0, axis2 = 0;
    int base = 0, rays = 0;
    float radius = 0, mass = 0;
    int propulsion = 0;
    bool braked = false;
    int braking = 0;
    int arm = -1;
    float rim_radius = 0;
    bool side_left = true;
    std::string mesh_name;
    std::string material_name;
    int rim_base = -1;
    bool is_flexwheel = false;
    std::string tyre_mesh_name;
};

struct ManagedMat
{
    std::string name;
    std::string diffuse;
    std::string damaged;
    std::string spec;
    bool double_sided = false;
    bool transparent = false;
};

struct SimAnim
{
    enum Src {
        NONE = 0, STEERING_WHEEL, ACCEL, BRAKES, CLUTCH, PARKING,
        SPEEDO, TACHO, SHIFT_LR, SHIFT_BF, SEQ_SHIFT,
        GEAR_NEUTRAL, GEAR_REVERSE, GEAR_FORWARD, ROLL, PITCH,
        IGNITION, DIFFLOCK, TORQUE
    };
    enum Mode {
        ROT_X = 1, ROT_Y = 2, ROT_Z = 4,
        OFF_X = 8, OFF_Y = 16, OFF_Z = 32
    };
    Src src = NONE;
    int mode = 0;
    float ratio = 1.0f;
    float lower = -1e9f, upper = 1e9f;
    int param = 0;
    bool auto_animate = false;
    bool no_flip = false;
    bool bounce = false;
};

struct SimProp
{
    int ref = -1, nx = -1, ny = -1;
    float ox = 0, oy = 0, oz = 0;
    float rx = 0, ry = 0, rz = 0;
    std::string mesh_name;
    bool has_dashboard = false;
    std::string wheel_mesh;
    float wox = 0, woy = 0, woz = 0;
    bool wheel_off_set = false;
    float wheel_rot_deg = 160.0f;
    char beacon_type = 0; // 0=none, 'b'=beacon, 'r'=redbeacon, 'p'=lightbar
    float br = 1.0f, bg = 0.5f, bb = 0.0f;
    std::vector<SimAnim> anims;
};

struct SimFlare
{
    enum Type : char {
        HEADLIGHT = 'f', HIGH_BEAM = 'h', FOG_LIGHT = 'g', SIDELIGHT = 's',
        TAIL_LIGHT = 't', BRAKE_LIGHT = 'b', REVERSE_LIGHT = 'R',
        BLINKER_LEFT = 'l', BLINKER_RIGHT = 'r', USER = 'u', DASHBOARD = 'd'
    };
    int ref = -1, nx = -1, ny = -1;
    float ox = 0, oy = 0, oz = 0;
    Type type = HEADLIGHT;
    int control_num = -1;
    float blink_delay = 0.0f;
    float size = 0.5f;
    float cr = 1.0f, cg = 0.96f, cb = 0.85f;
};

struct SimFlexbody
{
    int ref = -1, nx = -1, ny = -1;
    float ox = 0, oy = 0, oz = 0;
    float rx = 0, ry = 0, rz = 0;
    std::string mesh_name;
    std::vector<int> forset;
    std::vector<SimAnim> anims;
};

struct SimCinecam
{
    float x = 0, y = 0, z = 0;
    int nodes[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
};

struct SimCommandBeam
{
    int key = 0;
    int beam_idx = -1;
    int state_idx = -1;
    float speed = 0.0f;
    float boundary = 1.0f;
    float center = 1.0f;
    float engine_coupling = 1.0f;
    bool is_contraction = false;
    bool force_restricted = false;
    bool autocenter = false;
    bool needs_engine = true;
    bool is_1press = false;
    bool is_1press_center = false;
};

struct SimRotator
{
    int axis1 = -1, axis2 = -1;
    int nodes1[4] = {-1, -1, -1, -1};
    int nodes2[4] = {-1, -1, -1, -1};
    int left_key = 0, right_key = 0;
    float rate = 0.0f;
    float force = 1e7f;
    float tolerance = 0.0f;
    float engine_coupling = 1.0f;
    bool needs_engine = false;
};

struct SimCommandKeyPair
{
    int key1 = 0, key2 = 0;
    std::string description;
};

struct SimHook
{
    int node = -1, beam_idx = -1, group = -1, lockgroup = -1;
    bool selflock = false, autolock = false, nodisable = false;
    float maxforce = 1e7f, lockrange = 0.4f, lockspeed = 0.01f, timer_preset = 5.0f, min_length = 0.0f;
};

struct SimRopable { int node = -1, group = -1; bool multilock = false; };

struct SimTie
{
    int root_node = -1, beam_idx = -1, group = -1;
    float contract_speed = 0.0f, max_stress = 100000.0f, min_length = 0.0f, max_reach = 5.0f;
    bool no_self_lock = false;
};

struct SimRope { int root_node = -1, end_node = -1, beam_idx = -1, group = 0; };

struct SimTransferCase
{
    bool present = false;
    int a1 = 0, a2 = -1;
    bool has_2wd = true, has_2wd_lo = false;
    std::vector<float> gear_ratios;
};

struct RigModel
{
    std::string name;
    std::vector<SimNode> nodes;
    std::vector<SimBeam> beams;
    std::vector<SimTri> submesh_tris;
    std::string submesh_material;
    std::vector<ManagedMat> managed_materials;
    std::vector<SimFlexbody> flexbodies;
    std::vector<SimProp> props;
    std::vector<SimCinecam> cinecams;
    float dry_mass = 0;
    float cargo_mass = 0;
    bool minimass_skip_loaded = false;
    int wheels = 0;
    std::vector<SimWheel> wheel_list;
    int skipped_beams = 0;
    int cam_center = -1, cam_back = -1, cam_left = -1;
    bool has_cinecam = false;
    float cinecam_x = 0, cinecam_y = 0, cinecam_z = 0;
    EngineDef engine;
    std::vector<DiffDef> wheel_diffs;
    std::vector<DiffDef> axle_diffs;
    SimTransferCase transfercase;
    bool has_axles = false;
    bool lockgroup_default_nolock = false;
    std::vector<SimCommandBeam> command_beams;
    int num_command_states = 0;
    std::vector<SimRotator> rotators;
    std::vector<SimCommandKeyPair> command_pairs;
    std::vector<SimHook> hooks;
    std::vector<SimRopable> ropables;
    std::vector<SimTie> ties;
    std::vector<SimRope> ropes;
    std::vector<SimFlare> flares;
    bool is_police = false;
    int net_first_wheel_node = 0;
    int net_anim_key_count = 0;
    std::string section_config;
    float brake_force = 30000.0f;
    float handbrake_force = 60000.0f;
    bool tc_on = false; float tc_ratio = 1.0f, tc_pulse_time = 1.0f / 2000.0f;
    bool alb_on = false; float alb_ratio = 1.0f, alb_minspeed = 0.5f, alb_pulse_time = 1.0f / 2000.0f;
    struct SimSoundSource { int node = 0; std::string template_name; };
    std::vector<SimShock> shocks;
    std::vector<SimRailGroup> rail_groups;
    std::vector<SimSlideNode> slidenodes;
    std::vector<SimMaterialFlare> material_flares;
    float speedo_max_kph = 140.0f;
    std::vector<SimSoundSource> soundsources;
    bool disable_default_sounds = false;
};

static inline float fast_invSqrt(float v)
{
    float y = v; int32_t i;
    std::memcpy(&i, &y, 4); i = 0x5f3759df - (i >> 1); std::memcpy(&y, &i, 4);
    return y * (1.5f - (0.5f * v * y * y));
}
static inline float approx_sqrt(float y)
{
    int32_t i; std::memcpy(&i, &y, 4);
    i = ((i - 1065353216) >> 1) + 1065353216;
    float r; std::memcpy(&r, &i, 4); return r;
}

struct Stats
{
    float min_y = 0, max_y = 0, min_chassis_y = 0, max_speed = 0, com_y = 0;
    float com_x = 0, com_z = 0, vel_x = 0, vel_z = 0;
    float min_x = 0, max_x = 0, min_z = 0, max_z = 0;
    bool finite = true;
};

struct Controls
{
    float throttle = 0;
    float brake = 0;
    float steer = 0;
    bool reverse = false;
    bool neutral = false;
    bool handbrake = false;
};

struct EngineParams
{
    float max_wheel_torque = 600.0f;
    float wheel_power = 45000.0f;
    float brake_torque = 6000.0f;
    float tyre_mu = 1.0f;
    float body_mu = 0.5f;
};

struct GroundModel
{
    float va = 3.0f;
    float ms = 1.2f;
    float mc = 0.75f;
    float t2 = 0.01f;
    float vs = 6.0f;
    float alpha = 2.0f;
    float strength = 1.0f;
};

struct Obstacle
{
    enum Kind { BOX, CYL, RAMP } kind = BOX;
    float cx = 0, cz = 0;
    float ux = 1, uz = 0;
    float hu = 1, hv = 1;
    float radius = 0.5f;
    float height = 1.0f;
    float r = 0.7f, g = 0.7f, b = 0.7f;
    bool dynamic = false;
    float cy = 0.0f;
    float vx = 0.0f, vy = 0.0f, vz = 0.0f;
    float mass = 120.0f;
    float fx = 0.0f, fy = 0.0f, fz = 0.0f;
};

struct GrabPin
{
    int node = -1;
    V3 target{0, 0, 0};
    float power = 1.0f;
};

class RigSim
{
public:
    enum DragMode { DRAG_AREA, DRAG_ROR };
    enum SteerMode { STEER_DIRECT = 0, STEER_ROR_SPEED = 1, STEER_PHYSICS_FFB = 2 };
    struct N { V3 pos, vel, force; float mass; bool tyre; bool rim; bool immovable; bool no_ground_contact; bool cab_node; float friction; int lockgroup; std::string name; };
    struct B { int n1, n2; float k, d, L, ref; bool hydro, dir, speed; float hspeed;
              bool is_rope = false, is_support = false; int shock_kind = 0, shock_idx = -1; float shortbound = 0.0f, longbound = 4.0f;
              bool deformable = false, broken = false, disabled = false;
              float maxpos = 1e30f, maxneg = -1e30f, minmax = 1e30f, strength = 1e30f, plastic = 0, stress = 0; };
    struct W { int a1, a2, base, rays; float radius, mass; int prop; bool braked; float speed;
              int braking = 0, arm = -1, near_node = -1;
              float avg_speed = 0, last_retorque = 0, last_torque = 0, torque = 0, tc_coef = 1.0f, alb_coef = 1.0f, net_rp = 0.0f; };

    EngineParams engine;
    GroundModel ground;
    Controls controls;
    DragMode drag_mode = DRAG_AREA;
    SteerMode steer_mode = STEER_DIRECT;
    bool course = true;
    const TerrainField* terrain = nullptr;
    std::vector<Obstacle> obstacles;

    GrabPin active_grab;
    std::vector<GrabPin> pinned_grabs;

    float minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;

    void init(const RigModel& m, const TerrainField* terr = nullptr, float spawnX = 0.0f, float spawnZ = 0.0f, bool start_engine = true)
    {
        terrain = terr;
        nodes_.clear(); beams_.clear(); wheels_.clear(); submesh_tris_.clear();
        cine_tracks_.clear();
        cmd_beams_.clear(); cmd_states_.clear(); rotators_.clear(); cmd_pairs_ = m.command_pairs;
        std::memset(cmd_key_input_, 0, sizeof(cmd_key_input_));
        std::memset(cmd_key_val_, 0, sizeof(cmd_key_val_));
        hooks_.clear(); ropables_ = m.ropables; ties_.clear(); ropes_.clear();
        active_grab = GrabPin(); pinned_grabs.clear(); last_grab_force_ = 0.0f;
        total_mass_ = 0.0f; cmd_pump_work_ = 0.0f;

        float shiftY = 0.0f;
        if (terrain && terrain->active)
        {
            float gy = terrain->sampleTop(spawnX, spawnZ, 40.0f);
            shiftY = gy + 0.08f;
        }

        for (const SimNode& s : m.nodes)
        {
            float nm = (std::isfinite(s.mass) && s.mass > 0.01f) ? s.mass : 0.05f;
            nodes_.push_back(N{{s.x + spawnX, s.y + shiftY, s.z + spawnZ}, {0, 0, 0}, {0, 0, 0}, nm, s.tyre, s.rim, s.immovable, s.no_ground_contact, false, s.friction, s.lockgroup, s.name});
            total_mass_ += nm;
        }
        if (total_mass_ < 100.0f) total_mass_ = 1000.0f;
        shocks_ = m.shocks;
        speedo_max_kph_ = m.speedo_max_kph > 1.0f ? m.speedo_max_kph : 140.0f;
        std::vector<int> beamRemap(m.beams.size(), -1);
        for (size_t bi = 0; bi < m.beams.size(); bi++)
        {
            const SimBeam& b = m.beams[bi];
            if (b.is_virtual) continue;
            B nb{b.n1, b.n2, b.k, b.d, b.L, b.L, b.hydro, b.hydro_dir, b.hydro_speed_coupled, b.hydro_speed};
            nb.is_rope = b.is_rope; nb.is_support = b.is_support;
            nb.shock_kind = b.shock_kind; nb.shock_idx = b.shock_idx;
            nb.shortbound = b.shortbound; nb.longbound = b.longbound;
            if (b.deformable)
            {
                nb.deformable = true; nb.maxpos = b.deform; nb.maxneg = -b.deform;
                nb.strength = b.strength; nb.plastic = b.plastic; nb.minmax = std::fmin(b.deform, b.strength);
            }
            beamRemap[bi] = (int)beams_.size();
            beams_.push_back(nb);
        }
        submesh_tris_ = m.submesh_tris;
        for (const SimTri& tr : submesh_tris_)
        {
            if (tr.n0 >= 0 && tr.n0 < (int)nodes_.size()) nodes_[tr.n0].cab_node = true;
            if (tr.n1 >= 0 && tr.n1 < (int)nodes_.size()) nodes_[tr.n1].cab_node = true;
            if (tr.n2 >= 0 && tr.n2 < (int)nodes_.size()) nodes_[tr.n2].cab_node = true;
        }
        node_active_beams_.assign(nodes_.size(), 0);
        for (const B& b : beams_)
            if (!b.disabled && !b.broken && !b.is_rope && !b.is_support && b.shock_kind == 0)
            { node_active_beams_[b.n1]++; node_active_beams_[b.n2]++; }
        rails_.clear(); slidenodes_.clear();
        for (const SimRailGroup& rg : m.rail_groups)
        {
            RailRuntime rr; rr.is_loop = rg.is_loop;
            for (int ob : rg.beam_indices)
                if (ob >= 0 && ob < (int)beamRemap.size() && beamRemap[ob] >= 0) rr.beams.push_back(beamRemap[ob]);
            rails_.push_back(std::move(rr));
        }
        for (const SimSlideNode& sn : m.slidenodes)
        {
            if (sn.slide_node < 0 || sn.slide_node >= (int)nodes_.size() || sn.rail_idx < 0 || sn.rail_idx >= (int)rails_.size()) continue;
            if (rails_[sn.rail_idx].beams.empty()) continue;
            SlideRuntime sr; sr.def = sn;
            sr.cur_seg = 0;
            float bestD2 = 1e30f;
            const auto& rbs = rails_[sn.rail_idx].beams;
            for (int si = 0; si < (int)rbs.size(); si++)
            {
                const B& sb = beams_[rbs[si]];
                V3 a = nodes_[sb.n1].pos, c = nodes_[sb.n2].pos, p = nodes_[sn.slide_node].pos;
                V3 ab = c - a; float l2 = dot(ab, ab);
                float t = (l2 > 1e-10f) ? std::fmax(0.0f, std::fmin(1.0f, dot(p - a, ab) / l2)) : 0.0f;
                V3 q = a + ab * t; float d2 = dot(p - q, p - q);
                if (d2 < bestD2) { bestD2 = d2; sr.cur_seg = si; }
            }
            slidenodes_.push_back(sr);
        }
        bool any_driven = false;
        for (const SimWheel& w : m.wheel_list) if (w.propulsion != 0) any_driven = true;
        for (const SimWheel& w : m.wheel_list)
        {
            W nw{w.axis1, w.axis2, w.base, w.rays, w.radius, w.mass, any_driven ? w.propulsion : 1, w.braked, 0.0f};
            nw.braking = w.braking; nw.arm = w.arm;
            if (w.arm >= 0)
            {
                V3 d1 = nodes_[w.axis1].pos - nodes_[w.arm].pos, d2 = nodes_[w.axis2].pos - nodes_[w.arm].pos;
                nw.near_node = (dot(d1, d1) < dot(d2, d2)) ? w.axis1 : w.axis2;
            }
            wheels_.push_back(nw);
        }

        cmd_states_.assign((size_t)std::max(0, m.num_command_states), CmdState{});
        for (const SimCommandBeam& cb : m.command_beams)
        {
            SimCommandBeam c2 = cb;
            if (c2.beam_idx >= 0 && c2.beam_idx < (int)beamRemap.size()) c2.beam_idx = beamRemap[c2.beam_idx];
            if (c2.beam_idx >= 0 && c2.key >= 1 && c2.key <= 96) cmd_beams_.push_back(c2);
        }
        for (const SimRotator& sr : m.rotators) rotators_.push_back(RotState{sr, 0.0f});
        for (const SimHook& hk : m.hooks)
        {
            HookState hs; hs.def = hk;
            if (hs.def.beam_idx >= 0 && hs.def.beam_idx < (int)beamRemap.size()) hs.def.beam_idx = beamRemap[hs.def.beam_idx];
            if (hs.def.beam_idx >= 0 && hs.def.beam_idx < (int)beams_.size()) beams_[hs.def.beam_idx].disabled = true;
            hooks_.push_back(hs);
        }
        for (const SimTie& ti : m.ties)
        {
            TieState ts; ts.def = ti;
            if (ts.def.beam_idx >= 0 && ts.def.beam_idx < (int)beamRemap.size()) ts.def.beam_idx = beamRemap[ts.def.beam_idx];
            if (ts.def.beam_idx >= 0 && ts.def.beam_idx < (int)beams_.size()) beams_[ts.def.beam_idx].disabled = true;
            ties_.push_back(ts);
        }
        for (const SimRope& rp : m.ropes)
        {
            RopeState rps; rps.def = rp;
            if (rps.def.beam_idx >= 0 && rps.def.beam_idx < (int)beamRemap.size()) rps.def.beam_idx = beamRemap[rps.def.beam_idx];
            ropes_.push_back(rps);
        }

        flares_ = m.flares;
        net_first_wheel_node_ = (m.net_first_wheel_node > 0) ? m.net_first_wheel_node : (int)nodes_.size();
        headlights_ = 0; foglights_ = false; beacons_ = false; blink_ = 0; blink_autoreset_ = false;
        has_eng_ = m.engine.present;
        has_axles_ = m.has_axles;
        tcase_ = m.transfercase;
        tcase_4wd_ = (!tcase_.present || !tcase_.has_2wd);
        tcase_gear_idx_ = 0;
        brake_force_ = m.brake_force; handbrake_force_ = m.handbrake_force;
        tc_on_ = m.tc_on; tc_ratio_ = m.tc_ratio; tc_pulse_time_ = m.tc_pulse_time;
        alb_on_ = m.alb_on; alb_ratio_ = m.alb_ratio; alb_minspeed_ = m.alb_minspeed; alb_pulse_time_ = m.alb_pulse_time;
        tc_timer_ = alb_timer_ = 0.0f; tc_pulse_ = alb_pulse_ = false;
        proped_.clear(); wdiffs_.clear(); adiffs_.clear();
        step_counter_ = 0; acc_ = 0; brake_in_ = 0; clutch_in_ = 0; last_mode_ = 1; broken_ = 0;
        step_tyre_slip_ = tyre_slip_avg_ = pending_creak_ = pending_break_ = 0.0f;
        if (has_eng_)
        {
            eng_ = DriveEngine(); eng_.init(m.engine, start_engine);
            if (tcase_.present && !tcase_.gear_ratios.empty()) eng_.setTCaseRatio(tcase_.gear_ratios[0]);
            for (size_t i = 0; i < wheels_.size(); i++) if (wheels_[i].prop != 0) proped_.push_back((int)i);
            if (m.has_axles) for (const DiffDef& d : m.wheel_diffs) wdiffs_.push_back(DiffState{d.a, d.b, 0.0f, 0, d.kinds});
            else
                for (size_t i = 1; i < proped_.size(); i++)
                    if (i % 2) wdiffs_.push_back(DiffState{proped_[i - 1], proped_[i], 0.0f, 0, {'v'}});
            if (tcase_.present && tcase_.a1 >= 0 && tcase_.a1 < (int)wdiffs_.size())
            {
                for (size_t i = 0; i < wheels_.size(); i++) wheels_[i].prop = 0;
                wheels_[wdiffs_[tcase_.a1].a].prop = 1; wheels_[wdiffs_[tcase_.a1].b].prop = 1;
                if (!tcase_.has_2wd && tcase_.a2 >= 0 && tcase_.a2 < (int)wdiffs_.size())
                { wheels_[wdiffs_[tcase_.a2].a].prop = 1; wheels_[wdiffs_[tcase_.a2].b].prop = 1; }
                proped_.clear();
                for (size_t i = 0; i < wheels_.size(); i++) if (wheels_[i].prop != 0) proped_.push_back((int)i);
            }
            if (!m.axle_diffs.empty())
                for (const DiffDef& d : m.axle_diffs) adiffs_.push_back(DiffState{d.a, d.b, 0.0f, 0, d.kinds});
            else
                for (size_t i = 1; i < wdiffs_.size(); i++)
                {
                    if (tcase_.present)
                    {
                        int ta1 = std::min(tcase_.a1, tcase_.a2), ta2 = std::max(tcase_.a1, tcase_.a2);
                        if (ta1 == (int)i - 1 && ta2 == (int)i) continue;
                    }
                    adiffs_.push_back(DiffState{(int)i - 1, (int)i, 0.0f, 0, {has_axles_ ? 'l' : 'v'}});
                }
            if (tcase_.present && tcase_.a2 >= 0 && tcase_.a2 < (int)wdiffs_.size())
                tcase_diff_ = DiffState{tcase_.a1, tcase_.a2, 0.0f, 0, {'l'}};
        }
        steer_state_ = 0.0f;
        wheel_speed_ = 0.0f;
        cam_center_ = m.cam_center; cam_back_ = m.cam_back; cam_left_ = m.cam_left;

        fback_front_ = -1; fback_back_ = -1;
        if (!nodes_.empty())
        {
            float minx = 1e9f, maxx = -1e9f;
            for (size_t i = 0; i < nodes_.size(); i++)
            {
                if (nodes_[i].tyre) continue;
                if (nodes_[i].pos.x < minx) { minx = nodes_[i].pos.x; fback_front_ = (int)i; }
                if (nodes_[i].pos.x > maxx) { maxx = nodes_[i].pos.x; fback_back_ = (int)i; }
            }
            if (fback_front_ < 0 || fback_back_ < 0 || fback_front_ == fback_back_)
                fback_front_ = fback_back_ = -1;
        }

        left_sign_ = 1.0f;
        if (cam_center_ >= 0 && cam_back_ >= 0 && cam_left_ >= 0)
        {
            V3 f = norm(nodes_[cam_center_].pos - nodes_[cam_back_].pos);
            V3 l = nodes_[cam_left_].pos - nodes_[cam_center_].pos;
            V3 u = cross(f, l);
            if (u.y < 0.0f) left_sign_ = -1.0f;
        }

        has_cinecam_ = m.has_cinecam || !m.cinecams.empty();
        cine_lf_ = cine_lu_ = cine_lr_ = 0.0f;
        if (!nodes_.empty())
        {
            float ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz;
            chassisFrame(ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz);
            V3 F{fx, fy, fz}, U{ux, uy, uz}, R{rx, ry, rz};
            for (const SimCinecam& sc : m.cinecams)
            {
                CineTrack ct;
                V3 ctr{0, 0, 0}; int cnt = 0;
                for (int k = 0; k < 8; k++)
                {
                    ct.nodes[k] = sc.nodes[k];
                    if (sc.nodes[k] >= 0 && sc.nodes[k] < (int)nodes_.size())
                    {
                        ctr += nodes_[sc.nodes[k]].pos;
                        cnt++;
                    }
                }
                if (cnt > 0) ctr = ctr * (1.0f / (float)cnt);
                else ctr = {ox, oy, oz};
                V3 d = V3{sc.x + spawnX, sc.y + shiftY, sc.z + spawnZ} - ctr;
                ct.lf = dot(d, F); ct.lu = dot(d, U); ct.lr = dot(d, R);
                V3 dc = V3{sc.x + spawnX, sc.y + shiftY, sc.z + spawnZ} - V3{ox, oy, oz};
                float carLr = dot(dc, R), carLf = dot(dc, F);
                ct.prio = (std::fabs(carLf) < 1.8f) ? ((std::fabs(carLr) > 0.12f && std::fabs(carLr) < 0.78f) ? 2 : (std::fabs(carLr) <= 0.12f ? 1 : 0)) : 0;
                cine_tracks_.push_back(ct);
            }
            std::stable_sort(cine_tracks_.begin(), cine_tracks_.end(),
                             [](const CineTrack& a, const CineTrack& b) { return a.prio > b.prio; });
            if (m.has_cinecam)
            {
                V3 d{m.cinecam_x + spawnX - ox, m.cinecam_y + shiftY - oy, m.cinecam_z + spawnZ - oz};
                cine_lf_ = dot(d, F); cine_lu_ = dot(d, U); cine_lr_ = dot(d, R);
            }
        }

        computeDrag();
        obstacles.clear();
        if (course && (!terrain || !terrain->active)) buildCourse();
        obst_max_h_ = 0.0f;
        for (const Obstacle& o : obstacles) obst_max_h_ = std::fmax(obst_max_h_, o.cy + o.height);
        updateBounds();
    }

    void updateBounds()
    {
        minX = minY = minZ = 1e9f; maxX = maxY = maxZ = -1e9f;
        for (const N& n : nodes_)
        {
            minX = std::fmin(minX, n.pos.x); maxX = std::fmax(maxX, n.pos.x);
            minY = std::fmin(minY, n.pos.y); maxY = std::fmax(maxY, n.pos.y);
            minZ = std::fmin(minZ, n.pos.z); maxZ = std::fmax(maxZ, n.pos.z);
        }
    }

    void teleportTo(float wx, float wz)
    {
        if (nodes_.empty()) return;
        Stats st = stats();
        float dx = wx - st.com_x, dz = wz - st.com_z;
        float minNodeY = 1e9f;
        for (const N& n : nodes_)
            if (!n.no_ground_contact) minNodeY = std::fmin(minNodeY, n.pos.y);
        if (minNodeY > 1e8f) minNodeY = st.min_y;

        float maxTargetY = -1e9f;
        for (const N& n : nodes_)
        {
            float nx = n.pos.x + dx, nz = n.pos.z + dz;
            float surfY = (terrain && terrain->active) ? terrain->sampleSurface(nx, nz, 250.0f) : 0.0f;
            float relY = n.pos.y - minNodeY;
            maxTargetY = std::fmax(maxTargetY, surfY - relY);
        }
        float dy = (maxTargetY + 0.25f) - minNodeY;
        for (N& n : nodes_)
        {
            if (!n.immovable)
            {
                n.pos.x += dx; n.pos.y += dy; n.pos.z += dz;
            }
            n.vel = V3{0.0f, 0.0f, 0.0f};
            n.force = V3{0.0f, n.mass * GRAVITY, 0.0f};
        }
        for (W& w : wheels_) { w.speed = 0.0f; w.avg_speed = 0.0f; w.last_retorque = 0.0f; w.torque = 0.0f; }
        updateBounds();
    }

    void step()
    {
        const float dt = kPhysicsDt;

        if (steer_mode == STEER_DIRECT)
        {
            float diff = controls.steer - steer_state_;
            float rate = std::exp(-std::fmin(std::fabs(diff), 1.0f)) * diff;
            steer_state_ += 10.0f * dt * rate;
        }
        else if (steer_mode == STEER_ROR_SPEED)
        {
            if (std::fabs(controls.steer) > 0.01f)
            {
                float rate = std::fmax(1.2f, 30.0f / (10.0f + std::fabs(wheel_speed_ * 0.5f)));
                if (steer_state_ > controls.steer) steer_state_ = std::fmax(controls.steer, steer_state_ - dt * rate);
                else steer_state_ = std::fmin(controls.steer, steer_state_ + dt * rate);
            }
            else
            {
                if (steer_state_ > dt) steer_state_ -= dt;
                else if (steer_state_ < -dt) steer_state_ += dt;
                else steer_state_ = 0.0f;
            }
        }
        else // STEER_PHYSICS_FFB: скорость руля от скорости авто + обратная связь/самовозврат от рулевых тяг
        {
            float rackRef = std::fmax(50000.0f, total_mass_ * 45.0f);
            float fb = std::fmax(-1.0f, std::fmin(1.0f, steer_rack_fb_ / rackRef));
            if (std::fabs(controls.steer) > 0.05f)
            {
                float rate = std::fmax(1.4f, 30.0f / (10.0f + std::fabs(wheel_speed_ * 0.5f)));
                float target = controls.steer;
                if (steer_state_ > target) steer_state_ = std::fmax(target, steer_state_ - dt * rate);
                else steer_state_ = std::fmin(target, steer_state_ + dt * rate);
                steer_state_ += fb * 1.1f * dt;
            }
            else
            {
                float align = 0.9f + std::fmin(2.6f, std::fabs(wheel_speed_) * 0.14f);
                steer_state_ += (-steer_state_ * align + fb * 2.0f) * dt;
            }
            steer_state_ = std::fmax(-1.0f, std::fmin(1.0f, steer_state_));
        }
        if (blink_ == 1 || blink_ == 2)
        {
            if (std::fabs(steer_state_) > 0.25f) blink_autoreset_ = true;
            else if (blink_autoreset_ && std::fabs(steer_state_) < 0.10f) { blink_ = 0; blink_autoreset_ = false; }
        }

        const bool useTerr = (terrain && terrain->active);
        const bool useWater = (useTerr && terrain->hasWater);
        const float waterY = useWater ? terrain->waterY : -1e9f;

        float bx0 = 1e9f, by0 = 1e9f, bz0 = 1e9f, bx1 = -1e9f, by1 = -1e9f, bz1 = -1e9f;
        for (N& n : nodes_)
        {
            if (!n.no_ground_contact)
            {
                if (useTerr)
                {
                    float gy = 0.0f; V3 gn{0, 1, 0};
                    terrain->sample(n.pos.x, n.pos.z, gy, gn);
                    if (n.pos.y <= gy) contact(n, gn, gy - n.pos.y, dt);
                    if (terrain->colW > 0) staticMeshContact(n, dt);
                }
                else
                {
                    if (n.pos.y <= 0.0f) contact(n, V3{0.0f, 1.0f, 0.0f}, -n.pos.y, dt);
                }
                if (n.pos.y < obst_max_h_) obstacleForce(n, dt);
            }

            if (!n.immovable)
            {
                n.vel += n.force * (1.0f / n.mass) * dt;
                n.pos += n.vel * dt;
            }
            bx0 = std::fmin(bx0, n.pos.x); by0 = std::fmin(by0, n.pos.y); bz0 = std::fmin(bz0, n.pos.z);
            bx1 = std::fmax(bx1, n.pos.x); by1 = std::fmax(by1, n.pos.y); bz1 = std::fmax(bz1, n.pos.z);

            n.force = V3{0.0f, n.mass * GRAVITY, 0.0f};
            float speed = approx_sqrt(dot(n.vel, n.vel));
            n.force += n.vel * (-drag_k_ * speed);

            if (useWater && n.pos.y < waterY)
            {
                float sub = std::fmin(waterY - n.pos.y, 1.5f);
                n.force.y += n.mass * 13.5f * sub;
                n.force -= n.vel * (n.mass * 2.2f + 1.8f * speed);
            }
        }
        minX = bx0; minY = by0; minZ = bz0; maxX = bx1; maxY = by1; maxZ = bz1;

        last_grab_force_ = applyGrab(active_grab);
        for (const GrabPin& g : pinned_grabs) applyGrab(g);

        float new_max_h = 0.0f;
        for (Obstacle& o : obstacles)
        {
            if (o.dynamic)
            {
                o.fy += o.mass * GRAVITY;
                if (o.cy <= 0.0f)
                {
                    float fn = std::fmax(0.0f, -o.fy);
                    o.fy += fn;
                    if (o.vy < 0.0f) o.vy = 0.0f;
                    o.cy = 0.0f;
                    float sp = std::sqrt(o.vx * o.vx + o.vz * o.vz);
                    if (sp > 1e-4f)
                    {
                        float fric = std::fmin(sp * o.mass / dt, fn * 0.70f);
                        o.vx -= (o.vx / sp) * (fric / o.mass) * dt;
                        o.vz -= (o.vz / sp) * (fric / o.mass) * dt;
                    }
                    else { o.vx = 0.0f; o.vz = 0.0f; }
                }
                o.vx += (o.fx / o.mass) * dt;
                o.vy += (o.fy / o.mass) * dt;
                o.vz += (o.fz / o.mass) * dt;
                o.vx *= 0.9998f; o.vy *= 0.9998f; o.vz *= 0.9998f;
                o.cx += o.vx * dt;
                o.cy += o.vy * dt;
                o.cz += o.vz * dt;
                if (o.cy < 0.0f) { o.cy = 0.0f; if (o.vy < 0.0f) o.vy = 0.0f; }
                o.fx = o.fy = o.fz = 0.0f;
            }
            new_max_h = std::fmax(new_max_h, o.cy + o.height);
        }
        obst_max_h_ = new_max_h;

        for (B& b : beams_)
        {
            if (!b.hydro) continue;
            float cstate = 0.0f; int div = 0;
            if (b.speed)
            {
                if (wheel_speed_ < 12.0f) cstate += steer_state_ * (12.0f - wheel_speed_) / 12.0f;
                div++;
            }
            if (b.dir) { cstate += steer_state_; div++; }
            if (div)
            {
                cstate = std::fmax(-1.0f, std::fmin(1.0f, cstate)) / (float)div;
                b.L = b.ref * (1.0f - cstate * b.hspeed);
            }
        }

        float rackAcc = 0.0f;
        for (B& b : beams_)
        {
            if (b.broken || b.disabled) continue;
            N& a = nodes_[b.n1]; N& c = nodes_[b.n2];
            V3 dis = a.pos - c.pos;
            float dislen = dot(dis, dis);
            if (dislen < 1e-10f) continue;
            float inv = fast_invSqrt(dislen);
            dislen *= inv;
            float v = dot(a.vel - c.vel, dis) * inv;
            float diff = dislen - b.L;
            float kk = b.k, dd = b.d;
            if (b.shock_kind == 1)
            {
                float interp_ratio = 0.0f;
                if (diff > b.longbound * b.L) interp_ratio = diff - b.longbound * b.L;
                else if (diff < -b.shortbound * b.L) interp_ratio = -diff - b.shortbound * b.L;
                if (interp_ratio != 0.0f)
                {
                    float ts = (b.shock_idx >= 0 && b.shock_idx < (int)shocks_.size()) ? shocks_[b.shock_idx].sbd_spring : 9000000.0f;
                    float td = (b.shock_idx >= 0 && b.shock_idx < (int)shocks_.size()) ? shocks_[b.shock_idx].sbd_damp : 12000.0f;
                    kk += (ts - kk) * interp_ratio;
                    dd += (td - dd) * interp_ratio;
                }
            }
            else if (b.shock_kind == 2 && b.shock_idx >= 0 && b.shock_idx < (int)shocks_.size())
            {
                const SimShock& sh = shocks_[b.shock_idx];
                if (v > 0.0f)
                {
                    kk = sh.spring_out; dd = sh.damp_out;
                    float lf = 1.0f;
                    if (b.longbound != 0.0f) { lf = diff / (b.longbound * b.L); lf = std::fmin(lf * lf, 1.0f); }
                    kk += sh.sprog_out * kk * lf; dd += sh.dprog_out * dd * lf;
                }
                else
                {
                    kk = sh.spring_in; dd = sh.damp_in;
                    float lf = 1.0f;
                    if (b.shortbound != 0.0f) { lf = diff / (b.shortbound * b.L); lf = std::fmin(lf * lf, 1.0f); }
                    kk += sh.sprog_in * kk * lf; dd += sh.dprog_in * dd * lf;
                }
                if (sh.soft_bump)
                {
                    float blep = b.L * 0.8f;
                    float lpre = b.longbound * blep, spre = -b.shortbound * blep;
                    if (diff > lpre)
                    {
                        kk = sh.spring_out; dd = sh.damp_out;
                        float lf = (b.longbound != 0.0f) ? std::fmin((diff / (b.longbound * b.L)) * (diff / (b.longbound * b.L)), 1.0f) : 1.0f;
                        kk += sh.sprog_out * kk * lf; dd += sh.dprog_out * dd * lf;
                        float lf2 = (b.longbound != 0.0f) ? std::fmin((((diff - lpre) * 5.0f) / (b.longbound * b.L)) * (((diff - lpre) * 5.0f) / (b.longbound * b.L)), 1.0f) : 1.0f;
                        kk += (kk + 100.0f) * sh.sprog_out * lf2; dd += (dd + 100.0f) * sh.dprog_out * lf2;
                        if (v < 0.0f) { kk = sh.spring_in; dd = sh.damp_in; }
                    }
                    else if (diff < spre)
                    {
                        kk = sh.spring_in; dd = sh.damp_in;
                        float lf = (b.shortbound != 0.0f) ? std::fmin((diff / (b.shortbound * b.L)) * (diff / (b.shortbound * b.L)), 1.0f) : 1.0f;
                        kk += sh.sprog_in * kk * lf; dd += sh.dprog_in * dd * lf;
                        float lf2 = (b.shortbound != 0.0f) ? std::fmin((((diff - spre) * 5.0f) / (b.shortbound * b.L)) * (((diff - spre) * 5.0f) / (b.shortbound * b.L)), 1.0f) : 1.0f;
                        kk += (kk + 100.0f) * sh.sprog_out * lf2; dd += (dd + 100.0f) * sh.dprog_out * lf2;
                        if (v > 0.0f) { kk = sh.spring_out; dd = sh.damp_out; }
                    }
                    if (diff > b.longbound * b.L || diff < -b.shortbound * b.L)
                    { kk = std::fmax(kk, sh.sbd_spring); dd = std::fmax(dd, sh.sbd_damp); }
                }
                else if (diff > b.longbound * b.L || diff < -b.shortbound * b.L)
                { kk = sh.sbd_spring; dd = sh.sbd_damp; }
            }
            else if (b.shock_kind == 3 && b.shock_idx >= 0 && b.shock_idx < (int)shocks_.size())
            {
                const SimShock& sh = shocks_[b.shock_idx];
                if (diff > b.longbound * b.L)
                {
                    float ir = diff - b.longbound * b.L;
                    kk += (sh.sbd_spring - kk) * ir; dd += (sh.sbd_damp - dd) * ir;
                }
                else if (diff < -b.shortbound * b.L)
                {
                    float ir = -diff - b.shortbound * b.L;
                    kk += (sh.sbd_spring - kk) * ir; dd += (sh.sbd_damp - dd) * ir;
                }
                else if (v > 0.0f)
                {
                    float av = std::fmin(20.0f, std::fmax(0.15f, std::fabs(v)));
                    kk = sh.spring_out;
                    dd = (sh.damp_out * sh.dslow_out * std::fmin(av, sh.split_out) +
                          sh.damp_out * sh.dfast_out * std::fmax(0.0f, av - sh.split_out)) / av;
                }
                else if (v < 0.0f)
                {
                    float av = std::fmin(20.0f, std::fmax(0.15f, std::fabs(v)));
                    kk = sh.spring_in;
                    dd = (sh.damp_in * sh.dslow_in * std::fmin(av, sh.split_in) +
                          sh.damp_in * sh.dfast_in * std::fmax(0.0f, av - sh.split_in)) / av;
                }
            }
            else if (b.is_support && diff > 0.0f)
            {
                kk = 0.0f; dd *= 0.1f;
                if (diff > b.L * b.longbound) { b.broken = true; b.disabled = true; broken_++; continue; }
            }
            else if (b.is_rope && diff < 0.0f) { kk = 0.0f; dd *= 0.1f; }
            float slen = -kk * diff - dd * v;
            b.stress = slen;
            if (b.deformable)
            {
                float len = std::fabs(slen);
                if (len > b.minmax)
                {
                    if (b.k != 0.0f && b.shock_kind != 1)
                    {
                        if (slen > b.maxpos && diff < 0.0f)
                        {
                            float yield_length = b.maxpos / b.k;
                            float deform = diff + yield_length * (1.0f - b.plastic);
                            float Lold = b.L;
                            b.L = std::fmax(0.1f, b.L + deform);
                            slen = slen - (slen - b.maxpos) * 0.5f;
                            len = slen;
                            if (b.L > 0.0f && Lold > b.L)
                            {
                                b.maxpos *= Lold / b.L;
                                b.minmax = std::fmin(std::fmin(b.maxpos, -b.maxneg), b.strength);
                            }
                        }
                        else if (slen < b.maxneg && diff > 0.0f)
                        {
                            float yield_length = b.maxneg / b.k;
                            float deform = diff + yield_length * (1.0f - b.plastic);
                            float Lold = b.L;
                            b.L += deform;
                            slen = slen - (slen - b.maxneg) * 0.5f;
                            len = -slen;
                            if (Lold > 0.0f && b.L > Lold)
                            {
                                b.maxneg *= b.L / Lold;
                                b.minmax = std::fmin(std::fmin(b.maxpos, -b.maxneg), b.strength);
                            }
                            b.strength -= deform * b.k;
                        }
                    }
                    if (len > b.strength)
                    {
                        bool cabProt = (a.cab_node && node_active_beams_[b.n1] < 3) || (c.cab_node && node_active_beams_[b.n2] < 3);
                        if (cabProt) { b.strength = 2.0f * b.minmax; }
                        else
                        {
                            b.broken = true; b.disabled = true; broken_++; slen = 0.0f;
                            if (!b.is_rope && !b.is_support && b.shock_kind == 0)
                            {
                                if (node_active_beams_[b.n1] > 0) node_active_beams_[b.n1]--;
                                if (node_active_beams_[b.n2] > 0) node_active_beams_[b.n2]--;
                            }
                        }
                    }
                }
            }
            if (b.hydro && (b.dir || b.speed)) rackAcc += slen * b.hspeed;
            V3 f = dis * (slen * inv);
            a.force += f; c.force -= f;
        }
        steer_rack_fb_ = steer_rack_fb_ * 0.92f + rackAcc * 0.08f;
        if (!slidenodes_.empty()) updateSlideNodes(dt);

        if (!cmd_beams_.empty() || !rotators_.empty()) calcCommands(dt);

        tyre_slip_avg_ = tyre_slip_avg_ * 0.992f + step_tyre_slip_ * 0.008f;
        step_tyre_slip_ = 0.0f;
        step_counter_++;
        if (has_eng_) { driveInputs(dt); calcDifferentials(dt); calcWheels(dt); eng_.update(dt, (step_counter_ % 33) == 0); }
        else applyWheels(dt);
    }

    Stats stats() const
    {
        Stats s; s.min_y = 1e9f; s.max_y = -1e9f; s.min_chassis_y = 1e9f;
        s.min_x = minX; s.max_x = maxX; s.min_z = minZ; s.max_z = maxZ;
        double msum = 0, mx = 0, my = 0, mz = 0, vx = 0, vz = 0;
        for (const N& n : nodes_)
        {
            if (!std::isfinite(n.pos.x) || !std::isfinite(n.pos.y) || !std::isfinite(n.pos.z)) s.finite = false;
            s.min_y = std::fmin(s.min_y, n.pos.y); s.max_y = std::fmax(s.max_y, n.pos.y);
            if (!n.tyre) s.min_chassis_y = std::fmin(s.min_chassis_y, n.pos.y);
            s.max_speed = std::fmax(s.max_speed, std::sqrt(dot(n.vel, n.vel)));
            msum += n.mass; mx += (double)n.mass * n.pos.x; my += (double)n.mass * n.pos.y; mz += (double)n.mass * n.pos.z;
            vx += (double)n.mass * n.vel.x; vz += (double)n.mass * n.vel.z;
        }
        if (msum > 0) { s.com_x = (float)(mx / msum); s.com_y = (float)(my / msum); s.com_z = (float)(mz / msum); s.vel_x = (float)(vx / msum); s.vel_z = (float)(vz / msum); }
        return s;
    }

    void forward(float& fx, float& fz) const
    {
        fx = -1.0f; fz = 0.0f;
        int n_f = cam_center_, n_b = cam_back_;
        if (n_f < 0 || n_b < 0) { n_f = fback_front_; n_b = fback_back_; }
        if (n_f >= 0 && n_b >= 0)
        {
            V3 d = nodes_[n_f].pos - nodes_[n_b].pos;
            float l = std::sqrt(d.x * d.x + d.z * d.z);
            if (l > 1e-4f) { fx = d.x / l; fz = d.z / l; }
        }
    }

    void chassisFrame(float& ox, float& oy, float& oz,
                      float& fx, float& fy, float& fz,
                      float& ux, float& uy, float& uz,
                      float& rx, float& ry, float& rz) const
    {
        Stats st = stats();
        ox = st.com_x; oy = st.com_y; oz = st.com_z;
        V3 fwd{-1.0f, 0.0f, 0.0f};
        int n_f = cam_center_, n_b = cam_back_;
        if (n_f < 0 || n_b < 0) { n_f = fback_front_; n_b = fback_back_; }
        if (n_f >= 0 && n_b >= 0)
        {
            V3 d = norm(nodes_[n_f].pos - nodes_[n_b].pos);
            if (dot(d, d) > 0.5f) fwd = d;
        }
        V3 up{0.0f, 1.0f, 0.0f};
        if (cam_center_ >= 0 && cam_back_ >= 0 && cam_left_ >= 0)
        {
            V3 l = nodes_[cam_left_].pos - nodes_[cam_center_].pos;
            V3 u = norm(cross(fwd, l) * left_sign_);
            if (dot(u, u) > 0.5f) up = u;
        }
        V3 right = norm(cross(fwd, up));
        if (dot(right, right) < 0.5f) right = {0.0f, 0.0f, -1.0f};
        up = norm(cross(right, fwd));
        fx = fwd.x; fy = fwd.y; fz = fwd.z;
        ux = up.x; uy = up.y; uz = up.z;
        rx = right.x; ry = right.y; rz = right.z;
    }

    size_t cinecamCount() const { return cine_tracks_.size(); }
    bool hasCinecam() const { return has_cinecam_; }
    void cinecamPosAt(size_t idx, float& cx, float& cy, float& cz) const
    {
        float ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz;
        chassisFrame(ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz);
        if (idx < cine_tracks_.size())
        {
            const auto& ct = cine_tracks_[idx];
            V3 ctr{0, 0, 0}; int cnt = 0;
            for (int k = 0; k < 8; k++)
            {
                if (ct.nodes[k] >= 0 && ct.nodes[k] < (int)nodes_.size())
                {
                    ctr += nodes_[ct.nodes[k]].pos;
                    cnt++;
                }
            }
            if (cnt > 0) ctr = ctr * (1.0f / (float)cnt);
            else ctr = {ox, oy, oz};
            cx = ctr.x + fx * ct.lf + ux * ct.lu + rx * ct.lr;
            cy = ctr.y + fy * ct.lf + uy * ct.lu + ry * ct.lr;
            cz = ctr.z + fz * ct.lf + uz * ct.lu + rz * ct.lr;
            return;
        }
        cx = ox + fx * cine_lf_ + ux * cine_lu_ + rx * cine_lr_;
        cy = oy + fy * cine_lf_ + uy * cine_lu_ + ry * cine_lr_;
        cz = oz + fz * cine_lf_ + uz * cine_lu_ + rz * cine_lr_;
    }
    void cinecamPos(float& cx, float& cy, float& cz) const { cinecamPosAt(0, cx, cy, cz); }

    float throttleInput() const { return acc_; }
    float brakeInput() const { return brake_in_; }
    float speedMs() const { return wheel_speed_; }
    float speedoMaxKph() const { return speedo_max_kph_; }
    float clutchInput() const { return 1.0f - clutch(); }
    float activeGrabForce() const { return last_grab_force_; }
    float totalMass() const { return total_mass_; }
    float steerState() const { return steer_state_; }
    size_t wheelCount() const { return wheels_.size(); }
    const std::vector<W>& wheels() const { return wheels_; }
    const std::vector<SimTri>& submeshTris() const { return submesh_tris_; }
    float wheelSpeedOf(size_t i) const { return wheels_[i].speed; }
    float wheelLastTorque(size_t i) const { return wheels_[i].last_torque; }
    int wheelProp(size_t i) const { return wheels_[i].prop; }
    int brokenBeams() const { return broken_; }
    bool hasEngine() const { return has_eng_; }
    float dragPerNode() const { return drag_k_; }
    float engineRpm() const { return net_remote_ ? net_eng_rpm_ : (has_eng_ ? eng_.rpm() : 0.0f); }
    float injectorRatio() const { return net_remote_ ? net_eng_inj_ : (has_eng_ ? eng_.injectorRatio() : 0.0f); }
    bool engineRunning() const { return net_remote_ ? net_eng_run_ : (has_eng_ ? eng_.running() : false); }
    float engineTorque() const { return has_eng_ ? eng_.torque() : 0.0f; }
    bool engineContact() const { return net_remote_ ? net_eng_cont_ : (has_eng_ ? eng_.contact() : false); }
    bool engineStarter() const { return has_eng_ ? eng_.starter() : false; }
    int gearboxMode() const { return has_eng_ ? (int)eng_.gearboxMode() : 0; }
    void toggleGearboxMode() { if (has_eng_) eng_.toggleGearboxMode(); }
    void toggleContact() { if (has_eng_) eng_.toggleContact(); }
    void setStarter(bool s) { if (has_eng_) eng_.setStarter(s); }
    void quickStartEngine() { if (has_eng_ && !eng_.running()) eng_.startEngine(); }

    int netFirstWheelNode() const { return net_first_wheel_node_; }
    void applyNetworkState(float engRpm, float engForce, float engClutch, int gearVal, float hydroSteer,
                           float brakeVal, float wheelSpd, uint32_t flagMask, uint32_t lightMask)
    {
        net_remote_ = true;
        steer_state_ = hydroSteer;
        brake_in_ = brakeVal;
        wheel_speed_ = wheelSpd;
        net_eng_rpm_ = engRpm;
        net_eng_inj_ = engForce;
        net_gear_ = gearVal;
        net_eng_run_ = (flagMask & (1u << 7)) != 0;
        net_eng_cont_ = (flagMask & (1u << 6)) != 0;
        net_horn_ = (flagMask & (1u << 0)) != 0;
        controls.handbrake = (flagMask & (1u << 3)) != 0;
        headlights_ = (lightMask & (1u << 11)) ? 2 : ((lightMask & (1u << 10)) ? 1 : 0);
        foglights_ = (lightMask & (1u << 12)) != 0;
        beacons_ = (lightMask & (1u << 16)) != 0;
        if (lightMask & (1u << 19)) blink_ = 3;
        else if (lightMask & (1u << 17)) blink_ = 1;
        else if (lightMask & (1u << 18)) blink_ = 2;
        else blink_ = 0;
        controls.brake = (lightMask & (1u << 14)) ? std::fmax(brakeVal, 0.5f) : brakeVal;
    }
    void reconstructNetWheels(const std::vector<float>& rps)
    {
        for (size_t wi = 0; wi < wheels_.size() && wi < rps.size(); wi++)
        {
            const W& w = wheels_[wi];
            if (w.rays <= 0 || w.a1 < 0 || w.a2 < 0 || w.base < 0 || w.base + w.rays * 2 > (int)nodes_.size()) continue;
            V3 p1 = nodes_[w.a1].pos, p2 = nodes_[w.a2].pos;
            V3 axis = norm(p2 - p1);
            if (dot(axis, axis) < 0.5f) continue;
            V3 armP = (w.arm >= 0 && w.arm < (int)nodes_.size()) ? nodes_[w.arm].pos : (p1 + V3{0, 1, 0});
            V3 ortho = (armP - p1);
            ortho -= axis * dot(axis, ortho);
            V3 ray = norm(cross(ortho, axis));
            if (dot(ray, ray) < 0.5f) { ray = cross(axis, V3{1, 0, 0}); if (dot(ray, ray) < 0.1f) ray = cross(axis, V3{0, 1, 0}); ray = norm(ray); }
            float rp = rps[wi];
            float drp = 6.28318530718f / (float)w.rays;
            for (int j = 0; j < w.rays; j++)
            {
                float th = rp - drp * (float)j;
                float c = std::cos(th), s = std::sin(th);
                V3 uray = (ray * c + cross(axis, ray) * s + axis * (dot(axis, ray) * (1.0f - c))) * w.radius;
                nodes_[w.base + j * 2 + 0].pos = p1 + uray;
                nodes_[w.base + j * 2 + 1].pos = p2 + uray;
            }
        }
        updateBounds();
    }
    bool netRemoteHorn() const { return net_horn_; }
    const std::vector<SimFlare>& flares() const { return flares_; }
    int headlightMode() const { return headlights_; }
    void toggleHeadlights() { headlights_ = (headlights_ + 1) % 3; }
    bool foglights() const { return foglights_; }
    void toggleFoglights() { foglights_ = !foglights_; }
    bool beacons() const { return beacons_; }
    void toggleBeacons() { beacons_ = !beacons_; }
    int blinkMode() const { return blink_; }
    void toggleBlink(int b) { blink_ = (blink_ == b) ? 0 : b; blink_autoreset_ = false; }
    void cycleBlink() { blink_ = (blink_ + 1) % 4; blink_autoreset_ = false; }
    uint32_t lightMask() const
    {
        uint32_t m = 0;
        if (headlights_ >= 1) m |= (1u << 10) | (1u << 13);
        if (headlights_ >= 2) m |= (1u << 11);
        if (foglights_)       m |= (1u << 12);
        if (brake_in_ > 0.05f || controls.brake > 0.05f) m |= (1u << 14);
        if (has_eng_ && eng_.gear() < 0 && eng_.running()) m |= (1u << 15);
        if (beacons_)         m |= (1u << 16);
        if (blink_ == 1)      m |= (1u << 17);
        else if (blink_ == 2) m |= (1u << 18);
        else if (blink_ == 3) m |= (1u << 19);
        return m;
    }
    bool computeHeadlightBeam(float outPos[3], float outDir[3], float& outRange, float& outPow) const
    {
        if (headlights_ <= 0 || nodes_.empty()) { outPow = 0.0f; return false; }
        float ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz;
        chassisFrame(ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz);
        V3 sumP{0, 0, 0}; int cnt = 0;
        for (const SimFlare& fl : flares_)
        {
            if (fl.type != SimFlare::HEADLIGHT && fl.type != SimFlare::HIGH_BEAM) continue;
            if (fl.ref < 0 || fl.nx < 0 || fl.ny < 0 ||
                fl.ref >= (int)nodes_.size() || fl.nx >= (int)nodes_.size() || fl.ny >= (int)nodes_.size()) continue;
            V3 dx = nodes_[fl.nx].pos - nodes_[fl.ref].pos;
            V3 dy = nodes_[fl.ny].pos - nodes_[fl.ref].pos;
            V3 nm = norm(cross(dy, dx));
            float ozEff = (std::fabs(fl.oz - 1.0f) < 1e-4f) ? 0.03f : std::fmax(-0.25f, std::fmin(0.25f, fl.oz));
            sumP += nodes_[fl.ref].pos + dx * fl.ox + dy * fl.oy + nm * ozEff;
            cnt++;
        }
        if (cnt > 0) { outPos[0] = sumP.x / cnt; outPos[1] = sumP.y / cnt; outPos[2] = sumP.z / cnt; }
        else { outPos[0] = ox + fx * 1.6f; outPos[1] = oy + fy * 1.6f; outPos[2] = oz + fz * 1.6f; }
        float pitchDown = (headlights_ >= 2) ? -0.05f : -0.11f;
        V3 dir = norm(V3{fx + ux * pitchDown, fy + uy * pitchDown, fz + uz * pitchDown});
        outDir[0] = dir.x; outDir[1] = dir.y; outDir[2] = dir.z;
        outRange = (headlights_ >= 2) ? 135.0f : 78.0f;
        outPow   = (headlights_ >= 2) ? 1.55f : 1.05f;
        return true;
    }
    void shift(int delta) { if (has_eng_) eng_.shift(delta); }
    void setManualClutch(float v) { clutch_in_ = v; if (has_eng_) eng_.setManualClutch(v); }
    bool consumeShiftSound() { return has_eng_ ? eng_.consumeShiftSound() : false; }
    bool consumeGearSlideSound() { return has_eng_ ? eng_.consumeGearSlideSound() : false; }
    bool consumeAirPurgeSound() { return has_eng_ ? eng_.consumeAirPurgeSound() : false; }
    float commandPumpWork() const { return cmd_pump_work_; }

    const std::vector<SimCommandKeyPair>& commandPairs() const { return cmd_pairs_; }
    void clearCommandInputs() { std::memset(cmd_key_input_, 0, sizeof(cmd_key_input_)); }
    void setCommandInput(int key, float val) { if (key >= 1 && key <= 96) cmd_key_input_[key] = val; }

    bool hasWheelDiffs() const { return !wdiffs_.empty(); }
    bool hasAxleDiffs() const { return !adiffs_.empty() || (tcase_.present && tcase_.a2 >= 0); }
    bool hasTransferCase() const { return tcase_.present; }
    bool anyDiffLocked() const
    {
        for (const auto& d : wdiffs_) if (!d.kinds.empty() && d.kinds[d.kind_idx] == 'l') return true;
        for (const auto& d : adiffs_) if (!d.kinds.empty() && d.kinds[d.kind_idx] == 'l') return true;
        return false;
    }
    void toggleWheelDiffMode() { for (auto& d : wdiffs_) if (d.kinds.size() > 1) d.kind_idx = (d.kind_idx + 1) % (int)d.kinds.size(); }
    void toggleAxleDiffMode()  { for (auto& d : adiffs_) if (d.kinds.size() > 1) d.kind_idx = (d.kind_idx + 1) % (int)d.kinds.size(); }
    const char* wheelDiffName() const
    {
        for (const auto& d : wdiffs_)
            if (!d.kinds.empty())
            {
                char k = d.kinds[d.kind_idx];
                return k=='l' ? "LOCKED" : (k=='o' ? "OPEN" : (k=='v' ? "VISCOUS" : "SPLIT"));
            }
        return "NONE";
    }
    void toggleTransferCaseMode()
    {
        if (!tcase_.present || tcase_.a2 < 0 || !tcase_.has_2wd || tcase_.a2 >= (int)wdiffs_.size()) return;
        tcase_4wd_ = !tcase_4wd_;
        int p = tcase_4wd_ ? 1 : 0;
        wheels_[wdiffs_[tcase_.a2].a].prop = p; wheels_[wdiffs_[tcase_.a2].b].prop = p;
        proped_.clear();
        for (size_t i = 0; i < wheels_.size(); i++) if (wheels_[i].prop != 0) proped_.push_back((int)i);
    }
    void toggleTransferCaseRatio()
    {
        if (!tcase_.present || tcase_.gear_ratios.size() <= 1 || !has_eng_) return;
        tcase_gear_idx_ = (tcase_gear_idx_ + 1) % (int)tcase_.gear_ratios.size();
        eng_.setTCaseRatio(tcase_.gear_ratios[tcase_gear_idx_]);
    }
    std::string transferCaseName() const
    {
        if (!tcase_.present) return "";
        std::string s = tcase_4wd_ ? "4WD" : "2WD";
        if (tcase_.gear_ratios.size() > 1) s += (tcase_gear_idx_ == 0) ? " Hi" : " Lo";
        return s;
    }

    struct CmdState { int8_t auto_mode = 0; bool pressed_center = false; bool move_lock = false; };
    struct RotState { SimRotator def; float angle = 0.0f; };
    struct HookState { SimHook def; int state = 0; int target_actor = -1; int target_node = -1; float timer = 0.0f; float L = 0.0f; };
    struct TieState  { SimTie def; bool tied = false; bool tying = false; int target_actor = -1; int target_ropable = -1; float L = 0.0f; };
    struct RopeState { SimRope def; int state = 0; int target_actor = -1; int target_ropable = -1; };

    bool hasHooks() const { return !hooks_.empty(); }
    bool hasTies()  const { return !ties_.empty(); }
    bool hasRopes() const { return !ropes_.empty(); }
    bool anyLinkLocked() const
    {
        for (const auto& h : hooks_) if (h.state != 0) return true;
        for (const auto& t : ties_)  if (t.tied || t.tying) return true;
        for (const auto& r : ropes_) if (r.state != 0) return true;
        return false;
    }
    std::vector<HookState>& hooksMut() { return hooks_; }
    std::vector<TieState>&  tiesMut()  { return ties_; }
    std::vector<RopeState>& ropesMut() { return ropes_; }
    const std::vector<HookState>& hooks() const { return hooks_; }
    const std::vector<TieState>&  ties()  const { return ties_; }
    const std::vector<RopeState>& ropes() const { return ropes_; }
    const std::vector<SimRopable>& ropables() const { return ropables_; }
    bool isShifting() const { return has_eng_ ? eng_.isShifting() : false; }
    float tyreSlipAvg() const { return tyre_slip_avg_; }
    bool albActive() const { for (const W& w : wheels_) if (w.alb_coef < 0.99f) return true; return false; }
    bool tcActive() const { for (const W& w : wheels_) if (w.tc_coef < 0.99f) return true; return false; }
    void consumeDamageAudio(float& outCreak, float& outBreak) { outCreak = pending_creak_; outBreak = pending_break_; pending_creak_ = 0.0f; pending_break_ = 0.0f; }
    float engineMaxRpm() const { return has_eng_ ? eng_.maxRpm() : 0.0f; }
    int gear() const { return net_remote_ ? net_gear_ : (has_eng_ ? eng_.gear() : 0); }
    float clutch() const { return has_eng_ ? eng_.clutch() : 0.0f; }
    float wheelSpeed() const { return wheel_speed_; }
    size_t nodeCount() const { return nodes_.size(); }
    size_t beamCount() const { return beams_.size(); }
    const std::vector<N>& nodes() const { return nodes_; }
    std::vector<N>& nodesMut() { return nodes_; }
    const std::vector<B>& beams() const { return beams_; }

private:
    float step_tyre_slip_ = 0.0f, tyre_slip_avg_ = 0.0f, pending_creak_ = 0.0f, pending_break_ = 0.0f;
    struct CineTrack { int nodes[8]; float lf = 0, lu = 0, lr = 0; int prio = 0; };
    std::vector<CineTrack> cine_tracks_;

    float applyGrab(const GrabPin& g)
    {
        if (g.node < 0 || g.node >= (int)nodes_.size()) return 0.0f;
        N& n = nodes_[g.node];
        float k_want = std::fmax(18000.0f, total_mass_ * 18.0f) * g.power;
        float k = std::fmin(k_want, 12000.0f * n.mass);
        float c = 1.8f * std::sqrt(k * n.mass);
        V3 diff = g.target - n.pos;
        V3 f = diff * k - n.vel * c;
        float maxF = std::fmax(2000.0f, total_mass_ * 28.0f * g.power);
        float fl = std::sqrt(dot(f, f));
        if (fl > maxF && fl > 1e-6f) { f = f * (maxF / fl); fl = maxF; }
        n.force += f;
        return fl;
    }

    void applyWheels(float dt)
    {
        float speed_sum = 0.0f; int speed_cnt = 0;
        for (W& w : wheels_)
        {
            V3 axis = nodes_[w.a2].pos - nodes_[w.a1].pos;
            float al = std::sqrt(dot(axis, axis));
            if (al < 1e-6f) continue;
            axis = axis * (1.0f / al);
            const int num = w.rays * 2;
            float wheel_speed = w.speed;

            float torque = 0.0f;
            if (!controls.neutral && controls.throttle > 0.0f && w.prop != 0)
            {
                float omega = std::fabs(wheel_speed) / w.radius;
                float t = engine.max_wheel_torque;
                if (omega > 1.0f) t = std::fmin(t, engine.wheel_power / omega);
                torque = t * controls.throttle * (controls.reverse ? -1.0f : 1.0f);
            }
            if ((controls.brake > 0.0f || controls.handbrake) && w.braked)
            {
                float force = -wheel_speed * w.radius * w.mass / dt;
                float maxb = engine.brake_torque * (controls.handbrake ? 1.5f : controls.brake);
                if (wheel_speed > 0.0f) torque += std::fmax(force, -maxb) < 0 ? std::fmax(force, -maxb) : 0.0f;
                else torque += std::fmin(force, maxb) > 0 ? std::fmin(force, maxb) : 0.0f;
            }

            float axis_precalc = torque / (float)num;
            float spd = 0.0f;
            for (int j = 0; j < num; j++)
            {
                N& outer = nodes_[w.base + j];
                N& inner = nodes_[(j % 2) ? w.a2 : w.a1];
                V3 radius = outer.pos - inner.pos;
                float rl = std::sqrt(dot(radius, radius));
                if (rl < 1e-6f) continue;
                float inv = 1.0f / rl;
                V3 dir{axis.y * radius.z - axis.z * radius.y, axis.z * radius.x - axis.x * radius.z, axis.x * radius.y - axis.y * radius.x};
                dir = dir * inv;
                outer.force += dir * (axis_precalc * inv);
                spd += dot(outer.vel - inner.vel, dir);
            }
            w.speed = spd / (float)num;
            if (w.radius > 0.01f) w.net_rp += (w.speed / w.radius) * dt;
            speed_sum += std::fabs(w.speed); speed_cnt++;
        }
        wheel_speed_ = speed_cnt ? speed_sum / (float)speed_cnt : 0.0f;
    }

    void contact(N& n, V3 normal, float penetration, float dt, Obstacle* dyn = nullptr, V3 surf_vel = V3{0, 0, 0})
    {
        const GroundModel& gm = ground;
        const V3 rvel = n.vel - surf_vel;
        const float Vnormal = dot(rvel, normal);
        const float Fnormal = dot(n.force, normal);
        float Freaction = -Fnormal;
        if (Vnormal < 0.0f)
            Freaction -= (0.8f * Vnormal + 0.2f * (-penetration) / dt) * n.mass / dt;
        if (Freaction <= 0.0f) return;
        V3 slipf = n.force - normal * Fnormal;
        V3 slip = rvel - normal * Vnormal;
        float slipv = std::sqrt(dot(slip, slip));
        if (slipv > 1e-9f) slip = slip * (1.0f / slipv); else slip = V3{0, 0, 0};
        const float G = Freaction * gm.strength * n.friction;
        const float msG = gm.ms * G;
        V3 f = normal * Freaction;
        if (slipv < gm.va && G > 0.0f && dot(slipf, slipf) <= msG * msG)
        {
            float ff = -msG * (1.0f - std::exp(-slipv / gm.va));
            f += slip * ff; f -= slipf;
        }
        else
        {
            float g = gm.mc + (gm.ms - gm.mc) * std::exp(-std::pow(slipv / gm.vs, gm.alpha));
            float ff = -(g + std::fmin(gm.t2 * slipv, 5.0f)) * G;
            f += slip * ff;
        }
        n.force += f;
        if (dyn)
        {
            dyn->fx -= f.x;
            dyn->fy -= f.y;
            dyn->fz -= f.z;
        }
    }

    void staticMeshContact(N& n, float dt)
    {
        const TerrainField& tf = *terrain;
        int cx = (int)std::floor((n.pos.x - tf.colMinX) / tf.colCell);
        int cz = (int)std::floor((n.pos.z - tf.colMinZ) / tf.colCell);
        if (cx < 0 || cx >= tf.colW || cz < 0 || cz >= tf.colH) return;
        int cell = cz * tf.colW + cx;
        float bestPen = 0.0f;
        V3 bestNorm{0, 1, 0};
        bool hit = false;
        for (int i = tf.colStart[cell]; i < tf.colStart[cell + 1]; i++)
        {
            const ColTri& t = tf.colTris[tf.colItems[i]];
            if (n.pos.y < t.minY - 0.30f || n.pos.y > t.maxY + 0.08f) continue;
            if (n.pos.x < t.minX - 0.30f || n.pos.x > t.maxX + 0.30f) continue;
            if (n.pos.z < t.minZ - 0.30f || n.pos.z > t.maxZ + 0.30f) continue;
            V3 q = closestPointTri(n.pos, t.a, t.b, t.c);
            V3 diff = n.pos - q;
            float d2 = dot(diff, diff);
            if (d2 > 0.28f * 0.28f) continue;
            float sd = dot(diff, t.n);
            if (sd < 0.015f && sd > -0.28f)
            {
                float pen = 0.015f - sd;
                if (!hit || pen < bestPen) { hit = true; bestPen = pen; bestNorm = t.n; }
            }
        }
        if (hit) contact(n, bestNorm, bestPen, dt);
    }

    void obstacleForce(N& n, float dt)
    {
        for (Obstacle& o : obstacles)
        {
            if (n.pos.y >= o.cy + o.height || n.pos.y < o.cy) continue;
            const float dx = n.pos.x - o.cx, dz = n.pos.z - o.cz;
            V3 nrm{0, 1, 0}; float pen = 0;
            if (o.kind == Obstacle::BOX)
            {
                const float u = dx * o.ux + dz * o.uz, v = -dx * o.uz + dz * o.ux;
                const float pu = o.hu - std::fabs(u), pv = o.hv - std::fabs(v), pt = (o.cy + o.height) - n.pos.y;
                if (pu <= 0.0f || pv <= 0.0f) continue;
                if (pt < pu && pt < pv) pen = pt;
                else if (pu < pv) { float sg = u > 0 ? 1.0f : -1.0f; nrm = V3{o.ux * sg, 0, o.uz * sg}; pen = pu; }
                else { float sg = v > 0 ? 1.0f : -1.0f; nrm = V3{-o.uz * sg, 0, o.ux * sg}; pen = pv; }
                if (o.dynamic) contact(n, nrm, pen, dt, &o, V3{o.vx, o.vy, o.vz});
                else contact(n, nrm, pen, dt);
                continue;
            }
            else if (o.kind == Obstacle::RAMP)
            {
                const float u = dx * o.ux + dz * o.uz, v = -dx * o.uz + dz * o.ux;
                if (std::fabs(u) >= o.hu || std::fabs(v) >= o.hv) continue;
                const float ramp_y = ((u + o.hu) / (2.0f * o.hu)) * o.height;
                if (n.pos.y >= ramp_y) continue;
                const float len = std::sqrt(4.0f * o.hu * o.hu + o.height * o.height);
                const float pen_top = (ramp_y - n.pos.y) * (2.0f * o.hu / len);
                const float pu = o.hu - u;
                const float pv = o.hv - std::fabs(v);
                if (pen_top <= pu && pen_top <= pv)
                {
                    nrm = V3{-o.height / len * o.ux, (2.0f * o.hu) / len, -o.height / len * o.uz};
                    pen = pen_top;
                }
                else if (pu <= pv) { nrm = V3{o.ux, 0, o.uz}; pen = pu; }
                else { float sg = v > 0 ? 1.0f : -1.0f; nrm = V3{-o.uz * sg, 0, o.ux * sg}; pen = pv; }
            }
            else
            {
                const float r2 = dx * dx + dz * dz;
                if (r2 >= o.radius * o.radius) continue;
                const float r = std::sqrt(r2), pr = o.radius - r, pt = o.height - n.pos.y;
                if (pt < pr) pen = pt;
                else
                {
                    nrm = r > 1e-5f ? V3{dx / r, 0, dz / r} : V3{1, 0, 0};
                    pen = pr;
                }
            }
            contact(n, nrm, pen, dt);
        }
    }

    void computeDrag()
    {
        drag_k_ = DEFAULT_DRAG;
        if (drag_mode == DRAG_ROR || nodes_.empty()) return;
        float fx, fz; forward(fx, fz);
        float rx = -fz, rz = fx;
        float lo = 1e9f, hi = -1e9f, ylo = 1e9f, yhi = -1e9f;
        for (const N& n : nodes_)
        {
            float w = n.pos.x * rx + n.pos.z * rz;
            lo = std::fmin(lo, w); hi = std::fmax(hi, w);
            ylo = std::fmin(ylo, n.pos.y); yhi = std::fmax(yhi, n.pos.y);
        }
        float area = 0.8f * (hi - lo) * (yhi - ylo);
        float total = 0.5f * 1.2f * 0.4f * area;
        drag_k_ = std::fmin(DEFAULT_DRAG, total / (float)nodes_.size());
    }

    void addBoxObst(float cx, float cz, float fx, float fz, float rx, float rz, float ahead, float side, float hu, float hv, float h, float r, float g, float b, bool dyn, float m)
    {
        Obstacle o; o.kind = Obstacle::BOX;
        o.cx = cx + fx * ahead + rx * side; o.cz = cz + fz * ahead + rz * side;
        o.ux = fx; o.uz = fz; o.hu = hu; o.hv = hv; o.height = h; o.r = r; o.g = g; o.b = b;
        o.dynamic = dyn; o.mass = m;
        obstacles.push_back(o);
    }

    void buildCourse()
    {
        float fx, fz; forward(fx, fz);
        float cx = 0, cz = 0, ms = 0;
        for (const N& n : nodes_) { cx += n.mass * n.pos.x; cz += n.mass * n.pos.z; ms += n.mass; }
        if (ms > 0) { cx /= ms; cz /= ms; }
        const float rx = -fz, rz = fx;
        addBoxObst(cx, cz, fx, fz, rx, rz, 20.0f, -1.8f, 0.6f, 0.6f, 1.1f, 0.82f, 0.60f, 0.30f, true, 75.0f);
        addBoxObst(cx, cz, fx, fz, rx, rz, 22.0f, -0.4f, 0.6f, 0.6f, 1.1f, 0.82f, 0.60f, 0.30f, true, 75.0f);
        addBoxObst(cx, cz, fx, fz, rx, rz, 24.0f, -3.5f, 0.6f, 0.6f, 1.1f, 0.82f, 0.60f, 0.30f, true, 75.0f);
        addBoxObst(cx, cz, fx, fz, rx, rz, 28.0f, -3.0f, 0.6f, 0.6f, 1.1f, 0.82f, 0.60f, 0.30f, true, 75.0f);
        {
            Obstacle o; o.kind = Obstacle::RAMP;
            o.cx = cx + fx * 38.0f + rx * 4.5f; o.cz = cz + fz * 38.0f + rz * 4.5f;
            o.ux = fx; o.uz = fz; o.hu = 4.0f; o.hv = 2.0f; o.height = 1.6f;
            o.r = 0.92f; o.g = 0.56f; o.b = 0.14f;
            obstacles.push_back(o);
        }
        {
            Obstacle o; o.kind = Obstacle::CYL;
            o.cx = cx + fx * 30.0f + rx * (-6.5f); o.cz = cz + fz * 30.0f + rz * (-6.5f);
            o.radius = 0.35f; o.height = 5.0f; o.r = 0.85f; o.g = 0.8f; o.b = 0.2f;
            obstacles.push_back(o);
        }
        addBoxObst(cx, cz, fx, fz, rx, rz, 58.0f, 0.0f, 0.4f, 7.0f, 1.0f, 0.62f, 0.62f, 0.65f, false, 120.0f);
        addBoxObst(cx, cz, fx, fz, rx, rz, 85.0f, 0.0f, 0.6f, 9.0f, 2.4f, 0.75f, 0.35f, 0.3f, false, 120.0f);
    }

    struct DiffState { int a, b; float delta; int kind_idx = 0; std::vector<char> kinds; };
    static constexpr float kRadPerSecToRpm = 9.5492965f;

    void calcCommands(float dt)
    {
        float crankfactor = 1.0f;
        bool engReady = true;
        if (has_eng_)
        {
            engReady = eng_.running() && (eng_.rpm() > eng_.idleRpm() * 0.95f);
            crankfactor = eng_.crankFactor();
        }
        for (CmdState& cs : cmd_states_) cs.move_lock = false;

        for (int k = 1; k <= 96; k++)
        {
            cmd_key_val_[k] = cmd_key_input_[k];
            if (cmd_key_val_[k] >= 0.5f)
            {
                for (const SimCommandBeam& cb : cmd_beams_)
                    if (cb.key == k && cb.state_idx >= 0 && cb.state_idx < (int)cmd_states_.size())
                    {
                        cmd_states_[cb.state_idx].move_lock = true;
                        if (cb.autocenter) cmd_states_[cb.state_idx].auto_mode = 0;
                    }
            }
        }

        float work = 0.0f;
        for (const SimCommandBeam& cb : cmd_beams_)
        {
            if (cb.beam_idx < 0 || cb.beam_idx >= (int)beams_.size()) continue;
            B& b = beams_[cb.beam_idx];
            if (b.broken || b.ref <= 0.0f || b.L <= 0.0f) continue;
            CmdState& st = cmd_states_[cb.state_idx];
            int dir = cb.is_contraction ? -1 : 1;
            float cf = cb.force_restricted ? std::fmin(crankfactor, 1.0f) : crankfactor;
            float v = cmd_key_val_[cb.key];

            if (cb.autocenter && !st.move_lock)
            {
                float cur = b.L / b.ref;
                if (std::fabs(cur - cb.center) < 0.0001f) st.auto_mode = 0;
                else
                {
                    int prev = st.auto_mode;
                    st.auto_mode = (cur > cb.center) ? -1 : 1;
                    if (prev != 0 && prev != st.auto_mode) { b.L = cb.center * b.ref; st.auto_mode = 0; }
                }
            }

            float clen = b.L / b.ref;
            if ((dir > 0 && clen < cb.boundary) || (dir < 0 && clen > cb.boundary))
            {
                float dl = b.L;
                if (cb.is_1press_center)
                {
                    if (dir * st.auto_mode > 0 && dir * clen > dir * cb.center && !st.pressed_center) { st.pressed_center = true; st.auto_mode = 0; }
                    else if (dir * st.auto_mode < 0 && dir * clen > dir * cb.center && st.pressed_center) { st.pressed_center = false; }
                }
                if (cb.is_1press || cb.is_1press_center)
                {
                    bool key = (v > 0.5f);
                    if (dir * st.auto_mode <= 0 && key) st.auto_mode = (int8_t)(dir * 1);
                    else if (st.auto_mode == dir * 1 && !key) st.auto_mode = (int8_t)(dir * 2);
                    else if (st.auto_mode == dir * 2 && key) st.auto_mode = (int8_t)(dir * 3);
                    else if (st.auto_mode == dir * 3 && !key) st.auto_mode = 0;
                }
                if (dir * st.auto_mode > 0) v = 1.0f;
                if (cb.needs_engine && has_eng_ && (!eng_.running() || !engReady)) continue;
                float effCf = (cb.engine_coupling > 0.0f) ? cf : 1.0f;
                b.L = std::fmax(0.05f, b.L + (float)dir * cb.speed * v * effCf * dt);
                dl = std::fabs(dl - b.L);
                if (v > 0.0f && cb.engine_coupling > 0.0f) work += std::fabs(b.stress) * dl * cb.engine_coupling;
            }
            else if ((cb.is_1press || cb.is_1press_center) && dir * st.auto_mode > 0) st.auto_mode = 0;
        }

        for (RotState& rs : rotators_)
        {
            const SimRotator& rd = rs.def;
            if (rd.axis1 < 0 || rd.axis2 < 0) continue;
            float v = 0.0f;
            if (rd.left_key >= 1 && rd.left_key <= 96) v -= cmd_key_val_[rd.left_key];
            if (rd.right_key >= 1 && rd.right_key <= 96) v += cmd_key_val_[rd.right_key];
            if (v != 0.0f && (!rd.needs_engine || !has_eng_ || (eng_.running() && engReady)))
            {
                float effCf = (rd.engine_coupling > 0.0f) ? crankfactor : 1.0f;
                rs.angle += rd.rate * v * effCf * dt;
                if (rd.engine_coupling > 0.0f) work += std::fabs(v) * 0.5f;
            }
            V3 ax1 = nodes_[rd.axis1].pos, ax2 = nodes_[rd.axis2].pos;
            V3 axis = norm(ax1 - ax2);
            if (dot(axis, axis) < 0.5f) continue;
            const float th = rs.angle + 1.5707963268f;
            const float ct = std::cos(th), st2 = std::sin(th);
            for (int k = 0; k < 2; k++)
            {
                int n1a = rd.nodes1[k], n2a = rd.nodes2[k], n1b = rd.nodes1[k + 2], n2b = rd.nodes2[k + 2];
                if (n1a < 0 || n2a < 0 || n1b < 0 || n2b < 0) continue;
                V3 r1 = ax1 - nodes_[n1a].pos; r1 -= axis * dot(axis, r1);
                V3 r2 = ax2 - nodes_[n2a].pos; r2 -= axis * dot(axis, r2);
                float r1l = std::sqrt(dot(r1, r1)), r2l = std::sqrt(dot(r2, r2));
                V3 u1 = (r1l > 1e-6f) ? r1 * (1.0f / r1l) : V3{0, 0, 0};
                V3 u2 = (r2l > 1e-6f) ? r2 * (1.0f / r2l) : V3{0, 0, 0};
                V3 th1 = u1 * ct + cross(axis, u1) * st2 + axis * (dot(axis, u1) * (1.0f - ct));
                float aerr = std::asin(std::fmax(-1.0f, std::fmin(1.0f, dot(th1, u2))));
                V3 d1 = cross(u1, axis), d2 = cross(u2, axis);
                if (r1l <= rd.tolerance) r1l = 0.0f;
                if (r2l <= rd.tolerance) r2l = 0.0f;
                V3 f1 = d1 * (aerr * r1l * rd.force), f2 = d2 * (aerr * r2l * rd.force);
                nodes_[n1a].force += f1; nodes_[n2a].force -= f2;
                nodes_[n1b].force -= f1; nodes_[n2b].force += f2;
            }
        }
        cmd_pump_work_ = work;
        if (has_eng_) eng_.setHydropumpWork(work);
    }

    void driveInputs(float dt)
    {
        auto ramp = [&](float& v, float target, float up, float down) {
            float d = target - v; float r = d > 0 ? up : down;
            if (std::fabs(d) <= r * dt) v = target; else v += (d > 0 ? 1.0f : -1.0f) * r * dt;
        };
        ramp(acc_, controls.throttle, 4.0f, 8.0f);
        ramp(brake_in_, controls.brake, 6.0f, 10.0f);
        int mode = controls.neutral ? 0 : (controls.reverse ? -1 : 1);
        if (eng_.gearboxMode() == DriveEngine::GB_AUTO && mode != last_mode_)
        {
            eng_.autoShiftSet(mode == 0 ? DriveEngine::NEUTRAL : (mode < 0 ? DriveEngine::REAR : DriveEngine::DRIVE));
            last_mode_ = mode;
        }
        eng_.setBrake(brake_in_);
        eng_.autoSetAcc(acc_);
    }

    void calcDifferentials(float dt)
    {
        if (!proped_.empty())
        {
            float torque = eng_.torque() / (float)proped_.size();
            if (has_axles_) torque *= 2.0f;
            for (int i : proped_) wheels_[i].torque += torque;
        }
        auto runAxleDiff = [&](DiffState& ad) {
            W *a1 = &wheels_[wdiffs_[ad.a].a], *a2 = &wheels_[wdiffs_[ad.a].b];
            W *b1 = &wheels_[wdiffs_[ad.b].a], *b2 = &wheels_[wdiffs_[ad.b].b];
            DiffData d;
            d.speed[0] = (a1->speed + a2->speed) * 0.5f; d.speed[1] = (b1->speed + b2->speed) * 0.5f;
            d.delta_rotation = ad.delta; d.out_torque[0] = d.out_torque[1] = 0.0f;
            d.in_torque = a1->torque + a2->torque + b1->torque + b2->torque; d.dt = dt;
            char k = ad.kinds.empty() ? 'l' : ad.kinds[ad.kind_idx % (int)ad.kinds.size()];
            CalcDiff(k, d);
            ad.delta = d.delta_rotation;
            a1->torque = a2->torque = d.out_torque[0] * 0.5f;
            b1->torque = b2->torque = d.out_torque[1] * 0.5f;
        };
        for (DiffState& ad : adiffs_) runAxleDiff(ad);
        if (tcase_.present && tcase_4wd_ && tcase_.a2 >= 0 && tcase_.a2 < (int)wdiffs_.size()) runAxleDiff(tcase_diff_);
        for (DiffState& wd : wdiffs_)
        {
            W& w1 = wheels_[wd.a]; W& w2 = wheels_[wd.b];
            DiffData d;
            d.speed[0] = w1.speed; d.speed[1] = w2.speed;
            d.delta_rotation = wd.delta; d.out_torque[0] = d.out_torque[1] = 0.0f;
            d.in_torque = w1.torque + w2.torque; d.dt = dt;
            char k = wd.kinds.empty() ? 'o' : wd.kinds[wd.kind_idx % (int)wd.kinds.size()];
            CalcDiff(k, d);
            wd.delta = d.delta_rotation;
            w1.torque = d.out_torque[0]; w2.torque = d.out_torque[1];
        }
    }

    void calcWheels(float dt)
    {
        float fx, fz; forward(fx, fz);
        V3 fdir{fx, 0.0f, fz};
        float relspeed = dot(nodes_[0].vel, fdir);
        float wheel_speed_acc = 0.0f, wheel_spin = 0.0f;
        tc_timer_ += dt; alb_timer_ += dt;
        if (alb_timer_ >= alb_pulse_time_) { alb_timer_ = 0.0f; alb_pulse_ = !alb_pulse_; }
        if (tc_timer_ >= tc_pulse_time_) { tc_timer_ = 0.0f; tc_pulse_ = !tc_pulse_; }
        const float curspeed = std::fabs(relspeed);
        const float nprop = (float)std::max<size_t>(proped_.size(), 1);
        float speed_sum = 0.0f; int speed_cnt = 0;
        for (W& w : wheels_)
        {
            V3 axis = nodes_[w.a2].pos - nodes_[w.a1].pos;
            float al = std::sqrt(dot(axis, axis));
            if (al < 1e-6f) continue;
            axis = axis * (1.0f / al);
            const int num = w.rays * 2;

            float wheel_slip = std::fabs(w.speed - relspeed) / std::fmax(1.0f, curspeed);
            if (tc_on_ && std::fabs(w.torque) > 0.0f && std::fabs(w.speed) > curspeed && wheel_slip > 0.25f)
            {
                if (tc_pulse_) w.tc_coef = std::pow(curspeed / std::fabs(w.speed), tc_ratio_);
                w.torque *= std::pow(w.tc_coef, std::fmin(std::fabs(w.speed) / 5.0f, 1.0f));
            }
            else w.tc_coef = 1.0f;

            if (w.braking != 0)
            {
                float abrake = brake_force_ * brake_in_;
                float dbrake = 0.0f;
                if (w.speed < 20.0f && ((w.braking == 3 && steer_state_ > 0.0f) || (w.braking == 4 && steer_state_ < 0.0f)))
                    dbrake = brake_force_ * std::fabs(steer_state_);
                float adbrake = abrake + dbrake;
                const float hbrake = (controls.handbrake && w.braking != 1) ? handbrake_force_ : 0.0f;
                if (alb_on_ && curspeed > alb_minspeed_ && curspeed > std::fabs(w.speed) && adbrake > 0.0f && wheel_slip > 0.25f)
                {
                    if (alb_pulse_) w.alb_coef = std::pow(std::fabs(w.speed) / curspeed, alb_ratio_);
                    adbrake *= w.alb_coef;
                }
                if (adbrake != 0.0f || hbrake != 0.0f)
                {
                    float force = -w.avg_speed * w.radius * w.mass / dt;
                    force -= w.last_retorque;
                    if (w.speed > 0.0f) w.torque += std::fmin(std::fmax(force, -(adbrake + hbrake)), 0.0f);
                    else w.torque += std::fmax(std::fmin(force, adbrake + hbrake), 0.0f);
                }
                else w.alb_coef = 1.0f;
            }

            float axis_precalc = w.torque / (float)num;
            float expected = w.speed;
            float spd = 0.0f;
            for (int j = 0; j < num; j++)
            {
                N& outer = nodes_[w.base + j];
                N& inner = nodes_[(j % 2) ? w.a2 : w.a1];
                V3 radius = outer.pos - inner.pos;
                float rl2 = dot(radius, radius);
                if (rl2 < 1e-12f) continue;
                float inv = 1.0f / std::sqrt(rl2);
                if (w.prop == -1) radius = radius * -1.0f;
                V3 dir{axis.y * radius.z - axis.z * radius.y, axis.z * radius.x - axis.x * radius.z, axis.x * radius.y - axis.y * radius.x};
                dir = dir * inv;
                outer.force += dir * (axis_precalc * inv);
                spd += dot(outer.vel - inner.vel, dir);
            }
            w.speed = spd / (float)num;
            if (w.radius > 0.01f) w.net_rp += (w.speed / w.radius) * dt;
            w.avg_speed = w.avg_speed * 0.99f + w.speed * 0.1f;
            speed_sum += std::fabs(w.speed); speed_cnt++;
            if (w.prop == 1)
            {
                float sa = w.speed / nprop;
                wheel_speed_acc += sa; wheel_spin += sa / w.radius;
            }
            expected += ((w.last_torque / w.radius) / w.mass) * dt;
            w.last_retorque = w.mass * (w.speed - expected) / dt;

            if (w.arm >= 0 && w.near_node >= 0)
            {
                V3 rradius = nodes_[w.arm].pos - nodes_[w.near_node].pos;
                V3 radius = rradius - axis * dot(axis, rradius);
                V3 err = rradius - radius;
                float offset = std::sqrt(dot(err, err));
                float rlen = std::sqrt(dot(radius, radius));
                if (rlen > 0.01f) radius = radius * (1.0f / rlen);
                if (rlen > 0.01f && offset * 2.0f < rlen && std::fabs(w.torque) > 0.01f)
                {
                    V3 cf{axis.y * radius.z - axis.z * radius.y, axis.z * radius.x - axis.x * radius.z, axis.x * radius.y - axis.y * radius.x};
                    cf = cf * ((0.5f * w.torque / rlen) * (1.0f - ((offset * 2.0f) / rlen)));
                    nodes_[w.arm].force -= cf;
                    nodes_[w.near_node].force += cf;
                }
            }
            w.last_torque = w.torque;
            w.torque = 0.0f;
        }
        wheel_speed_ = speed_cnt ? speed_sum / (float)speed_cnt : 0.0f;
        eng_.setWheelSpin(wheel_spin * kRadPerSecToRpm);
        if (!wheels_.empty() && wheels_[0].radius > 0.0f)
            eng_.setRefWheelRevs(dot(nodes_[0].vel, fdir) / wheels_[0].radius * kRadPerSecToRpm);
        (void)wheel_speed_acc;
    }

    struct RailRuntime { std::vector<int> beams; bool is_loop = false; };
    struct SlideRuntime { SimSlideNode def; int cur_seg = 0; float cur_threshold = 0.0f; bool broken = false; };
    std::vector<SimShock> shocks_;
    std::vector<int> node_active_beams_;
    std::vector<RailRuntime> rails_;
    std::vector<SlideRuntime> slidenodes_;
    float speedo_max_kph_ = 140.0f;

    void updateSlideNodes(float dt)
    {
        for (SlideRuntime& sr : slidenodes_)
        {
            if (sr.broken || sr.def.rail_idx < 0 || sr.def.rail_idx >= (int)rails_.size()) continue;
            const RailRuntime& rr = rails_[sr.def.rail_idx];
            if (rr.beams.empty() || sr.cur_seg < 0 || sr.cur_seg >= (int)rr.beams.size()) continue;
            const V3& np = nodes_[sr.def.slide_node].pos;
            auto distToSeg = [&](int si, V3& outIdeal, float& outRatio) -> float {
                const B& sb = beams_[rr.beams[si]];
                if (sb.broken || sb.disabled) return 1e30f;
                V3 a = nodes_[sb.n1].pos, c = nodes_[sb.n2].pos;
                V3 ab = c - a; float l2 = dot(ab, ab);
                if (l2 < 1e-10f) { outIdeal = a; outRatio = 0.0f; return dot(np - a, np - a); }
                float inv = fast_invSqrt(l2), blen = l2 * inv;
                V3 bdir = ab * inv;
                float proj = std::fmax(0.0f, std::fmin(dot(np - a, bdir), blen));
                outIdeal = a + bdir * proj;
                outRatio = proj * inv;
                return dot(np - outIdeal, np - outIdeal);
            };
            V3 bestIdeal = np; float bestRatio = 0.0f;
            float bestD2 = distToSeg(sr.cur_seg, bestIdeal, bestRatio);
            int nsegs = (int)rr.beams.size();
            int prevIdx = (sr.cur_seg > 0) ? (sr.cur_seg - 1) : (rr.is_loop ? nsegs - 1 : -1);
            int nextIdx = (sr.cur_seg + 1 < nsegs) ? (sr.cur_seg + 1) : (rr.is_loop ? 0 : -1);
            int bestSeg = sr.cur_seg;
            for (int cand : {prevIdx, nextIdx})
            {
                if (cand < 0 || cand == sr.cur_seg) continue;
                V3 id2; float r2;
                float d2 = distToSeg(cand, id2, r2);
                if (d2 < bestD2) { bestD2 = d2; bestSeg = cand; bestIdeal = id2; bestRatio = r2; }
            }
            sr.cur_seg = bestSeg;
            const B& sb = beams_[rr.beams[bestSeg]];
            if (sb.broken || sb.disabled) { sr.broken = true; continue; }
            if (sr.cur_threshold > sr.def.tolerance) sr.cur_threshold -= sr.def.attach_rate * dt;
            V3 fvec = bestIdeal - np;
            float d2 = dot(fvec, fvec);
            if (d2 < 1e-12f) continue;
            float dist = std::sqrt(d2);
            float corrLen = std::fmax(0.0f, dist - sr.cur_threshold);
            V3 perp = fvec * (-sr.def.spring_rate * corrLen / dist);
            float fl = std::sqrt(dot(perp, perp));
            if (fl > sr.def.break_force) { sr.broken = true; continue; }
            nodes_[sr.def.slide_node].force -= perp;
            nodes_[sb.n1].force += perp * (1.0f - bestRatio);
            nodes_[sb.n2].force += perp * bestRatio;
        }
    }

    bool has_eng_ = false, has_axles_ = false, tcase_4wd_ = true;
    int last_mode_ = 1, tcase_gear_idx_ = 0;
    DriveEngine eng_;
    SimTransferCase tcase_;
    DiffState tcase_diff_;
    std::vector<int> proped_;
    std::vector<DiffState> wdiffs_, adiffs_;
    std::vector<SimCommandBeam> cmd_beams_;
    std::vector<CmdState> cmd_states_;
    std::vector<RotState> rotators_;
    std::vector<SimCommandKeyPair> cmd_pairs_;
    float cmd_key_input_[97] = {0}, cmd_key_val_[97] = {0};
    float cmd_pump_work_ = 0.0f;
    std::vector<HookState> hooks_;
    std::vector<SimRopable> ropables_;
    std::vector<TieState> ties_;
    std::vector<RopeState> ropes_;
    float brake_force_ = 30000.0f, handbrake_force_ = 60000.0f, acc_ = 0.0f, brake_in_ = 0.0f, clutch_in_ = 0.0f;
    float drag_k_ = DEFAULT_DRAG, obst_max_h_ = 0.0f;
    float total_mass_ = 1000.0f, last_grab_force_ = 0.0f;
    int broken_ = 0;
    long step_counter_ = 0;
    bool tc_on_ = false, alb_on_ = false, tc_pulse_ = false, alb_pulse_ = false;
    float tc_ratio_ = 1, tc_pulse_time_ = 0.0005f, alb_ratio_ = 1, alb_minspeed_ = 0.5f, alb_pulse_time_ = 0.0005f, tc_timer_ = 0, alb_timer_ = 0;

    std::vector<N> nodes_;
    std::vector<B> beams_;
    std::vector<W> wheels_;
    std::vector<SimTri> submesh_tris_;
    float steer_state_ = 0.0f;
    float steer_rack_fb_ = 0.0f;
    float wheel_speed_ = 0.0f;
    int cam_center_ = -1, cam_back_ = -1, cam_left_ = -1;
    int fback_front_ = -1, fback_back_ = -1;
    float left_sign_ = 1.0f;
    bool has_cinecam_ = false;
    float cine_lf_ = 0, cine_lu_ = 0, cine_lr_ = 0;
    std::vector<SimFlare> flares_;
    int headlights_ = 0, blink_ = 0, net_first_wheel_node_ = 0, net_gear_ = 1;
    bool foglights_ = false, beacons_ = false, blink_autoreset_ = false;
    bool net_remote_ = false, net_eng_run_ = false, net_eng_cont_ = false, net_horn_ = false;
    float net_eng_rpm_ = 0.0f, net_eng_inj_ = 0.0f;
};

struct ActorPairCache
{
    std::vector<std::pair<int, int>> pairs;
};

inline void CollideVehicles(RigSim& A, RigSim& B, ActorPairCache& cache, bool rebuild)
{
    const float rad = 0.36f;
    const float margin = 0.65f;
    if (A.maxX + margin < B.minX || B.maxX + margin < A.minX ||
        A.maxY + margin < B.minY || B.maxY + margin < A.minY ||
        A.maxZ + margin < B.minZ || B.maxZ + margin < A.minZ)
    {
        cache.pairs.clear();
        return;
    }

    auto& nA = A.nodesMut();
    auto& nB = B.nodesMut();
    if (rebuild)
    {
        cache.pairs.clear();
        const float r2 = (rad + 0.25f) * (rad + 0.25f);
        for (size_t i = 0; i < nA.size(); i++)
        {
            const V3& p = nA[i].pos;
            if (p.x + margin < B.minX || p.x - margin > B.maxX ||
                p.y + margin < B.minY || p.y - margin > B.maxY ||
                p.z + margin < B.minZ || p.z - margin > B.maxZ) continue;
            for (size_t j = 0; j < nB.size(); j++)
            {
                V3 d = p - nB[j].pos;
                if (dot(d, d) < r2)
                {
                    cache.pairs.push_back({(int)i, (int)j});
                    if (cache.pairs.size() >= 384) break;
                }
            }
            if (cache.pairs.size() >= 384) break;
        }
    }

    for (const auto& pr : cache.pairs)
    {
        auto& a = nA[pr.first];
        auto& b = nB[pr.second];
        V3 d = a.pos - b.pos;
        float d2 = dot(d, d);
        if (d2 >= rad * rad || d2 < 1e-10f) continue;
        float dist = std::sqrt(d2);
        V3 nrm = d * (1.0f / dist);
        float pen = rad - dist;
        float mEff = (a.mass * b.mass) / std::fmax(1.0f, a.mass + b.mass);
        V3 relV = a.vel - b.vel;
        float vn = dot(relV, nrm);
        float fn = pen * 2400.0f * mEff - vn * 16.0f * mEff;
        if (fn <= 0.0f) continue;
        float maxF = mEff * 1800.0f;
        if (fn > maxF) fn = maxF;
        V3 vt = relV - nrm * vn;
        float vtl = std::sqrt(dot(vt, vt));
        V3 f = nrm * fn;
        if (vtl > 1e-5f)
        {
            float ff = std::fmin(vtl * mEff * 35.0f, fn * 0.65f);
            f -= vt * (ff / vtl);
        }
        a.force += f;
        b.force -= f;
    }
}

inline void ClearLinksToActor(std::vector<RigSim*>& sims, int removedIdx)
{
    for (int i = 0; i < (int)sims.size(); i++)
    {
        for (auto& h : sims[i]->hooksMut())
            if (h.target_actor == removedIdx || i == removedIdx) { h.state = 0; h.target_actor = -1; h.target_node = -1; }
        for (auto& t : sims[i]->tiesMut())
            if (t.target_actor == removedIdx || i == removedIdx) { t.tied = t.tying = false; t.target_actor = -1; t.target_ropable = -1; }
        for (auto& r : sims[i]->ropesMut())
            if (r.target_actor == removedIdx || i == removedIdx) { r.state = 0; r.target_actor = -1; r.target_ropable = -1; }
    }
}

inline bool ToggleHooks(std::vector<RigSim*>& sims, int actorIdx)
{
    if (actorIdx < 0 || actorIdx >= (int)sims.size()) return false;
    RigSim& A = *sims[actorIdx];
    const auto& nA = A.nodes();
    bool any = false;
    for (auto& h : A.hooksMut())
    {
        if (h.state != 0)
        { h.state = 0; h.target_actor = -1; h.target_node = -1; h.timer = h.def.timer_preset; any = true; }
        else if (h.timer <= 0.0f && h.def.node >= 0 && h.def.node < (int)nA.size())
        {
            V3 hp = nA[h.def.node].pos;
            float bestD2 = h.def.lockrange * h.def.lockrange;
            int bestAct = -1, bestNode = -1;
            for (int j = 0; j < (int)sims.size(); j++)
            {
                if (j == actorIdx && !h.def.selflock) continue;
                const auto& nB = sims[j]->nodes();
                for (int ni = 0; ni < (int)nB.size(); ni++)
                {
                    if ((j == actorIdx && ni == h.def.node) || nB[ni].lockgroup == 9999) continue;
                    if (h.def.lockgroup >= 0 && nB[ni].lockgroup != h.def.lockgroup) continue;
                    float d2 = dot(nB[ni].pos - hp, nB[ni].pos - hp);
                    if (d2 < bestD2) { bestD2 = d2; bestAct = j; bestNode = ni; }
                }
            }
            if (bestAct >= 0) { h.state = 1; h.target_actor = bestAct; h.target_node = bestNode; h.L = std::sqrt(bestD2); any = true; }
        }
    }
    return any;
}

inline bool ToggleTies(std::vector<RigSim*>& sims, int actorIdx)
{
    if (actorIdx < 0 || actorIdx >= (int)sims.size()) return false;
    RigSim& A = *sims[actorIdx];
    const auto& nA = A.nodes();
    bool any = false;
    for (auto& t : A.tiesMut())
    {
        if (t.tied || t.tying) { t.tied = t.tying = false; t.target_actor = -1; t.target_ropable = -1; any = true; }
        else if (t.def.root_node >= 0 && t.def.root_node < (int)nA.size())
        {
            V3 rp = nA[t.def.root_node].pos;
            float bestD2 = t.def.max_reach * t.def.max_reach;
            int bestAct = -1, bestRop = -1;
            for (int j = 0; j < (int)sims.size(); j++)
            {
                if (j == actorIdx && t.def.no_self_lock) continue;
                const auto& rps = sims[j]->ropables(); const auto& nB = sims[j]->nodes();
                for (int ri = 0; ri < (int)rps.size(); ri++)
                {
                    if (t.def.group >= 0 && rps[ri].group != t.def.group) continue;
                    int ni = rps[ri].node;
                    if (ni < 0 || ni >= (int)nB.size()) continue;
                    float d2 = dot(nB[ni].pos - rp, nB[ni].pos - rp);
                    if (d2 < bestD2) { bestD2 = d2; bestAct = j; bestRop = ri; }
                }
            }
            if (bestAct >= 0) { t.tied = t.tying = true; t.target_actor = bestAct; t.target_ropable = bestRop; t.L = std::sqrt(bestD2); any = true; }
        }
    }
    return any;
}

inline bool ToggleRopes(std::vector<RigSim*>& sims, int actorIdx)
{
    if (actorIdx < 0 || actorIdx >= (int)sims.size()) return false;
    RigSim& A = *sims[actorIdx];
    const auto& nA = A.nodes();
    bool any = false;
    for (auto& r : A.ropesMut())
    {
        if (r.state != 0) { r.state = 0; r.target_actor = -1; r.target_ropable = -1; any = true; }
        else if (r.def.end_node >= 0 && r.def.end_node < (int)nA.size())
        {
            V3 ep = nA[r.def.end_node].pos;
            float bestD2 = 1.6f * 1.6f;
            int bestAct = -1, bestRop = -1;
            for (int j = 0; j < (int)sims.size(); j++)
            {
                if (j == actorIdx) continue;
                const auto& rps = sims[j]->ropables(); const auto& nB = sims[j]->nodes();
                for (int ri = 0; ri < (int)rps.size(); ri++)
                {
                    int ni = rps[ri].node;
                    if (ni < 0 || ni >= (int)nB.size()) continue;
                    float d2 = dot(nB[ni].pos - ep, nB[ni].pos - ep);
                    if (d2 < bestD2) { bestD2 = d2; bestAct = j; bestRop = ri; }
                }
            }
            if (bestAct >= 0) { r.state = 2; r.target_actor = bestAct; r.target_ropable = bestRop; any = true; }
        }
    }
    return any;
}

inline void StepActorLinks(std::vector<RigSim*>& sims, float dt)
{
    for (int i = 0; i < (int)sims.size(); i++)
    {
        RigSim& A = *sims[i];
        auto& nA = A.nodesMut();
        const auto& bA = A.beams();

        for (auto& h : A.hooksMut())
        {
            h.timer = std::fmax(0.0f, h.timer - dt);
            if (h.state == 0) continue;
            if (h.target_actor < 0 || h.target_actor >= (int)sims.size() || h.def.node < 0 || h.def.node >= (int)nA.size()) { h.state = 0; continue; }
            auto& nB = sims[h.target_actor]->nodesMut();
            if (h.target_node < 0 || h.target_node >= (int)nB.size()) { h.state = 0; continue; }
            V3 dis = nA[h.def.node].pos - nB[h.target_node].pos;
            float d2 = dot(dis, dis);
            float k = (h.def.beam_idx >= 0 && h.def.beam_idx < (int)bA.size()) ? bA[h.def.beam_idx].k : 9000000.0f;
            float damp = (h.def.beam_idx >= 0 && h.def.beam_idx < (int)bA.size()) ? bA[h.def.beam_idx].d : 1200.0f;
            float slen = 0.0f;
            if (d2 > 1e-10f)
            {
                float dist = std::sqrt(d2), diff = dist - h.L;
                float v = dot(nA[h.def.node].vel - nB[h.target_node].vel, dis) / dist;
                slen = (diff >= 0.0f) ? (-k * diff - damp * v) : (-damp * 0.1f * v);
                V3 f = dis * (slen / dist);
                nA[h.def.node].force += f; nB[h.target_node].force -= f;
            }
            if (h.state == 1)
            {
                if (h.L < h.def.min_length) h.state = 2;
                else if (h.L > h.def.lockspeed && std::fabs(slen) < h.def.maxforce) h.L -= h.def.lockspeed;
                else if (std::fabs(slen) < h.def.maxforce) { h.L = 0.001f; h.state = 2; }
                else if (h.def.nodisable) h.state = 2;
                else { h.state = 0; h.target_actor = -1; h.target_node = -1; h.timer = h.def.timer_preset; }
            }
        }

        for (auto& t : A.tiesMut())
        {
            if (!t.tied) continue;
            if (t.target_actor < 0 || t.target_actor >= (int)sims.size() || t.def.root_node < 0 || t.def.root_node >= (int)nA.size()) { t.tied = t.tying = false; continue; }
            const auto& rps = sims[t.target_actor]->ropables();
            if (t.target_ropable < 0 || t.target_ropable >= (int)rps.size()) { t.tied = t.tying = false; continue; }
            int targetNode = rps[t.target_ropable].node;
            auto& nB = sims[t.target_actor]->nodesMut();
            if (targetNode < 0 || targetNode >= (int)nB.size()) { t.tied = t.tying = false; continue; }
            V3 dis = nA[t.def.root_node].pos - nB[targetNode].pos;
            float d2 = dot(dis, dis);
            float k = (t.def.beam_idx >= 0 && t.def.beam_idx < (int)bA.size()) ? bA[t.def.beam_idx].k : 9000000.0f;
            float damp = (t.def.beam_idx >= 0 && t.def.beam_idx < (int)bA.size()) ? bA[t.def.beam_idx].d : 12000.0f;
            float slen = 0.0f;
            if (d2 > 1e-10f)
            {
                float dist = std::sqrt(d2), diff = dist - t.L;
                float v = dot(nA[t.def.root_node].vel - nB[targetNode].vel, dis) / dist;
                slen = (diff >= 0.0f) ? (-k * diff - damp * v) : (-damp * 0.1f * v);
                V3 f = dis * (slen / dist);
                nA[t.def.root_node].force += f; nB[targetNode].force -= f;
            }
            if (t.tying)
            {
                float clen = t.L / std::fmax(0.01f, t.def.max_reach);
                if (clen > t.def.min_length && t.L > 0.05f) t.L = std::fmax(0.05f, t.L - t.def.contract_speed * dt);
                else t.tying = false;
                if (std::fabs(slen) > t.def.max_stress) t.tying = false;
            }
        }

        for (auto& r : A.ropesMut())
        {
            if (r.state != 2) continue;
            if (r.target_actor < 0 || r.target_actor >= (int)sims.size() || r.def.end_node < 0 || r.def.end_node >= (int)nA.size()) { r.state = 0; continue; }
            const auto& rps = sims[r.target_actor]->ropables();
            if (r.target_ropable < 0 || r.target_ropable >= (int)rps.size()) { r.state = 0; continue; }
            int targetNode = rps[r.target_ropable].node;
            auto& nB = sims[r.target_actor]->nodesMut();
            if (targetNode < 0 || targetNode >= (int)nB.size()) { r.state = 0; continue; }
            nA[r.def.end_node].pos = nB[targetNode].pos;
            nA[r.def.end_node].vel = nB[targetNode].vel;
            nB[targetNode].force += nA[r.def.end_node].force;
            nA[r.def.end_node].force = V3{0, 0, 0};
        }
    }
}

} // namespace mini
