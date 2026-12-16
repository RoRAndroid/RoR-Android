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
    bool loaded = false;
    bool override_mass = false;
    float friction = 1.0f;
    float override_weight = 0;
    float minimass = 50.0f;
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
    bool hydro = false;
    bool hydro_dir = false;
    bool hydro_speed_coupled = false;
    float hydro_speed = 0;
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
        GEAR_NEUTRAL, GEAR_REVERSE, ROLL, PITCH
    };
    enum Mode {
        ROT_X = 1, ROT_Y = 2, ROT_Z = 4,
        OFF_X = 8, OFF_Y = 16, OFF_Z = 32
    };
    Src src = NONE;
    int mode = 0;
    float ratio = 1.0f;
    float lower = -1e9f, upper = 1e9f;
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
    std::vector<SimAnim> anims;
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
    bool has_axles = false;
    float brake_force = 30000.0f;
    float handbrake_force = 60000.0f;
    bool tc_on = false; float tc_ratio = 1.0f, tc_pulse_time = 1.0f / 2000.0f;
    bool alb_on = false; float alb_ratio = 1.0f, alb_minspeed = 0.5f, alb_pulse_time = 1.0f / 2000.0f;
    struct SimSoundSource { int node = 0; std::string template_name; };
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
    struct N { V3 pos, vel, force; float mass; bool tyre; float friction; std::string name; };
    struct B { int n1, n2; float k, d, L, ref; bool hydro, dir, speed; float hspeed;
              bool deformable = false, broken = false; float maxpos = 1e30f, maxneg = -1e30f, minmax = 1e30f, strength = 1e30f, plastic = 0; };
    struct W { int a1, a2, base, rays; float radius, mass; int prop; bool braked; float speed;
              int braking = 0, arm = -1, near_node = -1;
              float avg_speed = 0, last_retorque = 0, last_torque = 0, torque = 0, tc_coef = 1.0f, alb_coef = 1.0f; };

    EngineParams engine;
    GroundModel ground;
    Controls controls;
    DragMode drag_mode = DRAG_AREA;
    bool course = true;
    const TerrainField* terrain = nullptr;
    std::vector<Obstacle> obstacles;

    GrabPin active_grab;
    std::vector<GrabPin> pinned_grabs;

    float minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;

    void init(const RigModel& m, const TerrainField* terr = nullptr, float spawnX = 0.0f, float spawnZ = 0.0f)
    {
        terrain = terr;
        nodes_.clear(); beams_.clear(); wheels_.clear(); submesh_tris_.clear();
        cine_tracks_.clear();
        active_grab = GrabPin(); pinned_grabs.clear(); last_grab_force_ = 0.0f;
        total_mass_ = 0.0f;

        float shiftY = 0.0f;
        if (terrain && terrain->active)
        {
            float gy = terrain->sampleTop(spawnX, spawnZ, 40.0f);
            shiftY = gy + 0.08f;
        }

        for (const SimNode& s : m.nodes)
        {
            float nm = (std::isfinite(s.mass) && s.mass >= 0.5f) ? s.mass : 5.0f;
            nodes_.push_back(N{{s.x + spawnX, s.y + shiftY, s.z + spawnZ}, {0, 0, 0}, {0, 0, 0}, nm, s.tyre, s.friction, s.name});
            total_mass_ += nm;
        }
        if (total_mass_ < 100.0f) total_mass_ = 1000.0f;
        for (const SimBeam& b : m.beams)
            if (!b.is_virtual)
            {
                B nb{b.n1, b.n2, b.k, b.d, b.L, b.L, b.hydro, b.hydro_dir, b.hydro_speed_coupled, b.hydro_speed};
                if (b.deformable)
                {
                    nb.deformable = true;
                    nb.maxpos = b.deform; nb.maxneg = -b.deform;
                    nb.strength = b.strength; nb.plastic = b.plastic;
                    nb.minmax = std::fmin(b.deform, b.strength);
                }
                beams_.push_back(nb);
            }
        submesh_tris_ = m.submesh_tris;
        bool any_driven = false;
        for (const SimWheel& w : m.wheel_list) if (w.propulsion != 0) any_driven = true;
        for (const SimWheel& w : m.wheel_list)
        {
            W nw{w.axis1, w.axis2, w.base, w.rays, w.radius, w.mass,
                 any_driven ? w.propulsion : 1, w.braked, 0.0f};
            nw.braking = w.braking; nw.arm = w.arm;
            if (w.arm >= 0)
            {
                V3 d1 = nodes_[w.axis1].pos - nodes_[w.arm].pos, d2 = nodes_[w.axis2].pos - nodes_[w.arm].pos;
                nw.near_node = (dot(d1, d1) < dot(d2, d2)) ? w.axis1 : w.axis2;
            }
            wheels_.push_back(nw);
        }

        has_eng_ = m.engine.present;
        has_axles_ = m.has_axles;
        brake_force_ = m.brake_force; handbrake_force_ = m.handbrake_force;
        tc_on_ = m.tc_on; tc_ratio_ = m.tc_ratio; tc_pulse_time_ = m.tc_pulse_time;
        alb_on_ = m.alb_on; alb_ratio_ = m.alb_ratio; alb_minspeed_ = m.alb_minspeed; alb_pulse_time_ = m.alb_pulse_time;
        tc_timer_ = alb_timer_ = 0.0f; tc_pulse_ = alb_pulse_ = false;
        proped_.clear(); wdiffs_.clear(); adiffs_.clear();
        step_counter_ = 0; acc_ = 0; brake_in_ = 0; last_mode_ = 1; broken_ = 0;
        step_tyre_slip_ = tyre_slip_avg_ = pending_creak_ = pending_break_ = 0.0f;
        if (has_eng_)
        {
            eng_ = DriveEngine(); eng_.init(m.engine);
            for (size_t i = 0; i < wheels_.size(); i++) if (wheels_[i].prop != 0) proped_.push_back((int)i);
            if (m.has_axles) for (const DiffDef& d : m.wheel_diffs) wdiffs_.push_back(DiffState{d.a, d.b, 0.0f, d.kinds});
            else
                for (size_t i = 1; i < proped_.size(); i++)
                    if (i % 2) wdiffs_.push_back(DiffState{proped_[i - 1], proped_[i], 0.0f, {'v'}});
            for (size_t i = 1; i < wdiffs_.size(); i++)
                adiffs_.push_back(DiffState{(int)i - 1, (int)i, 0.0f, {has_axles_ ? 'l' : 'v'}});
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

    void step()
    {
        const float dt = kPhysicsDt;

        {
            float diff = controls.steer - steer_state_;
            float rate = std::exp(-std::fmin(std::fabs(diff), 1.0f)) * diff;
            steer_state_ += 10.0f * dt * rate;
        }

        const bool useTerr = (terrain && terrain->active);
        const bool useWater = (useTerr && terrain->hasWater);
        const float waterY = useWater ? terrain->waterY : -1e9f;

        float bx0 = 1e9f, by0 = 1e9f, bz0 = 1e9f, bx1 = -1e9f, by1 = -1e9f, bz1 = -1e9f;
        for (N& n : nodes_)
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

            n.vel += n.force * (1.0f / n.mass) * dt;
            n.pos += n.vel * dt;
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

        for (B& b : beams_)
        {
            if (b.broken) continue;
            N& a = nodes_[b.n1]; N& c = nodes_[b.n2];
            V3 dis = a.pos - c.pos;
            float dislen = dot(dis, dis);
            if (dislen < 1e-10f) continue;
            float inv = fast_invSqrt(dislen);
            dislen *= inv;
            float v = dot(a.vel - c.vel, dis) * inv;
            float diff = dislen - b.L;
            float slen = -b.k * diff - b.d * v;
            if (b.deformable)
            {
                float len = std::fabs(slen);
                if (len > b.minmax)
                {
                    if (b.k != 0.0f)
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
                    if (len > b.strength) { b.broken = true; broken_++; slen = 0.0f; }
                }
            }
            V3 f = dis * (slen * inv);
            a.force += f; c.force -= f;
        }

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
    float engineRpm() const { return has_eng_ ? eng_.rpm() : 0.0f; }
    float injectorRatio() const { return has_eng_ ? eng_.injectorRatio() : 0.0f; }
    bool engineRunning() const { return has_eng_ ? eng_.running() : false; }
    float engineTorque() const { return has_eng_ ? eng_.torque() : 0.0f; }
    bool isShifting() const { return has_eng_ ? eng_.isShifting() : false; }
    float tyreSlipAvg() const { return tyre_slip_avg_; }
    bool albActive() const { for (const W& w : wheels_) if (w.alb_coef < 0.99f) return true; return false; }
    bool tcActive() const { for (const W& w : wheels_) if (w.tc_coef < 0.99f) return true; return false; }
    void consumeDamageAudio(float& outCreak, float& outBreak) { outCreak = pending_creak_; outBreak = pending_break_; pending_creak_ = 0.0f; pending_break_ = 0.0f; }
    float engineMaxRpm() const { return has_eng_ ? eng_.maxRpm() : 0.0f; }
    int gear() const { return has_eng_ ? eng_.gear() : 0; }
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

    struct DiffState { int a, b; float delta; std::vector<char> kinds; };
    static constexpr float kRadPerSecToRpm = 9.5492965f;

    void driveInputs(float dt)
    {
        auto ramp = [&](float& v, float target, float up, float down) {
            float d = target - v; float r = d > 0 ? up : down;
            if (std::fabs(d) <= r * dt) v = target; else v += (d > 0 ? 1.0f : -1.0f) * r * dt;
        };
        ramp(acc_, controls.throttle, 4.0f, 8.0f);
        ramp(brake_in_, controls.brake, 6.0f, 10.0f);
        int mode = controls.neutral ? 0 : (controls.reverse ? -1 : 1);
        if (mode != last_mode_)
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
        for (DiffState& ad : adiffs_)
        {
            W *a1 = &wheels_[wdiffs_[ad.a].a], *a2 = &wheels_[wdiffs_[ad.a].b];
            W *b1 = &wheels_[wdiffs_[ad.b].a], *b2 = &wheels_[wdiffs_[ad.b].b];
            DiffData d;
            d.speed[0] = (a1->speed + a2->speed) * 0.5f; d.speed[1] = (b1->speed + b2->speed) * 0.5f;
            d.delta_rotation = ad.delta; d.out_torque[0] = d.out_torque[1] = 0.0f;
            d.in_torque = a1->torque + a2->torque + b1->torque + b2->torque; d.dt = dt;
            CalcDiff(ad.kinds.empty() ? 'l' : ad.kinds[0], d);
            ad.delta = d.delta_rotation;
            a1->torque = a2->torque = d.out_torque[0] * 0.5f;
            b1->torque = b2->torque = d.out_torque[1] * 0.5f;
        }
        for (DiffState& wd : wdiffs_)
        {
            W& w1 = wheels_[wd.a]; W& w2 = wheels_[wd.b];
            DiffData d;
            d.speed[0] = w1.speed; d.speed[1] = w2.speed;
            d.delta_rotation = wd.delta; d.out_torque[0] = d.out_torque[1] = 0.0f;
            d.in_torque = w1.torque + w2.torque; d.dt = dt;
            CalcDiff(wd.kinds.empty() ? 'o' : wd.kinds[0], d);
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

    bool has_eng_ = false, has_axles_ = false;
    int last_mode_ = 1;
    DriveEngine eng_;
    std::vector<int> proped_;
    std::vector<DiffState> wdiffs_, adiffs_;
    float brake_force_ = 30000.0f, handbrake_force_ = 60000.0f, acc_ = 0.0f, brake_in_ = 0.0f;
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
    float wheel_speed_ = 0.0f;
    int cam_center_ = -1, cam_back_ = -1, cam_left_ = -1;
    int fback_front_ = -1, fback_back_ = -1;
    float left_sign_ = 1.0f;
    bool has_cinecam_ = false;
    float cine_lf_ = 0, cine_lu_ = 0, cine_lr_ = 0;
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

} // namespace mini
