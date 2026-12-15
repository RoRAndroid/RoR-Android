// mini_spawner.cpp
// Повторяет логику ActorSpawner.cpp из RoR: узлы, балки, колёса, трансмиссия, субмеши,
// flexbodies, props (руль, педали, стрелки, КПП), managedmaterials и все cinecam.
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
        else continue;

        if (a.mode & Animation::MODE_ROTATION_X) sa.mode |= mini::SimAnim::ROT_X;
        if (a.mode & Animation::MODE_ROTATION_Y) sa.mode |= mini::SimAnim::ROT_Y;
        if (a.mode & Animation::MODE_ROTATION_Z) sa.mode |= mini::SimAnim::ROT_Z;
        if (a.mode & Animation::MODE_OFFSET_X)   sa.mode |= mini::SimAnim::OFF_X;
        if (a.mode & Animation::MODE_OFFSET_Y)   sa.mode |= mini::SimAnim::OFF_Y;
        if (a.mode & Animation::MODE_OFFSET_Z)   sa.mode |= mini::SimAnim::OFF_Z;
        sa.ratio = a.ratio;
        sa.lower = a.lower_limit;
        sa.upper = a.upper_limit;
        out.push_back(sa);
    }
    return out;
}

void buildSingleRingWheel(Ctx& c, BaseWheel const& w, float radius, float spring, float damping,
                          std::string const& meshName = "", std::string const& matName = "",
                          float rimRadius = 0.0f, bool sideLeft = true)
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
    const float rim_k = w.beam_defaults ? w.beam_defaults->springiness : 9000000.0f;
    const float rim_d = w.beam_defaults ? w.beam_defaults->damping_constant : 12000.0f;
    int rig = resolveNode(c, w.rigidity_node);
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        int outer = base + i * 2, inner = outer + 1;
        int next_outer = base + ((i + 1) % w.num_rays) * 2, next_inner = next_outer + 1;
        addBeam(c, a1, outer, tyre_k, tyre_d);
        addBeam(c, a2, inner, tyre_k, tyre_d);
        addBeam(c, a2, outer, tyre_k, tyre_d);
        addBeam(c, a1, inner, tyre_k, tyre_d);
        addBeam(c, outer, inner, rim_k, rim_d);
        addBeam(c, outer, next_outer, rim_k, rim_d);
        addBeam(c, inner, next_inner, rim_k, rim_d);
        addBeam(c, inner, next_outer, rim_k, rim_d);
        if (rig >= 0)
        {
            addBeam(c, rig, outer, rim_k, rim_d);
            addBeam(c, rig, inner, rim_k, rim_d);
        }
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

void buildTwoRingWheel2(Ctx& c, Wheel2 const& w)
{
    if (w.rim_radius <= 0.01f || w.tyre_radius <= w.rim_radius + 0.01f)
    {
        buildSingleRingWheel(c, w, w.tyre_radius, w.tyre_springiness, w.tyre_damping);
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

    int rim_base = (int)c.R->nodes.size();
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        mini::SimNode outer, inner;
        outer.x = n1.x + ray_rim.x; outer.y = n1.y + ray_rim.y; outer.z = n1.z + ray_rim.z;
        ray_rim = rotate(ray_rim, axis, step);
        inner.x = n2.x + ray_rim.x; inner.y = n2.y + ray_rim.y; inner.z = n2.z + ray_rim.z;
        ray_rim = rotate(ray_rim, axis, step);
        outer.mass = inner.mass = w.mass / (4.0f * w.num_rays);
        outer.tyre = inner.tyre = true;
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

        addBeam(c, a1, r_o, rk, rd);
        addBeam(c, a2, r_i, rk, rd);
        addBeam(c, a2, r_o, rk, rd);
        addBeam(c, a1, r_i, rk, rd);
        addBeam(c, r_o, r_i, rk, rd);
        addBeam(c, r_o, r_no, rk, rd);
        addBeam(c, r_i, r_ni, rk, rd);
        addBeam(c, r_i, r_no, rk, rd);

        addBeam(c, r_o, t_o, tk, td);
        addBeam(c, r_i, t_i, tk, td);
        addBeam(c, r_o, t_no, tk, td);
        addBeam(c, r_i, t_ni, tk, td);
        addBeam(c, r_no, t_o, tk, td);
        addBeam(c, r_ni, t_i, tk, td);
        addBeam(c, r_i, t_o, tk, td);
        addBeam(c, r_o, t_i, tk, td);

        addBeam(c, t_o, t_i, tk, td);
        addBeam(c, t_o, t_no, tk, td);
        addBeam(c, t_i, t_ni, tk, td);
        addBeam(c, t_i, t_no, tk, td);
        if (rig >= 0)
        {
            addBeam(c, rig, r_o, rk, rd);
            addBeam(c, rig, r_i, rk, rd);
        }
    }

    mini::SimWheel sw;
    sw.axis1 = a1; sw.axis2 = a2; sw.base = tyre_base; sw.rays = (int)w.num_rays;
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

void buildFlexBodyWheel(Ctx& c, FlexBodyWheel const& w)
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
    ray_tyre = rotate(ray_tyre, axis, step); // ActorSpawner: сдвиг шины на полшага относительно обода

    int rim_base = (int)c.R->nodes.size();
    for (unsigned i = 0; i < w.num_rays; i++)
    {
        mini::SimNode outer, inner;
        outer.x = n1.x + ray_rim.x; outer.y = n1.y + ray_rim.y; outer.z = n1.z + ray_rim.z;
        ray_rim = rotate(ray_rim, axis, step);
        inner.x = n2.x + ray_rim.x; inner.y = n2.y + ray_rim.y; inner.z = n2.z + ray_rim.z;
        ray_rim = rotate(ray_rim, axis, step);
        outer.mass = inner.mass = w.mass / (4.0f * w.num_rays);
        outer.tyre = inner.tyre = true;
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

} // namespace

mini::RigModel SpawnMini(Document& doc, int* out_warnings)
{
    mini::RigModel R;
    R.name = doc.name;
    R.disable_default_sounds = doc.disable_default_sounds;
    Ctx c; c.R = &R;

    // Выбираем root_module + первую секцию из sectionconfig (user_modules), как в RoR по умолчанию
    std::vector<Document::Module*> mods;
    if (doc.root_module) mods.push_back(doc.root_module.get());
    if (!doc.user_modules.empty()) mods.push_back(doc.user_modules.begin()->second.get());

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
            if (n.node_defaults && n.node_defaults->friction >= 0.0f) s.friction = n.node_defaults->friction;
            s.minimass = n.default_minimass ? n.default_minimass->min_mass_Kg : global_minimass;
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
            R.nodes.push_back(s);
            if (n.id.IsTypeNamed()) c.named[n.id.Str()] = (int)idx;
        }
    }

    for (Document::Module* mp : mods)
    {
        for (Beam& b : mp->beams)
        {
            float k = b.defaults ? b.defaults->GetScaledSpringiness() : 9000000.0f;
            float d = b.defaults ? b.defaults->GetScaledDamping() : 12000.0f;
            int bi = addBeam(c, resolveNode(c, b.nodes[0]), resolveNode(c, b.nodes[1]), k, d);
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
            addBeam(c, resolveNode(c, s.nodes[0]), resolveNode(c, s.nodes[1]), s.spring_rate, s.damping);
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
            if (!sb.hydro_dir && !sb.hydro_speed_coupled) sb.hydro = false;
        }
        for (Command2& cmd : mp->commands2)
        {
            float k = cmd.beam_defaults ? cmd.beam_defaults->GetScaledSpringiness() : 9000000.0f;
            float d = cmd.beam_defaults ? cmd.beam_defaults->GetScaledDamping() : 12000.0f;
            addBeam(c, resolveNode(c, cmd.nodes[0]), resolveNode(c, cmd.nodes[1]), k, d);
        }
    }

    for (Document::Module* mp : mods)
    {
        for (MeshWheel2& w : mp->meshwheels2)
            buildSingleRingWheel(c, w, w.tyre_radius, w.spring, w.damping, w.mesh_name, w.material_name, w.rim_radius, w.side != RoR::WheelSide::RIGHT);
        for (MeshWheel& w : mp->meshwheels)
            buildSingleRingWheel(c, w, w.tyre_radius, w.spring, w.damping, w.mesh_name, w.material_name, w.rim_radius, w.side != RoR::WheelSide::RIGHT);
        for (Wheel& w : mp->wheels)
            buildSingleRingWheel(c, w, w.radius, w.springiness, w.damping);
        for (Wheel2& w : mp->wheels2)
            buildTwoRingWheel2(c, w);
        for (FlexBodyWheel& w : mp->flexbodywheels)
            buildFlexBodyWheel(c, w);
    }

    for (Document::Module* mp : mods)
    {
        for (Submesh const& sm : mp->submeshes)
        {
            std::unordered_map<int, std::pair<float, float>> uv;
            for (Texcoord const& tc : sm.texcoords)
            {
                int idx = resolveNode(c, tc.node);
                if (idx >= 0) uv[idx] = {tc.u, tc.v};
            }
            for (Cab const& cab : sm.cab_triangles)
            {
                int n0 = resolveNode(c, cab.nodes[0]);
                int n1 = resolveNode(c, cab.nodes[1]);
                int n2 = resolveNode(c, cab.nodes[2]);
                if (n0 < 0 || n1 < 0 || n2 < 0 || n0 == n1 || n1 == n2 || n0 == n2) continue;
                mini::SimTri t;
                t.n0 = n0; t.n1 = n1; t.n2 = n2; t.backmesh = sm.backmesh;
                auto i0 = uv.find(n0), i1 = uv.find(n1), i2 = uv.find(n2);
                if (i0 != uv.end()) { t.u0 = i0->second.first; t.v0 = i0->second.second; }
                if (i1 != uv.end()) { t.u1 = i1->second.first; t.v1 = i1->second.second; }
                if (i2 != uv.end()) { t.u2 = i2->second.first; t.v2 = i2->second.second; }
                R.submesh_tris.push_back(t);
            }
        }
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
        for (Flexbody const& fb : mp->flexbodies)
        {
            mini::SimFlexbody sfb;
            sfb.ref = resolveNode(c, fb.reference_node);
            sfb.nx = resolveNode(c, fb.x_axis_node);
            sfb.ny = resolveNode(c, fb.y_axis_node);
            sfb.ox = fb.offset.x; sfb.oy = fb.offset.y; sfb.oz = fb.offset.z;
            sfb.rx = fb.rotation.x; sfb.ry = fb.rotation.y; sfb.rz = fb.rotation.z;
            sfb.mesh_name = fb.mesh_name;
            sfb.anims = convertAnims(fb.animations);
            for (Node::Ref const& nr : fb.node_list)
            {
                int idx = resolveNode(c, nr);
                if (idx >= 0) sfb.forset.push_back(idx);
            }
            if (sfb.forset.empty() && !fb.node_list_to_import.empty())
            {
                for (Node::Range const& rng : fb.node_list_to_import)
                {
                    int a = resolveNode(c, rng.start), b = resolveNode(c, rng.end);
                    if (a >= 0 && b >= 0)
                    {
                        if (a > b) std::swap(a, b);
                        for (int k = a; k <= b; k++) sfb.forset.push_back(k);
                    }
                }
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
            sp.anims = convertAnims(pr.animations);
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
            if (!sp.mesh_name.empty() || sp.has_dashboard) R.props.push_back(std::move(sp));
        }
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
        if (!mp->cameras.empty())
        {
            R.cam_center = resolveNode(c, mp->cameras[0].center_node);
            R.cam_back = resolveNode(c, mp->cameras[0].back_node);
            R.cam_left = resolveNode(c, mp->cameras[0].left_node);
        }
        for (Cinecam const& cc : mp->cinecam)
        {
            mini::SimCinecam sc;
            sc.x = cc.position.x; sc.y = cc.position.y; sc.z = cc.position.z;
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
    if (R.handbrake_force <= 0.0f) R.handbrake_force = 2.0f * R.brake_force;
    R.has_axles = !R.wheel_diffs.empty();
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
        double half = b.L / 2.0;
        if (!R.nodes[b.n1].tyre) len += half;
        if (!R.nodes[b.n2].tyre) len += half;
    }
    if (len > 0.0)
    {
        for (const mini::SimBeam& b : R.beams)
        {
            double half_mass = b.L * R.dry_mass / len / 2.0;
            if (!R.nodes[b.n1].tyre) R.nodes[b.n1].mass += (float)half_mass;
            if (!R.nodes[b.n2].tyre) R.nodes[b.n2].mass += (float)half_mass;
        }
    }
    for (mini::SimNode& n : R.nodes)
        if (!n.tyre && !(R.minimass_skip_loaded && n.loaded) && n.mass < n.minimass)
            n.mass = n.minimass;

    float min_y = 1e9f;
    for (const mini::SimNode& n : R.nodes) min_y = std::min(min_y, n.y);
    const float lift = 0.05f - min_y;
    for (mini::SimNode& n : R.nodes) n.y += lift;
    if (R.has_cinecam) R.cinecam_y += lift;
    for (mini::SimCinecam& sc : R.cinecams) sc.y += lift;

    if (out_warnings) *out_warnings = c.warnings;
    return R;
}
