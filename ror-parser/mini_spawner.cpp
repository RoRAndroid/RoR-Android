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

// mini_spawner.cpp
// Повторяет логику ActorSpawner.cpp / ActorSpawnerFlow.cpp из RoR:
// узлы, fixes, cinecam (node_mass + no_ground_contact), балки, shocks/shocks2/shocks3,
// railgroups/slidenodes, колёса (все 5 типов с nd_rim_node и support beams), трансмиссия,
// субмеши, flexbodies, props, managedmaterials и materialflarebindings.
// Лицензия: GPLv3 (производное от Rigs of Rods).

#include "mini_rig.h"
#include "RigDef_File.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_map>

using namespace RigDef;

namespace {

struct Ctx
{
    mini::RigModel* R;
    std::unordered_map<std::string, int> named;
    int warnings = 0;
};

int resolveNode(Ctx& c, Node::Ref const& ref)
{
    if (!ref.IsValidAnyState()) return -1;
    bool imported = ref.GetImportState_IsValid();
    bool is_named = imported ? ref.GetImportState_IsResolvedNamed() : ref.GetRegularState_IsNamed();
    if (is_named)
    {
        auto it = c.named.find(ref.Str());
        return it != c.named.end() ? it->second : -1;
    }
    if (ref.Num() >= c.R->nodes.size()) return -1;
    return (int)ref.Num();
}

float dist(mini::SimNode const& a, mini::SimNode const& b)
{
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

int addBeam(Ctx& c, int n1, int n2, float k, float d, bool is_virtual = false)
{
    if (n1 < 0 || n2 < 0 || n1 == n2) { c.R->skipped_beams++; return -1; }
    mini::SimBeam b;
    b.n1 = n1; b.n2 = n2; b.k = k; b.d = d;
    b.L = dist(c.R->nodes[n1], c.R->nodes[n2]);
    b.is_virtual = is_virtual;
    if (b.L < 1e-4f) { c.R->skipped_beams++; return -1; }
    c.R->beams.push_back(b);
    return (int)c.R->beams.size() - 1;
}

int findBeam(mini::RigModel const& R, int n1, int n2)
{
    for (size_t i = 0; i < R.beams.size(); i++)
    {
        const auto& b = R.beams[i];
        if (b.is_virtual) continue;
        if ((b.n1 == n1 && b.n2 == n2) || (b.n1 == n2 && b.n2 == n1)) return (int)i;
    }
    return -1;
}

struct V { float x, y, z; };
V add(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V mul(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dotv(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V normalize(V a) { float l = std::sqrt(dotv(a, a)); return l > 0 ? mul(a, 1.0f / l) : a; }

V perpendicular(V v)
{
    V perp = cross(v, V{1, 0, 0});
    if (dotv(perp, perp) < 1e-12f) perp = cross(v, V{0, 1, 0});
    return normalize(perp);
}

V rotate(V v, V k, float theta)
{
    float c = std::cos(theta), s = std::sin(theta);
    V kxv = cross(k, v);
    float kv = dotv(k, v);
    return add(add(mul(v, c), mul(kxv, s)), mul(k, kv * (1.0f - c)));
}

int mapBraking(RoR::WheelBraking b)
{
    switch (b)
    {
    case RoR::WheelBraking::FOOT_ONLY: return 1;
    case RoR::WheelBraking::FOOT_HAND: return 2;
    case RoR::WheelBraking::FOOT_HAND_SKID_LEFT: return 3;
    case RoR::WheelBraking::FOOT_HAND_SKID_RIGHT: return 4;
    default: return 0;
    }
}

std::vector<mini::SimAnim> convertAnims(std::list<Animation> const& src)
{
    std::vector<mini::SimAnim> out;
    for (Animation const& a : src)
    {
        mini::SimAnim sa;
        if (a.source & Animation::SOURCE_STEERING_WHEEL) sa.src = mini::SimAnim::STEERING_WHEEL;
        else if (a.source & Animation::SOURCE_ACCEL) sa.src = mini::SimAnim::ACCEL;
        else if (a.source & Animation::SOURCE_BRAKES) sa.src = mini::SimAnim::BRAKES;
        else if (a.source & Animation::SOURCE_CLUTCH) sa.src = mini::SimAnim::CLUTCH;
        else if (a.source & Animation::SOURCE_PARKING) sa.src = mini::SimAnim::PARKING;
        else if (a.source & Animation::SOURCE_SPEEDO) sa.src = mini::SimAnim::SPEEDO;
        else if (a.source & Animation::SOURCE_TACHO) sa.src = mini::SimAnim::TACHO;
        else if (a.source & Animation::SOURCE_SHIFT_LEFT_RIGHT) sa.src = mini::SimAnim::SHIFT_LR;
        else if (a.source & Animation::SOURCE_SHIFT_BACK_FORTH) sa.src = mini::SimAnim::SHIFT_BF;
        else if (a.source & Animation::SOURCE_SEQUENTIAL_SHIFT) sa.src = mini::SimAnim::SEQ_SHIFT;
        else if (a.source & Animation::SOURCE_GEAR_NEUTRAL) sa.src = mini::SimAnim::GEAR_NEUTRAL;
        else if (a.source & Animation::SOURCE_GEAR_REVERSE) sa.src = mini::SimAnim::GEAR_REVERSE;
        else if (a.source & Animation::SOURCE_IGNITION) sa.src = mini::SimAnim::IGNITION;
        else if (a.source & Animation::SOURCE_DIFFLOCK) sa.src = mini::SimAnim::DIFFLOCK;
        else if (a.source & Animation::SOURCE_TORQUE) sa.src = mini::SimAnim::TORQUE;
        else if (a.source & Animation::SOURCE_TURBO) sa.src = mini::SimAnim::TURBO;
        else if (a.source & Animation::SOURCE_HEADING) sa.src = mini::SimAnim::HEADING;
        else if (a.source & Animation::SOURCE_ROLL) sa.src = mini::SimAnim::ROLL;
        else if (a.source & Animation::SOURCE_PITCH) sa.src = mini::SimAnim::PITCH;
        else if (a.source & Animation::SOURCE_AIRSPEED) sa.src = mini::SimAnim::AIRSPEED;
        else if (a.source & Animation::SOURCE_VERTICAL_VELOCITY) sa.src = mini::SimAnim::VVI;
        else if (a.source & Animation::SOURCE_ALTIMETER_100K) sa.src = mini::SimAnim::ALTIMETER_100K;
        else if (a.source & Animation::SOURCE_ALTIMETER_10K) sa.src = mini::SimAnim::ALTIMETER_10K;
        else if (a.source & Animation::SOURCE_ALTIMETER_1K) sa.src = mini::SimAnim::ALTIMETER_1K;
        else if (a.source & Animation::SOURCE_ANGLE_OF_ATTACK) sa.src = mini::SimAnim::AOA;
        else if (a.source & Animation::SOURCE_FLAP) sa.src = mini::SimAnim::FLAP;
        else if (a.source & Animation::SOURCE_AIR_BRAKE) sa.src = mini::SimAnim::AIR_BRAKE;
        else if (a.source & Animation::SOURCE_AILERON) sa.src = mini::SimAnim::AILERON;
        else if (a.source & Animation::SOURCE_ELEVATOR) sa.src = mini::SimAnim::ELEVATOR;
        else if (a.source & Animation::SOURCE_AIR_RUDDER) sa.src = mini::SimAnim::AIR_RUDDER;
        else if (a.source & Animation::SOURCE_BOAT_RUDDER) sa.src = mini::SimAnim::BOAT_RUDDER;
        else if (a.source & Animation::SOURCE_BOAT_THROTTLE) sa.src = mini::SimAnim::BOAT_THROTTLE;
        else if (a.source & Animation::SOURCE_PERMANENT) sa.src = mini::SimAnim::PERMANENT;
        else if (a.source & Animation::SOURCE_SIGNALSTALK) sa.src = mini::SimAnim::SIGNALSTALK;
        else if (a.source & (Animation::SOURCE_SHIFTERLIN | Animation::SOURCE_AUTOSHIFTERLIN)) sa.src = mini::SimAnim::SEQ_SHIFT;
        else if (a.source & Animation::SOURCE_EVENT)
        {
            std::string ev = a.event_name;
            for (char& ch : ev) ch = (char)std::toupper((unsigned char)ch);
            if (ev.find("TOGGLE_CONTACT") != std::string::npos || ev.find("IGNITION") != std::string::npos) sa.src = mini::SimAnim::EVT_CONTACT;
            else if (ev.find("STARTER") != std::string::npos) sa.src = mini::SimAnim::EVT_STARTER;
            else if (ev.find("LIGHTS") != std::string::npos) sa.src = mini::SimAnim::EVT_LIGHTS;
            else if (ev.find("BLINK_LEFT") != std::string::npos) sa.src = mini::SimAnim::EVT_BLINK_L;
            else if (ev.find("BLINK_RIGHT") != std::string::npos) sa.src = mini::SimAnim::EVT_BLINK_R;
            else if (ev.find("BLINK_WARN") != std::string::npos) sa.src = mini::SimAnim::EVT_BLINK_HZ;
            else if (ev.find("BEACON") != std::string::npos) sa.src = mini::SimAnim::EVT_BEACONS;
            else if (ev.find("PARKING_BRAKE") != std::string::npos) sa.src = mini::SimAnim::EVT_PARKBRAKE;
            else if (ev.find("AIRBRAKE") != std::string::npos) sa.src = mini::SimAnim::EVT_AIRBRAKE;
            else if (ev.find("FLAPS") != std::string::npos) sa.src = mini::SimAnim::EVT_FLAPS;
            else if (ev.find("REVERSE") != std::string::npos) sa.src = mini::SimAnim::EVT_REVERSER;
            else if (ev.find("HORN") != std::string::npos) sa.src = mini::SimAnim::EVT_HORN;
            else continue;
        }
        else
        {
            bool foundMotor = false;
            for (auto const& ms : a.motor_sources)
            {
                if (ms.source & Animation::MotorSource::SOURCE_GEAR_FORWARD)
                { sa.src = mini::SimAnim::GEAR_FORWARD; sa.param = (int)ms.motor; foundMotor = true; break; }
                if (ms.source & Animation::MotorSource::SOURCE_AERO_THROTTLE)
                { sa.src = mini::SimAnim::AERO_THROTTLE; sa.param = (int)ms.motor; foundMotor = true; break; }
                if (ms.source & Animation::MotorSource::SOURCE_AERO_RPM)
                { sa.src = mini::SimAnim::AERO_RPM; sa.param = (int)ms.motor; foundMotor = true; break; }
                if (ms.source & Animation::MotorSource::SOURCE_AERO_TORQUE)
                { sa.src = mini::SimAnim::AERO_TORQUE; sa.param = (int)ms.motor; foundMotor = true; break; }
                if (ms.source & Animation::MotorSource::SOURCE_AERO_PITCH)
                { sa.src = mini::SimAnim::AERO_PITCH; sa.param = (int)ms.motor; foundMotor = true; break; }
                if (ms.source & Animation::MotorSource::SOURCE_AERO_STATUS)
                { sa.src = mini::SimAnim::AERO_STATUS; sa.param = (int)ms.motor; foundMotor = true; break; }
            }
            if (!foundMotor) continue;
        }

        if (a.mode & Animation::MODE_ROTATION_X) sa.mode |= mini::SimAnim::ROT_X;
        if (a.mode & Animation::MODE_ROTATION_Y) sa.mode |= mini::SimAnim::ROT_Y;
        if (a.mode & Animation::MODE_ROTATION_Z) sa.mode |= mini::SimAnim::ROT_Z;
        if (a.mode & Animation::MODE_OFFSET_X)   sa.mode |= mini::SimAnim::OFF_X;
        if (a.mode & Animation::MODE_OFFSET_Y)   sa.mode |= mini::SimAnim::OFF_Y;
        if (a.mode & Animation::MODE_OFFSET_Z)   sa.mode |= mini::SimAnim::OFF_Z;
        sa.auto_animate = (a.mode & Animation::MODE_AUTO_ANIMATE) != 0;
        sa.no_flip      = (a.mode & Animation::MODE_NO_FLIP) != 0;
        sa.bounce       = (a.mode & Animation::MODE_BOUNCE) != 0;
        sa.event_lock   = (a.mode & Animation::MODE_EVENT_LOCK) != 0;
        sa.ratio = a.ratio;
        sa.lower = a.lower_limit;
        sa.upper = a.upper_limit;
        out.push_back(sa);
    }
    return out;
}

void buildSingleRingWheel(Ctx& c, BaseWheel const& w, float radius, float spring, float damping,
                          std::string const& meshName = "", std::string const& matName = "",
                          float rimRadius = 0.0f, bool sideLeft = true, float maxExt = 0.0f,
                          bool rimFromBeamDefaults = false)
{
    int a1 = resolveNode(c, w.nodes[0]);
    int a2 = resolveNode(c, w.nodes[1]);
    if (a1 < 0 || a2 < 0 || w.num_rays == 0 || radius <= 1e-4f) { c.warnings++; return; }
    if (c.R->nodes[a1].z > c.R->nodes[a2].z) std::swap(a1, a2);
    const mini::SimNode n1 = c.R->nodes[a1], n2 = c.R->nodes[a2];

    V axis = normalize(V{n2.x - n1.x, n2.y - n1.y, n2.z - n1.z});
    V ray = mul(perpendicular(axis), radius);
    const float step = -6.28318530718f / (w.num_rays * 2.0f);

    int base = (int)c.R->nodes.size();
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        mini::SimNode outer, inner;
        outer.x = n1.x + ray.x; outer.y = n1.y + ray.y; outer.z = n1.z + ray.z;
        ray = rotate(ray, axis, step);
        inner.x = n2.x + ray.x; inner.y = n2.y + ray.y; inner.z = n2.z + ray.z;
        ray = rotate(ray, axis, step);
        outer.mass = inner.mass = w.mass / (2.0f * w.num_rays);
        outer.tyre = inner.tyre = true;
        if (w.node_defaults && w.node_defaults->friction >= 0.0f) outer.friction = inner.friction = w.node_defaults->friction;
        c.R->nodes.push_back(outer);
        c.R->nodes.push_back(inner);
    }

    const float tyre_k = spring > 0 ? spring : 500000.0f;
    const float tyre_d = damping > 0 ? damping : 2000.0f;
    const float rim_k = rimFromBeamDefaults && w.beam_defaults ? w.beam_defaults->GetScaledSpringiness() : tyre_k;
    const float rim_d = std::fmax(tyre_d, rimFromBeamDefaults && w.beam_defaults ? w.beam_defaults->GetScaledDamping() : tyre_d);
    int wShockIdx = -1;
    if (rimFromBeamDefaults && w.beam_defaults)
    {
        mini::SimShock sk;
        sk.sbd_spring = (w.beam_defaults->GetScaledSpringiness() > 0.0f) ? w.beam_defaults->GetScaledSpringiness() : 9000000.0f;
        sk.sbd_damp = std::fmax(tyre_d, (w.beam_defaults->GetScaledDamping() > 0.0f) ? w.beam_defaults->GetScaledDamping() : 12000.0f);
        wShockIdx = (int)c.R->shocks.size();
        c.R->shocks.push_back(sk);
    }
    int rig = resolveNode(c, w.rigidity_node);
    bool rigSide1 = (rig >= 0) && (dist(c.R->nodes[rig], n1) < dist(c.R->nodes[rig], n2));
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        int outer = base + i * 2, inner = outer + 1;
        int next_outer = base + ((i + 1) % w.num_rays) * 2, next_inner = next_outer + 1;
        int b0 = addBeam(c, a1, outer, tyre_k, tyre_d);
        if (b0 >= 0) { c.R->beams[b0].shock_kind = 1; c.R->beams[b0].shock_idx = wShockIdx; c.R->beams[b0].shortbound = 0.66f; c.R->beams[b0].longbound = maxExt; }
        int b1 = addBeam(c, a2, inner, tyre_k, tyre_d);
        if (b1 >= 0) { c.R->beams[b1].shock_kind = 1; c.R->beams[b1].shock_idx = wShockIdx; c.R->beams[b1].shortbound = 0.66f; c.R->beams[b1].longbound = maxExt; }
        addBeam(c, a2, outer, tyre_k, tyre_d);
        addBeam(c, a1, inner, tyre_k, tyre_d);
        addBeam(c, outer, inner, rim_k, rim_d);
        addBeam(c, outer, next_outer, rim_k, rim_d);
        addBeam(c, inner, next_inner, rim_k, rim_d);
        addBeam(c, inner, next_outer, rim_k, rim_d);
        if (rig >= 0)
            addBeam(c, rig, rigSide1 ? outer : inner, tyre_k, tyre_d, true);
    }

    mini::SimWheel sw;
    sw.axis1 = a1; sw.axis2 = a2; sw.base = base; sw.rays = (int)w.num_rays;
    sw.radius = radius; sw.mass = w.mass;
    sw.propulsion = (w.propulsion == RoR::WheelPropulsion::FORWARD) ? 1
                  : (w.propulsion == RoR::WheelPropulsion::BACKWARD) ? -1 : 0;
    sw.braked = (w.braking != RoR::WheelBraking::NONE);
    sw.braking = mapBraking(w.braking);
    sw.arm = resolveNode(c, w.reference_arm_node);
    sw.mesh_name = meshName;
    sw.material_name = matName;
    sw.rim_radius = rimRadius;
    sw.side_left = sideLeft;
    c.R->wheel_list.push_back(sw);
    c.R->wheels++;
}

void buildTwoRingWheel2(Ctx& c, Wheel2 const& w, float global_minimass)
{
    if (w.rim_radius <= 0.01f || w.tyre_radius <= w.rim_radius + 0.01f)
    {
        buildSingleRingWheel(c, w, w.tyre_radius, w.tyre_springiness, w.tyre_damping, "", "", 0.0f, true, 0.0f, true);
        return;
    }
    int a1 = resolveNode(c, w.nodes[0]);
    int a2 = resolveNode(c, w.nodes[1]);
    if (a1 < 0 || a2 < 0 || w.num_rays == 0) { c.warnings++; return; }
    if (c.R->nodes[a1].z > c.R->nodes[a2].z) std::swap(a1, a2);
    const mini::SimNode n1 = c.R->nodes[a1], n2 = c.R->nodes[a2];

    V axis = normalize(V{n2.x - n1.x, n2.y - n1.y, n2.z - n1.z});
    V ray_rim{0.0f, w.rim_radius, 0.0f};
    const float step_rim = -6.28318530718f / (float)w.num_rays;
    V ray_tyre = rotate(V{0.0f, w.tyre_radius, 0.0f}, axis, -3.14159265359f / (float)w.num_rays);

    int rim_base = (int)c.R->nodes.size();
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        mini::SimNode outer, inner;
        outer.x = n1.x + ray_rim.x; outer.y = n1.y + ray_rim.y; outer.z = n1.z + ray_rim.z;
        inner.x = n2.x + ray_rim.x; inner.y = n2.y + ray_rim.y; inner.z = n2.z + ray_rim.z;
        ray_rim = rotate(ray_rim, axis, step_rim);
        outer.mass = inner.mass = w.mass / (4.0f * w.num_rays);
        outer.tyre = inner.tyre = false;
        outer.rim = inner.rim = true;
        outer.minimass = inner.minimass = global_minimass;
        if (w.node_defaults && w.node_defaults->friction >= 0.0f) outer.friction = inner.friction = w.node_defaults->friction;
        c.R->nodes.push_back(outer);
        c.R->nodes.push_back(inner);
    }

    int tyre_base = (int)c.R->nodes.size();
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        mini::SimNode outer, inner;
        outer.x = n1.x + ray_tyre.x; outer.y = n1.y + ray_tyre.y; outer.z = n1.z + ray_tyre.z;
        inner.x = n2.x + ray_tyre.x; inner.y = n2.y + ray_tyre.y; inner.z = n2.z + ray_tyre.z;
        ray_tyre = rotate(ray_tyre, axis, step_rim);
        outer.mass = (0.67f * w.mass) / (2.0f * w.num_rays);
        inner.mass = (0.33f * w.mass) / (2.0f * w.num_rays);
        outer.tyre = inner.tyre = true;
        outer.friction = inner.friction = 1.0f;
        c.R->nodes.push_back(outer);
        c.R->nodes.push_back(inner);
    }

    const float rk = w.rim_springiness > 0 ? w.rim_springiness : 9000000.0f;
    const float rd = w.rim_damping > 0 ? w.rim_damping : 12000.0f;
    const float tk = w.tyre_springiness > 0 ? w.tyre_springiness : 500000.0f;
    const float td = w.tyre_damping > 0 ? w.tyre_damping : 2000.0f;
    int rig = resolveNode(c, w.rigidity_node);

    for (unsigned i = 0; i < w.num_rays; i++)
    {
        int r_o = rim_base + i * 2, r_i = r_o + 1;
        int r_no = rim_base + ((i + 1) % w.num_rays) * 2, r_ni = r_no + 1;
        int t_o = tyre_base + i * 2, t_i = t_o + 1;
        int t_no = tyre_base + ((i + 1) % w.num_rays) * 2, t_ni = t_no + 1;

        int b0 = addBeam(c, a1, r_o, rk, rd);
        if (b0 >= 0) { c.R->beams[b0].shock_kind = 1; c.R->beams[b0].shortbound = 0.66f; c.R->beams[b0].longbound = 0.0f; }
        int b1 = addBeam(c, a2, r_i, rk, rd);
        if (b1 >= 0) { c.R->beams[b1].shock_kind = 1; c.R->beams[b1].shortbound = 0.66f; c.R->beams[b1].longbound = 0.0f; }
        addBeam(c, a2, r_o, rk, rd);
        addBeam(c, a1, r_i, rk, rd);
        addBeam(c, a1, r_o, rk, rd);
        addBeam(c, r_o, r_i, rk, rd);
        addBeam(c, r_o, r_no, rk, rd);
        addBeam(c, r_i, r_ni, rk, rd);
        addBeam(c, r_o, r_ni, rk, rd);
        addBeam(c, r_i, r_no, rk, rd);

        addBeam(c, t_o, t_no, tk, td);
        addBeam(c, t_o, t_ni, tk, td);
        addBeam(c, t_i, t_no, tk, td);
        addBeam(c, t_i, t_ni, tk, td);
        addBeam(c, t_o, r_o, tk, td);
        addBeam(c, t_o, r_no, tk, td);
        addBeam(c, t_i, r_i, tk, td);
        addBeam(c, t_i, r_ni, tk, td);
        addBeam(c, t_o, r_i, tk, td);
        addBeam(c, t_o, r_ni, tk, td);
        addBeam(c, t_i, r_o, tk, td);
        addBeam(c, t_i, r_no, tk, td);
        addBeam(c, a1, t_o, tk, td);
        addBeam(c, a2, t_i, tk, td);
        if (rig >= 0) {
            bool rSide1 = dist(c.R->nodes[rig], n1) < dist(c.R->nodes[rig], n2);
            addBeam(c, rig, rSide1 ? r_o : r_i, rk, rd, true);
        }
    }

    mini::SimWheel sw;
    sw.axis1 = a1; sw.axis2 = a2; sw.base = tyre_base; sw.rim_base = rim_base; sw.rays = (int)w.num_rays;
    sw.radius = w.tyre_radius; sw.mass = w.mass;
    sw.propulsion = (w.propulsion == RoR::WheelPropulsion::FORWARD) ? 1
                  : (w.propulsion == RoR::WheelPropulsion::BACKWARD) ? -1 : 0;
    sw.braked = (w.braking != RoR::WheelBraking::NONE);
    sw.braking = mapBraking(w.braking);
    sw.arm = resolveNode(c, w.reference_arm_node);
    sw.rim_radius = w.rim_radius;
    c.R->wheel_list.push_back(sw);
    c.R->wheels++;
}

void buildFlexBodyWheel(Ctx& c, FlexBodyWheel const& w, float global_minimass)
{
    if (w.rim_radius <= 0.01f || w.tyre_radius <= w.rim_radius + 0.01f)
    {
        buildSingleRingWheel(c, w, w.tyre_radius, w.tyre_springiness, w.tyre_damping,
                             w.rim_mesh_name, "", w.rim_radius, w.side != RoR::WheelSide::RIGHT);
        return;
    }
    int a1 = resolveNode(c, w.nodes[0]);
    int a2 = resolveNode(c, w.nodes[1]);
    if (a1 < 0 || a2 < 0 || w.num_rays == 0) { c.warnings++; return; }
    if (c.R->nodes[a1].z > c.R->nodes[a2].z) std::swap(a1, a2);
    const mini::SimNode n1 = c.R->nodes[a1], n2 = c.R->nodes[a2];

    V axis = normalize(V{n2.x - n1.x, n2.y - n1.y, n2.z - n1.z});
    V ray_rim = mul(perpendicular(axis), w.rim_radius);
    V ray_tyre = mul(perpendicular(axis), w.tyre_radius);
    const float step = -6.28318530718f / (w.num_rays * 2.0f);
    ray_tyre = rotate(ray_tyre, axis, step);

    int rim_base = (int)c.R->nodes.size();
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        mini::SimNode outer, inner;
        outer.x = n1.x + ray_rim.x; outer.y = n1.y + ray_rim.y; outer.z = n1.z + ray_rim.z;
        ray_rim = rotate(ray_rim, axis, step);
        inner.x = n2.x + ray_rim.x; inner.y = n2.y + ray_rim.y; inner.z = n2.z + ray_rim.z;
        ray_rim = rotate(ray_rim, axis, step);
        outer.mass = inner.mass = w.mass / (4.0f * w.num_rays);
        outer.tyre = inner.tyre = false;
        outer.rim = inner.rim = true;
        outer.minimass = inner.minimass = global_minimass;
        if (w.node_defaults && w.node_defaults->friction >= 0.0f) outer.friction = inner.friction = w.node_defaults->friction;
        c.R->nodes.push_back(outer);
        c.R->nodes.push_back(inner);
    }

    int tyre_base = (int)c.R->nodes.size();
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        mini::SimNode outer, inner;
        outer.x = n1.x + ray_tyre.x; outer.y = n1.y + ray_tyre.y; outer.z = n1.z + ray_tyre.z;
        ray_tyre = rotate(ray_tyre, axis, step);
        inner.x = n2.x + ray_tyre.x; inner.y = n2.y + ray_tyre.y; inner.z = n2.z + ray_tyre.z;
        ray_tyre = rotate(ray_tyre, axis, step);
        outer.mass = inner.mass = w.mass / (4.0f * w.num_rays);
        outer.tyre = inner.tyre = true;
        if (w.node_defaults && w.node_defaults->friction >= 0.0f) outer.friction = inner.friction = w.node_defaults->friction;
        else outer.friction = inner.friction = 1.0f;
        c.R->nodes.push_back(outer);
        c.R->nodes.push_back(inner);
    }

    const float rk = w.rim_springiness > 0 ? w.rim_springiness : 300000.0f;
    const float rd = w.rim_damping > 0 ? w.rim_damping : 350.0f;
    const float tk = w.tyre_springiness > 0 ? w.tyre_springiness : 105000.0f;
    const float td = w.tyre_damping > 0 ? w.tyre_damping : 450.0f;
    const float trk = (w.beam_defaults && w.beam_defaults->springiness > 0) ? w.beam_defaults->springiness : tk;
    const float trd = (w.beam_defaults && w.beam_defaults->damping_constant > 0) ? w.beam_defaults->damping_constant : td;
    int rig = resolveNode(c, w.rigidity_node);

    for (unsigned i = 0; i < w.num_rays; i++)
    {
        int r_o = rim_base + i * 2, r_i = r_o + 1;
        int r_no = rim_base + ((i + 1) % w.num_rays) * 2, r_ni = r_no + 1;
        int t_o = tyre_base + i * 2, t_i = t_o + 1;
        int t_no = tyre_base + ((i + 1) % w.num_rays) * 2, t_ni = t_no + 1;
        int t_po = tyre_base + ((i + w.num_rays - 1) % w.num_rays) * 2, t_pi = t_po + 1;

        addBeam(c, a1, r_o, rk, rd);
        addBeam(c, a2, r_i, rk, rd);
        addBeam(c, a2, r_o, rk, rd);
        addBeam(c, a1, r_i, rk, rd);
        addBeam(c, r_o, r_i, rk, rd);
        addBeam(c, r_o, r_no, rk, rd);
        addBeam(c, r_i, r_ni, rk, rd);
        addBeam(c, r_i, r_no, rk, rd);

        addBeam(c, r_o, t_o, tk * 0.5f, td);
        addBeam(c, r_o, t_pi, tk * 0.5f, td);
        addBeam(c, r_o, t_po, tk * 0.5f, td);
        addBeam(c, r_i, t_o, tk * 0.5f, td);
        addBeam(c, r_i, t_i, tk * 0.5f, td);
        addBeam(c, r_i, t_pi, tk * 0.5f, td);

        addBeam(c, t_o, t_i, trk, trd);
        addBeam(c, t_o, t_no, trk, trd);
        addBeam(c, t_i, t_ni, trk, trd);
        addBeam(c, t_i, t_no, trk, trd);

        if (rig >= 0)
        {
            float d1 = dist(c.R->nodes[rig], n1), d2 = dist(c.R->nodes[rig], n2);
            addBeam(c, rig, (d1 < d2) ? t_o : t_i, tk, td, true);
        }
    }

    float supShort = 1.0f - ((w.rim_radius / w.tyre_radius) * 0.95f);
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        int t_o = tyre_base + i * 2, t_i = t_o + 1;
        int bs0 = addBeam(c, a1, t_o, tk * 0.5f, td);
        if (bs0 >= 0) { c.R->beams[bs0].shock_kind = 1; c.R->beams[bs0].shortbound = supShort; c.R->beams[bs0].longbound = 0.0f; }
        int bs1 = addBeam(c, a2, t_i, tk * 0.5f, td);
        if (bs1 >= 0) { c.R->beams[bs1].shock_kind = 1; c.R->beams[bs1].shortbound = supShort; c.R->beams[bs1].longbound = 0.0f; }
    }

    mini::SimWheel sw;
    sw.axis1 = a1; sw.axis2 = a2; sw.base = tyre_base; sw.rim_base = rim_base; sw.rays = (int)w.num_rays;
    sw.radius = w.tyre_radius; sw.mass = w.mass;
    sw.propulsion = (w.propulsion == RoR::WheelPropulsion::FORWARD) ? 1
                  : (w.propulsion == RoR::WheelPropulsion::BACKWARD) ? -1 : 0;
    sw.braked = (w.braking != RoR::WheelBraking::NONE);
    sw.braking = mapBraking(w.braking);
    sw.arm = resolveNode(c, w.reference_arm_node);
    sw.rim_radius = w.rim_radius;
    sw.is_flexwheel = true;
    sw.mesh_name = w.rim_mesh_name;
    sw.tyre_mesh_name = w.tyre_mesh_name;
    sw.side_left = (w.side != RoR::WheelSide::RIGHT);
    c.R->wheel_list.push_back(sw);
    c.R->wheels++;
}

int buildRail(Ctx& c, std::vector<Node::Range> const& ranges)
{
    std::vector<int> nidx;
    for (Node::Range const& r : ranges)
    {
        if (r.IsRange())
        {
            int a = resolveNode(c, r.start), b = resolveNode(c, r.end);
            if (a < 0) continue;
            if (b < 0 && r.end.Str().empty()) b = (int)r.end.Num();
            if (b < 0 || b >= (int)c.R->nodes.size()) continue;
            if (a > b) std::swap(a, b);
            for (int k = a; k <= b; k++) nidx.push_back(k);
        }
        else
        {
            int a = resolveNode(c, r.start);
            if (a >= 0) nidx.push_back(a);
        }
    }
    if (nidx.size() < 2) return -1;
    mini::SimRailGroup rg;
    for (size_t i = 0; i + 1 < nidx.size(); i++)
    {
        int bi = findBeam(*c.R, nidx[i], nidx[i + 1]);
        if (bi < 0) return -1;
        rg.beam_indices.push_back(bi);
    }
    rg.is_loop = (nidx.front() == nidx.back());
    c.R->rail_groups.push_back(std::move(rg));
    return (int)c.R->rail_groups.size() - 1;
}

bool moduleHasWheels(Document::Module const* m)
{
    return m && (!m->wheels.empty() || !m->wheels2.empty() || !m->meshwheels.empty() || !m->meshwheels2.empty() || !m->flexbodywheels.empty());
}

} // namespace

mini::RigModel SpawnMini(Document& doc, int* out_warnings, std::string const& section_config, const mini::TuneupOverrides* tuneup = nullptr)
{
    mini::RigModel R;
    R.name = doc.name;
    R.disable_default_sounds = doc.disable_default_sounds;
    R.lockgroup_default_nolock = doc.lockgroup_default_nolock;
    R.forward_commands = doc.forward_commands;
    R.import_commands = doc.import_commands;
    R.rescuer = doc.rescuer;
    Ctx c; c.R = &R;

    std::vector<Document::Module*> mods;
    if (doc.root_module) mods.push_back(doc.root_module.get());
    if (!section_config.empty())
    {
        auto it = doc.user_modules.find(section_config);
        if (it != doc.user_modules.end())
        {
            mods.push_back(it->second.get());
            R.section_config = it->first;
        }
    }
    for (auto const& kv : doc.user_modules)
        if (kv.first.rfind("__addon_", 0) == 0) mods.push_back(kv.second.get());
    if (R.section_config.empty() && !doc.user_modules.empty()) {
        if (!moduleHasWheels(doc.root_module.get()))
            for (auto const& kv : doc.user_modules)
                if (kv.first.rfind("__addon_", 0) != 0 && moduleHasWheels(kv.second.get())) { mods.push_back(kv.second.get()); R.section_config = kv.first; break; }
        if (R.section_config.empty())
            for (auto const& kv : doc.user_modules)
                if (kv.first.rfind("__addon_", 0) != 0) { mods.push_back(kv.second.get()); R.section_config = kv.first; break; }
    }

    float global_minimass = 50.0f;
    for (Document::Module* mp : mods)
    {
        if (!mp->minimass.empty())
        {
            global_minimass = mp->minimass.back().global_min_mass_Kg;
            R.minimass_skip_loaded = (mp->minimass.back().option == MinimassOption::l_SKIP_LOADED);
        }
    }

    for (Document::Module* mp : mods)
    {
        for (Node& n : mp->nodes)
        {
            size_t idx = R.nodes.size();
            mini::SimNode s;
            s.x = n.position.x; s.y = n.position.y; s.z = n.position.z;
            s.name = n.id.Str();
            if (n.node_defaults)
            {
                if (n.node_defaults->friction >= 0.0f) s.friction = n.node_defaults->friction;
                if (n.node_defaults->volume > 0.0f) s.volume = n.node_defaults->volume;
                if (n.node_defaults->surface > 0.0f) s.surface = n.node_defaults->surface;
            }
            s.minimass = n.default_minimass ? n.default_minimass->min_mass_Kg : global_minimass;
            s.lockgroup = R.lockgroup_default_nolock ? Lockgroup::LOCKGROUP_NOLOCK : Lockgroup::LOCKGROUP_DEFAULT;
            if (n.node_defaults && n.node_defaults->load_weight >= 0.0f)
            {
                s.override_mass = true; s.loaded = true; s.override_weight = n.node_defaults->load_weight;
            }
            unsigned int opts = n.options | (n.node_defaults ? n.node_defaults->options : 0u);
            if (opts & Node::OPTION_l_LOAD_WEIGHT)
            {
                s.loaded = true;
                if (n._has_load_weight_override) { s.override_mass = true; s.override_weight = n.load_weight_override; }
            }
            if (opts & Node::OPTION_c_NO_GROUND_CONTACT) s.no_ground_contact = true;
            if (opts & Node::OPTION_b_EXTRA_BUOYANCY) s.buoyancy = 10000.0f;
            R.nodes.push_back(s);
            if (n.id.IsTypeNamed()) c.named[n.id.Str()] = (int)idx;
        }
    }

    size_t hookScanIdx = 0;
    for (Document::Module* mp : mods)
    {
        for (const Node& n : mp->nodes)
        {
            int n1 = (int)hookScanIdx++;
            unsigned int opts = n.options | (n.node_defaults ? n.node_defaults->options : 0u);
            if (opts & Node::OPTION_h_HOOK_POINT)
            {
                if (n1 >= 0 && R.nodes.size() > 1)
                {
                    int n2 = (n1 == 0) ? 1 : 0;
                    float k = n.beam_defaults ? n.beam_defaults->GetScaledSpringiness() : 9000000.0f;
                    float d = n.beam_defaults ? n.beam_defaults->GetScaledDamping() * 0.1f : 1200.0f;
                    int bi = addBeam(c, n1, n2, k, d);
                    if (bi >= 0)
                    {
                        R.beams[bi].is_rope = true; R.beams[bi].L = HOOK_RANGE_DEFAULT;
                        R.beams[bi].strength = n.beam_defaults ? n.beam_defaults->GetScaledBreakingThreshold() * 100.0f : 1e9f;
                        mini::SimHook hk;
                        hk.node = n1; hk.beam_idx = bi;
                        hk.maxforce = HOOK_FORCE_DEFAULT; hk.lockrange = HOOK_RANGE_DEFAULT;
                        hk.lockspeed = HOOK_SPEED_DEFAULT; hk.timer_preset = HOOK_LOCK_TIMER_DEFAULT;
                        R.hooks.push_back(hk);
                    }
                }
            }
        }
        for (const Node::Ref& cr : mp->contacters)
        {
            int idx = resolveNode(c, cr);
            if (idx >= 0) R.nodes[idx].is_contacter = true;
        }
        for (const Lockgroup& lg : mp->lockgroups)
            for (const Node::Ref& nr : lg.nodes)
            {
                int idx = resolveNode(c, nr);
                if (idx >= 0) R.nodes[idx].lockgroup = lg.number;
            }
        for (const Node::Ref& nr : mp->fixes)
        {
            int idx = resolveNode(c, nr);
            if (idx >= 0) R.nodes[idx].immovable = true;
        }
    }

    // Cinecam nodes (до колёс!)
    for (Document::Module* mp : mods)
    {
        for (Cinecam const& cc : mp->cinecam)
        {
            mini::SimNode sn;
            sn.x = cc.position.x; sn.y = cc.position.y; sn.z = cc.position.z;
            sn.friction = 0.65f;
            sn.minimass = global_minimass;
            sn.no_ground_contact = true;
            sn.is_cinecam = true;
            sn.cinecam_mass = (cc.node_mass > 0.0f) ? cc.node_mass : 20.0f;
            int cidx = (int)R.nodes.size();
            R.nodes.push_back(sn);
            for (int k = 0; k < 8; k++)
            {
                int target = resolveNode(c, cc.nodes[k]);
                if (target >= 0) addBeam(c, cidx, target, cc.spring, cc.damping);
            }
        }
    }
    R.net_first_wheel_node = (int)R.nodes.size();

    for (Document::Module* mp : mods)
    {
        for (Wheel& w : mp->wheels)
            buildSingleRingWheel(c, w, w.radius, w.springiness, w.damping);
        for (Wheel2& w : mp->wheels2)
            buildTwoRingWheel2(c, w, global_minimass);
        for (MeshWheel& w : mp->meshwheels)
            buildSingleRingWheel(c, w, w.tyre_radius, w.spring, w.damping, w.mesh_name, w.material_name, w.rim_radius, w.side != RoR::WheelSide::RIGHT, 0.0f, false);
        for (MeshWheel2& w : mp->meshwheels2)
            buildSingleRingWheel(c, w, w.tyre_radius, w.spring, w.damping, w.mesh_name, w.material_name, w.rim_radius, w.side != RoR::WheelSide::RIGHT, 0.15f, true);
        for (FlexBodyWheel& w : mp->flexbodywheels)
            buildFlexBodyWheel(c, w, global_minimass);
    }

    for (Document::Module* mp : mods)
    {
        for (Beam& b : mp->beams)
        {
            float k = b.defaults ? b.defaults->GetScaledSpringiness() : 9000000.0f;
            float d = b.defaults ? b.defaults->GetScaledDamping() : 12000.0f;
            int bi = addBeam(c, resolveNode(c, b.nodes[0]), resolveNode(c, b.nodes[1]), k, d);
            if (bi >= 0)
            {
                mini::SimBeam& sb = R.beams[bi];
                sb.detacher_group = b.detacher_group;
                if (b.options & Beam::OPTION_r_ROPE) sb.is_rope = true;
                if (b.options & Beam::OPTION_s_SUPPORT)
                {
                    sb.is_support = true;
                    sb.longbound = (b.extension_break_limit > 0.0f) ? b.extension_break_limit : SUPPORT_BEAM_LIMIT_DEFAULT;
                }
            }
            if (bi >= 0 && b.defaults)
            {
                mini::SimBeam& sb = R.beams[bi];
                sb.deformable = true;
                sb.strength = b.defaults->GetScaledBreakingThreshold();
                float dd = 400000.0f, creak = 100000.0f;
                if (b.defaults->_is_user_defined)
                {
                    dd = b.defaults->deformation_threshold;
                    if (!b.defaults->_enable_advanced_deformation && dd < 400000.0f) dd = 400000.0f;
                    if (b.defaults->_is_plastic_deform_coef_user_defined && b.defaults->plastic_deform_coef >= 0.0f) creak = 0.0f;
                }
                if (dd < creak) dd = creak;
                sb.deform = dd * b.defaults->scale.deformation_threshold_constant;
                sb.plastic = b.defaults->plastic_deform_coef;
                if (sb.strength <= 0.0f) sb.strength = 1e9f;
            }
        }
        for (Shock& s : mp->shocks)
        {
            int n1 = resolveNode(c, s.nodes[0]), n2 = resolveNode(c, s.nodes[1]);
            int bi = addBeam(c, n1, n2, s.spring_rate, s.damping);
            if (bi < 0) continue;
            float origL = R.beams[bi].L;
            float sb = s.short_bound, lb = s.long_bound;
            if ((s.options & Shock::OPTION_m_METRIC) && origL > 1e-4f) { sb /= origL; lb /= origL; }
            R.beams[bi].L *= s.precompression;
            R.beams[bi].shock_kind = 1;
            if (s.options & Shock::OPTION_L_ACTIVE_LEFT)  { R.beams[bi].shock_active = -1; R.has_active_shocks = true; }
            if (s.options & Shock::OPTION_R_ACTIVE_RIGHT) { R.beams[bi].shock_active =  1; R.has_active_shocks = true; }
            R.beams[bi].shortbound = sb; R.beams[bi].longbound = lb;
            mini::SimShock sk;
            sk.sbd_spring = (s.beam_defaults && s.beam_defaults->GetScaledSpringiness() > 0.0f) ? s.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            sk.sbd_damp = (s.beam_defaults && s.beam_defaults->GetScaledDamping() > 0.0f) ? s.beam_defaults->GetScaledDamping() : 12000.0f;
            R.beams[bi].shock_idx = (int)R.shocks.size();
            R.shocks.push_back(sk);
        }
        for (Shock2& s : mp->shocks2)
        {
            int n1 = resolveNode(c, s.nodes[0]), n2 = resolveNode(c, s.nodes[1]);
            int bi = addBeam(c, n1, n2, s.spring_in, s.damp_in);
            if (bi < 0) continue;
            float origL = R.beams[bi].L;
            float sb = s.short_bound, lb = s.long_bound;
            if ((s.options & Shock2::OPTION_m_METRIC) && origL > 1e-4f) { sb /= origL; lb /= origL; }
            if ((s.options & Shock2::OPTION_M_ABSOLUTE_METRIC) && origL > 1e-4f)
            {
                sb = std::fmin(1.0f, (origL - sb) / origL);
                lb = std::fmax(0.0f, (lb - origL) / origL);
            }
            R.beams[bi].L *= s.precompression;
            R.beams[bi].shock_kind = 2;
            R.beams[bi].shortbound = sb; R.beams[bi].longbound = lb;
            mini::SimShock sk;
            sk.sbd_spring = (s.beam_defaults && s.beam_defaults->GetScaledSpringiness() > 0.0f) ? s.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            sk.sbd_damp = (s.beam_defaults && s.beam_defaults->GetScaledDamping() > 0.0f) ? s.beam_defaults->GetScaledDamping() : 12000.0f;
            sk.soft_bump = (s.options & Shock2::OPTION_s_SOFT_BUMP_BOUNDS) != 0;
            sk.spring_in = s.spring_in; sk.damp_in = s.damp_in;
            sk.sprog_in = s.progress_factor_spring_in; sk.dprog_in = s.progress_factor_damp_in;
            sk.spring_out = s.spring_out; sk.damp_out = s.damp_out;
            sk.sprog_out = s.progress_factor_spring_out; sk.dprog_out = s.progress_factor_damp_out;
            R.beams[bi].shock_idx = (int)R.shocks.size();
            R.shocks.push_back(sk);
        }
        for (Shock3& s : mp->shocks3)
        {
            int n1 = resolveNode(c, s.nodes[0]), n2 = resolveNode(c, s.nodes[1]);
            int bi = addBeam(c, n1, n2, s.spring_in, s.damp_in);
            if (bi < 0) continue;
            float origL = R.beams[bi].L;
            float sb = s.short_bound, lb = s.long_bound;
            if ((s.options & Shock3::OPTION_m_METRIC) && origL > 1e-4f) { sb /= origL; lb /= origL; }
            if ((s.options & Shock3::OPTION_M_ABSOLUTE_METRIC) && origL > 1e-4f)
            {
                sb = std::fmin(1.0f, (origL - sb) / origL);
                lb = std::fmax(0.0f, (lb - origL) / origL);
            }
            R.beams[bi].L *= s.precompression;
            R.beams[bi].shock_kind = 3;
            R.beams[bi].shortbound = sb; R.beams[bi].longbound = lb;
            mini::SimShock sk;
            sk.sbd_spring = (s.beam_defaults && s.beam_defaults->GetScaledSpringiness() > 0.0f) ? s.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            sk.sbd_damp = (s.beam_defaults && s.beam_defaults->GetScaledDamping() > 0.0f) ? s.beam_defaults->GetScaledDamping() : 12000.0f;
            sk.spring_in = s.spring_in; sk.damp_in = s.damp_in;
            sk.spring_out = s.spring_out; sk.damp_out = s.damp_out;
            sk.split_in = s.split_vel_in; sk.dslow_in = s.damp_in_slow; sk.dfast_in = s.damp_in_fast;
            sk.split_out = s.split_vel_out; sk.dslow_out = s.damp_out_slow; sk.dfast_out = s.damp_out_fast;
            R.beams[bi].shock_idx = (int)R.shocks.size();
            R.shocks.push_back(sk);
        }
        for (Hydro& h : mp->hydros)
        {
            float k = h.beam_defaults ? h.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            float d = h.beam_defaults ? h.beam_defaults->GetScaledDamping() : 12000.0f;
            int bi = addBeam(c, resolveNode(c, h.nodes[0]), resolveNode(c, h.nodes[1]), k, d);
            if (bi < 0) continue;
            mini::SimBeam& sb = R.beams[bi];
            sb.hydro = true;
            sb.hydro_speed = h.lenghtening_factor;
            sb.hydro_speed_coupled = (h.options & Hydro::OPTION_s_DISABLE_ON_HIGH_SPEED) != 0;
            sb.hydro_dir = (h.options & Hydro::OPTION_n_INPUT_NORMAL) != 0 || h.options == 0;
            uint16_t am = 0;
            if (h.options & Hydro::OPTION_a_INPUT_AILERON)             am |= 1u;
            if (h.options & Hydro::OPTION_r_INPUT_RUDDER)              am |= 2u;
            if (h.options & Hydro::OPTION_e_INPUT_ELEVATOR)            am |= 4u;
            if (h.options & Hydro::OPTION_u_INPUT_AILERON_ELEVATOR)    am |= 8u;
            if (h.options & Hydro::OPTION_v_INPUT_InvAILERON_ELEVATOR) am |= 16u;
            if (h.options & Hydro::OPTION_x_INPUT_AILERON_RUDDER)      am |= 32u;
            if (h.options & Hydro::OPTION_y_INPUT_InvAILERON_RUDDER)   am |= 64u;
            if (h.options & Hydro::OPTION_g_INPUT_ELEVATOR_RUDDER)     am |= 128u;
            if (h.options & Hydro::OPTION_h_INPUT_InvELEVATOR_RUDDER)  am |= 256u;
            sb.hydro_aero = am;
            if (!sb.hydro_dir && !sb.hydro_speed_coupled && !sb.hydro_aero) sb.hydro = false;
        }
        for (Command2& cmd : mp->commands2)
        {
            int n1 = resolveNode(c, cmd.nodes[0]), n2 = resolveNode(c, cmd.nodes[1]);
            float k = cmd.beam_defaults ? cmd.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            float d = cmd.beam_defaults ? cmd.beam_defaults->GetScaledDamping() : 12000.0f;
            int bi = addBeam(c, n1, n2, k, d);
            if (bi < 0) continue;
            if (cmd.option_r_rope) R.beams[bi].is_rope = true;
            if (cmd.beam_defaults) R.beams[bi].strength = cmd.beam_defaults->GetScaledBreakingThreshold();

            float center_len = (cmd.max_extension > cmd.max_contraction)
                ? ((cmd.max_extension - cmd.max_contraction) * 0.5f + cmd.max_contraction)
                : ((cmd.max_contraction - cmd.max_extension) * 0.5f + cmd.max_extension);
            int stateIdx = R.num_command_states++;

            mini::SimCommandBeam cbC;
            cbC.key = (int)cmd.contract_key; cbC.beam_idx = bi; cbC.state_idx = stateIdx;
            cbC.speed = cmd.shorten_rate; cbC.boundary = cmd.max_contraction; cbC.center = center_len;
            cbC.engine_coupling = cmd.affect_engine; cbC.is_contraction = true;
            cbC.force_restricted = cmd.option_f_not_faster; cbC.autocenter = cmd.option_c_auto_center;
            cbC.needs_engine = cmd.needs_engine; cbC.is_1press = cmd.option_p_1press; cbC.is_1press_center = cmd.option_o_1press_center;

            mini::SimCommandBeam cbE = cbC;
            cbE.key = (int)cmd.extend_key; cbE.is_contraction = false;
            cbE.speed = cmd.lengthen_rate; cbE.boundary = cmd.max_extension;

            if (cbC.key >= 1 && cbC.key <= 96) R.command_beams.push_back(cbC);
            if (cbE.key >= 1 && cbE.key <= 96) R.command_beams.push_back(cbE);

            if (cmd.description != "hide" && cbC.key >= 1 && cbC.key <= 96 && cbE.key >= 1 && cbE.key <= 96)
            {
                bool exists = false;
                for (auto& qp : R.command_pairs)
                    if ((qp.key1 == cbC.key && qp.key2 == cbE.key) || (qp.key1 == cbE.key && qp.key2 == cbC.key))
                    { exists = true; if (!cmd.description.empty()) qp.description = cmd.description; break; }
                if (!exists) R.command_pairs.push_back({cbC.key, cbE.key, cmd.description});
            }
        }
        auto addRot = [&](const Rotator& rt, float force, float tol, std::string desc) {
            mini::SimRotator sr;
            sr.axis1 = resolveNode(c, rt.axis_nodes[0]); sr.axis2 = resolveNode(c, rt.axis_nodes[1]);
            for (int k = 0; k < 4; k++) { sr.nodes1[k] = resolveNode(c, rt.base_plate_nodes[k]); sr.nodes2[k] = resolveNode(c, rt.rotating_plate_nodes[k]); }
            sr.rate = rt.rate; sr.left_key = (int)rt.spin_left_key; sr.right_key = (int)rt.spin_right_key;
            sr.force = force; sr.tolerance = tol; sr.engine_coupling = rt.engine_coupling; sr.needs_engine = rt.needs_engine;
            if (sr.axis1 >= 0 && sr.axis2 >= 0)
            {
                R.rotators.push_back(sr);
                if (sr.left_key >= 1 && sr.left_key <= 96 && sr.right_key >= 1 && sr.right_key <= 96)
                {
                    bool exists = false;
                    for (auto& qp : R.command_pairs)
                        if ((qp.key1 == sr.left_key && qp.key2 == sr.right_key) || (qp.key1 == sr.right_key && qp.key2 == sr.left_key))
                        { exists = true; if (!desc.empty()) qp.description = desc; break; }
                    if (!exists) R.command_pairs.push_back({sr.left_key, sr.right_key, desc.empty() ? "Rotate" : desc});
                }
            }
        };
        for (const Rotator& rt : mp->rotators) addRot(rt, ROTATOR_FORCE_DEFAULT, ROTATOR_TOLERANCE_DEFAULT, "Rotate");
        for (const Rotator2& rt : mp->rotators2) addRot(rt, rt.rotating_force, rt.tolerance, rt.description);
        for (const Animator& an : mp->animators)
        {
            int n1 = resolveNode(c, an.nodes[0]), n2 = resolveNode(c, an.nodes[1]);
            float k = an.beam_defaults ? an.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            float d = an.beam_defaults ? an.beam_defaults->GetScaledDamping() : 12000.0f;
            int bi = addBeam(c, n1, n2, k, d);
            if (bi < 0) continue;
            mini::SimAnimator sa; sa.beam_idx = bi; sa.factor = an.lenghtening_factor;
            sa.short_limit = an.short_limit; sa.long_limit = an.long_limit;
            if (an.flags & Animator::OPTION_AIRSPEED) sa.flags |= mini::SimAnimator::F_AIRSPEED;
            if (an.flags & Animator::OPTION_VERTICAL_VELOCITY) sa.flags |= mini::SimAnimator::F_VVI;
            if (an.flags & Animator::OPTION_ALTIMETER_100K) sa.flags |= mini::SimAnimator::F_ALT_100K;
            if (an.flags & Animator::OPTION_ALTIMETER_10K)  sa.flags |= mini::SimAnimator::F_ALT_10K;
            if (an.flags & Animator::OPTION_ALTIMETER_1K)   sa.flags |= mini::SimAnimator::F_ALT_1K;
            if (an.flags & Animator::OPTION_ANGLE_OF_ATTACK) sa.flags |= mini::SimAnimator::F_AOA;
            if (an.flags & Animator::OPTION_FLAP) sa.flags |= mini::SimAnimator::F_FLAP;
            if (an.flags & Animator::OPTION_AIR_BRAKE) sa.flags |= mini::SimAnimator::F_AIRBRAKE;
            if (an.flags & Animator::OPTION_BOAT_RUDDER) sa.flags |= mini::SimAnimator::F_BRUDDER;
            if (an.flags & Animator::OPTION_BOAT_THROTTLE) sa.flags |= mini::SimAnimator::F_BTHROTTLE;
            if (an.flags & Animator::OPTION_ROLL) sa.flags |= mini::SimAnimator::F_ROLL;
            if (an.flags & Animator::OPTION_PITCH) sa.flags |= mini::SimAnimator::F_PITCH;
            if (an.flags & Animator::OPTION_BRAKES) sa.flags |= mini::SimAnimator::F_BRAKES;
            if (an.flags & Animator::OPTION_ACCEL) sa.flags |= mini::SimAnimator::F_ACCEL;
            if (an.flags & Animator::OPTION_CLUTCH) sa.flags |= mini::SimAnimator::F_CLUTCH;
            if (an.flags & Animator::OPTION_SPEEDO) sa.flags |= mini::SimAnimator::F_SPEEDO;
            if (an.flags & Animator::OPTION_TACHO) sa.flags |= mini::SimAnimator::F_TACHO;
            if (an.flags & Animator::OPTION_TURBO) sa.flags |= mini::SimAnimator::F_TURBO;
            if (an.flags & Animator::OPTION_PARKING) sa.flags |= mini::SimAnimator::F_PARKING;
            if (an.flags & Animator::OPTION_SHIFT_LEFT_RIGHT) sa.flags |= mini::SimAnimator::F_SHIFT_LR;
            if (an.flags & Animator::OPTION_SHIFT_BACK_FORTH) sa.flags |= mini::SimAnimator::F_SHIFT_BF;
            if (an.flags & Animator::OPTION_SEQUENTIAL_SHIFT) sa.flags |= mini::SimAnimator::F_SEQ_SHIFT;
            if (an.flags & Animator::OPTION_GEAR_SELECT) sa.flags |= mini::SimAnimator::F_GEAR_SEL;
            if (an.flags & Animator::OPTION_TORQUE) sa.flags |= mini::SimAnimator::F_TORQUE;
            if (an.flags & Animator::OPTION_DIFFLOCK) sa.flags |= mini::SimAnimator::F_DIFFLOCK;
            if (an.flags & Animator::OPTION_SHORT_LIMIT) sa.flags |= mini::SimAnimator::F_SHORT_LIM;
            if (an.flags & Animator::OPTION_LONG_LIMIT) sa.flags |= mini::SimAnimator::F_LONG_LIM;
            if (an.aero_animator.flags & AeroAnimator::OPTION_THROTTLE) { sa.flags |= mini::SimAnimator::F_AERO_THROTTLE; sa.param = (int)an.aero_animator.engine_idx; }
            if (an.aero_animator.flags & AeroAnimator::OPTION_RPM)      { sa.flags |= mini::SimAnimator::F_AERO_RPM; sa.param = (int)an.aero_animator.engine_idx; }
            if (an.aero_animator.flags & AeroAnimator::OPTION_TORQUE)   { sa.flags |= mini::SimAnimator::F_AERO_TORQUE; sa.param = (int)an.aero_animator.engine_idx; }
            if (an.aero_animator.flags & AeroAnimator::OPTION_PITCH)    { sa.flags |= mini::SimAnimator::F_AERO_PITCH; sa.param = (int)an.aero_animator.engine_idx; }
            if (an.aero_animator.flags & AeroAnimator::OPTION_STATUS)   { sa.flags |= mini::SimAnimator::F_AERO_STATUS; sa.param = (int)an.aero_animator.engine_idx; }
            R.animators.push_back(sa);
        }
        for (const Trigger& tr : mp->triggers)
        {
            int n1 = resolveNode(c, tr.nodes[0]), n2 = resolveNode(c, tr.nodes[1]);
            if (n1 < 0 || n2 < 0 || n1 == n2) continue;
            float rL = dist(R.nodes[n1], R.nodes[n2]);
            if (rL < 1e-4f) continue;
            mini::SimTrigger st;
            st.n1 = n1; st.n2 = n2; st.refL = rL;
            st.short_limit = tr.contraction_trigger_limit; st.long_limit = tr.expansion_trigger_limit;
            if (tr.options & Trigger::OPTION_c_COMMAND_STYLE) { st.short_limit = std::fabs(st.short_limit - 1.0f); st.long_limit -= 1.0f; }
            st.short_action = tr.shortbound_trigger_action; st.long_action = tr.longbound_trigger_action;
            st.boundary_timer = tr.boundary_timer > 0.0f ? tr.boundary_timer : 1.0f;
            if (tr.options & Trigger::OPTION_c_COMMAND_STYLE) st.opts |= mini::SimTrigger::O_CMD_STYLE;
            if (tr.options & Trigger::OPTION_x_START_DISABLED) st.opts |= mini::SimTrigger::O_START_DIS;
            if (tr.options & Trigger::OPTION_b_KEY_BLOCKER) st.opts |= mini::SimTrigger::O_KEY_BLOCK;
            if (tr.options & Trigger::OPTION_B_TRIGGER_BLOCKER) st.opts |= mini::SimTrigger::O_TRIG_BLOCK;
            if (tr.options & Trigger::OPTION_A_INV_TRIGGER_BLOCKER) st.opts |= mini::SimTrigger::O_INV_TRIG_BLOCK;
            if (tr.options & Trigger::OPTION_s_CMD_NUM_SWITCH) st.opts |= mini::SimTrigger::O_CMD_SWITCH;
            if (tr.options & Trigger::OPTION_h_UNLOCKS_HOOK_GROUP) st.opts |= mini::SimTrigger::O_HOOK_UNLOCK;
            if (tr.options & Trigger::OPTION_H_LOCKS_HOOK_GROUP) st.opts |= mini::SimTrigger::O_HOOK_LOCK;
            if (tr.options & Trigger::OPTION_t_CONTINUOUS) st.opts |= mini::SimTrigger::O_CONTINUOUS;
            if (tr.options & Trigger::OPTION_E_ENGINE_TRIGGER) st.opts |= mini::SimTrigger::O_ENGINE_TRIG;
            if (!(tr.options & (Trigger::OPTION_B_TRIGGER_BLOCKER | Trigger::OPTION_A_INV_TRIGGER_BLOCKER |
                                Trigger::OPTION_h_UNLOCKS_HOOK_GROUP | Trigger::OPTION_H_LOCKS_HOOK_GROUP |
                                Trigger::OPTION_E_ENGINE_TRIGGER)) && tr.longbound_trigger_action == -1)
                st.opts |= mini::SimTrigger::O_CMD_BLOCKER;
            R.triggers.push_back(st);
        }

        for (const RailGroup& rgDef : mp->railgroups)
        {
            int ri = buildRail(c, rgDef.node_list);
            if (ri >= 0) R.rail_groups[ri].id = rgDef.id;
        }
        for (const SlideNode& snDef : mp->slidenodes)
        {
            int snode = resolveNode(c, snDef.slide_node);
            if (snode < 0) continue;
            int railIdx = -1;
            if (snDef._railgroup_id_set)
            {
                for (size_t ri = 0; ri < R.rail_groups.size(); ri++)
                    if (R.rail_groups[ri].id == (unsigned int)snDef.railgroup_id) { railIdx = (int)ri; break; }
            }
            else if (!snDef.rail_node_ranges.empty())
                railIdx = buildRail(c, snDef.rail_node_ranges);
            if (railIdx < 0) continue;
            mini::SimSlideNode ssn;
            ssn.slide_node = snode; ssn.rail_idx = railIdx;
            if (snDef._spring_rate_set) ssn.spring_rate = snDef.spring_rate;
            if (snDef._break_force_set) ssn.break_force = snDef.break_force;
            if (snDef._tolerance_set)   ssn.tolerance = snDef.tolerance;
            if (snDef._attachment_rate_set) ssn.attach_rate = snDef.attachment_rate;
            if (snDef._max_attach_dist_set) ssn.attach_dist = snDef.max_attach_dist;
            R.slidenodes.push_back(ssn);
        }

        for (const Hook& hkDef : mp->hooks)
        {
            int hn = resolveNode(c, hkDef.node);
            if (hn < 0) continue;
            for (auto& hk : R.hooks)
            {
                if (hk.node != hn) continue;
                hk.lockrange = hkDef.option_hook_range; hk.lockspeed = hkDef.option_speed_coef * HOOK_SPEED_DEFAULT;
                hk.maxforce = hkDef.option_max_force; hk.group = hkDef.option_hookgroup; hk.lockgroup = hkDef.option_lockgroup;
                hk.timer_preset = hkDef.option_timer; hk.min_length = hkDef.option_min_range_meters;
                hk.selflock = hkDef.flag_self_lock; hk.nodisable = hkDef.flag_no_disable;
                if (hkDef.flag_auto_lock) { hk.autolock = true; if (hk.group == -1) hk.group = -2; }
                if (hkDef.flag_no_rope && hk.beam_idx >= 0) R.beams[hk.beam_idx].is_rope = false;
                break;
            }
        }
        for (const Ropable& rpDef : mp->ropables)
        {
            int rn = resolveNode(c, rpDef.node);
            if (rn >= 0) R.ropables.push_back({rn, rpDef.group, rpDef.has_multilock});
        }
        for (const Tie& tiDef : mp->ties)
        {
            int rn = resolveNode(c, tiDef.root_node);
            if (rn < 0 || R.nodes.size() < 2) continue;
            int n2 = (rn == 0) ? 1 : 0;
            float k = tiDef.beam_defaults ? tiDef.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            float d = tiDef.beam_defaults ? tiDef.beam_defaults->GetScaledDamping() : 12000.0f;
            int bi = addBeam(c, rn, n2, k, d);
            if (bi < 0) continue;
            R.beams[bi].is_rope = true;
            mini::SimTie st; st.root_node = rn; st.beam_idx = bi; st.group = tiDef.group;
            st.contract_speed = tiDef.auto_shorten_rate; st.max_stress = tiDef.max_stress;
            st.min_length = tiDef.min_length; st.max_reach = tiDef.max_reach_length;
            st.no_self_lock = (tiDef.options & Tie::OPTION_s_DISABLE_SELF_LOCK) != 0;
            R.ties.push_back(st);
        }
        for (const Rope& rpDef : mp->ropes)
        {
            int n1 = resolveNode(c, rpDef.root_node), n2 = resolveNode(c, rpDef.end_node);
            if (n1 < 0 || n2 < 0) continue;
            float k = rpDef.beam_defaults ? rpDef.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            float d = rpDef.beam_defaults ? rpDef.beam_defaults->GetScaledDamping() : 12000.0f;
            int bi = addBeam(c, n1, n2, k, d);
            if (bi < 0) continue;
            R.beams[bi].is_rope = true;
            R.ropes.push_back({n1, n2, bi, 0});
        }
    }

    std::unordered_map<int, std::pair<float, float>> sharedCabUV;
    bool anyTexcoords = false;
    for (Document::Module* mp : mods)
    {
        for (Submesh const& sm : mp->submeshes)
        {
            for (Texcoord const& tc : sm.texcoords)
            {
                int idx = resolveNode(c, tc.node);
                if (idx >= 0) { sharedCabUV[idx] = {tc.u, tc.v}; anyTexcoords = true; }
            }
            for (Cab const& cab : sm.cab_triangles)
            {
                int n0 = resolveNode(c, cab.nodes[0]);
                int n1 = resolveNode(c, cab.nodes[1]);
                int n2 = resolveNode(c, cab.nodes[2]);
                if (n0 < 0 || n1 < 0 || n2 < 0 || n0 == n1 || n1 == n2 || n0 == n2) continue;
                mini::SimTri t;
                t.n0 = n0; t.n1 = n1; t.n2 = n2; t.backmesh = sm.backmesh;
                t.contact = (cab.options & (Cab::OPTION_c_CONTACT | Cab::OPTION_p_10xTOUGHER | Cab::OPTION_u_INVULNERABLE)) != 0;
                t.buoyant = (cab.options & Cab::OPTION_b_BUOYANT) != 0;
                t.buoy_no_drag = (cab.options & Cab::OPTION_s_BUOYANT_NO_DRAG) != 0;
                t.buoy_only_drag = (cab.options & Cab::OPTION_r_BUOYANT_ONLY_DRAG) != 0;
                auto i0 = sharedCabUV.find(n0), i1 = sharedCabUV.find(n1), i2 = sharedCabUV.find(n2);
                if (i0 != sharedCabUV.end()) { t.u0 = i0->second.first; t.v0 = i0->second.second; }
                if (i1 != sharedCabUV.end()) { t.u1 = i1->second.first; t.v1 = i1->second.second; }
                if (i2 != sharedCabUV.end()) { t.u2 = i2->second.first; t.v2 = i2->second.second; }
                R.submesh_tris.push_back(t);
            }
        }
        if (!mp->submesh_groundmodel.empty()) R.submesh_groundmodel = mp->submesh_groundmodel[0];
        for (ManagedMaterial const& mm : mp->managedmaterials)
        {
            mini::ManagedMat out;
            out.name = mm.name;
            out.diffuse = (mm.diffuse_map == "-") ? "" : mm.diffuse_map;
            out.damaged = (mm.damaged_diffuse_map == "-") ? "" : mm.damaged_diffuse_map;
            out.spec = (mm.specular_map == "-") ? "" : mm.specular_map;
            out.double_sided = mm.options.double_sided;
            const char* ts = ManagedMaterial::TypeToStr(mm.type);
            if (ts)
            {
                std::string lts = ts;
                for (char& ch : lts) ch = (char)std::tolower((unsigned char)ch);
                if (lts.find("transparent") != std::string::npos) out.transparent = true;
            }
            R.managed_materials.push_back(out);
        }
        for (MaterialFlareBinding const& mfb : mp->materialflarebindings)
            R.material_flares.push_back({(int)mfb.flare_number, mfb.material_name});
        for (GuiSettings const& gs : mp->guisettings)
        {
            if (gs.key == "speedoMax")
            {
                float mk = (float)std::atof(gs.value.c_str());
                if (mk > 10.0f && mk < 32000.0f) R.speedo_max_kph = mk;
            }
            else if (gs.key == "tachoMaterial") R.tacho_material = gs.value;
            else if (gs.key == "speedoMaterial") R.speedo_material = gs.value;
        }
        for (Flexbody const& fb : mp->flexbodies)
        {
            mini::SimFlexbody sfb;
            sfb.ref = resolveNode(c, fb.reference_node);
            sfb.nx = resolveNode(c, fb.x_axis_node);
            sfb.ny = resolveNode(c, fb.y_axis_node);
            sfb.ox = fb.offset.x; sfb.oy = fb.offset.y; sfb.oz = fb.offset.z;
            sfb.rx = fb.rotation.x; sfb.ry = fb.rotation.y; sfb.rz = fb.rotation.z;
            sfb.mesh_name = fb.mesh_name;
            sfb.cam_mode = fb.camera_settings.mode;
            sfb.anims = convertAnims(fb.animations);
            for (Node::Ref const& nr : fb.node_list)
            {
                int idx = resolveNode(c, nr);
                if (idx >= 0) sfb.forset.push_back(idx);
            }
            for (Node::Range const& rng : fb.node_list_to_import)
            {
                if (rng.IsRange())
                {
                    int a = resolveNode(c, rng.start), b = resolveNode(c, rng.end);
                    if (a >= 0 && b >= 0)
                    {
                        if (a > b) std::swap(a, b);
                        for (int k = a; k <= b; k++) sfb.forset.push_back(k);
                    }
                }
                else
                {
                    int a = resolveNode(c, rng.start);
                    if (a >= 0) sfb.forset.push_back(a);
                }
            }
            for (Forvert const& fv : fb.forvert)
            {
                int nr = resolveNode(c, fv.node_ref), nx = resolveNode(c, fv.node_x), ny = resolveNode(c, fv.node_y);
                if (nr >= 0 && nx >= 0 && ny >= 0)
                    sfb.forverts.push_back({nr, nx, ny, fv.vert_index});
            }
            if (!sfb.mesh_name.empty()) R.flexbodies.push_back(std::move(sfb));
        }
        for (Prop const& pr : mp->props)
        {
            mini::SimProp sp;
            sp.ref = resolveNode(c, pr.reference_node);
            sp.nx = resolveNode(c, pr.x_axis_node);
            sp.ny = resolveNode(c, pr.y_axis_node);
            sp.ox = pr.offset.x; sp.oy = pr.offset.y; sp.oz = pr.offset.z;
            sp.rx = pr.rotation.x; sp.ry = pr.rotation.y; sp.rz = pr.rotation.z;
            sp.mesh_name = pr.mesh_name;
            sp.cam_mode = pr.camera_settings.mode;
            sp.anims = convertAnims(pr.animations);
            if (pr.special == RigDef::SpecialProp::BEACON)
            { sp.beacon_type = 'b'; sp.br = pr.special_prop_beacon.color.r; sp.bg = pr.special_prop_beacon.color.g; sp.bb = pr.special_prop_beacon.color.b; }
            else if (pr.special == RigDef::SpecialProp::REDBEACON)
            { sp.beacon_type = 'r'; sp.br = 1.0f; sp.bg = 0.08f; sp.bb = 0.08f; }
            else if (pr.special == RigDef::SpecialProp::LIGHTBAR)
            { sp.beacon_type = 'p'; R.is_police = true; }
            else if (pr.special == RigDef::SpecialProp::AERO_PROP_SPIN)
            { sp.is_aero_spin = true; }
            else if (pr.special == RigDef::SpecialProp::AERO_PROP_BLADE)
            { sp.is_aero_blade = true; }
            if (pr.special == RigDef::SpecialProp::DASHBOARD_LEFT || pr.special == RigDef::SpecialProp::DASHBOARD_RIGHT)
            {
                sp.has_dashboard = true;
                sp.wheel_mesh = pr.special_prop_dashboard.mesh_name;
                sp.wheel_rot_deg = pr.special_prop_dashboard.rotation_angle;
                sp.wheel_off_set = true;
                if (pr.special_prop_dashboard._offset_is_set)
                {
                    sp.wox = pr.special_prop_dashboard.offset.x;
                    sp.woy = pr.special_prop_dashboard.offset.y;
                    sp.woz = pr.special_prop_dashboard.offset.z;
                }
                else if (pr.special == RigDef::SpecialProp::DASHBOARD_LEFT)
                {
                    sp.wox = -0.67f; sp.woy = -0.61f; sp.woz = 0.24f;
                }
                else
                {
                    sp.wox = 0.67f; sp.woy = -0.61f; sp.woz = 0.24f;
                }
            }
            for (auto const& an : pr.animations)
                if ((an.source & Animation::SOURCE_EVENT) && !an.event_name.empty()) R.net_anim_key_count++;
            if (!sp.mesh_name.empty() || sp.has_dashboard || sp.beacon_type != 0) R.props.push_back(std::move(sp));
        }
        auto addFlare = [&](FlareBase const& fl) {
            int nref = resolveNode(c, fl.reference_node), nx = resolveNode(c, fl.node_axis_x), ny = resolveNode(c, fl.node_axis_y);
            if (nref < 0 || nx < 0 || ny < 0) return;
            mini::SimFlare sf;
            sf.ref = nref; sf.nx = nx; sf.ny = ny; sf.ox = fl.offset.x; sf.oy = fl.offset.y; sf.oz = fl.offset.z;
            bool usingDefMat = (fl.material_name.empty() || fl.material_name == "default");
            RoR::FlareType ft = fl.type;
            if (ft == RoR::FlareType::HEADLIGHT && !usingDefMat) ft = RoR::FlareType::TAIL_LIGHT;
            switch (ft)
            {
            case RoR::FlareType::HEADLIGHT:     sf.type = mini::SimFlare::HEADLIGHT; sf.cr=1.0f; sf.cg=0.96f; sf.cb=0.86f; break;
            case RoR::FlareType::HIGH_BEAM:     sf.type = mini::SimFlare::HIGH_BEAM; sf.cr=1.0f; sf.cg=0.98f; sf.cb=0.94f; break;
            case RoR::FlareType::FOG_LIGHT:     sf.type = mini::SimFlare::FOG_LIGHT; sf.cr=1.0f; sf.cg=0.92f; sf.cb=0.65f; break;
            case RoR::FlareType::SIDELIGHT:     sf.type = mini::SimFlare::SIDELIGHT; sf.cr=1.0f; sf.cg=0.68f; sf.cb=0.18f; break;
            case RoR::FlareType::TAIL_LIGHT:    sf.type = mini::SimFlare::TAIL_LIGHT; sf.cr=1.0f; sf.cg=0.10f; sf.cb=0.08f; break;
            case RoR::FlareType::BRAKE_LIGHT:   sf.type = mini::SimFlare::BRAKE_LIGHT; sf.cr=1.0f; sf.cg=0.08f; sf.cb=0.06f; break;
            case RoR::FlareType::REVERSE_LIGHT: sf.type = mini::SimFlare::REVERSE_LIGHT; sf.cr=0.95f; sf.cg=0.97f; sf.cb=1.0f; break;
            case RoR::FlareType::BLINKER_LEFT:  sf.type = mini::SimFlare::BLINKER_LEFT; sf.cr=1.0f; sf.cg=0.58f; sf.cb=0.06f; break;
            case RoR::FlareType::BLINKER_RIGHT: sf.type = mini::SimFlare::BLINKER_RIGHT; sf.cr=1.0f; sf.cg=0.58f; sf.cb=0.06f; break;
            case RoR::FlareType::USER:
                if (fl.control_number == 12) { sf.type = mini::SimFlare::DASHBOARD; sf.cr=0.15f; sf.cg=0.95f; sf.cb=0.25f; }
                else { sf.type = mini::SimFlare::USER; sf.control_num = std::max(0, fl.control_number - 1); sf.cr=1.0f; sf.cg=0.88f; sf.cb=0.55f; }
                break;
            case RoR::FlareType::DASHBOARD:     sf.type = mini::SimFlare::DASHBOARD; sf.cr=0.15f; sf.cg=0.95f; sf.cb=0.25f; break;
            default: return;
            }
            if (!usingDefMat)
            {
                std::string lm = fl.material_name;
                for (char& ch : lm) ch = (char)std::tolower((unsigned char)ch);
                if (lm.find("red") != std::string::npos || lm.find("brake") != std::string::npos) { sf.cr=1.0f; sf.cg=0.10f; sf.cb=0.08f; }
                else if (lm.find("blink") != std::string::npos || lm.find("amber") != std::string::npos || lm.find("orange") != std::string::npos) { sf.cr=1.0f; sf.cg=0.58f; sf.cb=0.06f; }
                else if (lm.find("blue") != std::string::npos) { sf.cr=0.15f; sf.cg=0.45f; sf.cb=1.0f; }
                else if (lm.find("green") != std::string::npos) { sf.cr=0.15f; sf.cg=0.95f; sf.cb=0.25f; }
                else if (lm.find("white") != std::string::npos || lm.find("rev") != std::string::npos) { sf.cr=0.96f; sf.cg=0.98f; sf.cb=1.0f; }
            }
            int bd = fl.blink_delay_milis;
            if (bd == -2) bd = (ft == RoR::FlareType::BLINKER_LEFT || ft == RoR::FlareType::BLINKER_RIGHT) ? -1 : 0;
            sf.blink_delay = (bd == -1) ? 0.5f : (bd > 0 ? (float)bd / 1000.0f : 0.0f);
            float sz = fl.size;
            if (sz == -2.0f && ft == RoR::FlareType::HEADLIGHT) sz = 1.0f;
            else if ((sz == -2.0f && ft != RoR::FlareType::HEADLIGHT) || sz <= 0.0f) sz = 0.5f;
            sf.size = sz;
            R.flares.push_back(sf);
        };
        for (Flare2 const& fl : mp->flares2) addFlare(fl);
        for (Flare3 const& fl : mp->flares3) addFlare(fl);
        if (!mp->engine.empty())
        {
            const RigDef::Engine& e = mp->engine.back();
            mini::EngineDef& d = R.engine;
            d.present = true;
            d.min_rpm = e.shift_down_rpm; d.max_rpm = e.shift_up_rpm; d.torque = e.torque;
            d.diff_ratio = e.global_gear_ratio; d.reverse_ratio = e.reverse_gear_ratio; d.neutral_ratio = e.neutral_gear_ratio;
            d.gears = e.gear_ratios;
        }
        if (!mp->engoption.empty())
        {
            const RigDef::Engoption& o = mp->engoption.back();
            mini::EngineDef& d = R.engine;
            d.inertia = o.inertia; d.type = (char)o.type; d.clutch_force = o.clutch_force;
            d.shift_time = o.shift_time; d.clutch_time = o.clutch_time; d.post_shift_time = o.post_shift_time;
            d.idle_rpm = o.idle_rpm; d.stall_rpm = o.stall_rpm;
            d.max_idle_mixture = o.max_idle_mixture; d.min_idle_mixture = o.min_idle_mixture;
            d.braking_torque = o.braking_torque;
        }
        if (!mp->engturbo.empty())
        {
            const RigDef::Engturbo& et = mp->engturbo.back();
            mini::EngineDef& d = R.engine;
            d.has_turbo = true; d.turbo_ver = et.version; d.turbo_inertia = et.tinertiaFactor; d.num_turbos = et.nturbos;
            d.t_p1 = et.param1; d.t_p2 = et.param2; d.t_p3 = et.param3; d.t_p4 = et.param4;
            d.t_p5 = et.param5; d.t_p6 = et.param6; d.t_p7 = et.param7; d.t_p8 = et.param8;
            d.t_p9 = et.param9; d.t_p10 = et.param10; d.t_p11 = et.param11;
        }
        if (!mp->extcamera.empty())
        {
            const auto& ec = mp->extcamera.back();
            R.extcam_mode = (int)ec.mode;
            if (ec.mode == RoR::ExtCameraMode::NODE) R.extcam_node = resolveNode(c, ec.node);
        }
        if (!mp->default_skin.empty()) R.default_skin = mp->default_skin.back().skin_name;
        if (!mp->cruisecontrol.empty())
        {
            R.has_cruisecontrol = true;
            R.cc_min_speed = mp->cruisecontrol.back().min_speed;
            R.cc_autobrake = mp->cruisecontrol.back().autobrake;
        }
        if (!mp->speedlimiter.empty() && mp->speedlimiter.back().is_enabled)
        {
            R.has_speedlimiter = true;
            R.max_speed_ms = mp->speedlimiter.back().max_speed;
        }
        if (!mp->fusedrag.empty() && !R.nodes.empty())
        {
            const auto& fd = mp->fusedrag.back();
            int nf = resolveNode(c, fd.front_node);
            int nb = resolveNode(c, fd.rear_node);
            if (nb < 0) nb = nf;
            float width = fd.approximate_width;
            if (fd.autocalc)
            {
                float zmin = 1e9f, zmax = -1e9f, ymin = 1e9f, ymax = -1e9f;
                for (const auto& nd : R.nodes)
                {
                    if (nd.tyre) continue;
                    zmin = std::fmin(zmin, nd.z); zmax = std::fmax(zmax, nd.z);
                    ymin = std::fmin(ymin, nd.y); ymax = std::fmax(ymax, nd.y);
                }
                width = std::max(0.1f, (zmax - zmin) * (ymax - ymin) * std::max(0.05f, fd.area_coefficient));
            }
            R.has_fusedrag = true;
            R.fusedrag_front = nf; R.fusedrag_back = nb;
            R.fusedrag_width = width; R.fusedrag_airfoil = fd.airfoil_name;
            float areaK = std::max(0.0f, fd.area_coefficient * std::max(0.5f, width));
            R.fusedrag_area_k = (0.5f * 1.2f * 0.08f * areaK) / (float)R.nodes.size();
        }
        if (!mp->set_collision_range.empty())
            R.collision_range = std::max(0.15f, std::min(1.5f, mp->set_collision_range.back().node_collision_range));
        for (const auto& wd : mp->wheeldetachers)
            R.wheel_detachers.push_back({wd.wheel_id, wd.detacher_group});
        for (const auto& w : mp->wings)
        {
            mini::SimWing sw;
            bool okW = true;
            for (int k = 0; k < 8; k++)
            {
                sw.n[k] = resolveNode(c, w.nodes[k]);
                if (sw.n[k] < 0) { okW = false; break; }
            }
            if (!okW) continue;
            for (int k = 0; k < 8; k++) sw.tex_coords[k] = w.tex_coords[k];
            sw.control = (char)w.control_surface;
            sw.chord_point = w.chord_point;
            sw.min_def = w.min_deflection;
            sw.max_def = w.max_deflection;
            sw.efficacy = w.efficacy_coef;
            sw.airfoil_name = w.airfoil;
            R.wings.push_back(std::move(sw));
        }
        for (const auto& ab : mp->airbrakes)
        {
            mini::SimAirbrake sab;
            sab.ref = resolveNode(c, ab.reference_node);
            sab.nx = resolveNode(c, ab.x_axis_node);
            sab.ny = resolveNode(c, ab.y_axis_node);
            sab.nadd = resolveNode(c, ab.aditional_node);
            sab.ox = ab.offset.x; sab.oy = ab.offset.y; sab.oz = ab.offset.z;
            sab.width = ab.width; sab.height = ab.height;
            sab.max_ang = ab.max_inclination_angle; sab.lift_k = ab.lift_coefficient;
            sab.tx1 = ab.texcoord_x1; sab.ty1 = ab.texcoord_y1; sab.tx2 = ab.texcoord_x2; sab.ty2 = ab.texcoord_y2;
            if (sab.ref >= 0 && sab.nx >= 0 && sab.ny >= 0) R.airbrakes.push_back(sab);
        }
        for (const auto& pp : mp->pistonprops)
        {
            mini::SimAeroProp sap;
            sap.ref = resolveNode(c, pp.reference_node);
            sap.axis = resolveNode(c, pp.axis_node);
            sap.couple = resolveNode(c, pp.couple_node);
            for (int k = 0; k < 4; k++) sap.tips[k] = resolveNode(c, pp.blade_tip_nodes[k]);
            sap.num_blades = (sap.tips[2] < 0) ? 2 : ((sap.tips[3] < 0) ? 3 : 4);
            sap.power_kw = pp.turbine_power_kW; sap.pitch = pp.pitch;
            sap.is_piston = true; sap.airfoil_name = pp.airfoil;
            if (sap.ref >= 0 && sap.axis >= 0) R.aeroprops.push_back(sap);
        }
        for (const auto& tp : mp->turboprops2)
        {
            mini::SimAeroProp sap;
            sap.ref = resolveNode(c, tp.reference_node);
            sap.axis = resolveNode(c, tp.axis_node);
            sap.couple = resolveNode(c, tp.couple_node);
            for (int k = 0; k < 4; k++) sap.tips[k] = resolveNode(c, tp.blade_tip_nodes[k]);
            sap.num_blades = (sap.tips[2] < 0) ? 2 : ((sap.tips[3] < 0) ? 3 : 4);
            sap.power_kw = tp.turbine_power_kW; sap.pitch = -10.0f; sap.is_piston = false; sap.airfoil_name = tp.airfoil;
            if (sap.ref >= 0 && sap.axis >= 0) R.aeroprops.push_back(sap);
        }
        for (const auto& tj : mp->turbojets)
        {
            mini::SimTurbojet stj;
            stj.front = resolveNode(c, tj.front_node);
            stj.back  = resolveNode(c, tj.back_node);
            stj.side  = resolveNode(c, tj.side_node);
            stj.reversible = (tj.is_reversable != 0);
            stj.dry_thrust = tj.dry_thrust; stj.wet_thrust = tj.wet_thrust;
            stj.front_diam = tj.front_diameter > 0.05f ? tj.front_diameter : 0.8f;
            stj.back_diam  = tj.back_diameter  > 0.05f ? tj.back_diameter  : 0.8f;
            stj.nozzle_len = tj.nozzle_length  > 0.05f ? tj.nozzle_length  : 0.8f;
            if (stj.front >= 0 && stj.back >= 0) R.turbojets.push_back(stj);
        }
        for (const auto& sp : mp->screwprops)
        {
            mini::SimScrewprop ssp;
            ssp.prop = resolveNode(c, sp.prop_node);
            ssp.back = resolveNode(c, sp.back_node);
            ssp.top  = resolveNode(c, sp.top_node);
            ssp.power = sp.power;
            if (ssp.prop >= 0 && ssp.back >= 0 && ssp.top >= 0) R.screwprops.push_back(ssp);
        }
        for (const auto& cb : mp->collisionboxes)
        {
            std::vector<int> box;
            for (const auto& nr : cb.nodes) { int ni = resolveNode(c, nr); if (ni >= 0) box.push_back(ni); }
            if (!box.empty()) R.col_boxes.push_back(std::move(box));
        }
        for (const auto& ex : mp->exhausts)
        {
            int r = resolveNode(c, ex.reference_node), d = resolveNode(c, ex.direction_node);
            if (r >= 0 && d >= 0) R.exhausts.push_back({r, d, ex.particle_name});
        }
        for (const auto& pt : mp->particles)
        {
            int em = resolveNode(c, pt.emitter_node), rf = resolveNode(c, pt.reference_node);
            if (em >= 0 && rf >= 0) R.particles.push_back({em, rf, pt.particle_system_name});
        }
        for (const auto& vc : mp->videocameras)
        {
            mini::SimVideoCam svc;
            svc.ref = resolveNode(c, vc.reference_node);
            svc.left = resolveNode(c, vc.left_node);
            svc.bottom = resolveNode(c, vc.bottom_node);
            svc.alt_ref = resolveNode(c, vc.alt_reference_node);
            svc.alt_ori = resolveNode(c, vc.alt_orientation_node);
            if (svc.alt_ref < 0) svc.alt_ref = svc.ref;
            svc.ox = vc.offset.x; svc.oy = vc.offset.y; svc.oz = vc.offset.z;
            svc.rx = vc.rotation.x; svc.ry = vc.rotation.y; svc.rz = vc.rotation.z;
            svc.fov = vc.field_of_view > 5.0f ? vc.field_of_view : 45.0f;
            svc.tex_w = vc.texture_width > 0 ? (int)vc.texture_width : 256;
            svc.tex_h = vc.texture_height > 0 ? (int)vc.texture_height : 256;
            svc.near_clip = vc.min_clip_distance > 0.05f ? vc.min_clip_distance : 0.25f;
            svc.far_clip = vc.max_clip_distance > 5.0f ? vc.max_clip_distance : 500.0f;
            svc.role = (int)vc.camera_role;
            svc.cam_mode = vc.camera_mode;
            svc.material_name = vc.material_name;
            if (svc.ref >= 0 && svc.left >= 0 && svc.bottom >= 0 && !svc.material_name.empty())
                R.videocameras.push_back(std::move(svc));
        }
        for (const auto& cr : mp->camerarail)
        {
            std::vector<int> rail;
            for (const auto& nr : cr.nodes) { int ni = resolveNode(c, nr); if (ni >= 0) rail.push_back(ni); }
            if (rail.size() >= 2) R.cam_rails.push_back(std::move(rail));
        }
        if (!mp->torquecurve.empty())
        {
            const RigDef::TorqueCurve& t = mp->torquecurve.back();
            R.engine.curve.clear();
            if (!t.predefined_func_name.empty())
            {
                if (!mini::PredefinedTorqueCurve(t.predefined_func_name, R.engine.curve)) c.warnings++;
            }
            else for (const auto& sm : t.samples) R.engine.curve.push_back({sm.power, sm.torque_percent});
        }
        if (!mp->tractioncontrol.empty())
        {
            const RigDef::TractionControl& t = mp->tractioncontrol.back();
            R.tc_on = t.attr_is_on;
            R.tc_ratio = std::fmin(std::fmax(t.regulation_force, 1.0f), 20.0f);
            float pulse = t.pulse_per_sec; if (pulse <= 1.0f || pulse >= 2000.0f) pulse = 2000.0f;
            R.tc_pulse_time = 1.0f / pulse;
        }
        if (!mp->antilockbrakes.empty())
        {
            const RigDef::AntiLockBrakes& a = mp->antilockbrakes.back();
            R.alb_on = a.attr_is_on;
            R.alb_ratio = std::fmin(std::fmax(a.regulation_force, 1.0f), 20.0f);
            R.alb_minspeed = std::fmax(0.5f, (float)a.min_speed / 3.6f);
            float pulse = a.pulse_per_sec; if (pulse <= 1.0f || pulse >= 2000.0f) pulse = 2000.0f;
            R.alb_pulse_time = 1.0f / pulse;
        }
        if (!mp->brakes.empty())
        {
            R.brake_force = mp->brakes.back().default_braking_force;
            R.handbrake_force = mp->brakes.back().parking_brake_force > 0 ? mp->brakes.back().parking_brake_force : 2.0f * R.brake_force;
        }
        for (const RigDef::Axle& ax : mp->axles)
        {
            auto findWheel = [&](const RigDef::Node::Ref& r1, const RigDef::Node::Ref& r2) -> int {
                int n1 = resolveNode(c, r1), n2 = resolveNode(c, r2);
                for (size_t i = 0; i < R.wheel_list.size(); i++)
                {
                    const mini::SimWheel& w = R.wheel_list[i];
                    if ((w.axis1 == n1 && w.axis2 == n2) || (w.axis1 == n2 && w.axis2 == n1)) return (int)i;
                }
                return -1;
            };
            int w1 = findWheel(ax.wheels[0][0], ax.wheels[0][1]), w2 = findWheel(ax.wheels[1][0], ax.wheels[1][1]);
            if (w1 < 0 || w2 < 0) { c.warnings++; continue; }
            mini::DiffDef dd; dd.a = w1; dd.b = w2;
            for (RigDef::DifferentialType t : ax.options) dd.kinds.push_back((char)t);
            if (dd.kinds.empty()) { dd.kinds.push_back('o'); dd.kinds.push_back('l'); }
            R.wheel_diffs.push_back(dd);
        }
        for (const RigDef::InterAxle& ia : mp->interaxles)
        {
            if (ia.a1 == ia.a2 || std::min(ia.a1, ia.a2) < 0 || std::max(ia.a1, ia.a2) >= (int)R.wheel_diffs.size()) continue;
            mini::DiffDef dd; dd.a = ia.a1; dd.b = ia.a2;
            for (RigDef::DifferentialType t : ia.options) dd.kinds.push_back((char)t);
            if (dd.kinds.empty()) dd.kinds.push_back('l');
            R.axle_diffs.push_back(dd);
        }
        if (!mp->transfercase.empty())
        {
            const RigDef::TransferCase& tc = mp->transfercase.back();
            if (tc.a1 != tc.a2 && tc.a1 >= 0 && std::max(tc.a1, tc.a2) < (int)R.wheel_diffs.size() && (tc.a2 >= 0 || tc.has_2wd))
            {
                R.transfercase.present = true; R.transfercase.a1 = tc.a1; R.transfercase.a2 = tc.a2;
                R.transfercase.has_2wd = tc.has_2wd; R.transfercase.has_2wd_lo = tc.has_2wd_lo; R.transfercase.gear_ratios = tc.gear_ratios;
            }
        }
        for (auto const& cam : mp->cameras)
        {
            mini::SimCamera scm;
            scm.pos  = resolveNode(c, cam.center_node);
            scm.dir  = resolveNode(c, cam.back_node);
            scm.roll = resolveNode(c, cam.left_node);
            if (scm.pos >= 0 && scm.dir >= 0 && scm.roll >= 0) R.cameras.push_back(scm);
        }
        if (!mp->cameras.empty())
        {
            R.cam_center = resolveNode(c, mp->cameras[0].center_node);
            R.cam_back = resolveNode(c, mp->cameras[0].back_node);
            R.cam_left = resolveNode(c, mp->cameras[0].left_node);
        }
        for (size_t ci = 0; ci < mp->cinecam.size(); ci++)
        {
            Cinecam const& cc = mp->cinecam[ci];
            mini::SimCinecam sc;
            sc.x = cc.position.x; sc.y = cc.position.y; sc.z = cc.position.z;
            sc.node_idx = -1;
            for (int k = 0; k < 8; k++) sc.nodes[k] = resolveNode(c, cc.nodes[k]);
            R.cinecams.push_back(sc);
        }
        for (SoundSource const& ss : mp->soundsources)
        {
            if (!ss.sound_script_name.empty())
            {
                int ni = resolveNode(c, ss.node);
                R.soundsources.push_back({ni >= 0 ? ni : 0, ss.sound_script_name});
            }
        }
        for (SoundSource2 const& ss : mp->soundsources2)
        {
            if (!ss.sound_script_name.empty())
            {
                int ni = resolveNode(c, ss.node);
                R.soundsources.push_back({ni >= 0 ? ni : 0, ss.sound_script_name});
            }
        }
        if (!mp->globals.empty())
        {
            R.dry_mass = mp->globals.back().dry_mass;
            R.cargo_mass = mp->globals.back().cargo_mass;
            R.submesh_material = mp->globals.back().material_name;
        }
    }
    R.has_cab_visual = anyTexcoords;
    if (R.handbrake_force <= 0.0f) R.handbrake_force = 2.0f * R.brake_force;
    R.has_axles = !R.wheel_diffs.empty();
    {
        size_t ck = 0;
        for (size_t ni = 0; ni < R.nodes.size() && ck < R.cinecams.size(); ni++)
            if (R.nodes[ni].is_cinecam) R.cinecams[ck++].node_idx = (int)ni;
    }
    if (!R.cinecams.empty())
    {
        R.has_cinecam = true;
        R.cinecam_x = R.cinecams[0].x;
        R.cinecam_y = R.cinecams[0].y;
        R.cinecam_z = R.cinecams[0].z;
    }
    if (R.dry_mass <= 0.0f) R.dry_mass = 1000.0f;

    int masscount = 0;
    for (const mini::SimNode& n : R.nodes)
        if (!n.tyre && n.loaded && !n.override_mass) masscount++;
    for (mini::SimNode& n : R.nodes)
    {
        if (n.tyre) continue;
        if (!n.loaded) n.mass = 0.0f;
        else if (!n.override_mass) n.mass = masscount > 0 ? R.cargo_mass / (float)masscount : 0.0f;
        else n.mass = n.override_weight;
    }

    double len = 0.0;
    for (const mini::SimBeam& b : R.beams)
    {
        if (b.is_virtual) continue;
        double half = b.L / 2.0;
        if (!R.nodes[b.n1].tyre) len += half;
        if (!R.nodes[b.n2].tyre) len += half;
    }
    if (len > 0.0)
    {
        for (const mini::SimBeam& b : R.beams)
        {
            if (b.is_virtual) continue;
            double half_mass = b.L * R.dry_mass / len / 2.0;
            if (!R.nodes[b.n1].tyre) R.nodes[b.n1].mass += (float)half_mass;
            if (!R.nodes[b.n2].tyre) R.nodes[b.n2].mass += (float)half_mass;
        }
    }
    for (const mini::SimRope& rp : R.ropes)
        if (rp.end_node >= 0 && rp.end_node < (int)R.nodes.size()) R.nodes[rp.end_node].mass = 100.0f;
    for (mini::SimNode& n : R.nodes)
        if (n.is_cinecam) n.mass = n.cinecam_mass;
    for (mini::SimNode& n : R.nodes)
        if (!n.tyre && !(R.minimass_skip_loaded && n.loaded) && n.mass < n.minimass)
            n.mass = n.minimass;

    for (size_t ai = 0; ai < R.aeroprops.size(); ai++)
    {
        const auto& ap = R.aeroprops[ai];
        if (ap.ref < 0 || ap.tips[0] < 0 || ap.ref >= (int)R.nodes.size() || ap.tips[0] >= (int)R.nodes.size()) continue;
        float scale = dist(R.nodes[ap.ref], R.nodes[ap.tips[0]]) / 2.25f;
        for (auto& pr : R.props)
            if (pr.ref == ap.ref && (pr.is_aero_spin || pr.is_aero_blade))
            { pr.aero_engine_idx = (int)ai; pr.aero_scale = scale; }
    }

    if (tuneup)
    {
        for (const auto& nt : tuneup->node_tweaks)
            if (nt.node >= 0 && nt.node < (int)R.nodes.size()) { R.nodes[nt.node].x = nt.x; R.nodes[nt.node].y = nt.y; R.nodes[nt.node].z = nt.z; }
        auto rmIdx = [](auto& vec, const std::vector<int>& bad) {
            if (bad.empty()) return;
            using ElemT = std::decay_t<decltype(vec[0])>; for (int idx : bad) if (idx >= 0 && idx < (int)vec.size()) vec[idx] = ElemT{};
        };
        rmIdx(R.props, tuneup->unwanted_props);
        rmIdx(R.flexbodies, tuneup->unwanted_flex);
        rmIdx(R.exhausts, tuneup->unwanted_exhausts);
    }
    if (out_warnings) *out_warnings = c.warnings;
    return R;
}
