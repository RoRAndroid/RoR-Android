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
#include <memory>
#ifdef ROR_USE_ORIG_PHYSICS
#include "ror_phys_bridge/ror_orig_backend.h"
#endif
#include "mini_drive.h"

namespace mini {

static const float kPhysicsDt = 0.0005f;
static const float GRAVITY = -9.807f;
static const float DEFAULT_DRAG = 0.05f;
static const float kFlapAngles[6] = {0.0f, -0.07f, -0.17f, -0.33f, -0.67f, -1.0f};

struct V3 { float x, y, z; };
static inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline V3& operator+=(V3& a, V3 b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
static inline V3& operator-=(V3& a, V3 b) { a.x -= b.x; a.y -= b.y; a.z -= b.z; return a; }
static inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline V3 norm(V3 a) { float l = std::sqrt(dot(a, a)); return l > 1e-6f ? a * (1.0f / l) : V3{0, 0, 0}; }
static inline V3 rotAxisAngle(V3 v, V3 k, float rad) {
    float c = std::cos(rad), sn = std::sin(rad);
    return v * c + cross(k, v) * sn + k * (dot(k, v) * (1.0f - c));
}

struct ColTri
{
    V3 a, b, c, n;
    float minX, maxX, minY, maxY, minZ, maxZ;
    uint8_t gmIdx = 0;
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



struct GroundModel
{
    float va = 3.0f;
    float ms = 1.2f;
    float mc = 0.75f;
    float t2 = 0.01f;
    float vs = 6.0f;
    float alpha = 2.0f;
    float strength = 1.0f;
    float solid_ground_level = 0.0f;
    float flow_consistency_index = 100.0f;
    float flow_behavior_index = 1.0f;
    float fluid_density = 1000.0f;
    float drag_anisotropy = 1.0f;
};

struct TerrainField
{
    bool active = false;
    int gridW = 0, gridH = 0;
    float worldX = 2000.0f, worldZ = 2000.0f;
    float gravity = -9.81f;
    bool hasWater = false;
    float waterY = 0.0f;
    std::vector<float> heights;
    std::vector<GroundModel> groundModels;
    std::vector<std::string> groundModelNames;
    int landuseW = 0, landuseH = 0;
    std::vector<uint8_t> landuseIdx;

    const GroundModel& sampleGround(float x, float z, const GroundModel& fallback) const
    {
        if (landuseW <= 0 || landuseH <= 0 || landuseIdx.empty() || groundModels.empty()) return fallback;
        int ix = std::max(0, std::min(landuseW - 1, (int)(x / std::fmax(1.0f, worldX) * (float)landuseW)));
        int iz = std::max(0, std::min(landuseH - 1, (int)(z / std::fmax(1.0f, worldZ) * (float)landuseH)));
        uint8_t gi = landuseIdx[(size_t)iz * (size_t)landuseW + (size_t)ix];
        return (gi < groundModels.size()) ? groundModels[gi] : fallback;
    }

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

    float sampleSurfaceBelow(float x, float z, float maxAllowedY, bool includeWater = true) const
    {
        float y = 0.0f; V3 n{0, 1, 0};
        sample(x, z, y, n);
        if (includeWater && hasWater && y < waterY) y = waterY;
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
                    if (t.minY > maxAllowedY || std::fabs(t.n.y) < 0.20f) continue;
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
                    if (u >= -0.01f && v >= -0.01f && (u + v) <= 1.01f)
                    {
                        float hy = t.a.y + u * (t.c.y - t.a.y) + v * (t.b.y - t.a.y);
                        if (hy <= maxAllowedY && hy > y) y = hy;
                    }
                }
            }
        }
        return y;
    }

    float sampleSurface(float x, float z, float maxAboveTerrain) const
    {
        float y = 0.0f; V3 n{0, 1, 0};
        sample(x, z, y, n);
        if (hasWater && y < waterY) y = waterY;
        return sampleSurfaceBelow(x, z, y + maxAboveTerrain, true);
    }

    float sampleTop(float x, float z, float maxAboveTerrain) const
    {
        return sampleSurface(x, z, maxAboveTerrain);
    }

    inline float sampleHeightOnly(float x, float z) const
    {
        if (!active || gridW < 2 || gridH < 2 || heights.empty()) return 0.0f;
        float gx = x / worldX; if (gx < 0.0f) gx = 0.0f; else if (gx > 1.0f) gx = 1.0f;
        float gz = z / worldZ; if (gz < 0.0f) gz = 0.0f; else if (gz > 1.0f) gz = 1.0f;
        gx *= (float)(gridW - 1); gz *= (float)(gridH - 1);
        int ix = (int)gx; if (ix > gridW - 2) ix = gridW - 2;
        int iz = (int)gz; if (iz > gridH - 2) iz = gridH - 2;
        float fx = gx - (float)ix, fz = gz - (float)iz;
        const float* row0 = heights.data() + (size_t)iz * (size_t)gridW + (size_t)ix;
        const float* row1 = row0 + gridW;
        float h0 = row0[0] + (row0[1] - row0[0]) * fx;
        float h1 = row1[0] + (row1[1] - row1[0]) * fx;
        return h0 + (h1 - h0) * fz;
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
    float volume = 1.0f;
    float surface = 1.0f;
    float buoyancy = 66.0f;
    float override_weight = 0;
    float minimass = 50.0f;
    int lockgroup = -1;
    bool is_contacter = false;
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
    int shock_active = 0;
    float shortbound = 0.0f;
    float longbound = 4.0f;
    bool hydro = false;
    bool hydro_dir = false;
    bool hydro_speed_coupled = false;
    uint16_t hydro_aero = 0;
    float hydro_speed = 0;
    int detacher_group = 0;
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
    bool contact = false;
    bool buoyant = false;
    bool buoy_no_drag = false;
    bool buoy_only_drag = false;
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
        GEAR_NEUTRAL, GEAR_REVERSE, GEAR_FORWARD, ROLL, PITCH, HEADING,
        IGNITION, DIFFLOCK, TORQUE, TURBO, PERMANENT, SIGNALSTALK,
        AIRSPEED, VVI, ALTIMETER_100K, ALTIMETER_10K, ALTIMETER_1K,
        AOA, FLAP, AIR_BRAKE, AILERON, ELEVATOR, AIR_RUDDER,
        BOAT_RUDDER, BOAT_THROTTLE,
        AERO_THROTTLE, AERO_RPM, AERO_TORQUE, AERO_PITCH, AERO_STATUS,
        EVT_CONTACT, EVT_STARTER, EVT_LIGHTS, EVT_BLINK_L, EVT_BLINK_R, EVT_BLINK_HZ, EVT_BEACONS, EVT_PARKBRAKE,
        EVT_AIRBRAKE, EVT_FLAPS, EVT_REVERSER, EVT_HORN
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
    bool event_lock = false;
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
    int cam_mode = -2;
    bool is_aero_spin = false;
    bool is_aero_blade = false;
    int aero_engine_idx = -1;
    float aero_scale = 1.0f;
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

struct SimForvert
{
    int ref = -1, nx = -1, ny = -1, vert_idx = -1;
};

struct SimFlexbody
{
    int ref = -1, nx = -1, ny = -1;
    float ox = 0, oy = 0, oz = 0;
    float rx = 0, ry = 0, rz = 0;
    std::string mesh_name;
    std::vector<int> forset;
    int cam_mode = -2;
    std::vector<SimForvert> forverts;
    std::vector<SimAnim> anims;
};

struct SimAnimator
{
    enum Flags : uint32_t {
        F_AIRSPEED = 1u<<0, F_ROLL = 1u<<1, F_PITCH = 1u<<2, F_BRAKES = 1u<<3,
        F_ACCEL = 1u<<4, F_CLUTCH = 1u<<5, F_SPEEDO = 1u<<6, F_TACHO = 1u<<7,
        F_TURBO = 1u<<8, F_PARKING = 1u<<9, F_SHIFT_LR = 1u<<10, F_SHIFT_BF = 1u<<11,
        F_SEQ_SHIFT = 1u<<12, F_GEAR_SEL = 1u<<13, F_TORQUE = 1u<<14, F_DIFFLOCK = 1u<<15,
        F_SHORT_LIM = 1u<<16, F_LONG_LIM = 1u<<17,
        F_VVI = 1u<<18, F_ALT_100K = 1u<<19, F_ALT_10K = 1u<<20, F_ALT_1K = 1u<<21,
        F_AOA = 1u<<22, F_FLAP = 1u<<23, F_AIRBRAKE = 1u<<24,
        F_BRUDDER = 1u<<25, F_BTHROTTLE = 1u<<26,
        F_AERO_THROTTLE = 1u<<27, F_AERO_RPM = 1u<<28, F_AERO_TORQUE = 1u<<29,
        F_AERO_PITCH = 1u<<30, F_AERO_STATUS = 1u<<31
    };
    int beam_idx = -1;
    uint32_t flags = 0;
    float factor = 0.0f;
    float short_limit = 0.0f;
    float long_limit = 0.0f;
    int param = 0;
};

struct SimTrigger
{
    enum Opts : uint32_t {
        O_CMD_STYLE = 1u<<0, O_START_DIS = 1u<<1, O_KEY_BLOCK = 1u<<2,
        O_TRIG_BLOCK = 1u<<3, O_INV_TRIG_BLOCK = 1u<<4, O_CONTINUOUS = 1u<<5,
        O_ENGINE_TRIG = 1u<<6, O_CMD_SWITCH = 1u<<7, O_HOOK_UNLOCK = 1u<<8,
        O_HOOK_LOCK = 1u<<9, O_CMD_BLOCKER = 1u<<10
    };
    int n1 = -1, n2 = -1;
    float refL = 1.0f;
    float short_limit = 0.0f, long_limit = 10.0f;
    int short_action = 0, long_action = 0;
    float boundary_timer = 1.0f;
    uint32_t opts = 0;
};

struct SimCamera
{
    int pos = -1, dir = -1, roll = -1;
    bool roll_inv = false;
};

struct SimCinecam
{
    float x = 0, y = 0, z = 0;
    int node_idx = -1;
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


struct SimAirfoil
{
    std::string name;
    std::vector<float> cl, cd, cm;

    void initDefault()
    {
        cl.resize(3601); cd.resize(3601); cm.resize(3601);
        for (int i = 0; i <= 3600; i++)
        {
            float a = ((float)i * 0.1f - 180.0f) * 3.14159265f / 180.0f;
            cl[i] = 1.15f * std::sin(2.0f * a);
            cd[i] = 0.025f + 1.25f * std::sin(a) * std::sin(a);
            cm[i] = -0.05f * std::sin(2.0f * a);
        }
    }

    void parseAfl(const std::string& txt)
    {
        initDefault();
        if (txt.empty()) return;
        std::vector<std::string> lines;
        size_t pos = 0;
        while (pos < txt.size())
        {
            size_t nl = txt.find('\n', pos);
            if (nl == std::string::npos) nl = txt.size();
            std::string l = txt.substr(pos, nl - pos);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(std::move(l));
            pos = nl + 1;
        }
        bool inData = false;
        int lastIa = -1;
        for (const std::string& l : lines)
        {
            if (l.find("alpha") != std::string::npos && l.find("cl") != std::string::npos) { inData = true; continue; }
            if (l.rfind("alpha", 0) == 0) { inData = true; continue; }
            if (!inData || l.empty()) continue;
            float alpha = 0, lval = 0, dval = 0, mval = 0;
            if (std::sscanf(l.c_str(), "%f %f %f %f", &alpha, &lval, &dval, &mval) < 3) continue;
            int ia = std::max(0, std::min(3600, (int)std::round((alpha + 180.0f) * 10.0f)));
            if (lastIa >= 0 && ia > lastIa + 1)
            {
                for (int k = lastIa + 1; k < ia; k++)
                {
                    float t = (float)(k - lastIa) / (float)(ia - lastIa);
                    cl[k] = cl[lastIa] + (lval - cl[lastIa]) * t;
                    cd[k] = cd[lastIa] + (dval - cd[lastIa]) * t;
                    cm[k] = cm[lastIa] + (mval - cm[lastIa]) * t;
                }
            }
            cl[ia] = lval; cd[ia] = dval; cm[ia] = mval;
            lastIa = ia;
            if (ia == 3600) break;
        }
        if (lastIa < 0) initDefault();
    }

    void getParams(float a, float cratio, float cdef, float& ocl, float& ocd, float& ocm) const
    {
        if (cl.size() < 3601) { ocl = ocd = ocm = 0.0f; return; }
        int ta = (int)(a / 360.0f);
        float va = a - (float)(ta * 360);
        if (va > 180.0f) va -= 360.0f;
        if (va < -180.0f) va += 360.0f;
        int ia = std::max(0, std::min(3600, (int)((va + 180.0f) * 10.0f)));
        float dva = va + 1.15f * (1.0f - cratio) * cdef;
        if (dva > 180.0f) dva -= 360.0f;
        if (dva < -180.0f) dva += 360.0f;
        int dia = std::max(0, std::min(3600, (int)((dva + 180.0f) * 10.0f)));
        float sign = (cdef < 0.0f) ? -1.0f : 1.0f;
        ocl = cl[ia] - 0.66f * sign * (1.0f - cratio) * std::sqrt(std::fabs(cdef));
        ocd = cd[dia] + 0.00015f * (1.0f - cratio) * cdef * cdef;
        ocm = cm[ia] + 0.20f * sign * (1.0f - cratio) * std::sqrt(std::fabs(cdef));
    }
};

struct SimWing
{
    int n[8] = {-1,-1,-1,-1,-1,-1,-1,-1};
    float tex_coords[8] = {0,0, 1,0, 0,1, 1,1};
    char control = 'n';
    float chord_point = 0.5f, min_def = -20.0f, max_def = 20.0f, efficacy = 1.0f;
    std::string airfoil_name;
    int airfoil_idx = -1;
};

struct SimAirbrake
{
    int ref = -1, nx = -1, ny = -1, nadd = -1;
    float ox = 0, oy = 0, oz = 0, width = 1.0f, height = 1.0f, max_ang = 45.0f, lift_k = 1.0f;
    float tx1 = 0, ty1 = 0, tx2 = 1, ty2 = 1;
};

struct SimAeroProp
{
    int ref = -1, axis = -1, couple = -1;
    int tips[4] = {-1, -1, -1, -1};
    int num_blades = 2;
    float power_kw = 0.0f, pitch = 0.0f;
    bool is_piston = false;
    std::string airfoil_name;
};

struct SimTurbojet
{
    int front = -1, back = -1, side = -1;
    bool reversible = false;
    float dry_thrust = 0.0f, wet_thrust = 0.0f, ref_len = 1.0f;
    float front_diam = 0.8f, back_diam = 0.8f, nozzle_len = 0.8f;
};

struct SimScrewprop
{
    int prop = -1, back = -1, top = -1;
    float power = 0.0f;
};


struct SimExhaust
{
    int ref = -1, dir = -1;
    std::string particle_name;
};

struct SimParticle
{
    int emitter = -1, ref = -1;
    std::string particle_system_name;
};

struct SimVideoCam
{
    int ref = -1, left = -1, bottom = -1, alt_ref = -1, alt_ori = -1;
    float ox = 0, oy = 0, oz = 0, rx = 0, ry = 0, rz = 0;
    float fov = 45.0f, near_clip = 0.2f, far_clip = 500.0f;
    int tex_w = 256, tex_h = 256, role = -1, cam_mode = 0;
    std::string material_name;
};

struct TuneupOverrides
{
    std::vector<int> unwanted_props, unwanted_flex, unwanted_exhausts;
    struct NodeTweak { int node = -1; float x = 0, y = 0, z = 0; };
    struct PropTweak { int idx = -1; float ox=0,oy=0,oz=0, rx=0,ry=0,rz=0; std::string m1, m2; };
    std::vector<NodeTweak> node_tweaks;
    std::vector<PropTweak> prop_tweaks;
    std::vector<std::pair<std::string, std::string>> mat_tweaks;
};

struct RigModel
{
    std::string name;
    std::vector<SimNode> nodes;
    std::vector<SimBeam> beams;
    std::vector<SimTri> submesh_tris;
    std::string submesh_material;
    std::string submesh_groundmodel;
    bool has_cab_visual = false;
    std::vector<ManagedMat> managed_materials;
    std::vector<SimFlexbody> flexbodies;
    std::vector<SimProp> props;
    std::vector<SimCamera> cameras;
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
    bool has_active_shocks = false;
    std::vector<SimRailGroup> rail_groups;
    std::vector<SimSlideNode> slidenodes;
    std::vector<SimMaterialFlare> material_flares;
    float speedo_max_kph = 140.0f;
    std::string tacho_material, speedo_material;
    std::vector<SimAnimator> animators;
    std::vector<SimTrigger> triggers;
    std::vector<SimSoundSource> soundsources;
    bool disable_default_sounds = false;
    std::string default_skin;
    int extcam_mode = 0; // 0=CLASSIC, 1=CINECAM/PITCHING, 2=NODE
    int extcam_node = -1;
    bool has_cruisecontrol = false; float cc_min_speed = 0.0f; int cc_autobrake = 0;
    bool has_speedlimiter = false; float max_speed_ms = 0.0f;
    bool has_fusedrag = false; float fusedrag_area_k = 0.0f;
    int fusedrag_front = -1, fusedrag_back = -1; float fusedrag_width = 0.0f; std::string fusedrag_airfoil;
    float collision_range = 0.02f;
    bool forward_commands = false, import_commands = false, rescuer = false;
    struct SimWheelDetacher { int wheel_id = -1; int detacher_group = 0; };
    std::vector<SimWheelDetacher> wheel_detachers;
    std::vector<SimWing> wings;
    std::vector<SimAirbrake> airbrakes;
    std::vector<SimAeroProp> aeroprops;
    std::vector<SimTurbojet> turbojets;
    std::vector<SimScrewprop> screwprops;
    std::vector<std::vector<int>> cam_rails;
    std::vector<std::vector<int>> col_boxes;
    std::vector<SimExhaust> exhausts;
    std::vector<SimParticle> particles;
    std::vector<SimVideoCam> videocameras;
    std::string orig_truck_name, orig_truck_text;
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
    float aileron = 0, elevator = 0, rudder = 0, airbrake = 0, aero_throttle = 0;
    bool reverser = false;
    int flap_step = 0;
};

struct EngineParams
{
    float max_wheel_torque = 600.0f;
    float wheel_power = 45000.0f;
    float brake_torque = 6000.0f;
    float tyre_mu = 1.0f;
    float body_mu = 0.5f;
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
    struct N { V3 pos, vel, force; float mass; bool tyre; bool rim; bool immovable; bool no_ground_contact; bool cab_node; float friction; float volume; float surface; float buoyancy; int lockgroup; bool is_contacter; std::string name; };
    struct B { int n1, n2; float k, d, L, ref; bool hydro, dir, speed; uint16_t aero_mix = 0; float hspeed;
              bool is_rope = false, is_support = false, is_virtual = false; int shock_kind = 0, shock_idx = -1, shock_active = 0; float shortbound = 0.0f, longbound = 4.0f;
              bool deformable = false, broken = false, disabled = false;
              int detacher_group = 0;
              float maxpos = 1e30f, maxneg = -1e30f, minmax = 1e30f, strength = 1e30f, plastic = 0, stress = 0;
              float rest_maxpos = 1e30f, rest_maxneg = -1e30f, rest_minmax = 1e30f, rest_strength = 1e30f; };
    struct W { int a1, a2, base, rays; float radius, mass; int prop; bool braked; float speed;
              int braking = 0, arm = -1, near_node = -1, detacher_group = 0;
              bool detached = false;
              float avg_speed = 0, last_retorque = 0, last_torque = 0, torque = 0, tc_coef = 1.0f, alb_coef = 1.0f, net_rp = 0.0f;
              bool skid_active = false;
              uint8_t skid_kind = 0, skid_node_parity = 0;
              float skid_slip = 0.0f, skid_width = 0.35f;
              V3 skid_pos{0, 0, 0}, skid_axis{0, 0, 0}; };

    struct WingRuntime
    {
        SimWing def;
        float aoa = 0.0f, deflection = 0.0f, sref = 0.0f;
        float lratio = 0.1f, rratio = 0.1f;
        bool broken = false, breakable = true;
        bool has_control = false, is_stabilator = false;
        bool use_id = false, id_left = false;
        float id_span = 0.0f, id_area = 0.0f;
        std::vector<std::pair<int, float>> washes;
    };
    struct AeroPropRuntime
    {
        SimAeroProp def;
        bool ignition = false, warmup = false, failed = false, reverse = false, use_blades = false;
        float rpm = 0.0f, pitch = 0.0f, propwash = 0.0f, radius = 1.0f, torquedist = 1.0f;
        float indicated_torque = 0.0f, max_torque = 0.0f, timer = 0.0f, warmup_start = 0.0f;
        double rotenergy = 0.0;
        int airfoil_idx = -1;
        V3 axis{1, 0, 0};
    };
    struct TurbojetRuntime
    {
        SimTurbojet def;
        bool ignition = false, warmup = false, failed = false, afterburner = false, reverse = false;
        float rpm_pc = 0.0f, exhaust_vel = 0.0f, timer = 0.0f, warmup_start = 0.0f;
        float area = 0.5f, radius = 0.4f;
        V3 axis{1, 0, 0};
    };
    struct AirbrakeRuntime
    {
        SimAirbrake def;
        float ratio = 0.0f;
        float area = 1.0f;
    };

    EngineParams engine;
    GroundModel ground;
    Controls controls;
    DragMode drag_mode = DRAG_AREA;
    SteerMode steer_mode = STEER_DIRECT;
    bool course = false;
    const TerrainField* terrain = nullptr;
    std::vector<Obstacle> obstacles;

    GrabPin active_grab;
    std::vector<GrabPin> pinned_grabs;

    float minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;

    std::vector<B>& beamsMut() { return beams_; }
    std::vector<W>& wheelsMut() { return wheels_; }
    void setBrokenCount(int b) { broken_ = b; }
    void markNodeContact(size_t idx) {
        if (idx >= node_contacted_.size()) node_contacted_.resize(nodes_.size(), 0);
        if (idx < node_contacted_.size()) node_contacted_[idx] = 1;
    }
    const std::vector<uint8_t>& nodeContacts() const { return node_contacted_; }
    void clearNodeContacts() { std::fill(node_contacted_.begin(), node_contacted_.end(), 0); }
    void syncTelemetryFromOrig(float st, float ws, bool albP, bool tcP, bool ccA, float tyreSlip) {
        steer_state_ = st; wheel_speed_ = ws; alb_pulse_ = albP; tc_pulse_ = tcP; cc_active_ = ccA; tyre_slip_avg_ = tyreSlip;
    }
    uint32_t orig_snd_mask_ = 0;
    void syncSoundCaptureFromOrig(uint32_t onceMask, float pumpW, float creakV, float breakV) {
        orig_snd_mask_ |= onceMask;
        cmd_pump_work_ = pumpW;
        if (creakV > pending_creak_) pending_creak_ = creakV;
        if (breakV > pending_break_) pending_break_ = breakV;
    }
    void syncAeroHydrosFromOrig(float ai, float ru, float el) { hydro_aileron_ = ai; hydro_rudder_ = ru; hydro_elevator_ = el; }
    void setLastGrabForce(float f) { last_grab_force_ = f; }
    void addPendingBreak(float e) { pending_break_ = std::fmax(pending_break_, e); }
    void syncEngineFromOrig(float rpm, int g, float cl, float tq, bool run, bool cnt, float acc, float psi = 0.0f, int gbMode = -1) {
        eng_.syncFromOrig(rpm, g, cl, tq, run, cnt, acc, psi, gbMode);
    }
    const float* cmdKeyInputs() const { return cmd_key_input_; }
#ifdef ROR_USE_ORIG_PHYSICS
    std::shared_ptr<ror_orig::OrigActorHandle> orig_;
    bool usingOrig() const { return orig_ && ror_orig::IsActive(orig_.get()); }
#else
    bool usingOrig() const { return false; }
#endif

    void init(const RigModel& m, const TerrainField* terr = nullptr, float spawnX = 0.0f, float spawnZ = 0.0f, bool start_engine = true, float spawnYawDeg = 0.0f, float spawnY = -1e9f)
    {
        terrain = terr;
        nodes_.clear(); node_contacted_.clear(); beams_.clear(); wheels_.clear(); submesh_tris_.clear();
        rest_pos_.clear(); rest_L_.clear();
        rack_bias_ = 0.0f; steer_rack_fb_ = 0.0f;
        hydro_aileron_ = hydro_rudder_ = hydro_elevator_ = 0.0f;
        stab_ratio_ = 0.0f; stab_req_ = 0; stab_sleep_ = 0.0f;
        has_active_shocks_ = m.has_active_shocks;
        cine_tracks_.clear();
        cameras_ = m.cameras;
        tacho_mat_ = m.tacho_material; speedo_mat_ = m.speedo_material;
        cmd_beams_.clear(); cmd_states_.clear(); rotators_.clear(); cmd_pairs_ = m.command_pairs;
        std::memset(cmd_key_input_, 0, sizeof(cmd_key_input_));
        std::memset(cmd_key_val_, 0, sizeof(cmd_key_val_));
        std::memset(cmd_key_blocked_, 0, sizeof(cmd_key_blocked_));
        hooks_.clear(); ropables_ = m.ropables; ties_.clear(); ropes_.clear();
        animators_.clear(); triggers_.clear();
        active_grab = GrabPin(); pinned_grabs.clear(); last_grab_force_ = 0.0f;
        total_mass_ = 0.0f; cmd_pump_work_ = 0.0f; spawn_settle_ticks_ = 400; pending_detach_grp_ = 0;

        for (const SimNode& s : m.nodes)
        {
            float nm = (std::isfinite(s.mass) && s.mass > 0.01f) ? s.mass : 0.05f;
            nodes_.push_back(N{{s.x + spawnX, s.y, s.z + spawnZ}, {0, 0, 0}, {0, 0, 0}, nm, s.tyre, s.rim, s.immovable, s.no_ground_contact, false, s.friction, s.volume, s.surface, s.buoyancy, s.lockgroup, s.is_contacter, s.name});
            total_mass_ += nm;
        }
        if (total_mass_ < 100.0f) total_mass_ = 1000.0f;
        shocks_ = m.shocks;
        speedo_max_kph_ = m.speedo_max_kph > 1.0f ? m.speedo_max_kph : 140.0f;
        if (m.cam_center >= 0 && m.cam_center < (int)nodes_.size()) air_intake_node_ = m.cam_center;
        else {
            int topN = 0; float topY = -1e9f;
            for (int ni = 0; ni < (int)nodes_.size(); ni++)
                if (!nodes_[ni].tyre && !nodes_[ni].rim && nodes_[ni].pos.y > topY) { topY = nodes_[ni].pos.y; topN = ni; }
            air_intake_node_ = topN;
        }
        std::vector<int> beamRemap(m.beams.size(), -1);
        for (size_t bi = 0; bi < m.beams.size(); bi++)
        {
            const SimBeam& b = m.beams[bi];
            B nb{b.n1, b.n2, b.k, b.d, b.L, b.L, b.hydro, b.hydro_dir, b.hydro_speed_coupled, b.hydro_aero, b.hydro_speed};
            nb.is_rope = b.is_rope; nb.is_support = b.is_support; nb.is_virtual = b.is_virtual;
            nb.shock_kind = b.shock_kind; nb.shock_idx = b.shock_idx; nb.shock_active = b.shock_active;
            nb.shortbound = b.shortbound; nb.longbound = b.longbound; nb.detacher_group = b.detacher_group;
            if (b.deformable)
            {
                nb.deformable = true; nb.maxpos = b.deform; nb.maxneg = -b.deform;
                nb.strength = b.strength; nb.plastic = b.plastic; nb.minmax = std::fmin(b.deform, b.strength);
                nb.rest_maxpos = nb.maxpos; nb.rest_maxneg = nb.maxneg; nb.rest_minmax = nb.minmax; nb.rest_strength = nb.strength;
            }
            beamRemap[bi] = (int)beams_.size();
            beams_.push_back(nb);
        }
        submesh_tris_ = m.submesh_tris;
        screwprops_ = m.screwprops;
        cam_rails_ = m.cam_rails; col_boxes_ = m.col_boxes;
        airfoils_.clear(); default_airfoil_.initDefault();
        for (const SimTri& tr : submesh_tris_)
        {
            if (tr.contact || tr.buoyant || tr.buoy_no_drag || tr.buoy_only_drag)
            {
                if (tr.n0 >= 0 && tr.n0 < (int)nodes_.size()) nodes_[tr.n0].cab_node = true;
                if (tr.n1 >= 0 && tr.n1 < (int)nodes_.size()) nodes_[tr.n1].cab_node = true;
                if (tr.n2 >= 0 && tr.n2 < (int)nodes_.size()) nodes_[tr.n2].cab_node = true;
            }
        }
        node_active_beams_.assign(nodes_.size(), 0);
        std::vector<int> node_any_beams(nodes_.size(), 0);
        for (const B& b : beams_)
        {
            if (!b.disabled && !b.broken) { node_any_beams[b.n1]++; node_any_beams[b.n2]++; }
            if (!b.disabled && !b.broken && !b.is_virtual && !b.is_rope && !b.is_support && b.shock_kind == 0)
            { node_active_beams_[b.n1]++; node_active_beams_[b.n2]++; }
        }

        wings_.clear(); wings_.reserve(m.wings.size());
        for (const SimWing& w : m.wings)
        {
            WingRuntime wr; wr.def = w;
            wr.has_control = (w.control != 'n' && w.control != 'S' && w.control != 'T' && w.control != 'U' && w.control != 'V');
            wr.is_stabilator = (w.control == 'S' || w.control == 'T' || w.control == 'U' || w.control == 'V');
            V3 vx = nodes_[w.n[1]].pos - nodes_[w.n[0]].pos;
            V3 vzl = nodes_[w.n[4]].pos - nodes_[w.n[0]].pos;
            V3 vzr = nodes_[w.n[5]].pos - nodes_[w.n[1]].pos;
            float s1 = 2.0f * std::sqrt(dot(cross(vx, vzl), cross(vx, vzl)));
            float s2 = 2.0f * std::sqrt(dot(cross(vx, vzr), cross(vx, vzr)));
            wr.sref = std::fmax(s1, s2); wr.sref = wr.sref * wr.sref * 1.15f;
            float chordL = std::sqrt(dot(vzl, vzl)), chordR = std::sqrt(dot(vzr, vzr));
            float thL = std::sqrt(dot(nodes_[w.n[2]].pos - nodes_[w.n[0]].pos, nodes_[w.n[2]].pos - nodes_[w.n[0]].pos));
            float thR = std::sqrt(dot(nodes_[w.n[3]].pos - nodes_[w.n[1]].pos, nodes_[w.n[3]].pos - nodes_[w.n[1]].pos));
            wr.lratio = (chordL > 1e-4f) ? (thL / chordL) : 0.1f;
            wr.rratio = (chordR > 1e-4f) ? (thR / chordR) : 0.1f;
            wings_.push_back(std::move(wr));
        }
        if (!wings_.empty())
        {
            auto wingArea = [&](const WingRuntime& wr) {
                V3 ref = nodes_[wr.def.n[0]].pos, x = nodes_[wr.def.n[1]].pos, y = nodes_[wr.def.n[4]].pos, aref = nodes_[wr.def.n[5]].pos;
                V3 c1 = cross(x - ref, y - ref), c2 = cross(x - aref, y - aref);
                return (std::sqrt(dot(c1, c1)) + std::sqrt(dot(c2, c2))) * 0.5f;
            };
            int firstIdx = 0; float areaAcc = wingArea(wings_[0]);
            for (int wi = 1; wi < (int)wings_.size(); wi++)
            {
                if (wings_[wi].def.n[1] != wings_[wi - 1].def.n[0])
                {
                    V3 spv = nodes_[wings_[firstIdx].def.n[1]].pos - nodes_[wings_[wi - 1].def.n[0]].pos;
                    float span = std::sqrt(dot(spv, spv));
                    if (span > 0.1f && areaAcc > 0.05f)
                    {
                        wings_[firstIdx].use_id = true; wings_[firstIdx].id_span = span; wings_[firstIdx].id_area = areaAcc; wings_[firstIdx].id_left = false;
                        wings_[wi - 1].use_id = true;  wings_[wi - 1].id_span = span;  wings_[wi - 1].id_area = areaAcc;  wings_[wi - 1].id_left = true;
                    }
                    firstIdx = wi; areaAcc = wingArea(wings_[wi]);
                }
                else areaAcc += wingArea(wings_[wi]);
            }
            int lastIdx = (int)wings_.size() - 1;
            V3 spv = nodes_[wings_[firstIdx].def.n[1]].pos - nodes_[wings_[lastIdx].def.n[0]].pos;
            float span = std::sqrt(dot(spv, spv));
            if (span > 0.1f && areaAcc > 0.05f)
            {
                wings_[firstIdx].use_id = true; wings_[firstIdx].id_span = span; wings_[firstIdx].id_area = areaAcc; wings_[firstIdx].id_left = false;
                wings_[lastIdx].use_id = true;  wings_[lastIdx].id_span = span;  wings_[lastIdx].id_area = areaAcc;  wings_[lastIdx].id_left = true;
            }
        }

        aeroprops_.clear(); aeroprops_.reserve(m.aeroprops.size());
        for (const SimAeroProp& ap : m.aeroprops)
        {
            AeroPropRuntime ar; ar.def = ap;
            ar.ignition = start_engine; ar.warmup = false; ar.failed = false;
            ar.rpm = start_engine ? 350.0f : 0.0f;
            ar.pitch = (ap.is_piston && ap.pitch > 0.0f) ? ap.pitch : (start_engine ? 5.0f : 0.0f);
            ar.max_torque = 9549.3f * ap.power_kw / 1000.0f;
            if (ap.ref >= 0 && ap.axis >= 0 && ap.ref < (int)nodes_.size() && ap.axis < (int)nodes_.size())
            {
                ar.axis = norm(nodes_[ap.ref].pos - nodes_[ap.axis].pos);
                if (ap.tips[0] >= 0 && ap.tips[1] >= 0 && ap.tips[0] < (int)nodes_.size() && ap.tips[1] < (int)nodes_.size())
                {
                    V3 r0 = nodes_[ap.ref].pos - nodes_[ap.tips[0]].pos;
                    ar.radius = std::sqrt(dot(r0, r0));
                    if (ar.radius > 0.05f && node_any_beams[ap.tips[0]] > 0 && node_any_beams[ap.tips[1]] > 0)
                    {
                        ar.use_blades = true;
                        if (start_engine)
                        {
                            float omega = ar.rpm / 9.5492965f;
                            for (int bi = 0; bi < ap.num_blades && bi < 4; bi++)
                            {
                                int ti = ap.tips[bi];
                                if (ti >= 0 && ti < (int)nodes_.size())
                                    nodes_[ti].vel += cross(ar.axis, nodes_[ti].pos - nodes_[ap.ref].pos) * omega;
                            }
                            ar.rotenergy = 0.5 * (double)ap.num_blades * (double)nodes_[ap.tips[0]].mass * (double)ar.radius * (double)ar.radius * (double)(omega * omega);
                        }
                    }
                }
                if (ap.couple >= 0 && ap.couple < (int)nodes_.size())
                {
                    V3 d = nodes_[ap.couple].pos - nodes_[ap.ref].pos;
                    V3 proj = d - ar.axis * dot(d, ar.axis);
                    ar.torquedist = std::fmax(0.25f, std::sqrt(dot(proj, proj)));
                }
            }
            aeroprops_.push_back(std::move(ar));
        }

        for (int pi = 0; pi < (int)aeroprops_.size(); pi++)
        {
            const auto& ap = aeroprops_[pi];
            if (ap.def.ref < 0 || ap.def.ref >= (int)nodes_.size()) continue;
            V3 prop = nodes_[ap.def.ref].pos;
            float pr = std::fmax(0.5f, ap.radius);
            for (auto& w : wings_)
            {
                V3 wcent = (nodes_[w.def.n[0]].pos + nodes_[w.def.n[1]].pos) * 0.5f;
                if (wcent.x > prop.x && wcent.x < prop.x + 15.0f && wcent.y > prop.y - pr && wcent.y < prop.y + pr)
                {
                    float wleft = nodes_[w.def.n[0]].pos.z, wright = nodes_[w.def.n[1]].pos.z;
                    float aleft = std::fmin(wleft, prop.z + pr), aright = std::fmax(wright, prop.z - pr);
                    if (aright < aleft && std::fabs(wleft - wright) > 0.05f)
                        w.washes.push_back({pi, (aleft - aright) / (wleft - wright)});
                }
            }
        }

        turbojets_.clear(); turbojets_.reserve(m.turbojets.size());
        for (const SimTurbojet& tj : m.turbojets)
        {
            TurbojetRuntime tr; tr.def = tj;
            tr.ignition = start_engine; tr.warmup = false; tr.failed = false;
            tr.rpm_pc = start_engine ? 20.0f : 0.0f;
            tr.radius = std::fmax(0.1f, tj.back_diam * 0.5f);
            tr.area = std::fmax(0.05f, 2.0f * 3.14159f * tr.radius * 0.6f * tr.radius * 0.6f);
            if (tj.front >= 0 && tj.back >= 0 && tj.front < (int)nodes_.size() && tj.back < (int)nodes_.size())
            {
                V3 d = nodes_[tj.front].pos - nodes_[tj.back].pos;
                tr.def.ref_len = std::sqrt(dot(d, d));
                tr.axis = (tr.def.ref_len > 1e-4f) ? (d * (1.0f / tr.def.ref_len)) : V3{1, 0, 0};
            }
            turbojets_.push_back(std::move(tr));
        }

        airbrakes_.clear(); airbrakes_.reserve(m.airbrakes.size());
        for (const SimAirbrake& ab : m.airbrakes)
        {
            AirbrakeRuntime ar; ar.def = ab; ar.ratio = 0.0f;
            ar.area = std::fmax(0.05f, ab.width * ab.height * std::fmax(0.1f, ab.lift_k));
            airbrakes_.push_back(ar);
        }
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
        for (const auto& wd : m.wheel_detachers)
            if (wd.wheel_id >= 0 && wd.wheel_id < (int)wheels_.size())
                wheels_[wd.wheel_id].detacher_group = wd.detacher_group;
        extcam_mode_ = m.extcam_mode; extcam_node_ = m.extcam_node;
        has_cc_ = m.has_cruisecontrol; cc_min_speed_ = m.cc_min_speed; cc_autobrake_ = m.cc_autobrake;
        cc_active_ = false; cc_target_ = 0.0f;
        has_sl_ = m.has_speedlimiter; max_speed_ms_ = m.max_speed_ms;
        has_fusedrag_ = m.has_fusedrag;
        fusedrag_k_ = m.has_fusedrag ? m.fusedrag_area_k : 0.0f;
        fusedrag_front_ = m.fusedrag_front; fusedrag_back_ = m.fusedrag_back;
        fusedrag_width_ = m.fusedrag_width; fusedrag_airfoil_name_ = m.fusedrag_airfoil;
        fusedrag_airfoil_idx_ = -1;
        collision_range_ = m.collision_range;

        cmd_states_.assign((size_t)std::max(0, m.num_command_states), CmdState{});
        for (const SimCommandBeam& cb : m.command_beams)
        {
            SimCommandBeam c2 = cb;
            if (c2.beam_idx >= 0 && c2.beam_idx < (int)beamRemap.size()) c2.beam_idx = beamRemap[c2.beam_idx];
            if (c2.beam_idx >= 0 && c2.key >= 1 && c2.key <= 96) cmd_beams_.push_back(c2);
        }
        for (const SimRotator& sr : m.rotators) rotators_.push_back(RotState{sr, 0.0f});
        for (const SimAnimator& sa : m.animators)
        {
            SimAnimator a2 = sa;
            if (a2.beam_idx >= 0 && a2.beam_idx < (int)beamRemap.size()) a2.beam_idx = beamRemap[a2.beam_idx];
            if (a2.beam_idx >= 0) animators_.push_back(a2);
        }
        for (const SimTrigger& st : m.triggers)
        {
            TrigState ts; ts.def = st; ts.disabled = (st.opts & SimTrigger::O_START_DIS) != 0;
            if ((st.opts & SimTrigger::O_KEY_BLOCK) && !(st.opts & SimTrigger::O_TRIG_BLOCK) && !(st.opts & SimTrigger::O_INV_TRIG_BLOCK))
            {
                if (st.short_action >= 1 && st.short_action <= 96) cmd_key_blocked_[st.short_action] = true;
                if (st.long_action >= 1 && st.long_action <= 96) cmd_key_blocked_[st.long_action] = true;
            }
            triggers_.push_back(ts);
        }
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
                    ct.node_idx = sc.node_idx;
                ct.nodes[k] = sc.nodes[k];
                    if (sc.nodes[k] >= 0 && sc.nodes[k] < (int)nodes_.size())
                    {
                        ctr += nodes_[sc.nodes[k]].pos;
                        cnt++;
                    }
                }
                if (cnt > 0) ctr = ctr * (1.0f / (float)cnt);
                else ctr = {ox, oy, oz};
                V3 cpos = (ct.node_idx >= 0 && ct.node_idx < (int)nodes_.size())
                          ? nodes_[ct.node_idx].pos : V3{sc.x + spawnX, sc.y, sc.z + spawnZ};
                V3 d = cpos - ctr;
                ct.lf = dot(d, F); ct.lu = dot(d, U); ct.lr = dot(d, R);
                V3 dc = cpos - V3{ox, oy, oz};
                float carLr = dot(dc, R), carLf = dot(dc, F);
                ct.prio = (std::fabs(carLf) < 1.8f) ? ((std::fabs(carLr) > 0.12f && std::fabs(carLr) < 0.78f) ? 2 : (std::fabs(carLr) <= 0.12f ? 1 : 0)) : 0;
                cine_tracks_.push_back(ct);
            }
            std::stable_sort(cine_tracks_.begin(), cine_tracks_.end(),
                             [](const CineTrack& a, const CineTrack& b) { return a.prio > b.prio; });
            if (m.has_cinecam)
            {
                V3 d{m.cinecam_x + spawnX - ox, m.cinecam_y - oy, m.cinecam_z + spawnZ - oz};
                cine_lf_ = dot(d, F); cine_lu_ = dot(d, U); cine_lr_ = dot(d, R);
            }
        }

        if (std::fabs(spawnYawDeg) > 1e-3f) rotateSpawnYaw(spawnYawDeg, spawnX, spawnZ);
        placeOnSurface(spawnX, spawnZ, spawnY);
        if (!cine_tracks_.empty())
        {
            float ox2, oy2, oz2, fx2, fy2, fz2, ux2, uy2, uz2, rx2, ry2, rz2;
            chassisFrame(ox2, oy2, oz2, fx2, fy2, fz2, ux2, uy2, uz2, rx2, ry2, rz2);
            V3 F2{fx2, fy2, fz2}, U2{ux2, uy2, uz2}, R2{rx2, ry2, rz2};
            for (auto& ct : cine_tracks_)
            {
                if (ct.node_idx >= 0 && ct.node_idx < (int)nodes_.size())
                {
                    V3 ctr{0, 0, 0}; int cnt = 0;
                    for (int k = 0; k < 8; k++) if (ct.nodes[k] >= 0 && ct.nodes[k] < (int)nodes_.size()) { ctr += nodes_[ct.nodes[k]].pos; cnt++; }
                    if (cnt > 0) ctr = ctr * (1.0f / (float)cnt); else ctr = {ox2, oy2, oz2};
                    V3 d = nodes_[ct.node_idx].pos - ctr;
                    ct.lf = dot(d, F2); ct.lu = dot(d, U2); ct.lr = dot(d, R2);
                }
            }
        }

        computeDrag();
        obstacles.clear();
        if (course && (!terrain || !terrain->active)) buildCourse();
        obst_max_h_ = 0.0f;
        for (const Obstacle& o : obstacles) obst_max_h_ = std::fmax(obst_max_h_, o.cy + o.height);
        rest_pos_.reserve(nodes_.size());
        for (const N& n : nodes_) rest_pos_.push_back(n.pos);
        rest_L_.reserve(beams_.size());
        for (const B& b : beams_) rest_L_.push_back(b.L);
        updateBounds();
    
#ifdef ROR_USE_ORIG_PHYSICS
        orig_.reset();
        if (!net_remote_ && !m.orig_truck_text.empty()) {
            auto* oh = ror_orig::CreateActor(m.orig_truck_name, m.orig_truck_text, m.section_config,
                                             terr, spawnX, spawnY, spawnZ, spawnYawDeg, start_engine);
            if (oh) {
                orig_.reset(oh, ror_orig::DestroyActor);
                ror_orig::SyncFromActor(orig_.get(), *this);
            }
        }
#endif
    }

    void placeOnSurface(float refX, float refZ, float spawnY = -1e9f)
    {
        if (nodes_.empty()) return;
        float minNodeY = 1e9f, maxNodeY = -1e9f;
        for (const N& n : nodes_)
        {
            if (!n.no_ground_contact)
            {
                minNodeY = std::fmin(minNodeY, n.pos.y);
                maxNodeY = std::fmax(maxNodeY, n.pos.y);
            }
        }
        if (minNodeY > 1e8f) { minNodeY = 0.0f; maxNodeY = 1.0f; }
        if (!terrain || !terrain->active)
        {
            float dy = 0.05f - minNodeY;
            for (N& n : nodes_) if (!n.immovable) n.pos.y += dy;
            return;
        }
        float gy0 = 0.0f; V3 gn0{0,1,0}; terrain->sample(refX, refZ, gy0, gn0);
        float topLim = (spawnY > gy0 + 0.5f) ? (spawnY + 3.0f) : (terrain->sampleTop(refX, refZ, 250.0f) + 0.5f);
        float baseGround = terrain->sampleSurfaceBelow(refX, refZ, topLim, true);
        float verticalOffset = (baseGround + 0.06f) - minNodeY;
        if (terrain->hasWater)
        {
            float wl = (terrain->waterY + 0.06f) - minNodeY;
            if (wl > verticalOffset) verticalOffset = wl;
        }
        float maxLim = maxNodeY + verticalOffset + 1.5f;
        for (const N& n : nodes_)
        {
            if (n.no_ground_contact) continue;
            float gy = terrain->sampleSurfaceBelow(n.pos.x, n.pos.z, maxLim, false);
            float need = (gy + 0.06f) - (n.pos.y + verticalOffset);
            if (need > 0.0f) verticalOffset += need;
        }
        for (N& n : nodes_) if (!n.immovable) n.pos.y += verticalOffset;
    }

    void rotateSpawnYaw(float yawDeg, float ox, float oz)
    {
        float rad = yawDeg * 3.14159265359f / 180.0f;
        float c = std::cos(rad), s = std::sin(rad);
        for (N& n : nodes_)
        {
            if (n.immovable) continue;
            float dx = n.pos.x - ox, dz = n.pos.z - oz;
            n.pos.x = ox + dx * c - dz * s;
            n.pos.z = oz + dx * s + dz * c;
        }
        updateBounds();
    }

    void resetInPlace(bool startEngine = true)
    {
#ifdef ROR_USE_ORIG_PHYSICS
        clearNodeContacts();
        if (orig_) { ror_orig::ResetActorInPlace(orig_.get(), *this, startEngine); return; }
#endif
        if (nodes_.empty() || rest_pos_.size() != nodes_.size()) return;
        Stats st = stats();
        if (!st.finite) { st.com_x = rest_pos_[0].x; st.com_y = rest_pos_[0].y; st.com_z = rest_pos_[0].z; st.max_y = st.com_y + 3.0f; }
        float fx = -1.0f, fz = 0.0f;
        forward(fx, fz);

        double rmsum = 0, rcx = 0, rcz = 0;
        float minRestY = 1e9f, maxRestY = -1e9f;
        for (size_t i = 0; i < nodes_.size(); i++)
        {
            rmsum += nodes_[i].mass;
            rcx += (double)nodes_[i].mass * rest_pos_[i].x;
            rcz += (double)nodes_[i].mass * rest_pos_[i].z;
            if (!nodes_[i].no_ground_contact)
            {
                minRestY = std::fmin(minRestY, rest_pos_[i].y);
                maxRestY = std::fmax(maxRestY, rest_pos_[i].y);
            }
        }
        if (rmsum > 0) { rcx /= rmsum; rcz /= rmsum; }
        if (minRestY > 1e8f) { minRestY = 0.0f; maxRestY = 1.0f; }

        float rfx = -1.0f, rfz = 0.0f;
        int nf = (cam_center_ >= 0 && cam_back_ >= 0) ? cam_center_ : fback_front_;
        int nb = (cam_center_ >= 0 && cam_back_ >= 0) ? cam_back_ : fback_back_;
        if (nf >= 0 && nb >= 0 && nf < (int)rest_pos_.size() && nb < (int)rest_pos_.size())
        {
            V3 rd = rest_pos_[nf] - rest_pos_[nb];
            float rl = std::sqrt(rd.x * rd.x + rd.z * rd.z);
            if (rl > 1e-4f) { rfx = rd.x / rl; rfz = rd.z / rl; }
        }

        float dyaw = std::atan2(fz, fx) - std::atan2(rfz, rfx);
        float c = std::cos(dyaw), s = std::sin(dyaw);

        float baseTargetY = (terrain && terrain->active) ? terrain->sampleSurfaceBelow(st.com_x, st.com_z, st.max_y + 1.0f, true) : 0.0f;
        float maxLim = baseTargetY + (maxRestY - minRestY) + 1.5f;
        float liftY = baseTargetY + 0.08f;
        std::vector<V3> nextPos(nodes_.size());
        for (size_t i = 0; i < nodes_.size(); i++)
        {
            float dx = rest_pos_[i].x - (float)rcx;
            float dz = rest_pos_[i].z - (float)rcz;
            nextPos[i].x = st.com_x + dx * c - dz * s;
            nextPos[i].z = st.com_z + dx * s + dz * c;
            nextPos[i].y = rest_pos_[i].y - minRestY;
            if (!nodes_[i].no_ground_contact)
            {
                float surfY = (terrain && terrain->active) ? terrain->sampleSurfaceBelow(nextPos[i].x, nextPos[i].z, maxLim, true) : 0.0f;
                liftY = std::fmax(liftY, (surfY + 0.08f) - nextPos[i].y);
            }
        }

        for (size_t i = 0; i < nodes_.size(); i++)
        {
            if (!nodes_[i].immovable)
            {
                nodes_[i].pos = {nextPos[i].x, nextPos[i].y + liftY, nextPos[i].z};
            }
            nodes_[i].vel = {0, 0, 0};
            nodes_[i].force = {0, nodes_[i].mass * GRAVITY, 0};
        }
        for (size_t i = 0; i < beams_.size() && i < rest_L_.size(); i++)
        {
            beams_[i].L = rest_L_[i];
            beams_[i].ref = rest_L_[i];
            beams_[i].broken = false;
            beams_[i].disabled = false;
            beams_[i].stress = 0.0f;
            beams_[i].maxpos = beams_[i].rest_maxpos;
            beams_[i].maxneg = beams_[i].rest_maxneg;
            beams_[i].minmax = beams_[i].rest_minmax;
            beams_[i].strength = beams_[i].rest_strength;
        }
        for (auto& hk : hooks_) { hk.state = 0; hk.target_actor = -1; hk.target_node = -1; hk.timer = 0.0f; if (hk.def.beam_idx >= 0 && hk.def.beam_idx < (int)beams_.size()) beams_[hk.def.beam_idx].disabled = true; }
        for (auto& ti : ties_)  { ti.tied = ti.tying = false; ti.target_actor = -1; ti.target_ropable = -1; if (ti.def.beam_idx >= 0 && ti.def.beam_idx < (int)beams_.size()) beams_[ti.def.beam_idx].disabled = true; }
        for (auto& rp : ropes_) { rp.state = 0; rp.target_actor = -1; rp.target_ropable = -1; }
        for (auto& sl : slidenodes_) sl.broken = false;
        for (auto& rs : rotators_) rs.angle = 0.0f;
        pending_detach_grp_ = 0;
        spawn_settle_ticks_ = 400;
        if (has_eng_) { eng_.setSubmerged(false); if (startEngine) eng_.startEngine(); }
        broken_ = 0;
        node_active_beams_.assign(nodes_.size(), 0);
        for (const B& b : beams_)
            if (!b.disabled && !b.broken && !b.is_virtual && !b.is_rope && !b.is_support && b.shock_kind == 0)
            { node_active_beams_[b.n1]++; node_active_beams_[b.n2]++; }
        for (W& w : wheels_) { w.speed = 0; w.avg_speed = 0; w.last_retorque = 0; w.last_torque = 0; w.torque = 0; w.detached = false; }
        for (auto& cs : cmd_states_) cs = CmdState{};
        for (auto& w : wings_) { w.broken = false; w.aoa = 0.0f; w.deflection = 0.0f; }
        for (auto& ap : aeroprops_) { ap.failed = false; ap.rotenergy = 0.0; }
        for (auto& tj : turbojets_) { tj.failed = false; }
        steer_rack_fb_ = 0.0f; rack_bias_ = 0.0f;
        hydro_aileron_ = hydro_rudder_ = hydro_elevator_ = 0.0f;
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

    V3 rotationCenter() const
    {
        if (nodes_.empty()) return V3{0, 0, 0};
        std::vector<V3> uniq;
        uniq.reserve(nodes_.size());
        V3 sum{0, 0, 0};
        for (const N& n : nodes_)
        {
            bool dup = false;
            for (const V3& u : uniq)
            {
                V3 d = n.pos - u;
                if (dot(d, d) < 1e-4f) { dup = true; break; }
            }
            if (!dup) { uniq.push_back(n.pos); sum += n.pos; }
        }
        return uniq.empty() ? nodes_[0].pos : sum * (1.0f / (float)uniq.size());
    }

    void translateAll(V3 delta)
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) ror_orig::TranslateActor(orig_.get(), delta.x, delta.y, delta.z);
#endif
        if (nodes_.empty()) return;
        for (N& n : nodes_)
        {
            if (!n.immovable) n.pos += delta;
        }
        updateBounds();
    }

    void rotateYawAround(float rad, V3 center)
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) ror_orig::RotateActorYaw(orig_.get(), rad, center.x, center.y, center.z);
#endif
        if (nodes_.empty() || std::fabs(rad) < 1e-7f) return;
        float c = std::cos(rad), s = std::sin(rad);
        for (N& n : nodes_)
        {
            float dx = n.pos.x - center.x, dz = n.pos.z - center.z;
            if (!n.immovable)
            {
                n.pos.x = center.x + dx * c + dz * s;
                n.pos.z = center.z - dx * s + dz * c;
            }
            float vx = n.vel.x, vz = n.vel.z;
            n.vel.x = vx * c + vz * s;
            n.vel.z = -vx * s + vz * c;
            float fx = n.force.x, fz = n.force.z;
            n.force.x = fx * c + fz * s;
            n.force.z = -fx * s + fz * c;
        }
        updateBounds();
    }

    void angleSnap(float degStep, V3 center)
    {
        if (nodes_.empty() || degStep <= 0.1f) return;
        float fx = 0.0f, fz = -1.0f;
        forward(fx, fz);
        float deg = std::atan2(fx, -fz) * (180.0f / 3.14159265359f);
        float target = std::round(deg / degStep) * degStep;
        float diffRad = -(target - deg) * (3.14159265359f / 180.0f);
        rotateYawAround(diffRad, center);
    }

    void zeroMotion()
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) ror_orig::ZeroActorMotion(orig_.get());
#endif
        for (N& n : nodes_)
        {
            n.vel = V3{0.0f, 0.0f, 0.0f};
            n.force = V3{0.0f, n.mass * GRAVITY, 0.0f};
        }
    }

    void softResetClamp()
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) ror_orig::ZeroActorMotion(orig_.get());
#endif
        if (nodes_.empty()) return;
        float maxY = -1e9f, minY = 1e9f;
        for (const N& n : nodes_)
        {
            if (!n.no_ground_contact) { maxY = std::fmax(maxY, n.pos.y); minY = std::fmin(minY, n.pos.y); }
        }
        if (minY > 1e8f) return;
        float agl = 1e9f;
        for (const N& n : nodes_)
        {
            if (n.no_ground_contact) continue;
            float surf = (terrain && terrain->active) ? terrain->sampleSurfaceBelow(n.pos.x, n.pos.z, maxY + 1.0f, true) : 0.0f;
            agl = std::fmin(agl, n.pos.y - surf);
        }
        if (terrain && terrain->active && terrain->hasWater) agl = std::fmin(agl, minY - terrain->waterY);
        if (agl < 0.0f) translateAll(V3{0.0f, -agl + 0.04f, 0.0f});
        zeroMotion();
    }

    void applySaveState(const std::vector<float>& npos,
                        const std::vector<float>& bL,
                        const std::vector<int>& bBrk,
                        const std::vector<int>& bDis,
                        bool engContact, bool engRunning,
                        float engRpm, int engGear, int gearboxMode)
    {
        clearNodeContacts();
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) {
            ror_orig::ApplySaveState(orig_.get(), npos, bL, bBrk, bDis,
                                     engContact, engRunning, engRpm, engGear, gearboxMode, *this);
            return;
        }
#endif
        for (size_t i = 0; i < nodes_.size() && i * 6 + 5 < npos.size(); i++) {
            nodes_[i].pos = {npos[i * 6 + 0], npos[i * 6 + 1], npos[i * 6 + 2]};
            nodes_[i].vel = {npos[i * 6 + 3], npos[i * 6 + 4], npos[i * 6 + 5]};
            nodes_[i].force = {0, 0, 0};
        }
        for (size_t i = 0; i < beams_.size() && i < bL.size(); i++) {
            beams_[i].L = bL[i];
            beams_[i].broken = (i < (size_t)bBrk.size() && bBrk[i] != 0);
            beams_[i].disabled = (i < (size_t)bDis.size() && bDis[i] != 0);
        }
        if (has_eng_) {
            if (eng_.contact() != engContact) eng_.toggleContact();
            if (engRunning && !eng_.running()) eng_.startEngine();
        }
        updateBounds();
    }

    void teleportTo(float wx, float wz)
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::TeleportActorTo(orig_.get(), wx, wz, *this); return; }
#endif
        if (nodes_.empty()) return;
        Stats st = stats();
        float dx = wx - st.com_x, dz = wz - st.com_z;
        float minNodeY = 1e9f;
        for (const N& n : nodes_)
            if (!n.no_ground_contact) minNodeY = std::fmin(minNodeY, n.pos.y);
        if (minNodeY > 1e8f) minNodeY = st.min_y;

        float maxNodeY = -1e9f;
        for (const N& n : nodes_) if (!n.no_ground_contact) maxNodeY = std::fmax(maxNodeY, n.pos.y);
        if (maxNodeY < -1e8f) maxNodeY = st.max_y;
        float baseTarget = (terrain && terrain->active) ? terrain->sampleTop(wx, wz, 250.0f) : 0.0f;
        float maxLim = baseTarget + (maxNodeY - minNodeY) + 2.0f;
        float maxTargetY = baseTarget;
        for (const N& n : nodes_)
        {
            if (n.no_ground_contact) continue;
            float nx = n.pos.x + dx, nz = n.pos.z + dz;
            float surfY = (terrain && terrain->active) ? terrain->sampleSurfaceBelow(nx, nz, maxLim, true) : 0.0f;
            float relY = n.pos.y - minNodeY;
            maxTargetY = std::fmax(maxTargetY, surfY - relY);
        }
        float dy = (maxTargetY + 0.12f) - minNodeY;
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

    void syncFromOrig() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) ror_orig::SyncFromActor(orig_.get(), *this);
#endif
    }

    bool stepOrig()
    {
#ifdef ROR_USE_ORIG_PHYSICS
        return orig_ && ror_orig::StepActor(orig_.get(), *this);
#else
        return false;
#endif
    }
    void step()
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_ && ror_orig::StepActor(orig_.get(), *this)) return;
#endif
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
        else // STEER_PHYSICS_FFB: скорость от скорости авто + самовозврат + дорожная отдача с вычетом стат. преднатяга
        {
            if (std::fabs(steer_state_) < 0.02f && std::fabs(wheel_speed_) < 0.5f)
                rack_bias_ = rack_bias_ * 0.99f + steer_rack_fb_ * 0.01f;
            float rackRef = std::fmax(80000.0f, total_mass_ * 65.0f);
            float fb = std::fmax(-0.5f, std::fmin(0.5f, (steer_rack_fb_ - rack_bias_) / rackRef));
            float spdGate = std::fmin(1.0f, std::fabs(wheel_speed_) / 3.0f);
            if (std::fabs(controls.steer) > 0.05f)
            {
                float rate = std::fmax(1.4f, 30.0f / (10.0f + std::fabs(wheel_speed_ * 0.5f)));
                float target = controls.steer;
                if (steer_state_ > target) steer_state_ = std::fmax(target, steer_state_ - dt * rate);
                else steer_state_ = std::fmin(target, steer_state_ + dt * rate);
                steer_state_ += fb * spdGate * 0.35f * dt;
            }
            else
            {
                float align = 1.6f + std::fmin(4.5f, std::fabs(wheel_speed_) * 0.28f);
                steer_state_ += (-steer_state_ * align + fb * spdGate * 0.35f) * dt;
                if (std::fabs(steer_state_) < 0.002f && std::fabs(fb * spdGate) < 0.02f) steer_state_ = 0.0f;
            }
            steer_state_ = std::fmax(-1.0f, std::fmin(1.0f, steer_state_));
        }
        auto stepAeroAxis = [&](float& st, float cmd) {
            if (st != 0.0f || cmd != 0.0f) {
                if (cmd != 0.0f) { st += (st > cmd ? -4.0f : 4.0f) * dt; }
                if (st > dt) st -= dt; else if (st < -dt) st += dt; else st = 0.0f;
                st = std::fmax(-1.0f, std::fmin(1.0f, st));
            }
        };
        stepAeroAxis(hydro_aileron_, controls.aileron);
        stepAeroAxis(hydro_rudder_, controls.rudder);
        stepAeroAxis(hydro_elevator_, controls.elevator);

        if (blink_ == 1 || blink_ == 2)
        {
            if (std::fabs(steer_state_) > 0.25f) blink_autoreset_ = true;
            else if (blink_autoreset_ && std::fabs(steer_state_) < 0.10f) { blink_ = 0; blink_autoreset_ = false; }
        }

        if (spawn_settle_ticks_ > 0) spawn_settle_ticks_--;
        const bool useTerr = (terrain && terrain->active);
        const bool useWater = (useTerr && terrain->hasWater);
        water_contact_ = false;
        const float waterY = useWater ? terrain->waterY : -1e9f;

        float bx0 = 1e9f, by0 = 1e9f, bz0 = 1e9f, bx1 = -1e9f, by1 = -1e9f, bz1 = -1e9f;
        const bool hasBuoyCabs = useWater && anyBuoyCabs();
        V3 fuseDragVec{0, 0, 0};
        if (fusedrag_width_ > 0.0f && fusedrag_front_ >= 0 && fusedrag_front_ < (int)nodes_.size())
            fuseDragVec = computeFuseDrag();
        for (N& n : nodes_)
        {
            if (!n.no_ground_contact)
            {
                if (useTerr)
                {
                    float gy = 0.0f; V3 gn{0, 1, 0};
                    terrain->sample(n.pos.x, n.pos.z, gy, gn);
                    const GroundModel& gm = (terrain->landuseW > 0) ? terrain->sampleGround(n.pos.x, n.pos.z, ground) : ground;
                    if (n.pos.y <= gy) contact(n, gn, gy - n.pos.y, dt, gm);
                    if (terrain->colW > 0) staticMeshContact(n, dt, gm);
                }
                else
                {
                    if (n.pos.y <= 0.0f) contact(n, V3{0.0f, 1.0f, 0.0f}, -n.pos.y, dt, ground);
                }
                if (n.pos.y < obst_max_h_) obstacleForce(n, dt);
            }

            if (!n.immovable)
            {
                n.vel += n.force * (1.0f / n.mass) * dt;
                if (spawn_settle_ticks_ > 250) n.vel = n.vel * 0.995f;
                n.pos += n.vel * dt;
            }
            bx0 = std::fmin(bx0, n.pos.x); by0 = std::fmin(by0, n.pos.y); bz0 = std::fmin(bz0, n.pos.z);
            bx1 = std::fmax(bx1, n.pos.x); by1 = std::fmax(by1, n.pos.y); bz1 = std::fmax(bz1, n.pos.z);

            n.force = V3{0.0f, n.mass * GRAVITY, 0.0f};
            float speed = approx_sqrt(dot(n.vel, n.vel));
            if (has_fusedrag_) { if (fusedrag_width_ > 0.0f) n.force += fuseDragVec; }
            else n.force += n.vel * (-drag_k_ * speed);

            if (useWater && n.pos.y < waterY)
            {
                water_contact_ = true;
                if (!hasBuoyCabs)
                {
                    float sub = std::fmin(1.0f, std::fmax(0.0f, (waterY - n.pos.y) / 0.35f));
                    float wDrag = std::fmin(12.0f * speed * sub, 0.35f * n.mass / dt);
                    n.force -= n.vel * wDrag;
                    n.force.y += n.buoyancy * sub;
                }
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

        if (has_active_shocks_)
        {
            if ((step_counter_ % 33) == 0)
            {
                stab_sleep_ -= dt * 33.0f;
                float roll = chassisRollRad();
                if (std::fabs(roll) > 0.2f) stab_sleep_ = -1.0f;
                if (std::fabs(roll) > 0.01f && stab_sleep_ < 0.0f)
                {
                    if (roll > 0.0f && stab_req_ != -1) stab_req_ = 1;
                    else if (roll < 0.0f && stab_req_ != 1) stab_req_ = -1;
                    else { stab_req_ = 0; stab_sleep_ = 3.0f; }
                }
                else stab_req_ = 0;
            }
            if (stab_req_ != 0)
            {
                if ((stab_req_ == 1 && stab_ratio_ < 0.1f) || (stab_req_ == -1 && stab_ratio_ > -0.1f))
                    stab_ratio_ += (float)stab_req_ * dt * 0.025f;
                for (B& b : beams_)
                {
                    if (b.shock_active == 1) b.L = b.ref * (1.0f + stab_ratio_);
                    else if (b.shock_active == -1) b.L = b.ref * (1.0f - stab_ratio_);
                }
            }
        }

        if (!animators_.empty())
        {
            float cRoll = chassisRollRad(), cPitch = chassisPitchRad();
            for (const SimAnimator& an : animators_)
            {
                if (an.beam_idx < 0 || an.beam_idx >= (int)beams_.size()) continue;
                B& b = beams_[an.beam_idx];
                if (b.broken || b.disabled) continue;
                float cstate = 0.0f; int div = 0;
                if (an.flags & SimAnimator::F_BRAKES)   { cstate -= brake_in_; div++; }
                if (an.flags & SimAnimator::F_ACCEL)    { cstate -= (acc_ + 0.06f); div++; }
                if (an.flags & SimAnimator::F_CLUTCH)   { cstate -= std::fabs(1.0f - clutch()); div++; }
                if (an.flags & SimAnimator::F_PARKING)  { cstate -= (controls.handbrake ? 1.0f : 0.0f); div++; }
                if (an.flags & SimAnimator::F_SPEEDO)   { cstate -= (wheel_speed_ / std::fmax(10.0f, speedo_max_kph_)) * 3.0f; div++; }
                if (an.flags & SimAnimator::F_TACHO)    { cstate -= (has_eng_ ? eng_.rpm() / std::fmax(100.0f, eng_.maxRpm()) : 0.0f); div++; }
                if (an.flags & SimAnimator::F_TURBO)    { cstate -= (has_eng_ ? eng_.turboPsi() * 3.34f / 67.0f : 0.0f); div++; }
                if (an.flags & SimAnimator::F_AIRSPEED) { cstate -= airspeedKnots() / 100.0f; div++; }
                if (an.flags & SimAnimator::F_VVI)      { cstate -= std::fmax(-1.0f, std::fmin(1.0f, (nodes_[0].vel.y * 196.85f) / 6000.0f)); div++; }
                if (an.flags & SimAnimator::F_ALT_1K)   { float al = nodes_[0].pos.y * 1.1811f / 360.0f; cstate -= (al - std::floor(al)); div++; }
                if (an.flags & SimAnimator::F_ALT_10K)  { float al = nodes_[0].pos.y * 1.1811f / 3600.0f; cstate -= std::fmin(1.0f, al - std::floor(al)); div++; }
                if (an.flags & SimAnimator::F_ALT_100K) { float al = nodes_[0].pos.y * 1.1811f / 36000.0f; cstate -= std::fmin(1.0f, al); div++; }
                if (an.flags & SimAnimator::F_AOA)      { float ao = (wings_.size() > 4 && airspeedKnots() >= 10.0f) ? (wings_[4].aoa / 25.0f) : 0.0f; cstate -= std::fmax(-1.0f, std::fmin(1.0f, ao)); div++; }
                if (an.flags & SimAnimator::F_FLAP)     { cstate = kFlapAngles[std::max(0, std::min(5, controls.flap_step))]; div++; }
                if (an.flags & SimAnimator::F_AIRBRAKE) { cstate -= controls.airbrake; div++; }
                if (an.flags & SimAnimator::F_BRUDDER)  { cstate += controls.rudder; div++; }
                if (an.flags & SimAnimator::F_BTHROTTLE){ cstate += (controls.reverse ? -controls.throttle : controls.throttle); div++; }
                if (an.flags & SimAnimator::F_ROLL)     { cstate += (cRoll * 57.29578f) / 180.0f; div++; }
                if (an.flags & SimAnimator::F_PITCH)    { cstate += (cPitch * 57.29578f) / 90.0f; div++; }
                if (an.flags & SimAnimator::F_TORQUE)   { cstate -= std::fmin(1.0f, std::fabs(engineTorque()) / 2000.0f); div++; }
                if (an.flags & SimAnimator::F_DIFFLOCK) { cstate += (anyDiffLocked() ? 1.0f : 0.0f); div++; }
                if (an.flags & SimAnimator::F_SHIFT_LR) { int g = gear(); cstate += (g == 0 ? -0.5f : (g < 0 ? 1.0f : -(float)((g - 1) / 2))); div++; }
                if (an.flags & SimAnimator::F_SHIFT_BF) { int g = gear(); cstate += (g < 0 ? 1.0f : (g == 0 ? 0.5f : (float)(g % 2))); div++; }
                if (an.flags & SimAnimator::F_SEQ_SHIFT || (an.flags & SimAnimator::F_GEAR_SEL)) { cstate -= (float)(gear() + 2) / 6.0f; div++; }
                if (an.flags & (SimAnimator::F_AERO_THROTTLE | SimAnimator::F_AERO_RPM | SimAnimator::F_AERO_TORQUE | SimAnimator::F_AERO_PITCH | SimAnimator::F_AERO_STATUS))
                {
                    if (an.flags & SimAnimator::F_AERO_THROTTLE) { cstate -= controls.aero_throttle; div++; }
                    if (an.flags & SimAnimator::F_AERO_RPM) {
                        float pc = aeroRpmPc(an.param);
                        float ang = (pc < 60.0f) ? (-5.0f + pc * 1.9167f) : ((pc < 110.0f) ? (110.0f + (pc - 60.0f) * 4.075f) : 314.0f);
                        cstate -= ang / 314.0f; div++;
                    }
                    if ((an.flags & SimAnimator::F_AERO_TORQUE) && an.param >= 0 && an.param < (int)aeroprops_.size()) {
                        const auto& ap = aeroprops_[an.param];
                        cstate = (ap.max_torque > 1.0f) ? ((100.0f * ap.indicated_torque / ap.max_torque) / 120.0f) : 0.0f; div++;
                    }
                    if ((an.flags & SimAnimator::F_AERO_PITCH) && an.param >= 0 && an.param < (int)aeroprops_.size()) {
                        cstate = aeroprops_[an.param].pitch / 120.0f; div++;
                    }
                    if (an.flags & SimAnimator::F_AERO_STATUS) {
                        bool ign = aeroIgnitionAt(an.param), fail = aeroFailedAt(an.param);
                        cstate = fail ? 1.0f : (ign ? 0.5f : 0.0f); div++;
                    }
                }
                if (div > 0) cstate /= (float)div;
                cstate = std::fmax(-1.0f, std::fmin(1.0f, cstate));
                float factor = 1.0f - cstate * an.factor;
                if (an.flags & SimAnimator::F_SHORT_LIM) factor = std::fmax(1.0f - an.short_limit, factor);
                if (an.flags & SimAnimator::F_LONG_LIM)  factor = std::fmin(1.0f + an.long_limit, factor);
                b.L = std::fmax(0.05f, b.ref * factor);
            }
        }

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
            if (b.aero_mix)
            {
                if (b.aero_mix & 1u)   { cstate += hydro_aileron_; div++; }
                if (b.aero_mix & 2u)   { cstate += hydro_rudder_; div++; }
                if (b.aero_mix & 4u)   { cstate += hydro_elevator_; div++; }
                if (b.aero_mix & 8u)   { cstate += hydro_aileron_ + hydro_elevator_; div++; }
                if (b.aero_mix & 16u)  { cstate += -hydro_aileron_ + hydro_elevator_; div++; }
                if (b.aero_mix & 32u)  { cstate += hydro_aileron_ + hydro_rudder_; div++; }
                if (b.aero_mix & 64u)  { cstate += -hydro_aileron_ + hydro_rudder_; div++; }
                if (b.aero_mix & 128u) { cstate += hydro_elevator_ + hydro_rudder_; div++; }
                if (b.aero_mix & 256u) { cstate += -hydro_elevator_ + hydro_rudder_; div++; }
            }
            if (div)
            {
                cstate = std::fmax(-1.0f, std::fmin(1.0f, cstate)) / (float)div;
                b.L = std::fmax(0.05f, b.ref * (1.0f - cstate * b.hspeed));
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
                if (diff > b.longbound * b.L) interp_ratio = std::fmin(1.0f, diff - b.longbound * b.L);
                else if (diff < -b.shortbound * b.L) interp_ratio = std::fmin(1.0f, -diff - b.shortbound * b.L);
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

            float mEff = (a.immovable && c.immovable) ? 1e6f
                       : (a.immovable ? c.mass : (c.immovable ? a.mass : (a.mass * c.mass) / std::fmax(0.02f, a.mass + c.mass)));
            float kLim = 0.42f * mEff / (dt * dt);
            float dLim = 0.35f * mEff / dt;
            if (kk > kLim) kk = kLim;
            if (dd > dLim) dd = dLim;

            float slen = -kk * diff - dd * v;
            b.stress = slen;
            if (b.deformable && spawn_settle_ticks_ == 0)
            {
                float len = std::fabs(slen);
                if (len > b.minmax)
                {
                    if (b.k != 0.0f && b.shock_kind == 0 && !b.hydro && !b.is_rope && !b.is_support)
                    {
                        if (slen > b.maxpos && diff < 0.0f)
                        {
                            float yield_length = b.maxpos / b.k;
                            float deform = diff + yield_length * (1.0f - b.plastic);
                            float Lold = b.L;
                            b.L = std::fmax(b.ref * 0.25f, std::fmin(b.ref * 2.5f, b.L + deform));
                            slen = slen - (slen - b.maxpos) * 0.65f;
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
                            b.L = std::fmax(b.ref * 0.25f, std::fmin(b.ref * 2.5f, b.L + deform));
                            slen = slen - (slen - b.maxneg) * 0.65f;
                            len = -slen;
                            if (Lold > 0.0f && b.L > Lold)
                            {
                                b.maxneg *= b.L / Lold;
                                b.minmax = std::fmin(std::fmin(b.maxpos, -b.maxneg), b.strength);
                            }
                            b.strength = std::fmax(b.minmax * 0.35f, b.strength - std::fmax(0.0f, deform) * b.k * 0.25f);
                        }
                    }
                    if (len > b.strength)
                    {
                        bool cabProt = (a.cab_node && node_active_beams_[b.n1] < 3) || (c.cab_node && node_active_beams_[b.n2] < 3);
                        if (cabProt) { b.strength = 2.0f * b.minmax; }
                        else
                        {
                            pending_break_ = std::fmax(pending_break_, 0.5f * kk * diff * diff);
                            b.broken = true; b.disabled = true; broken_++; slen = 0.0f;
                            if (!b.is_rope && !b.is_support && b.shock_kind == 0)
                            {
                                if (node_active_beams_[b.n1] > 0) node_active_beams_[b.n1]--;
                                if (node_active_beams_[b.n2] > 0) node_active_beams_[b.n2]--;
                            }
                            if (b.detacher_group != 0) pending_detach_grp_ = b.detacher_group;
                        }
                    }
                }
            }
            if (b.hydro && (b.dir || b.speed)) rackAcc += slen * b.hspeed;
            V3 f = dis * (slen * inv);
            a.force += f; c.force -= f;
        }
        steer_rack_fb_ = steer_rack_fb_ * 0.92f + rackAcc * 0.08f;
        if (pending_detach_grp_ != 0)
        {
            int dg = pending_detach_grp_; pending_detach_grp_ = 0;
            for (B& db : beams_)
                if (std::abs(db.detacher_group) == std::abs(dg) && !db.broken) { db.broken = true; db.disabled = true; broken_++; }
            for (W& dw : wheels_)
                if (dw.detacher_group == dg) { dw.detached = true; dw.prop = 0; dw.braked = false; dw.braking = 0; }
        }
        if (!slidenodes_.empty()) updateSlideNodes(dt);

        if (!cmd_beams_.empty() || !rotators_.empty() || !triggers_.empty()) calcCommands(dt);

        tyre_slip_avg_ = tyre_slip_avg_ * 0.992f + step_tyre_slip_ * 0.008f;
        step_tyre_slip_ = 0.0f;
        step_counter_++;
        if (has_eng_) { bool subEng = useWater && !isBoat() && !hasBuoyCabs && !nodes_.empty() && air_intake_node_ >= 0 && air_intake_node_ < (int)nodes_.size() && nodes_[air_intake_node_].pos.y < waterY - 0.15f; eng_.setSubmerged(subEng); driveInputs(dt); calcDifferentials(dt); calcWheels(dt); eng_.update(dt, (step_counter_ % 33) == 0); }
        else applyWheels(dt);
        if (!wings_.empty() || !airbrakes_.empty() || !aeroprops_.empty() || !turbojets_.empty() || !screwprops_.empty() || hasBuoyCabs)
            stepAeroAndMarine(dt, useWater ? waterY : -1e9f, useWater);
    }

    Stats stats() const
    {
        Stats s; s.min_y = 1e9f; s.max_y = -1e9f; s.min_chassis_y = 1e9f;
        s.min_x = minX; s.max_x = maxX; s.min_z = minZ; s.max_z = maxZ;
        double msum = 0, mx = 0, my = 0, mz = 0, vx = 0, vz = 0;
        for (const N& n : nodes_)
        {
            if (!std::isfinite(n.pos.x) || !std::isfinite(n.pos.y) || !std::isfinite(n.pos.z) ||
                std::fabs(n.pos.x) > 1e6f || std::fabs(n.pos.y) > 1e6f || std::fabs(n.pos.z) > 1e6f) s.finite = false;
            float spd = std::sqrt(dot(n.vel, n.vel));
            if (!std::isfinite(spd) || spd > 6860.0f) s.finite = false;
            s.min_y = std::fmin(s.min_y, n.pos.y); s.max_y = std::fmax(s.max_y, n.pos.y);
            if (!n.tyre) s.min_chassis_y = std::fmin(s.min_chassis_y, n.pos.y);
            s.max_speed = std::fmax(s.max_speed, spd);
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
    const std::string& tachoMaterial() const { return tacho_mat_; }
    const std::string& speedoMaterial() const { return speedo_mat_; }

    void cinecamFrameAt(size_t idx, float& cx, float& cy, float& cz,
                        float& fx, float& fy, float& fz,
                        float& ux, float& uy, float& uz,
                        float& rx, float& ry, float& rz) const
    {
        float ox, oy, oz;
        chassisFrame(ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz);
        cx = ox; cy = oy; cz = oz;
        if (idx < cine_tracks_.size())
        {
            int ni = cine_tracks_[idx].node_idx;
            if (ni >= 0 && ni < (int)nodes_.size())
            {
                cx = nodes_[ni].pos.x; cy = nodes_[ni].pos.y; cz = nodes_[ni].pos.z;
            }
            else cinecamPosAt(idx, cx, cy, cz);
        }
        if (!cameras_.empty())
        {
            const SimCamera& cm = cameras_[std::min(idx, cameras_.size() - 1)];
            if (cm.pos >= 0 && cm.dir >= 0 && cm.roll >= 0 &&
                cm.pos < (int)nodes_.size() && cm.dir < (int)nodes_.size() && cm.roll < (int)nodes_.size())
            {
                V3 dir = norm(nodes_[cm.pos].pos - nodes_[cm.dir].pos);
                V3 roll = norm(nodes_[cm.pos].pos - nodes_[cm.roll].pos);
                if (cm.roll_inv) roll = roll * -1.0f;
                V3 up = norm(cross(dir, roll));
                if (dot(up, up) > 0.5f)
                {
                    if (up.y < 0.0f && !cm.roll_inv) { roll = roll * -1.0f; up = norm(cross(dir, roll)); }
                    roll = norm(cross(up, dir));
                    fx = dir.x; fy = dir.y; fz = dir.z;
                    ux = up.x;  uy = up.y;  uz = up.z;
                    rx = roll.x; ry = roll.y; rz = roll.z;
                }
            }
        }
    }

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
    float chassisPitchRad() const { float ox,oy,oz,fx,fy,fz,ux,uy,uz,rx,ry,rz; chassisFrame(ox,oy,oz,fx,fy,fz,ux,uy,uz,rx,ry,rz); return std::asin(std::fmax(-1.0f, std::fmin(1.0f, fy))); }
    float chassisRollRad() const  { float ox,oy,oz,fx,fy,fz,ux,uy,uz,rx,ry,rz; chassisFrame(ox,oy,oz,fx,fy,fz,ux,uy,uz,rx,ry,rz); return std::asin(std::fmax(-1.0f, std::fmin(1.0f, ry))); }
    float chassisHeadingNorm() const { float ox,oy,oz,fx,fy,fz,ux,uy,uz,rx,ry,rz; chassisFrame(ox,oy,oz,fx,fy,fz,ux,uy,uz,rx,ry,rz); return (std::atan2(fz, fx) * 57.29578f) / 360.0f; }

    float throttleInput() const { return acc_; }
    float brakeInput() const { return brake_in_; }
    float speedMs() const { return wheel_speed_; }
    float speedoMaxKph() const { return speedo_max_kph_; }
    float clutchInput() const { return 1.0f - clutch(); }
    float activeGrabForce() const { return last_grab_force_; }
    float totalMass() const { return total_mass_; }
    float steerState() const { return steer_state_; }
    float hydroAileron() const { return hydro_aileron_; }
    float hydroRudder() const { return hydro_rudder_; }
    float hydroElevator() const { return hydro_elevator_; }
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
    void toggleGearboxMode() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::ToggleGearboxMode(orig_.get()); return; }
#endif
        if (has_eng_) eng_.toggleGearboxMode();
    }
    void toggleContact() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::ToggleContact(orig_.get()); return; }
#endif
        if (has_eng_) eng_.toggleContact();
    }
    void setStarter(bool s) {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::SetStarter(orig_.get(), s); return; }
#endif
        if (has_eng_) eng_.setStarter(s);
    }
    void quickStartEngine() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::QuickStartEngine(orig_.get()); return; }
#endif
        if (has_eng_ && !eng_.running()) eng_.startEngine();
    }

    void toggleAeroIgnition() { setAeroIgnition(!aeroIgnition()); }
    void setAeroIgnition(bool on)
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) ror_orig::SetAeroIgnition(orig_.get(), on);
#endif
        for (auto& ap : aeroprops_) { ap.ignition = on; if (on && !ap.failed && ap.rpm < 200.0f) { ap.warmup = true; ap.warmup_start = ap.timer; } }
        for (auto& tj : turbojets_) { tj.ignition = on; if (on && !tj.failed && tj.rpm_pc < 15.0f) { tj.warmup = true; tj.warmup_start = tj.timer; } }
    }
    bool aeroIgnition() const
    {
        for (const auto& ap : aeroprops_) if (ap.ignition) return true;
        for (const auto& tj : turbojets_) if (tj.ignition) return true;
        return false;
    }
    bool aeroIgnitionAt(int idx) const
    {
        int nAp = (int)aeroprops_.size();
        if (idx >= 0 && idx < nAp) return aeroprops_[idx].ignition;
        int ti = idx - nAp;
        if (ti >= 0 && ti < (int)turbojets_.size()) return turbojets_[ti].ignition;
        return aeroIgnition();
    }
    bool aeroFailedAt(int idx) const
    {
        int nAp = (int)aeroprops_.size();
        if (idx >= 0 && idx < nAp) return aeroprops_[idx].failed;
        int ti = idx - nAp;
        if (ti >= 0 && ti < (int)turbojets_.size()) return turbojets_[ti].failed;
        return false;
    }
    float aeroRpmPc(int idx = 0) const
    {
        int nAp = (int)aeroprops_.size();
        if (idx >= 0 && idx < nAp) return aeroprops_[idx].rpm * 0.1f;
        int ti = idx - nAp;
        if (ti >= 0 && ti < (int)turbojets_.size()) return turbojets_[ti].rpm_pc;
        if (!aeroprops_.empty()) return aeroprops_[0].rpm * 0.1f;
        if (!turbojets_.empty()) return turbojets_[0].rpm_pc;
        return 0.0f;
    }
    float aeroRpm(int idx = 0) const
    {
        if (idx >= 0 && idx < (int)aeroprops_.size()) return aeroprops_[idx].rpm;
        int ti = idx - (int)aeroprops_.size();
        if (ti >= 0 && ti < (int)turbojets_.size()) return turbojets_[ti].rpm_pc;
        return 0.0f;
    }
    bool aeroAfterburner() const { for (const auto& tj : turbojets_) if (tj.afterburner) return true; return false; }
    float airspeedKnots() const
    {
        if (nodes_.empty()) return 0.0f;
        float gsKt = std::sqrt(dot(nodes_[0].vel, nodes_[0].vel)) * 1.94384f;
        float alt = nodes_[0].pos.y;
        float ap = 101325.0f * std::pow(std::fmax(0.1f, 1.0f - 0.0065f * alt / 288.15f), 5.24947f);
        float rho = ap * 0.0000120896f;
        return gsKt * std::sqrt(std::fmax(0.05f, rho / 1.225f));
    }
    const std::vector<WingRuntime>& wingStates() const { return wings_; }
    const std::vector<AeroPropRuntime>& aeroPropStates() const { return aeroprops_; }
    const std::vector<TurbojetRuntime>& turbojetStates() const { return turbojets_; }
    const std::vector<AirbrakeRuntime>& airbrakeStates() const { return airbrakes_; }
    std::vector<WingRuntime>& wingsMut() { return wings_; }
    std::vector<AeroPropRuntime>& aeroPropsMut() { return aeroprops_; }
    std::vector<TurbojetRuntime>& turbojetsMut() { return turbojets_; }
    std::vector<AirbrakeRuntime>& airbrakesMut() { return airbrakes_; }

    int netFirstWheelNode() const { return (orig_ && orig_first_wheel_node_ > 0) ? orig_first_wheel_node_ : net_first_wheel_node_; }
    int netAnimKeyCount(int fallback) const { return (orig_ && orig_anim_key_count_ >= 0) ? orig_anim_key_count_ : fallback; }
    const std::vector<uint8_t>& netAnimBits() const { return orig_anim_bits_; }
    float netAeroRpm() const { return orig_aero_rpm_; }
    void syncNetMetaFromOrig(int firstWheel, int animKeyCnt, const std::vector<uint8_t>& animBits, float aeroRpm) {
        orig_first_wheel_node_ = firstWheel;
        orig_anim_key_count_ = animKeyCnt;
        orig_anim_bits_ = animBits;
        orig_aero_rpm_ = aeroRpm;
    }
    void setNetRemote(bool v) { net_remote_ = v; }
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
    void shift(int delta) {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::ShiftGear(orig_.get(), delta); return; }
#endif
        if (has_eng_) eng_.shift(delta);
    }
    void setManualClutch(float v) { clutch_in_ = v;
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::SetManualClutch(orig_.get(), v); return; }
#endif
        if (has_eng_) eng_.setManualClutch(v);
    }
    bool consumeShiftSound() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { bool v = (orig_snd_mask_ & (1u << 0)) != 0; orig_snd_mask_ &= ~(1u << 0); return v; }
#endif
        return has_eng_ ? eng_.consumeShiftSound() : false;
    }
    bool consumeGearSlideSound() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { bool v = (orig_snd_mask_ & (1u << 1)) != 0; orig_snd_mask_ &= ~(1u << 1); return v; }
#endif
        return has_eng_ ? eng_.consumeGearSlideSound() : false;
    }
    bool consumeAirPurgeSound() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { bool v = (orig_snd_mask_ & (1u << 2)) != 0; orig_snd_mask_ &= ~(1u << 2); return v; }
#endif
        return has_eng_ ? eng_.consumeAirPurgeSound() : false;
    }
    bool consumeBovSound() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { bool v = (orig_snd_mask_ & (1u << 3)) != 0; orig_snd_mask_ &= ~(1u << 3); return v; }
#endif
        return has_eng_ ? eng_.consumeBovSound() : false;
    }
    bool consumeWgSound() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { bool v = (orig_snd_mask_ & (1u << 4)) != 0; orig_snd_mask_ &= ~(1u << 4); return v; }
#endif
        return has_eng_ ? eng_.consumeWgSound() : false;
    }
    bool consumeBackfireSound() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { bool v = (orig_snd_mask_ & (1u << 5)) != 0; orig_snd_mask_ &= ~(1u << 5); return v; }
#endif
        return has_eng_ ? eng_.consumeBackfireSound() : false;
    }
    float engineTurboRpm() const { return has_eng_ ? eng_.turboRpm() : 0.0f; }
    int extcamMode() const { return extcam_mode_; }
    int extcamNode() const { return extcam_node_; }
    float collisionRange() const { return collision_range_; }
    bool hasCruiseControl() const { return has_cc_ || has_eng_; }
    bool cruiseActive() const { return cc_active_; }
    float cruiseTargetMs() const { return cc_target_; }
    void toggleCruiseControl() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::ToggleCruiseControl(orig_.get()); return; }
#endif
        if (cc_active_) cc_active_ = false;
        else if (wheel_speed_ >= std::fmax(1.0f, cc_min_speed_)) { cc_active_ = true; cc_target_ = wheel_speed_; }
    }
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
    void toggleWheelDiffMode() {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::ToggleWheelDiff(orig_.get()); return; }
#endif
         for (auto& d : wdiffs_) if (d.kinds.size() > 1) d.kind_idx = (d.kind_idx + 1) % (int)d.kinds.size(); }
    void toggleAxleDiffMode()  {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::ToggleAxleDiff(orig_.get()); return; }
#endif
         for (auto& d : adiffs_) if (d.kinds.size() > 1) d.kind_idx = (d.kind_idx + 1) % (int)d.kinds.size(); }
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
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::ToggleTransferCaseMode(orig_.get()); return; }
#endif
        if (!tcase_.present || tcase_.a2 < 0 || !tcase_.has_2wd || tcase_.a2 >= (int)wdiffs_.size()) return;
        tcase_4wd_ = !tcase_4wd_;
        int p = tcase_4wd_ ? 1 : 0;
        wheels_[wdiffs_[tcase_.a2].a].prop = p; wheels_[wdiffs_[tcase_.a2].b].prop = p;
        proped_.clear();
        for (size_t i = 0; i < wheels_.size(); i++) if (wheels_[i].prop != 0) proped_.push_back((int)i);
    }
    void toggleTransferCaseRatio()
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) { ror_orig::ToggleTransferCaseRatio(orig_.get()); return; }
#endif
        if (!tcase_.present || tcase_.gear_ratios.size() <= 1 || !has_eng_) return;
        tcase_gear_idx_ = (tcase_gear_idx_ + 1) % (int)tcase_.gear_ratios.size();
        eng_.setTCaseRatio(tcase_.gear_ratios[tcase_gear_idx_]);
    }
    std::string transferCaseName() const
    {
#ifdef ROR_USE_ORIG_PHYSICS
        if (orig_) return ror_orig::GetTransferCaseName(orig_.get());
#endif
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
    bool isAircraft() const
    {
        if (!turbojets_.empty() || !aeroprops_.empty() || !airbrakes_.empty()) return true;
        for (const auto& w : wings_)
            if (w.def.control != 'n' && w.def.control != 'f' && w.def.control != 0) return true;
        return false;
    }
    bool isBoat() const { return !screwprops_.empty(); }
    const std::vector<std::vector<int>>& colBoxes() const { return col_boxes_; }
    const std::vector<std::vector<int>>& camRails() const { return cam_rails_; }

    void loadAirfoilData(const std::string& name, const std::string& aflText)
    {
        if (name.empty()) return;
        int idx = -1;
        for (size_t i = 0; i < airfoils_.size(); i++)
            if (airfoils_[i].name == name) { idx = (int)i; break; }
        if (idx < 0)
        {
            SimAirfoil af; af.name = name; af.parseAfl(aflText);
            idx = (int)airfoils_.size();
            airfoils_.push_back(std::move(af));
        }
        for (auto& w : wings_)
            if (w.def.airfoil_name == name) w.def.airfoil_idx = idx;
        for (auto& ap : aeroprops_)
            if (ap.def.airfoil_name == name) ap.airfoil_idx = idx;
        if (fusedrag_airfoil_name_ == name) fusedrag_airfoil_idx_ = idx;
    }

    void stepAeroAndMarine(float dt, float waterY, bool hasWater)
    {
        if (nodes_.empty()) return;

        if (hasWater && anyBuoyCabs())
        {
            auto computeVolume = [](V3 o, V3 a, V3 b, V3 c) {
                return dot(a - o, cross(b - o, c - o)) / 6.0f;
            };
            auto pressureSub = [&](V3 a, V3 b, V3 c, V3 vel, bool noDrag, bool onlyDrag) -> V3 {
                V3 normal = cross(b - a, c - a);
                float surf = std::sqrt(dot(normal, normal));
                if (surf < 1e-5f) return {0, 0, 0};
                normal = normal * (1.0f / surf);
                surf *= 0.5f;
                float vol = 0.0f;
                if (!onlyDrag)
                {
                    V3 ap = a + normal * ((waterY - a.y) * 9810.0f);
                    V3 bp = b + normal * ((waterY - b.y) * 9810.0f);
                    V3 cp = c + normal * ((waterY - c.y) * 9810.0f);
                    V3 ctd = (a + b + c + ap + bp + cp) * (1.0f / 6.0f);
                    vol += computeVolume(ctd, a, b, c);
                    vol += computeVolume(ctd, a, ap, bp);
                    vol += computeVolume(ctd, a, bp, b);
                    vol += computeVolume(ctd, b, bp, cp);
                    vol += computeVolume(ctd, b, cp, c);
                    vol += computeVolume(ctd, c, cp, ap);
                    vol += computeVolume(ctd, c, ap, a);
                    vol += computeVolume(ctd, ap, cp, bp);
                }
                V3 drg{0, 0, 0};
                if (!noDrag)
                {
                    float vell = std::sqrt(dot(vel, vel));
                    if (vell > 0.01f)
                    {
                        float dn = dot(normal, vel * (1.0f / vell));
                        float cosaoa = std::fabs(dn);
                        drg = normal * (-500.0f * surf * vell * vell * cosaoa);
                        if (dn < 0.0f) drg = drg * -1.0f;
                    }
                }
                return normal * vol + drg;
            };
            auto pressureForce = [&](V3 a, V3 b, V3 c, V3 vel, bool noDrag, bool onlyDrag) -> V3 {
                if (a.y > waterY && b.y > waterY && c.y > waterY) return {0, 0, 0};
                if (a.y > waterY || b.y > waterY || c.y > waterY)
                {
                    if (a.y < waterY && b.y > waterY && c.y > waterY)
                        return pressureSub(a, a + (b - a) * ((waterY - a.y) / (b.y - a.y)), a + (c - a) * ((waterY - a.y) / (c.y - a.y)), vel, noDrag, onlyDrag);
                    if (b.y < waterY && c.y > waterY && a.y > waterY)
                        return pressureSub(b, b + (c - b) * ((waterY - b.y) / (c.y - b.y)), b + (a - b) * ((waterY - b.y) / (a.y - b.y)), vel, noDrag, onlyDrag);
                    if (c.y < waterY && a.y > waterY && b.y > waterY)
                        return pressureSub(c, c + (a - c) * ((waterY - c.y) / (a.y - c.y)), c + (b - c) * ((waterY - c.y) / (b.y - c.y)), vel, noDrag, onlyDrag);
                    if (a.y > waterY && b.y < waterY && c.y < waterY)
                    {
                        V3 tb = a + (b - a) * ((waterY - a.y) / (b.y - a.y));
                        V3 tc = a + (c - a) * ((waterY - a.y) / (c.y - a.y));
                        return pressureSub(tb, b, tc, vel, noDrag, onlyDrag) + pressureSub(tc, b, c, vel, noDrag, onlyDrag);
                    }
                    if (b.y > waterY && c.y < waterY && a.y < waterY)
                    {
                        V3 tc = b + (c - b) * ((waterY - b.y) / (c.y - b.y));
                        V3 ta = b + (a - b) * ((waterY - b.y) / (a.y - b.y));
                        return pressureSub(tc, c, ta, vel, noDrag, onlyDrag) + pressureSub(ta, c, a, vel, noDrag, onlyDrag);
                    }
                    if (c.y > waterY && a.y < waterY && b.y < waterY)
                    {
                        V3 ta = c + (a - c) * ((waterY - c.y) / (a.y - c.y));
                        V3 tb = c + (b - c) * ((waterY - c.y) / (b.y - c.y));
                        return pressureSub(ta, a, tb, vel, noDrag, onlyDrag) + pressureSub(tb, a, b, vel, noDrag, onlyDrag);
                    }
                    return {0, 0, 0};
                }
                return pressureSub(a, b, c, vel, noDrag, onlyDrag);
            };
            for (const SimTri& t : submesh_tris_)
            {
                if (!t.buoyant && !t.buoy_no_drag && !t.buoy_only_drag) continue;
                V3 a = nodes_[t.n0].pos, b = nodes_[t.n1].pos, c = nodes_[t.n2].pos;
                if (a.y > waterY && b.y > waterY && c.y > waterY) continue;
                V3 m = (a + b + c) * (1.0f / 3.0f);
                V3 mab = (a + b) * 0.5f, mbc = (b + c) * 0.5f, mca = (c + a) * 0.5f;
                V3 vel = (nodes_[t.n0].vel + nodes_[t.n1].vel + nodes_[t.n2].vel) * (1.0f / 3.0f);
                nodes_[t.n0].force += pressureForce(a, mab, m, vel, t.buoy_no_drag, t.buoy_only_drag) + pressureForce(a, m, mca, vel, t.buoy_no_drag, t.buoy_only_drag);
                nodes_[t.n1].force += pressureForce(b, mbc, m, vel, t.buoy_no_drag, t.buoy_only_drag) + pressureForce(b, m, mab, vel, t.buoy_no_drag, t.buoy_only_drag);
                nodes_[t.n2].force += pressureForce(c, mca, m, vel, t.buoy_no_drag, t.buoy_only_drag) + pressureForce(c, m, mbc, vel, t.buoy_no_drag, t.buoy_only_drag);
            }
        }

        for (const SimScrewprop& sp : screwprops_)
        {
            if (sp.prop < 0 || sp.back < 0 || sp.top < 0) continue;
            if (!hasWater || nodes_[sp.prop].pos.y > waterY) continue;
            V3 dir = norm(nodes_[sp.back].pos - nodes_[sp.prop].pos);
            V3 rudaxis = norm(nodes_[sp.prop].pos - nodes_[sp.top].pos);
            if (dot(dir, dir) < 0.5f || dot(rudaxis, rudaxis) < 0.5f) continue;
            if (controls.reverse || controls.brake > 0.1f) dir = dir * -1.0f;
            float thr = (controls.brake > 0.1f ? controls.brake : controls.throttle) * sp.power;
            V3 tdir = rotAxisAngle(dir, rudaxis, controls.rudder * 0.785398f);
            nodes_[sp.prop].force += tdir * thr;
        }

        for (AirbrakeRuntime& ab : airbrakes_)
        {
            ab.ratio = controls.airbrake;
            if (ab.ratio <= 0.001f || ab.def.ref < 0 || ab.def.nx < 0 || ab.def.ny < 0) continue;
            float alt = nodes_[ab.def.ref].pos.y;
            float ap = 101325.0f * std::pow(std::fmax(0.1f, 1.0f - 0.0065f * alt / 288.15f), 5.24947f);
            float rho = ap * 0.0000120896f;
            V3 wind = nodes_[ab.def.ref].vel * -1.0f;
            float wspeed = std::sqrt(dot(wind, wind));
            V3 drag = wind * (1.2f * ab.area * std::sin(std::fabs(ab.ratio * ab.def.max_ang / 57.3f)) * 0.5f * rho * wspeed / 4.0f);
            nodes_[ab.def.ref].force += drag;
            nodes_[ab.def.nx].force += drag;
            nodes_[ab.def.ny].force += drag;
            if (ab.def.nadd >= 0 && ab.def.nadd < (int)nodes_.size()) nodes_[ab.def.nadd].force += drag;
        }

        for (size_t i = 0; i < turbojets_.size(); i++)
        {
            TurbojetRuntime& tj = turbojets_[i];
            if (tj.def.front < 0 || tj.def.back < 0) continue;
            tj.timer += dt;
            V3 ax = nodes_[tj.def.front].pos - nodes_[tj.def.back].pos;
            float axlen = std::sqrt(dot(ax, ax));
            if (axlen < 1e-4f) { tj.failed = true; tj.rpm_pc = 0.0f; continue; }
            tj.axis = ax * (1.0f / axlen);
            if (std::fabs(tj.def.ref_len - axlen) > 0.35f) { tj.rpm_pc = 0.0f; tj.failed = true; }

            float warmupfactor = 1.0f;
            if (tj.warmup)
            {
                warmupfactor = (tj.timer - tj.warmup_start) / 15.0f;
                if (warmupfactor >= 1.0f) { warmupfactor = 1.0f; tj.warmup = false; }
            }
            if (tj.rpm_pc < 0.0f) tj.rpm_pc = 0.0f;
            float torque = -tj.rpm_pc / 100.0f;
            if (tj.rpm_pc < 100.0f && !tj.failed && tj.ignition)
                torque += (0.2f + controls.aero_throttle * 0.8f) * warmupfactor;
            tj.rpm_pc = std::fmax(0.0f, tj.rpm_pc + dt * torque * 30.0f);

            float enginethrust = 0.0f;
            if (!tj.failed && tj.ignition)
            {
                enginethrust = tj.def.dry_thrust * tj.rpm_pc / 100.0f;
                tj.afterburner = (tj.def.wet_thrust > 0.0f && controls.aero_throttle > 0.95f && tj.rpm_pc > 80.0f);
                if (tj.afterburner) enginethrust += (tj.def.wet_thrust - tj.def.dry_thrust);
            }
            else tj.afterburner = false;

            tj.reverse = (controls.reverser && tj.def.reversible);
            V3 thrVec = tj.axis * (enginethrust * 1000.0f);
            if (tj.reverse) nodes_[tj.def.back].force -= thrVec;
            else nodes_[tj.def.back].force += thrVec;
            tj.exhaust_vel = enginethrust * 5.6f / tj.area;
        }

        static const float kTwistMap[5] = {2.0f, 6.0f, 10.0f, 19.0f, 32.0f};
        for (AeroPropRuntime& ap : aeroprops_)
        {
            if (ap.def.ref < 0 || ap.def.axis < 0) continue;
            ap.timer += dt;
            float alt = nodes_[ap.def.ref].pos.y;
            float airp = 101325.0f * std::pow(std::fmax(0.1f, 1.0f - 0.0065f * alt / 288.15f), 5.24947f);
            float airdensity = airp * 0.0000120896f;
            ap.reverse = controls.reverser;

            float warmupfactor = 1.0f;
            if (ap.warmup)
            {
                warmupfactor = (ap.timer - ap.warmup_start) / 14.0f;
                if (warmupfactor >= 1.0f) { warmupfactor = 1.0f; ap.warmup = false; }
            }

            if (ap.use_blades)
            {
                int nb = ap.def.num_blades;
                float velacc = 0.0f; V3 avg{0, 0, 0};
                for (int bi = 0; bi < nb; bi++)
                {
                    int ti = ap.def.tips[bi];
                    V3 dv = nodes_[ti].vel - nodes_[ap.def.ref].vel;
                    velacc += std::sqrt(dot(dv, dv));
                    avg += nodes_[ti].pos;
                }
                avg = avg * (1.0f / (float)nb);
                ap.rpm = (velacc / (float)nb) * 9.5492965f / ap.radius;
                V3 dAvg = avg - nodes_[ap.def.ref].pos;
                float failLim = std::fmax(0.45f, ap.radius * 0.35f);
                if (dot(dAvg, dAvg) > failLim * failLim && ap.timer > 0.25f) ap.failed = true;

                float revpenalty = ap.reverse ? 0.5f : 1.0f;
                float enginepower = (!ap.failed && ap.ignition) ? (0.0575f + controls.aero_throttle * revpenalty * 0.9425f) * ap.def.power_kw * warmupfactor : 0.0f;
                float enginecouple = 9549.3f * enginepower / std::fmax(10.0f, ap.rpm);
                ap.indicated_torque = enginecouple;

                if (ap.def.couple >= 0 && ap.def.couple < (int)nodes_.size())
                {
                    V3 along = nodes_[ap.def.ref].pos - nodes_[ap.def.axis].pos;
                    V3 orth = nodes_[ap.def.ref].pos - nodes_[ap.def.couple].pos;
                    float al2 = dot(along, along);
                    if (al2 > 1e-6f) orth -= along * (dot(orth, along) / al2);
                    V3 cdir = norm(cross(orth, along));
                    nodes_[ap.def.couple].force += cdir * (enginecouple / ap.torquedist);
                }

                float tipforce = (enginecouple / ap.radius) / (float)nb;
                const float pitchspeed = 5.0f, regspeed = 1010.0f;
                if (ap.def.is_piston && ap.def.pitch > 0.0f) ap.pitch = ap.def.pitch;
                else if (!ap.reverse)
                {
                    if (controls.aero_throttle < 0.01f)
                    {
                        if (ap.pitch > 0.0f && ap.rpm < regspeed * 1.4f) ap.pitch -= pitchspeed * dt;
                        if (ap.rpm > regspeed * 1.4f) ap.pitch += pitchspeed * dt;
                    }
                    else
                    {
                        float dp = std::fmax(-pitchspeed, std::fmin(pitchspeed, ap.rpm - regspeed));
                        if (!(dp < 0.0f && ap.pitch < 0.0f) && !(dp > 0.0f && ap.pitch > 45.0f)) ap.pitch += dp * dt;
                    }
                }
                else
                {
                    if (ap.rpm < regspeed * 1.1f) ap.pitch += (ap.pitch < -4.0f ? pitchspeed : -pitchspeed) * dt;
                    if (ap.rpm > regspeed * 1.11f) ap.pitch -= pitchspeed * dt;
                }
                if (!ap.failed) ap.axis = norm(nodes_[ap.def.ref].pos - nodes_[ap.def.axis].pos);

                float estrotenergy = 0.5f * (float)nb * nodes_[ap.def.tips[0]].mass * ap.radius * ap.radius * (ap.rpm / 9.5492965f) * (ap.rpm / 9.5492965f);
                const SimAirfoil& af = (ap.airfoil_idx >= 0 && ap.airfoil_idx < (int)airfoils_.size()) ? airfoils_[ap.airfoil_idx] : default_airfoil_;
                float totthrust = 0.0f, tottorque = 0.0f;
                const float bladewidth = 0.4f;
                for (int bi = 0; bi < nb; bi++)
                {
                    int ti = ap.def.tips[bi];
                    if (!ap.failed && ap.ignition)
                    {
                        V3 spanv = norm(nodes_[ti].pos - nodes_[ap.def.ref].pos);
                        V3 refchordv = cross(ap.axis, spanv) * -1.0f;
                        V3 tipf = refchordv * -1.0f;
                        V3 totaltipforce = tipf * (tipforce - ap.rpm / 10.0f);
                        for (int j = 0; j < 5; j++)
                        {
                            float proport = ((float)j + 0.5f) / 6.0f;
                            V3 wind = (nodes_[ti].vel * (1.0f - proport) + nodes_[ap.def.ref].vel * proport) * -1.0f;
                            float wspeed = std::sqrt(dot(wind, wind));
                            V3 liftv = norm(cross(spanv, wind * -1.0f));
                            V3 chordv = rotAxisAngle(refchordv, spanv, (ap.pitch + kTwistMap[j] - 7.0f) * 3.14159265f / 180.0f);
                            V3 normv = norm(cross(chordv, spanv));
                            V3 pwind = wind - spanv * dot(wind, spanv);
                            float cw = dot(chordv, pwind);
                            float cl0 = std::sqrt(dot(chordv, chordv)) * std::sqrt(dot(pwind, pwind));
                            float cosA = (cl0 > 1e-6f) ? std::fmax(-1.0f, std::fmin(1.0f, cw / cl0)) : 1.0f;
                            float aoa = std::acos(cosA) * 57.29578f;
                            if (dot(cross(chordv, pwind), spanv) > 0.0f) aoa = -aoa;

                            float cz, cx, cm;
                            af.getParams(aoa, 1.0f, 0.0f, cz, cx, cm);
                            float s = ap.radius * bladewidth / 6.0f;
                            V3 eforce = wind * ((4.0f * cx + cx * cx / (3.14159f * ap.radius / bladewidth)) * 0.5f * airdensity * wspeed * s);
                            float lift = cz * 0.5f * airdensity * wspeed * wspeed * s;
                            eforce += liftv * lift;
                            totthrust += dot(eforce, ap.axis);
                            nodes_[ap.def.ref].force += eforce * proport;
                            totaltipforce += eforce * (1.0f - proport);
                        }
                        tottorque += dot(tipf, totaltipforce) * ap.radius;
                        float cf = 0.0f;
                        if (ap.rpm > 100.0f)
                            cf = std::fmax(-1000.0f, std::fmin(1000.0f, (float)((ap.rotenergy - (double)estrotenergy) / ((double)nb * (double)ap.radius * (double)dt * (double)ap.rpm / 9.5492965))));
                        nodes_[ti].force += totaltipforce + tipf * cf;
                    }
                    else
                    {
                        float refSpd = std::sqrt(dot(nodes_[ap.def.ref].vel, nodes_[ap.def.ref].vel));
                        if (refSpd > 0.01f)
                        {
                            V3 wind = nodes_[ti].vel * -1.0f;
                            float wspeed = (std::sqrt(dot(wind, wind)) / 15.0f) / (refSpd / 2.0f);
                            nodes_[ti].force += wind * (airdensity * wspeed);
                        }
                    }
                }
                ap.rotenergy += (double)tottorque * (double)dt * (double)ap.rpm / 9.5492965;
                float speed = std::sqrt(dot(nodes_[ap.def.ref].vel, nodes_[ap.def.ref].vel));
                float proparea = 3.14159f * ap.radius * ap.radius;
                float thrsign = 1.0f;
                if (totthrust < 0.0f) { thrsign = -0.1f; totthrust = -totthrust; }
                ap.propwash = ap.failed ? 0.0f : std::fmax(0.0f, thrsign * std::sqrt(totthrust / (0.5f * airdensity * proparea) + speed * speed) - speed);
            }
            else
            {
                ap.axis = norm(nodes_[ap.def.ref].pos - nodes_[ap.def.axis].pos);
                float tgtRpm = ap.ignition ? (350.0f + controls.aero_throttle * 700.0f) * warmupfactor : 0.0f;
                ap.rpm += (tgtRpm - ap.rpm) * std::fmin(1.0f, dt * 1.5f);
                float sp = std::fmax(14.0f, std::fabs(dot(nodes_[ap.def.ref].vel, ap.axis)));
                float thr = ap.ignition ? (controls.aero_throttle * (ap.rpm / 1050.0f) * ap.def.power_kw * 1000.0f * 0.78f / sp) * (airdensity / 1.225f) : 0.0f;
                if (ap.reverse && !ap.def.is_piston) thr = -thr * 0.35f;
                V3 f = ap.axis * (thr * 0.5f);
                nodes_[ap.def.ref].force += f; nodes_[ap.def.axis].force += f;
                ap.propwash = ap.ignition ? (15.0f * controls.aero_throttle) : 0.0f;
            }
        }

        if (!wings_.empty())
        {
            float flapAng = kFlapAngles[std::max(0, std::min(5, controls.flap_step))];
            for (WingRuntime& wr : wings_)
            {
                const SimWing& w = wr.def;
                V3 vx = nodes_[w.n[1]].pos - nodes_[w.n[0]].pos;
                V3 vzl = nodes_[w.n[4]].pos - nodes_[w.n[0]].pos;
                V3 vzr = nodes_[w.n[5]].pos - nodes_[w.n[1]].pos;
                V3 cxL = cross(vx, vzl), cxR = cross(vx, vzr);
                if (wr.breakable) wr.broken = wr.broken || (dot(cxL, cxL) > wr.sref) || (dot(cxR, cxR) > wr.sref);
                else wr.broken = (dot(cxL, cxL) > wr.sref) || (dot(cxR, cxR) > wr.sref);

                float ctrl = 0.0f;
                switch (w.control)
                {
                case 'a': ctrl = controls.aileron; break;
                case 'b': ctrl = -controls.aileron; break;
                case 'f': ctrl = flapAng; break;
                case 'e': case 'S': case 'T': ctrl = controls.elevator; break;
                case 'r': ctrl = controls.rudder; break;
                case 'c': case 'V': ctrl = (controls.aileron + controls.elevator) * 0.5f; break;
                case 'd': case 'U': ctrl = (-controls.aileron + controls.elevator) * 0.5f; break;
                case 'g': ctrl = (controls.aileron + flapAng) * 0.5f; break;
                case 'h': ctrl = (-controls.aileron + flapAng) * 0.5f; break;
                case 'i': ctrl = (-controls.elevator + controls.rudder) * 0.5f; break;
                case 'j': ctrl = (controls.elevator + controls.rudder) * 0.5f; break;
                default: break;
                }
                ctrl = std::fmax(-1.0f, std::fmin(1.0f, ctrl));
                wr.deflection = (ctrl < 0.0f) ? (-ctrl * w.min_def) : (ctrl * w.max_def);
                if (wr.broken) continue;

                V3 wind = (nodes_[w.n[0]].vel + nodes_[w.n[1]].vel) * -0.5f;
                for (const auto& ws : wr.washes)
                    if (ws.first >= 0 && ws.first < (int)aeroprops_.size())
                        wind -= aeroprops_[ws.first].axis * (0.5f * ws.second * aeroprops_[ws.first].propwash);
                float wspeed = std::sqrt(dot(wind, wind));
                if (wspeed < 0.05f) continue;

                V3 chordv = ((nodes_[w.n[4]].pos - nodes_[w.n[0]].pos) + (nodes_[w.n[5]].pos - nodes_[w.n[1]].pos)) * 0.5f;
                V3 spanv  = ((nodes_[w.n[1]].pos - nodes_[w.n[0]].pos) + (nodes_[w.n[5]].pos - nodes_[w.n[4]].pos)) * 0.5f;
                float chord = std::sqrt(dot(chordv, chordv));
                float span  = std::sqrt(dot(spanv, spanv));
                if (chord < 0.05f || span < 0.05f) continue;
                float s = span * chord;

                V3 liftv = cross(spanv, wind * -1.0f);
                V3 normv = norm(cross(chordv, spanv));
                V3 spanU = spanv * (1.0f / span);
                V3 pwind = wind - spanU * dot(wind, spanU);
                float pLen = std::sqrt(dot(pwind, pwind));
                float aoa = 0.0f;
                if (pLen > 1e-5f)
                {
                    float cs = std::fmax(-1.0f, std::fmin(1.0f, dot(chordv, pwind) / (chord * pLen)));
                    aoa = std::acos(cs) * 57.29578f;
                    if (dot(cross(chordv, pwind), spanv) > 0.0f) aoa = -aoa;
                }
                wr.aoa = aoa;

                const SimAirfoil& af = (w.airfoil_idx >= 0 && w.airfoil_idx < (int)airfoils_.size()) ? airfoils_[w.airfoil_idx] : default_airfoil_;
                float cz = 0, cx = 0, cm = 0;
                if (wr.is_stabilator) af.getParams(aoa - wr.deflection, w.chord_point, 0.0f, cz, cx, cm);
                else af.getParams(aoa, w.chord_point, wr.deflection, cz, cx, cm);

                float alt = nodes_[w.n[0]].pos.y;
                float ap = 101325.0f * std::pow(std::fmax(0.1f, 1.0f - 0.0065f * alt / 288.15f), 5.24947f);
                float rho = ap * 0.0000120896f;

                V3 wforce = wind * (cx * 0.5f * rho * wspeed * s);
                if (wr.use_id && wr.id_span > 0.1f)
                {
                    V3 idf = wind * (cx * cx * 0.25f * rho * wspeed * wr.id_area * wr.id_area / (3.14159f * wr.id_span * wr.id_span));
                    if (wr.id_left) { nodes_[w.n[6]].force += idf; nodes_[w.n[4]].force += idf; }
                    else            { nodes_[w.n[7]].force += idf; nodes_[w.n[5]].force += idf; }
                }
                wforce += liftv * (cz * 0.5f * rho * wspeed * chord);
                float moment = -cm * 0.5f * rho * wspeed * wspeed * s;
                V3 f1 = wforce * (w.efficacy * 0.75f / 4.0f) + normv * (w.efficacy * moment / (4.0f * 0.25f));
                V3 f2 = wforce * (w.efficacy * 0.25f / 4.0f) - normv * (w.efficacy * moment / (4.0f * 0.75f));

                for (int k = 0; k < 4; k++) nodes_[w.n[k]].force += f1;
                for (int k = 4; k < 8; k++) nodes_[w.n[k]].force += f2;
            }
        }
    }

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
    bool anyBuoyCabs() const
    {
        for (const auto& t : submesh_tris_)
            if (t.buoyant || t.buoy_no_drag || t.buoy_only_drag) return true;
        return false;
    }

    V3 computeFuseDrag() const
    {
        V3 wind = nodes_[fusedrag_front_].vel * -1.0f;
        float wspeed = std::sqrt(dot(wind, wind));
        if (wspeed < 0.05f || nodes_.empty()) return {0, 0, 0};
        int bi = fusedrag_front_;
        V3 axis = nodes_[fusedrag_front_].pos - nodes_[bi].pos;
        float alen = std::sqrt(dot(axis, axis));
        float s = alen * fusedrag_width_;
        float aoa = 0.0f;
        if (alen > 1e-4f)
        {
            float cs = std::fmax(-1.0f, std::fmin(1.0f, dot(axis, wind) / (alen * wspeed)));
            aoa = std::acos(cs) * 57.29578f;
        }
        const SimAirfoil& af = (fusedrag_airfoil_idx_ >= 0 && fusedrag_airfoil_idx_ < (int)airfoils_.size()) ? airfoils_[fusedrag_airfoil_idx_] : default_airfoil_;
        float cz = 0, cx = 0, cm = 0;
        af.getParams(aoa, 1.0f, 0.0f, cz, cx, cm);
        float alt = nodes_[fusedrag_front_].pos.y;
        float ap = 101325.0f * std::pow(std::fmax(0.1f, 1.0f - 0.0065f * alt / 288.15f), 5.24947f);
        float rho = ap * 0.0000120896f;
        return wind * (((cx * s + fusedrag_width_ * fusedrag_width_ * 0.5f) * 0.5f * rho * wspeed) / (float)nodes_.size());
    }

    float step_tyre_slip_ = 0.0f, tyre_slip_avg_ = 0.0f, pending_creak_ = 0.0f, pending_break_ = 0.0f, rack_bias_ = 0.0f;
    float hydro_aileron_ = 0.0f, hydro_rudder_ = 0.0f, hydro_elevator_ = 0.0f;
    float stab_ratio_ = 0.0f, stab_sleep_ = 0.0f; int stab_req_ = 0; bool has_active_shocks_ = false;
    std::vector<V3> rest_pos_; std::vector<float> rest_L_;
    struct CineTrack { int node_idx = -1; int nodes[8]; float lf = 0, lu = 0, lr = 0; int prio = 0; };
    std::vector<SimCamera> cameras_;
    std::string tacho_mat_, speedo_mat_;
    int extcam_mode_ = 0, extcam_node_ = -1, cc_autobrake_ = 0, pending_detach_grp_ = 0;
    bool has_cc_ = false, cc_active_ = false, has_sl_ = false, has_fusedrag_ = false;
    float cc_min_speed_ = 0.0f, cc_target_ = 0.0f, max_speed_ms_ = 0.0f, fusedrag_k_ = 0.0f, collision_range_ = 0.02f;
    int fusedrag_front_ = -1, fusedrag_back_ = -1, fusedrag_airfoil_idx_ = -1;
    float fusedrag_width_ = 0.0f; std::string fusedrag_airfoil_name_;
    std::vector<WingRuntime> wings_; std::vector<AirbrakeRuntime> airbrakes_; std::vector<AeroPropRuntime> aeroprops_;
    std::vector<TurbojetRuntime> turbojets_; std::vector<SimScrewprop> screwprops_;
    std::vector<SimAirfoil> airfoils_; SimAirfoil default_airfoil_;
    std::vector<std::vector<int>> cam_rails_, col_boxes_;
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
        float maxF = std::fmin(std::fmax(2000.0f, total_mass_ * 28.0f * g.power), std::fmax(400.0f, n.mass * 1600.0f * g.power));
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
            if (w.detached) continue;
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

    void contact(N& n, V3 normal, float penetration, float dt, const GroundModel& gm, Obstacle* dyn = nullptr, V3 surf_vel = V3{0, 0, 0})
    {
        const V3 rvel = n.vel - surf_vel;
        const float Vnormal = dot(rvel, normal);
        const float Fnormal = dot(n.force, normal);
        V3 f{0.0f, 0.0f, 0.0f};

        if (gm.solid_ground_level != 0.0f && penetration >= 0.0f)
        {
            float Vsq = dot(rvel, rvel);
            float m = gm.flow_consistency_index * std::pow(std::fmax(1e-6f, Vsq), (gm.flow_behavior_index - 1.0f) * 0.5f);
            V3 Fdrag = rvel * (-m * 0.1f);
            if (gm.drag_anisotropy < 1.0f && Vnormal > 0.0f)
            {
                float da = (Vsq > gm.va * gm.va) ? 1.0f : (Vsq / std::fmax(1e-5f, gm.va * gm.va));
                Fdrag += normal * (Vnormal * m * (1.0f - gm.drag_anisotropy) * da);
            }
            f += Fdrag;
            float Fbuoy = gm.fluid_density * penetration * (-GRAVITY) * 0.01f;
            if (gm.flow_behavior_index < 1.0f && Vnormal >= 0.0f && Fnormal < 0.0f && Fbuoy > -Fnormal)
                Fbuoy = -Fnormal;
            f += normal * Fbuoy;
        }

        if (penetration >= gm.solid_ground_level)
        {
            float Freaction = -Fnormal;
            if (Vnormal < 0.0f)
            {
                float effPen = std::fmin(penetration - gm.solid_ground_level, 0.08f);
                Freaction -= (0.8f * Vnormal - 0.2f * effPen / dt) * n.mass / dt;
                Freaction = std::fmin(Freaction, n.mass * 380.0f / dt);
            }
            if (Freaction > 0.0f)
            {
                V3 slipf = n.force - normal * Fnormal;
                V3 slip = rvel - normal * Vnormal;
                float slipv = std::sqrt(dot(slip, slip));
                if (slipv > 1e-9f) slip = slip * (1.0f / slipv); else slip = V3{0, 0, 0};
                const float G = Freaction * gm.strength * n.friction;
                const float msG = gm.ms * G;
                if (slipv < gm.va && G > 0.0f && dot(slipf, slipf) <= msG * msG)
                {
                    float ff = -msG * (1.0f - std::exp(-slipv / gm.va));
                    f += normal * Freaction + slip * ff - slipf;
                }
                else
                {
                    float g = gm.mc + (gm.ms - gm.mc) * std::exp(-std::pow(slipv / gm.vs, gm.alpha));
                    float ff = -(g + std::fmin(gm.t2 * slipv, 5.0f)) * G;
                    f += normal * Freaction + slip * ff;
                }
                if (n.tyre) step_tyre_slip_ = std::fmax(step_tyre_slip_, slipv);
            }
        }
        n.force += f;
        if (dyn)
        {
            dyn->fx -= f.x;
            dyn->fy -= f.y;
            dyn->fz -= f.z;
        }
    }

    void staticMeshContact(N& n, float dt, const GroundModel& gm)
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
            if (n.pos.y < t.minY - 0.12f || n.pos.y > t.maxY + 0.05f) continue;
            if (n.pos.x < t.minX - 0.12f || n.pos.x > t.maxX + 0.12f) continue;
            if (n.pos.z < t.minZ - 0.12f || n.pos.z > t.maxZ + 0.12f) continue;
            V3 q = closestPointTri(n.pos, t.a, t.b, t.c);
            V3 diff = n.pos - q;
            float d2 = dot(diff, diff);
            if (d2 > 0.10f * 0.10f) continue;
            float sd = dot(diff, t.n);
            if (sd < 0.0f && sd > -0.10f)
            {
                float pen = -sd;
                if (!hit || pen < bestPen) { hit = true; bestPen = pen; bestNorm = t.n; }
            }
        }
        if (hit) contact(n, bestNorm, bestPen, dt, gm);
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
                if (o.dynamic) contact(n, nrm, pen, dt, ground, &o, V3{o.vx, o.vy, o.vz});
                else contact(n, nrm, pen, dt, ground);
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
            contact(n, nrm, pen, dt, ground);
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
        float width = hi - lo;
        if (!wings_.empty()) width = std::fmin(width, 3.2f);
        float area = 0.8f * width * (yhi - ylo);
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
            engReady = eng_.running() && eng_.contact();
            crankfactor = eng_.crankFactor();
        }
        for (CmdState& cs : cmd_states_) cs.move_lock = false;

        for (int k = 1; k <= 96; k++) { float rate = (cmd_key_input_[k] > cmd_inertia_val_[k]) ? 4.5f : 6.0f; float d = cmd_key_input_[k] - cmd_inertia_val_[k]; if (std::fabs(d) <= rate * dt) cmd_inertia_val_[k] = cmd_key_input_[k]; else cmd_inertia_val_[k] += (d > 0 ? 1.0f : -1.0f) * rate * dt; cmd_key_val_[k] = cmd_inertia_val_[k]; }

        for (size_t ti = 0; ti < triggers_.size(); ti++)
        {
            TrigState& tr = triggers_[ti];
            if (tr.timer > 0.0f) tr.timer = std::fmax(0.0f, tr.timer - dt);
            if (tr.disabled || tr.def.n1 < 0 || tr.def.n2 < 0 || tr.def.refL < 1e-4f) continue;
            V3 d = nodes_[tr.def.n1].pos - nodes_[tr.def.n2].pos;
            float difftoL = std::sqrt(dot(d, d)) - tr.def.refL;
            float sLim = -tr.def.short_limit * tr.def.refL, lLim = tr.def.long_limit * tr.def.refL;
            bool pastS = (difftoL < sLim), pastL = (difftoL > lLim);
            bool cont = (tr.def.opts & SimTrigger::O_CONTINUOUS) != 0;

            if (pastS || pastL)
            {
                if (tr.def.opts & SimTrigger::O_TRIG_BLOCK)
                {
                    for (size_t k = ti + 1; k < triggers_.size() && k <= ti + (size_t)std::max(0, tr.def.short_action); k++)
                        triggers_[k].disabled = true;
                }
                else if (tr.def.opts & SimTrigger::O_INV_TRIG_BLOCK)
                {
                    for (size_t k = ti + 1; k < triggers_.size() && k <= ti + (size_t)std::max(0, tr.def.long_action); k++)
                        triggers_[k].disabled = false;
                }
                else if (tr.def.opts & SimTrigger::O_CMD_BLOCKER)
                {
                    if (tr.def.short_action >= 1 && tr.def.short_action <= 96) cmd_key_blocked_[tr.def.short_action] = false;
                }
                else if (tr.def.opts & SimTrigger::O_CMD_SWITCH)
                {
                    if (tr.timer <= 0.0f)
                    {
                        for (size_t k = 0; k < triggers_.size(); k++)
                        {
                            if (k == ti) continue;
                            auto& o = triggers_[k].def;
                            if ((o.short_action == tr.def.short_action && o.long_action == tr.def.long_action) ||
                                (o.short_action == tr.def.long_action  && o.long_action == tr.def.short_action))
                                std::swap(o.short_action, o.long_action);
                        }
                        tr.timer = tr.def.boundary_timer;
                    }
                }
                else if (tr.def.opts & SimTrigger::O_ENGINE_TRIG)
                {
                    float val = pastL ? 1.0f : (cont ? 0.0f : 1.0f);
                    if (tr.def.long_action == 2 && has_eng_) eng_.setAcc(val);
                    else if (tr.def.long_action == 1) brake_in_ = val;
                    else if (tr.def.long_action == 4 && !tr.prev_long && has_eng_) eng_.shift(1);
                    else if (tr.def.long_action == 5 && !tr.prev_short && has_eng_) eng_.shift(-1);
                }
                else
                {
                    int act = pastL ? tr.def.long_action : tr.def.short_action;
                    if (act >= 1 && act <= 96 && !cmd_key_blocked_[act])
                        cmd_key_val_[act] = (cont && pastS) ? 0.0f : std::fmax(cmd_key_val_[act], 1.0f);
                }
                tr.prev_short = pastS; tr.prev_long = pastL;
            }
            else
            {
                if (cont && tr.def.long_limit > tr.def.short_limit)
                {
                    float pct = difftoL / tr.def.refL;
                    float tv = std::fmax(0.0f, std::fmin(1.0f, (pct - tr.def.short_limit) / (tr.def.long_limit - tr.def.short_limit)));
                    if (tr.def.opts & SimTrigger::O_ENGINE_TRIG)
                    {
                        if (tr.def.long_action == 2 && has_eng_) eng_.setAcc(tv);
                        else if (tr.def.long_action == 1) brake_in_ = tv;
                    }
                    else
                    {
                        if (tr.def.short_action >= 1 && tr.def.short_action <= 96) cmd_key_val_[tr.def.short_action] = std::fmax(cmd_key_val_[tr.def.short_action], tv);
                        if (tr.def.long_action >= 1 && tr.def.long_action <= 96)  cmd_key_val_[tr.def.long_action]  = std::fmax(cmd_key_val_[tr.def.long_action], tv);
                    }
                }
                else if (tr.def.opts & SimTrigger::O_TRIG_BLOCK)
                {
                    for (size_t k = ti + 1; k < triggers_.size() && k <= ti + (size_t)std::max(0, tr.def.long_action); k++)
                        triggers_[k].disabled = false;
                }
                else if (tr.def.opts & SimTrigger::O_INV_TRIG_BLOCK)
                {
                    for (size_t k = ti + 1; k < triggers_.size() && k <= ti + (size_t)std::max(0, tr.def.short_action); k++)
                        triggers_[k].disabled = true;
                }
                else if (tr.def.opts & SimTrigger::O_CMD_BLOCKER)
                {
                    if (tr.def.short_action >= 1 && tr.def.short_action <= 96) cmd_key_blocked_[tr.def.short_action] = true;
                }
                else if (tr.def.opts & SimTrigger::O_CMD_SWITCH) tr.timer = 0.0f;
                tr.prev_short = false; tr.prev_long = false;
            }
        }

        for (int k = 1; k <= 96; k++)
        {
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
        float effThr = controls.throttle;
        if (cc_active_)
        {
            if (controls.brake > 0.05f || controls.handbrake || clutch_in_ > 0.25f || controls.reverse || controls.neutral)
                cc_active_ = false;
            else if (controls.throttle < 0.05f)
            {
                float err = cc_target_ - wheel_speed_;
                effThr = std::fmax(0.0f, std::fmin(1.0f, err * 0.35f + 0.18f));
            }
        }
        if (has_sl_ && max_speed_ms_ > 0.5f && wheel_speed_ > max_speed_ms_)
            effThr = 0.0f;
        ramp(acc_, effThr, 4.0f, 8.0f);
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
            w.avg_speed = w.avg_speed * 0.90f + w.speed * 0.10f;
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
    struct TrigState { SimTrigger def; bool disabled = false, prev_short = false, prev_long = false; float timer = 0.0f; };
    std::vector<RotState> rotators_;
    std::vector<SimAnimator> animators_;
    std::vector<TrigState> triggers_;
    std::vector<SimCommandKeyPair> cmd_pairs_;
    float cmd_key_input_[97] = {0}, cmd_key_val_[97] = {0}, cmd_inertia_val_[97] = {0};
    int air_intake_node_ = 0; bool water_contact_ = false; int spawn_settle_ticks_ = 0;
    bool cmd_key_blocked_[97] = {false};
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
    std::vector<uint8_t> node_contacted_;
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
    int orig_first_wheel_node_ = -1, orig_anim_key_count_ = -1;
    float orig_aero_rpm_ = 0.0f;
    std::vector<uint8_t> orig_anim_bits_;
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
#ifdef ROR_USE_ORIG_PHYSICS
    if (A.usingOrig() && B.usingOrig()) return; // handled by RoR::ResolveInterActorCollisions
#endif
    const float rad = std::fmax(0.28f, std::fmax(A.collisionRange(), B.collisionRange()));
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
        const float r2 = (rad + 0.90f) * (rad + 0.90f);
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
                    if (cache.pairs.size() >= 1024) break;
                }
            }
            if (cache.pairs.size() >= 1024) break;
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

    auto collideBoxes = [&](RigSim& BoxOwner, RigSim& NodeOwner) {
        auto& nB = BoxOwner.nodesMut();
        auto& nN = NodeOwner.nodesMut();
        for (const auto& box : BoxOwner.colBoxes())
        {
            if (box.empty()) continue;
            float x0 = 1e9f, y0 = 1e9f, z0 = 1e9f, x1 = -1e9f, y1 = -1e9f, z1 = -1e9f;
            V3 bvel{0, 0, 0}; int cnt = 0;
            for (int bi : box)
            {
                if (bi < 0 || bi >= (int)nB.size()) continue;
                const auto& bn = nB[bi];
                x0 = std::fmin(x0, bn.pos.x); x1 = std::fmax(x1, bn.pos.x);
                y0 = std::fmin(y0, bn.pos.y); y1 = std::fmax(y1, bn.pos.y);
                z0 = std::fmin(z0, bn.pos.z); z1 = std::fmax(z1, bn.pos.z);
                bvel += bn.vel; cnt++;
            }
            if (cnt == 0) continue;
            bvel = bvel * (1.0f / (float)cnt);
            if (x1 < NodeOwner.minX || x0 > NodeOwner.maxX || y1 < NodeOwner.minY || y0 > NodeOwner.maxY || z1 < NodeOwner.minZ || z0 > NodeOwner.maxZ) continue;
            int repNode = box[0];
            if (repNode < 0 || repNode >= (int)nB.size()) continue;
            for (auto& nd : nN)
            {
                if (nd.immovable) continue;
                if (nd.pos.x <= x0 || nd.pos.x >= x1 || nd.pos.y <= y0 || nd.pos.y >= y1 || nd.pos.z <= z0 || nd.pos.z >= z1) continue;
                float px0 = nd.pos.x - x0, px1 = x1 - nd.pos.x;
                float py0 = nd.pos.y - y0, py1 = y1 - nd.pos.y;
                float pz0 = nd.pos.z - z0, pz1 = z1 - nd.pos.z;
                float pen = px0; V3 nrm{-1, 0, 0};
                if (px1 < pen) { pen = px1; nrm = {1, 0, 0}; }
                if (py0 < pen) { pen = py0; nrm = {0, -1, 0}; }
                if (py1 < pen) { pen = py1; nrm = {0, 1, 0}; }
                if (pz0 < pen) { pen = pz0; nrm = {0, 0, -1}; }
                if (pz1 < pen) { pen = pz1; nrm = {0, 0, 1}; }
                V3 rv = nd.vel - bvel;
                float fn = pen * 2200.0f * nd.mass - dot(rv, nrm) * 14.0f * nd.mass;
                if (fn > 0.0f)
                {
                    V3 fc = nrm * std::fmin(fn, nd.mass * 1500.0f);
                    nd.force += fc;
                    nB[repNode].force -= fc;
                }
            }
        }
    };
    if (!A.colBoxes().empty()) collideBoxes(A, B);
    if (!B.colBoxes().empty()) collideBoxes(B, A);

    auto collideCabs = [&](RigSim& CabOwner, RigSim& NodeOwner) {
        auto& nC = CabOwner.nodesMut(); auto& nN = NodeOwner.nodesMut();
        V3 cabCtr{(CabOwner.minX + CabOwner.maxX) * 0.5f, (CabOwner.minY + CabOwner.maxY) * 0.5f, (CabOwner.minZ + CabOwner.maxZ) * 0.5f};
        for (const auto& tr : CabOwner.submeshTris())
        {
            if (!tr.contact || tr.n0 < 0 || tr.n1 < 0 || tr.n2 < 0) continue;
            if (tr.n0 >= (int)nC.size() || tr.n1 >= (int)nC.size() || tr.n2 >= (int)nC.size()) continue;
            const V3& a = nC[tr.n0].pos; const V3& b = nC[tr.n1].pos; const V3& c = nC[tr.n2].pos;
            float tx0 = std::fmin(a.x, std::fmin(b.x, c.x)) - 0.25f, tx1 = std::fmax(a.x, std::fmax(b.x, c.x)) + 0.25f;
            float ty0 = std::fmin(a.y, std::fmin(b.y, c.y)) - 0.25f, ty1 = std::fmax(a.y, std::fmax(b.y, c.y)) + 0.25f;
            float tz0 = std::fmin(a.z, std::fmin(b.z, c.z)) - 0.25f, tz1 = std::fmax(a.z, std::fmax(b.z, c.z)) + 0.25f;
            if (tx1 < NodeOwner.minX || tx0 > NodeOwner.maxX || ty1 < NodeOwner.minY || ty0 > NodeOwner.maxY || tz1 < NodeOwner.minZ || tz0 > NodeOwner.maxZ) continue;
            V3 ab = b - a, ac = c - a, cr = cross(ab, ac);
            float crl = std::sqrt(dot(cr, cr));
            if (crl < 1e-5f) continue;
            V3 nrm = cr * (1.0f / crl);
            V3 triCtr = (a + b + c) * (1.0f / 3.0f);
            if (dot(triCtr - cabCtr, nrm) < -0.02f) nrm = nrm * -1.0f;
            float d00 = dot(ab, ab), d01 = dot(ab, ac), d11 = dot(ac, ac), den = d00 * d11 - d01 * d01;
            if (std::fabs(den) < 1e-8f) continue;
            V3 triVel = (nC[tr.n0].vel + nC[tr.n1].vel + nC[tr.n2].vel) * (1.0f / 3.0f);
            for (auto& nd : nN)
            {
                if (nd.immovable || nd.no_ground_contact) continue;
                if (nd.pos.x < tx0 || nd.pos.x > tx1 || nd.pos.y < ty0 || nd.pos.y > ty1 || nd.pos.z < tz0 || nd.pos.z > tz1) continue;
                V3 ap = nd.pos - a;
                float dist = dot(ap, nrm);
                if (dist > 0.14f || dist < -0.22f) continue;
                V3 proj = ap - nrm * dist;
                float d20 = dot(proj, ab), d21 = dot(proj, ac);
                float u = (d11 * d20 - d01 * d21) / den, v = (d00 * d21 - d01 * d20) / den;
                if (u < -0.04f || v < -0.04f || (u + v) > 1.04f) continue;
                float w0 = std::fmax(0.0f, 1.0f - u - v), w1 = std::fmax(0.0f, u), w2 = std::fmax(0.0f, v);
                float ws = w0 + w1 + w2; if (ws > 1e-4f) { w0 /= ws; w1 /= ws; w2 /= ws; }
                float pen = 0.14f - dist;
                V3 rv = nd.vel - triVel;
                float vn = dot(rv, nrm);
                float fn = pen * 2200.0f * nd.mass - vn * 14.0f * nd.mass;
                if (fn <= 0.0f) continue;
                fn = std::fmin(fn, nd.mass * 1400.0f);
                V3 fc = nrm * fn;
                V3 vt = rv - nrm * vn;
                float vtl = std::sqrt(dot(vt, vt));
                if (vtl > 1e-5f) fc -= vt * (std::fmin(vtl * nd.mass * 30.0f, fn * 0.55f) / vtl);
                nd.force += fc;
                nC[tr.n0].force -= fc * w0; nC[tr.n1].force -= fc * w1; nC[tr.n2].force -= fc * w2;
            }
        }
    };
    if (!A.submeshTris().empty()) collideCabs(A, B);
    if (!B.submeshTris().empty()) collideCabs(B, A);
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
#ifdef ROR_USE_ORIG_PHYSICS
    if (actorIdx >= 0 && actorIdx < (int)sims.size() && sims[actorIdx] && sims[actorIdx]->usingOrig())
        return ror_orig::ToggleHooks(sims[actorIdx]->orig_.get(), -1);
#endif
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
#ifdef ROR_USE_ORIG_PHYSICS
    if (actorIdx >= 0 && actorIdx < (int)sims.size() && sims[actorIdx] && sims[actorIdx]->usingOrig())
        return ror_orig::ToggleTies(sims[actorIdx]->orig_.get(), -1);
#endif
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
#ifdef ROR_USE_ORIG_PHYSICS
    if (actorIdx >= 0 && actorIdx < (int)sims.size() && sims[actorIdx] && sims[actorIdx]->usingOrig())
        return ror_orig::ToggleRopes(sims[actorIdx]->orig_.get(), -1);
#endif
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
#ifdef ROR_USE_ORIG_PHYSICS
    ror_orig::StepInterActorPhysics();
#endif
    for (int i = 0; i < (int)sims.size(); i++)
    {
        RigSim& A = *sims[i];
#ifdef ROR_USE_ORIG_PHYSICS
        if (A.usingOrig()) continue;
#endif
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
