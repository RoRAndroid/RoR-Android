// mini_rig.h
//
// Модель машины (узлы и балки) и ядро физики, повторяющее CalcNodes/CalcBeams
// из Rigs of Rods (source/main/physics/ActorForcesEuler.cpp).
// Не зависит ни от OGRE, ни от парсера: её можно собирать и под Android.
//
// Лицензия: GPLv3 (алгоритмы упрощённо повторяют исходники Rigs of Rods).
#pragma once

#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "mini_drive.h"

namespace mini {

static const float kPhysicsDt = 0.0005f;   // как в RoR: 2000 шагов в секунду
static const float GRAVITY = -9.807f;
static const float DEFAULT_DRAG = 0.05f;

struct SimNode
{
    float x = 0, y = 0, z = 0;   // начальное положение
    float mass = 0;
    bool tyre = false;           // узел шины (масса задаётся колесом)
    bool loaded = false;         // узел несёт груз (опция l в файле)
    bool override_mass = false;  // масса узла задана явно
    float friction = 1.0f;       // friction_coef узла (set_node_defaults, 2-е число)
    float override_weight = 0;
    float minimass = 50.0f;      // нижний предел массы (DEFAULT_MINIMASS)
    std::string name;
};

struct SimBeam
{
    int n1 = 0, n2 = 0;
    float k = 0, d = 0, L = 0, strength = 1e9f;
    // пластическая деформация и поломка (только обычные балки секции beams, как BEAM_NORMAL в RoR)
    bool deformable = false;
    float deform = 1e30f;        // порог деформации, Н
    float plastic = 0.0f;        // plastic_deform_coef
    bool is_virtual = false;     // служебные балки (жёсткость колеса), в физике не участвуют
    // гидравлика (руление): длина = L * (1 - состояние * hydro_speed)
    bool hydro = false;
    bool hydro_dir = false;      // реагирует на руль
    bool hydro_speed_coupled = false; // опция s: ослабляется с ростом скорости
    float hydro_speed = 0;       // lenghtening_factor из файла
};

struct SimWheel
{
    int axis1 = 0, axis2 = 0;    // узлы оси
    int base = 0, rays = 0;      // первое кольцевое узел и число лучей (узлов 2 * rays)
    float radius = 0, mass = 0;
    int propulsion = 0;          // 0 нет, 1 вперёд, -1 назад
    bool braked = false;
    int braking = 0;             // 0 нет, 1 ножной, 2 ножной+ручной, 3/4 ещё и «бортовой» тормоз (влево/вправо)
    int arm = -1;                // reference_arm_node: узел, на который уходит реакция момента
};

struct RigModel
{
    std::string name;
    std::vector<SimNode> nodes;
    std::vector<SimBeam> beams;
    float dry_mass = 0;
    float cargo_mass = 0;
    bool minimass_skip_loaded = false;
    int wheels = 0;
    std::vector<SimWheel> wheel_list;
    int skipped_beams = 0;       // балки, у которых не нашлись узлы
    // направление «вперёд» и «влево» (по узлам cameras: центр, зад, лево); если нет, берётся -x
    int cam_center = -1, cam_back = -1, cam_left = -1;
    // трансмиссия из файла (секции engine, engoption, torquecurve, axles, brakes)
    EngineDef engine;
    std::vector<DiffDef> wheel_diffs;   // секция axles: пары колёс (индексы wheel_list)
    bool has_axles = false;
    float brake_force = 30000.0f;       // секция brakes (по умолчанию как в RoR)
    float handbrake_force = 60000.0f;   // ручной тормоз: по умолчанию 2 * brake_force
    // помощники водителя: TractionControl и AntiLockBrakes
    bool tc_on = false; float tc_ratio = 1.0f, tc_pulse_time = 1.0f / 2000.0f;
    bool alb_on = false; float alb_ratio = 1.0f, alb_minspeed = 0.5f, alb_pulse_time = 1.0f / 2000.0f;
};

// ---------------------------------------------------------------- математика
struct V3 { float x, y, z; };
static inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline V3& operator+=(V3& a, V3 b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
static inline V3& operator-=(V3& a, V3 b) { a.x -= b.x; a.y -= b.y; a.z -= b.z; return a; }
static inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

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

// ---------------------------------------------------------------- симуляция
struct Stats
{
    float min_y = 0, max_y = 0, min_chassis_y = 0, max_speed = 0, com_y = 0;
    float com_x = 0, com_z = 0, vel_x = 0, vel_z = 0;
    bool finite = true;
};

struct Controls
{
    float throttle = 0;   // 0..1
    float brake = 0;      // 0..1
    float steer = 0;      // команда руля -1..1
    bool reverse = false; // передача назад
    bool handbrake = false; // ручной тормоз (колёса не только с ножным тормозом)
};

// Простой «двигатель»: НЕ из файла мода, а общий для любой машины.
struct EngineParams
{
    float max_wheel_torque = 600.0f;     // Н·м на ведущее колесо
    float wheel_power = 45000.0f;        // Вт на ведущее колесо (ограничивает момент на скорости)
    float brake_torque = 6000.0f;        // Н·м на колесо (в RoR по умолчанию ar_brake_force = 30000)
    float tyre_mu = 1.0f;                // (старое, не используется)
    float body_mu = 0.5f;                // (старое, не используется)
};

// Модель земли «concrete» из resources/config/ground_models.cfg (Rigs of Rods)
struct GroundModel
{
    float va = 3.0f;      // скорость прилипания, м/с
    float ms = 1.2f;      // коэффициент трения покоя
    float mc = 0.75f;     // коэффициент трения скольжения
    float t2 = 0.01f;     // гидродинамическое трение, с/м
    float vs = 6.0f;      // скорость Стрибека, м/с
    float alpha = 2.0f;
    float strength = 1.0f;
};

// Статичное препятствие на карте: коробка (стена, ящик, блок) или вертикальный цилиндр (столб).
struct Obstacle
{
    enum Kind { BOX, CYL } kind = BOX;
    float cx = 0, cz = 0;        // центр на земле
    float ux = 1, uz = 0;        // единичное направление оси u коробки; ось v = (-uz, ux)
    float hu = 1, hv = 1;        // половины размеров вдоль u и v
    float radius = 0.5f;         // для цилиндра
    float height = 1.0f;         // от земли вверх
    float r = 0.7f, g = 0.7f, b = 0.7f;   // цвет для отрисовки
};

class RigSim
{
public:
    enum DragMode { DRAG_AREA, DRAG_ROR };
    struct N { V3 pos, vel, force; float mass; bool tyre; float friction; };
    struct B { int n1, n2; float k, d, L, ref; bool hydro, dir, speed; float hspeed;
              bool deformable = false, broken = false; float maxpos = 1e30f, maxneg = -1e30f, minmax = 1e30f, strength = 1e30f, plastic = 0; };
    struct W { int a1, a2, base, rays; float radius, mass; int prop; bool braked; float speed;
              int braking = 0, arm = -1, near_node = -1;
              float avg_speed = 0, last_retorque = 0, last_torque = 0, torque = 0, tc_coef = 1.0f, alb_coef = 1.0f; };

    EngineParams engine;
    GroundModel ground;
    Controls controls;
    // Параметры мира (задаются до init)
    DragMode drag_mode = DRAG_AREA;   // сопротивление воздуха: по площади или «как в RoR» (0.05 на каждый узел)
    bool course = true;               // расставить стартовые препятствия перед машиной
    std::vector<Obstacle> obstacles;

    void init(const RigModel& m)
    {
        nodes_.clear(); beams_.clear(); wheels_.clear();
        for (const SimNode& s : m.nodes)
            nodes_.push_back(N{{s.x, s.y, s.z}, {0, 0, 0}, {0, 0, 0}, s.mass, s.tyre, s.friction});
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
        bool any_driven = false;
        for (const SimWheel& w : m.wheel_list) if (w.propulsion != 0) any_driven = true;
        for (const SimWheel& w : m.wheel_list)
        {
            // у мода приводных колёс нет: тогда ведущими считаем все
            W nw{w.axis1, w.axis2, w.base, w.rays, w.radius, w.mass,
                 any_driven ? w.propulsion : 1, w.braked, 0.0f};
            nw.braking = w.braking; nw.arm = w.arm;
            // near attach node: ближайший к узлу arm узел оси (как в RoR)
            if (w.arm >= 0)
            {
                V3 d1 = nodes_[w.axis1].pos - nodes_[w.arm].pos, d2 = nodes_[w.axis2].pos - nodes_[w.arm].pos;
                nw.near_node = (dot(d1, d1) < dot(d2, d2)) ? w.axis1 : w.axis2;
            }
            wheels_.push_back(nw);
        }
        // --- трансмиссия ---
        has_eng_ = m.engine.present;
        has_axles_ = m.has_axles;
        brake_force_ = m.brake_force; handbrake_force_ = m.handbrake_force;
        tc_on_ = m.tc_on; tc_ratio_ = m.tc_ratio; tc_pulse_time_ = m.tc_pulse_time;
        alb_on_ = m.alb_on; alb_ratio_ = m.alb_ratio; alb_minspeed_ = m.alb_minspeed; alb_pulse_time_ = m.alb_pulse_time;
        tc_timer_ = alb_timer_ = 0.0f; tc_pulse_ = alb_pulse_ = false;
        proped_.clear(); wdiffs_.clear(); adiffs_.clear();
        step_counter_ = 0; acc_ = 0; brake_in_ = 0; last_reverse_ = false;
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
        computeDrag();
        if (course) buildCourse();
        obst_max_h_ = 0.0f;
        for (const Obstacle& o : obstacles) obst_max_h_ = std::fmax(obst_max_h_, o.height);
    }

    void step()
    {
        const float dt = kPhysicsDt;

        // состояние руля (сглаживание как в RoR: ar_hydro_dir_state)
        {
            float diff = controls.steer - steer_state_;
            float rate = std::exp(-std::fmin(std::fabs(diff), 1.0f)) * diff;
            steer_state_ += 10.0f * dt * rate;
        }

        for (N& n : nodes_)
        {
            if (n.pos.y <= 0.0f) contact(n, V3{0.0f, 1.0f, 0.0f}, -n.pos.y, dt);
            if (n.pos.y < obst_max_h_) obstacleForce(n, dt);
            n.vel += n.force * (1.0f / n.mass) * dt;
            n.pos += n.vel * dt;
            n.force = V3{0.0f, n.mass * GRAVITY, 0.0f};
            float speed = approx_sqrt(dot(n.vel, n.vel));
            n.force += n.vel * (-drag_k_ * speed);
        }

        // гидравлика: руль меняет длину балок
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
            float inv = fast_invSqrt(dislen);
            dislen *= inv;
            float v = dot(a.vel - c.vel, dis) * inv;
            float diff = dislen - b.L;
            float slen = -b.k * diff - b.d * v;
            // деформация и поломка (порт Actor::CalcBeams)
            if (b.deformable)
            {
                float len = std::fabs(slen);
                if (len > b.minmax)
                {
                    if (b.k != 0.0f)
                    {
                        if (slen > b.maxpos && diff < 0.0f)          // сжатие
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
                        else if (slen < b.maxneg && diff > 0.0f)     // растяжение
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

        step_counter_++;
        if (has_eng_) { driveInputs(dt); calcDifferentials(dt); calcWheels(dt); eng_.update(dt, (step_counter_ % 33) == 0); }
        else applyWheels(dt);
    }

    Stats stats() const
    {
        Stats s; s.min_y = 1e9f; s.max_y = -1e9f; s.min_chassis_y = 1e9f;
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

    // Направление «вперёд» в плоскости земли (единичный вектор x, z).
    void forward(float& fx, float& fz) const
    {
        fx = -1.0f; fz = 0.0f;   // по умолчанию RoR-машины смотрят в -x
        if (cam_center_ >= 0 && cam_back_ >= 0)
        {
            V3 d = nodes_[cam_center_].pos - nodes_[cam_back_].pos;
            float l = std::sqrt(d.x * d.x + d.z * d.z);
            if (l > 1e-4f) { fx = d.x / l; fz = d.z / l; }
        }
    }

    float steerState() const { return steer_state_; }
    size_t wheelCount() const { return wheels_.size(); }
    float wheelSpeedOf(size_t i) const { return wheels_[i].speed; }
    float wheelLastTorque(size_t i) const { return wheels_[i].last_torque; }
    int wheelProp(size_t i) const { return wheels_[i].prop; }
    int brokenBeams() const { return broken_; }
    bool hasEngine() const { return has_eng_; }
    float dragPerNode() const { return drag_k_; }
    float engineRpm() const { return has_eng_ ? eng_.rpm() : 0.0f; }
    float engineMaxRpm() const { return has_eng_ ? eng_.maxRpm() : 0.0f; }
    int gear() const { return has_eng_ ? eng_.gear() : 0; }
    float clutch() const { return has_eng_ ? eng_.clutch() : 0.0f; }
    float wheelSpeed() const { return wheel_speed_; }   // м/с, по ободам
    size_t nodeCount() const { return nodes_.size(); }
    size_t beamCount() const { return beams_.size(); }
    const std::vector<N>& nodes() const { return nodes_; }
    const std::vector<B>& beams() const { return beams_; }

private:
    // Порт блока колёс из ActorForcesEuler.cpp: тормоз и момент на узлы колеса.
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

            // скорость обода по предыдущему шагу
            float wheel_speed = w.speed;

            float torque = 0.0f;
            if (controls.throttle > 0.0f && w.prop != 0)
            {
                float omega = std::fabs(wheel_speed) / w.radius;
                float t = engine.max_wheel_torque;
                if (omega > 1.0f) t = std::fmin(t, engine.wheel_power / omega);
                torque = t * controls.throttle * (controls.reverse ? -1.0f : 1.0f);
            }
            if (controls.brake > 0.0f && w.braked)
            {
                float force = -wheel_speed * w.radius * w.mass / dt;
                float maxb = engine.brake_torque * controls.brake;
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
                // dir = axis x radius / |radius|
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



    // Порт RoR::primitiveCollision (Collisions.cpp): нормальная реакция + трение Стрибека / покоя.
    // normal — единичная нормаль поверхности, penetration — глубина проникновения (>= 0).
    // Используется и для земли (normal = вверх), и для препятствий.
    void contact(N& n, V3 normal, float penetration, float dt)
    {
        const GroundModel& gm = ground;
        const float Vnormal = dot(n.vel, normal);
        const float Fnormal = dot(n.force, normal);
        float Freaction = -Fnormal;
        if (Vnormal < 0.0f)
            Freaction -= (0.8f * Vnormal + 0.2f * (-penetration) / dt) * n.mass / dt;
        if (Freaction <= 0.0f) return;
        V3 slipf = n.force - normal * Fnormal;
        V3 slip = n.vel - normal * Vnormal;
        float slipv = std::sqrt(dot(slip, slip));
        if (slipv > 1e-9f) slip = slip * (1.0f / slipv); else slip = V3{0, 0, 0};
        const float G = Freaction * gm.strength * n.friction;   // «общая» реакция с учётом friction_coef узла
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
    }

    // Столкновение узла со статичными препятствиями: ближайшая грань = нормаль контакта.
    void obstacleForce(N& n, float dt)
    {
        for (const Obstacle& o : obstacles)
        {
            if (n.pos.y >= o.height) continue;
            const float dx = n.pos.x - o.cx, dz = n.pos.z - o.cz;
            V3 nrm{0, 1, 0}; float pen;
            if (o.kind == Obstacle::BOX)
            {
                const float u = dx * o.ux + dz * o.uz, v = -dx * o.uz + dz * o.ux;
                const float pu = o.hu - std::fabs(u), pv = o.hv - std::fabs(v), pt = o.height - n.pos.y;
                if (pu <= 0.0f || pv <= 0.0f) continue;
                if (pt < pu && pt < pv) pen = pt;
                else if (pu < pv) { float sg = u > 0 ? 1.0f : -1.0f; nrm = V3{o.ux * sg, 0, o.uz * sg}; pen = pu; }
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

    // Сопротивление воздуха.
    // DRAG_ROR: формула RoR как есть: на каждый узел F = -0.05 * |v| * v. Сумма растёт с числом узлов:
    //   у Accord (393 узла) это ~20 Н/(м/с)², то есть потолок ~45 км/ч при двигателе 100 кВт.
    // DRAG_AREA: тот же закон, но полное сопротивление берётся по лобовой площади кузова
    //   (0.5 * 1.2 кг/м³ * Cd 0.4 * S, S = 0.8 * ширина * высота) и делится на число узлов.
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

    // Стартовая «полоса препятствий» впереди машины: ящики, столб и бетонная стена.
    void buildCourse()
    {
        float fx, fz; forward(fx, fz);
        float cx = 0, cz = 0, ms = 0;
        for (const N& n : nodes_) { cx += n.mass * n.pos.x; cz += n.mass * n.pos.z; ms += n.mass; }
        if (ms > 0) { cx /= ms; cz /= ms; }
        const float rx = -fz, rz = fx;
        auto place = [&](float ahead, float side) { return V3{cx + fx * ahead + rx * side, 0.0f, cz + fz * ahead + rz * side}; };
        auto box = [&](float ahead, float side, float hu, float hv, float h, float r, float g, float b) {
            Obstacle o; o.kind = Obstacle::BOX; V3 p = place(ahead, side);
            o.cx = p.x; o.cz = p.z; o.ux = fx; o.uz = fz; o.hu = hu; o.hv = hv; o.height = h; o.r = r; o.g = g; o.b = b;
            obstacles.push_back(o);
        };
        // три деревянных ящика слева по курсу, на разном расстоянии
        box(22.0f, -4.5f, 0.6f, 0.6f, 1.2f, 0.78f, 0.58f, 0.32f);
        box(28.0f, -3.0f, 0.6f, 0.6f, 1.2f, 0.78f, 0.58f, 0.32f);
        box(34.0f, -4.5f, 0.6f, 0.6f, 1.2f, 0.78f, 0.58f, 0.32f);
        // столб справа
        { Obstacle o; o.kind = Obstacle::CYL; V3 p = place(30.0f, 4.0f); o.cx = p.x; o.cz = p.z;
          o.radius = 0.35f; o.height = 5.0f; o.r = 0.85f; o.g = 0.8f; o.b = 0.2f; obstacles.push_back(o); }
        // бетонный отбойник поперёк дороги, подальше
        box(55.0f, 0.0f, 0.4f, 7.0f, 1.0f, 0.62f, 0.62f, 0.65f);
        // невысокая стена-тупик с торцом к машине
        box(80.0f, 0.0f, 0.6f, 9.0f, 2.4f, 0.75f, 0.35f, 0.3f);
    }

    // ---------------------------------------------------------------- трансмиссия (порт RoR)
    struct DiffState { int a, b; float delta; std::vector<char> kinds; };
    static constexpr float kRadPerSecToRpm = 9.5492965f;

    // Ввод: сглаживание педалей и выбор D/R (в RoR это делает InputEngine и Engine::UpdateInputEvents)
    void driveInputs(float dt)
    {
        auto ramp = [&](float& v, float target, float up, float down) {
            float d = target - v; float r = d > 0 ? up : down;
            if (std::fabs(d) <= r * dt) v = target; else v += (d > 0 ? 1.0f : -1.0f) * r * dt;
        };
        ramp(acc_, controls.throttle, 4.0f, 8.0f);
        ramp(brake_in_, controls.brake, 6.0f, 10.0f);
        if (controls.reverse != last_reverse_)
        {
            eng_.autoShiftSet(controls.reverse ? DriveEngine::REAR : DriveEngine::DRIVE);
            last_reverse_ = controls.reverse;
        }
        eng_.setBrake(brake_in_);
        eng_.autoSetAcc(acc_);
    }

    // Actor::CalcDifferentials
    void calcDifferentials(float dt)
    {
        if (!proped_.empty())
        {
            float torque = eng_.torque() / (float)proped_.size();
            if (has_axles_) torque *= 2.0f;   // «для обратной совместимости», как в RoR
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

    // Actor::CalcWheels: тормоза, момент на узлы колеса, реакция на кузов, обороты на двигатель
    void calcWheels(float dt)
    {
        float fx, fz; forward(fx, fz);
        V3 fdir{fx, 0.0f, fz};
        float relspeed = dot(nodes_[0].vel, fdir);
        (void)relspeed;
        float wheel_speed_acc = 0.0f, wheel_spin = 0.0f;
        // импульсы помощников (как tc_pulse_state / alb_pulse_state в RoR)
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

            // контроль тяги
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
                // ручной тормоз: на колёсах, у которых тормоз не только ножной (в RoR: hbrake = m_handbrake_force)
                const float hbrake = (controls.handbrake && w.braking != 1) ? handbrake_force_ : 0.0f;
                // антиблокировка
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

            // реакция момента на кузов (как «reaction torque» в RoR)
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
        // скорость вдоль кузова (для коробки: «ref_wheel_revolutions»)
        if (!wheels_.empty() && wheels_[0].radius > 0.0f)
            eng_.setRefWheelRevs(dot(nodes_[0].vel, fdir) / wheels_[0].radius * kRadPerSecToRpm);
        (void)wheel_speed_acc;
    }

    bool has_eng_ = false, has_axles_ = false, last_reverse_ = false;
    DriveEngine eng_;
    std::vector<int> proped_;
    std::vector<DiffState> wdiffs_, adiffs_;
    float brake_force_ = 30000.0f, handbrake_force_ = 60000.0f, acc_ = 0.0f, brake_in_ = 0.0f;
    float drag_k_ = DEFAULT_DRAG, obst_max_h_ = 0.0f;
    int broken_ = 0;
    long step_counter_ = 0;
    bool tc_on_ = false, alb_on_ = false, tc_pulse_ = false, alb_pulse_ = false;
    float tc_ratio_ = 1, tc_pulse_time_ = 0.0005f, alb_ratio_ = 1, alb_minspeed_ = 0.5f, alb_pulse_time_ = 0.0005f, tc_timer_ = 0, alb_timer_ = 0;

    std::vector<N> nodes_;
    std::vector<B> beams_;
    std::vector<W> wheels_;
    float steer_state_ = 0.0f;
    float wheel_speed_ = 0.0f;
    int cam_center_ = -1, cam_back_ = -1, cam_left_ = -1;
};

} // namespace mini
