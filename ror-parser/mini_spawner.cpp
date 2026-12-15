// mini_spawner.cpp
//
// Упрощённый «сборщик» машины: по документу, который разобрал парсер RigDef
// из Rigs of Rods, строит модель из узлов и балок (mini_rig.h).
//
// Повторяет логику ActorSpawner.cpp из RoR в части:
//   - ResolveNodeRef (имена и номера узлов),
//   - ProcessBeam (жёсткость, демпфирование, длина покоя),
//   - BuildWheelObjectAndNodes + BuildWheelBeams для meshwheels2,
//   - Actor::recalculateNodeMasses (распределение массы по узлам).
//
// ЧЕГО НЕТ: амортизаторы и гидравлика заменены обычными балками, у колёс
// упрощены «ограниченные» балки, нет wheels/wheels2/meshwheels (только
// meshwheels2), нет груза, канатов, крыльев, двигателя и т.д.
//
// Лицензия: GPLv3 (производное от Rigs of Rods).

#include "mini_rig.h"
#include "RigDef_File.h"

#include <algorithm>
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

// Порт ActorSpawner::ResolveNodeRef.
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
    if (!imported && ref.Num() >= c.R->nodes.size()) return -1;
    if (imported && ref.Num() >= c.R->nodes.size()) return -1;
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
V sub(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V add(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V mul(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dotv(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V normalize(V a) { float l = std::sqrt(dotv(a, a)); return l > 0 ? mul(a, 1.0f / l) : a; }

// Ogre::Vector3::perpendicular()
V perpendicular(V v)
{
    V perp = cross(v, V{1, 0, 0});
    if (dotv(perp, perp) < 1e-12f) perp = cross(v, V{0, 1, 0});
    return normalize(perp);
}

// Поворот вектора v вокруг оси k (единичной) на угол theta (формула Родрига).
V rotate(V v, V k, float theta)
{
    float c = std::cos(theta), s = std::sin(theta);
    V kxv = cross(k, v);
    float kv = dotv(k, v);
    return add(add(mul(v, c), mul(kxv, s)), mul(k, kv * (1.0f - c)));
}

} // namespace

mini::RigModel SpawnMini(Document& doc, int* out_warnings)
{
    mini::RigModel R;
    R.name = doc.name;
    Ctx c; c.R = &R;
    Document::Module& m = *doc.root_module;

    // --- minimass (секция minimass действует на узлы, объявленные после неё) ---
    float global_minimass = 50.0f;   // DEFAULT_MINIMASS
    if (!m.minimass.empty())
    {
        global_minimass = m.minimass.back().global_min_mass_Kg;
        R.minimass_skip_loaded = (m.minimass.back().option == MinimassOption::l_SKIP_LOADED);
    }

    // --- узлы ---
    for (size_t i = 0; i < m.nodes.size(); i++)
    {
        Node& n = m.nodes[i];
        mini::SimNode s;
        s.x = n.position.x; s.y = n.position.y; s.z = n.position.z;
        s.name = n.id.Str();
        if (n.node_defaults && n.node_defaults->friction >= 0.0f) s.friction = n.node_defaults->friction;
        // как в ActorSpawner::ProcessNode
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
        if (n.id.IsTypeNamed()) c.named[n.id.Str()] = (int)i;
    }

    // --- обычные балки ---
    for (Beam& b : m.beams)
    {
        float k = b.defaults ? b.defaults->GetScaledSpringiness() : 9000000.0f;
        float d = b.defaults ? b.defaults->GetScaledDamping() : 12000.0f;
        int bi = addBeam(c, resolveNode(c, b.nodes[0]), resolveNode(c, b.nodes[1]), k, d);
        if (bi >= 0 && b.defaults)
        {
            // порт ActorSpawner::ProcessBeam + SetBeamDeformationThreshold
            mini::SimBeam& sb = R.beams[bi];
            sb.deformable = true;
            sb.strength = b.defaults->GetScaledBreakingThreshold();
            float dd = 400000.0f, creak = 100000.0f;   // BEAM_DEFORM, BEAM_CREAK_DEFAULT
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

    // --- амортизаторы (упрощение: обычная балка с жёсткостью и демпфированием) ---
    for (Shock& s : m.shocks)
        addBeam(c, resolveNode(c, s.nodes[0]), resolveNode(c, s.nodes[1]), s.spring_rate, s.damping);

    // --- гидравлика и commands2 (упрощение: обычные балки по умолчаниям) ---
    for (Hydro& h : m.hydros)
    {
        float k = h.beam_defaults ? h.beam_defaults->GetScaledSpringiness() : 9000000.0f;
        float d = h.beam_defaults ? h.beam_defaults->GetScaledDamping() : 12000.0f;
        int bi = addBeam(c, resolveNode(c, h.nodes[0]), resolveNode(c, h.nodes[1]), k, d);
        if (bi < 0) continue;
        mini::SimBeam& sb = R.beams[bi];
        sb.hydro = true;
        sb.hydro_speed = h.lenghtening_factor;
        sb.hydro_speed_coupled = (h.options & Hydro::OPTION_s_DISABLE_ON_HIGH_SPEED) != 0;
        // «руль»: опция n, либо никаких опций (по умолчанию)
        sb.hydro_dir = (h.options & Hydro::OPTION_n_INPUT_NORMAL) != 0 || h.options == 0;
        // остальные входы (элероны, руль высоты и т.д.) в этой модели не поддерживаются
        if (!sb.hydro_dir && !sb.hydro_speed_coupled) sb.hydro = false;
    }
    for (Command2& cmd : m.commands2)
    {
        float k = cmd.beam_defaults ? cmd.beam_defaults->GetScaledSpringiness() : 9000000.0f;
        float d = cmd.beam_defaults ? cmd.beam_defaults->GetScaledDamping() : 12000.0f;
        addBeam(c, resolveNode(c, cmd.nodes[0]), resolveNode(c, cmd.nodes[1]), k, d);
    }

    // --- колёса meshwheels2 (порт BuildWheelObjectAndNodes / BuildWheelBeams) ---
    for (MeshWheel2& w : m.meshwheels2)
    {
        int a1 = resolveNode(c, w.nodes[0]);
        int a2 = resolveNode(c, w.nodes[1]);
        if (a1 < 0 || a2 < 0 || w.num_rays == 0) { c.warnings++; continue; }
        // как в RoR: второй осевой узел должен иметь большую координату z (иначе момент у левого и правого колеса разный по знаку)
        if (R.nodes[a1].z > R.nodes[a2].z) std::swap(a1, a2);
        const mini::SimNode n1 = R.nodes[a1], n2 = R.nodes[a2];

        V axis = normalize(V{n2.x - n1.x, n2.y - n1.y, n2.z - n1.z});
        V ray = mul(perpendicular(axis), w.tyre_radius);
        const float step = -6.28318530718f / (w.num_rays * 2.0f);

        int base = (int)R.nodes.size();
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
            R.nodes.push_back(outer);
            R.nodes.push_back(inner);
        }

        const float tyre_k = w.spring, tyre_d = w.damping;
        const float rim_k = w.beam_defaults ? w.beam_defaults->springiness : 9000000.0f;
        const float rim_d = w.beam_defaults ? w.beam_defaults->damping_constant : 12000.0f;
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
        }
        mini::SimWheel sw;
        sw.axis1 = a1; sw.axis2 = a2; sw.base = base; sw.rays = (int)w.num_rays;
        sw.radius = w.tyre_radius; sw.mass = w.mass;
        sw.propulsion = (w.propulsion == RoR::WheelPropulsion::FORWARD) ? 1
                      : (w.propulsion == RoR::WheelPropulsion::BACKWARD) ? -1 : 0;
        sw.braked = (w.braking != RoR::WheelBraking::NONE);
        switch (w.braking)
        {
        case RoR::WheelBraking::FOOT_ONLY: sw.braking = 1; break;
        case RoR::WheelBraking::FOOT_HAND: sw.braking = 2; break;
        case RoR::WheelBraking::FOOT_HAND_SKID_LEFT: sw.braking = 3; break;
        case RoR::WheelBraking::FOOT_HAND_SKID_RIGHT: sw.braking = 4; break;
        default: sw.braking = 0; break;
        }
        sw.arm = resolveNode(c, w.reference_arm_node);
        R.wheel_list.push_back(sw);
        R.wheels++;
    }

    // --- трансмиссия: engine, engoption, torquecurve, brakes, axles ---
    if (!m.engine.empty())
    {
        const RigDef::Engine& e = m.engine.back();
        mini::EngineDef& d = R.engine;
        d.present = true;
        d.min_rpm = e.shift_down_rpm; d.max_rpm = e.shift_up_rpm; d.torque = e.torque;
        d.diff_ratio = e.global_gear_ratio; d.reverse_ratio = e.reverse_gear_ratio; d.neutral_ratio = e.neutral_gear_ratio;
        d.gears = e.gear_ratios;
        if (!m.engoption.empty())
        {
            const RigDef::Engoption& o = m.engoption.back();
            d.inertia = o.inertia; d.type = (char)o.type; d.clutch_force = o.clutch_force;
            d.shift_time = o.shift_time; d.clutch_time = o.clutch_time; d.post_shift_time = o.post_shift_time;
            d.idle_rpm = o.idle_rpm; d.stall_rpm = o.stall_rpm;
            d.max_idle_mixture = o.max_idle_mixture; d.min_idle_mixture = o.min_idle_mixture;
            d.braking_torque = o.braking_torque;
        }
        if (!m.torquecurve.empty())
        {
            const RigDef::TorqueCurve& t = m.torquecurve.back();
            if (!t.predefined_func_name.empty())
            {
                if (!mini::PredefinedTorqueCurve(t.predefined_func_name, d.curve)) c.warnings++;
            }
            else for (const auto& sm : t.samples) d.curve.push_back({sm.power, sm.torque_percent});
        }
    }
    if (!m.tractioncontrol.empty())
    {
        const RigDef::TractionControl& t = m.tractioncontrol.back();
        R.tc_on = t.attr_is_on;
        R.tc_ratio = std::fmin(std::fmax(t.regulation_force, 1.0f), 20.0f);
        float pulse = t.pulse_per_sec; if (pulse <= 1.0f || pulse >= 2000.0f) pulse = 2000.0f;
        R.tc_pulse_time = 1.0f / pulse;
    }
    if (!m.antilockbrakes.empty())
    {
        const RigDef::AntiLockBrakes& a = m.antilockbrakes.back();
        R.alb_on = a.attr_is_on;
        R.alb_ratio = std::fmin(std::fmax(a.regulation_force, 1.0f), 20.0f);
        R.alb_minspeed = std::fmax(0.5f, (float)a.min_speed / 3.6f);
        float pulse = a.pulse_per_sec; if (pulse <= 1.0f || pulse >= 2000.0f) pulse = 2000.0f;
        R.alb_pulse_time = 1.0f / pulse;
    }
    R.handbrake_force = 2.0f * R.brake_force;
    if (!m.brakes.empty())
    {
        R.brake_force = m.brakes.back().default_braking_force;
        R.handbrake_force = m.brakes.back().parking_brake_force > 0 ? m.brakes.back().parking_brake_force : 2.0f * R.brake_force;
    }
    for (const RigDef::Axle& ax : m.axles)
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
        if (dd.kinds.empty()) { dd.kinds.push_back('o'); dd.kinds.push_back('l'); }   // «Open & Locked» по умолчанию
        R.wheel_diffs.push_back(dd);
    }
    R.has_axles = !R.wheel_diffs.empty();

    // --- направление «вперёд» по узлам секции cameras ---
    if (!m.cameras.empty())
    {
        R.cam_center = resolveNode(c, m.cameras[0].center_node);
        R.cam_back = resolveNode(c, m.cameras[0].back_node);
        R.cam_left = resolveNode(c, m.cameras[0].left_node);
    }

    // --- массы (порт Actor::recalculateNodeMasses, без канатов и камер) ---
    R.dry_mass = m.globals.empty() ? 1000.0f : m.globals[0].dry_mass;
    R.cargo_mass = m.globals.empty() ? 0.0f : m.globals[0].cargo_mass;

    int masscount = 0;
    for (const mini::SimNode& n : R.nodes)
        if (!n.tyre && n.loaded && !n.override_mass) masscount++;
    for (mini::SimNode& n : R.nodes)
    {
        if (n.tyre) continue;
        if (!n.loaded) n.mass = 0.0f;
        else if (!n.override_mass) n.mass = R.cargo_mass / (float)masscount;
        else n.mass = n.override_weight;
    }

    double len = 0.0;
    for (const mini::SimBeam& b : R.beams)
    {
        double half = b.L / 2.0;
        if (!R.nodes[b.n1].tyre) len += half;
        if (!R.nodes[b.n2].tyre) len += half;
    }
    for (const mini::SimBeam& b : R.beams)
    {
        double half_mass = b.L * R.dry_mass / len / 2.0;
        if (!R.nodes[b.n1].tyre) R.nodes[b.n1].mass += (float)half_mass;
        if (!R.nodes[b.n2].tyre) R.nodes[b.n2].mass += (float)half_mass;
    }
    for (mini::SimNode& n : R.nodes)
        if (!n.tyre && !(R.minimass_skip_loaded && n.loaded) && n.mass < n.minimass)
            n.mass = n.minimass;

    // --- поставить машину на землю: самый низкий узел на 5 см над y = 0 ---
    float min_y = 1e9f;
    for (const mini::SimNode& n : R.nodes) min_y = std::min(min_y, n.y);
    for (mini::SimNode& n : R.nodes) n.y += 0.05f - min_y;

    if (out_warnings) *out_warnings = c.warnings;
    return R;
}
