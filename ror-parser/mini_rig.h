// mini_rig.h
//
// Модель машины (узлы и балки) и ядро физики, повторяющее CalcNodes/CalcBeams
// из Rigs of Rods (source/main/physics/ActorForcesEuler.cpp).
// Не зависит ни от OGRE, ни от парсера: её можно собирать и под Android.
//
// Лицензия: GPLv3 (алгоритмы упрощённо повторяют исходники Rigs of Rods).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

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
    float override_weight = 0;
    float minimass = 50.0f;      // нижний предел массы (DEFAULT_MINIMASS)
    std::string name;
};

struct SimBeam
{
    int n1 = 0, n2 = 0;
    float k = 0, d = 0, L = 0, strength = 1e9f;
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
};

// Простой «двигатель»: НЕ из файла мода, а общий для любой машины.
struct EngineParams
{
    float max_wheel_torque = 600.0f;     // Н·м на ведущее колесо
    float wheel_power = 45000.0f;        // Вт на ведущее колесо (ограничивает момент на скорости)
    float brake_torque = 6000.0f;        // Н·м на колесо (в RoR по умолчанию ar_brake_force = 30000)
    float tyre_mu = 1.0f;                // трение шин о землю
    float body_mu = 0.5f;                // трение кузова о землю
};

class RigSim
{
public:
    struct N { V3 pos, vel, force; float mass; bool tyre; };
    struct B { int n1, n2; float k, d, L, ref; bool hydro, dir, speed; float hspeed; };
    struct W { int a1, a2, base, rays; float radius, mass; int prop; bool braked; float speed; };

    EngineParams engine;
    Controls controls;
    struct Dbg { double torque_sum=0; int driven=0; int tyre_contacts=0, body_contacts=0; double tyre_normal=0, tyre_fx=0, tyre_need=0, body_normal=0; } dbg;

    void init(const RigModel& m)
    {
        nodes_.clear(); beams_.clear(); wheels_.clear();
        for (const SimNode& s : m.nodes)
            nodes_.push_back(N{{s.x, s.y, s.z}, {0, 0, 0}, {0, 0, 0}, s.mass, s.tyre});
        for (const SimBeam& b : m.beams)
            if (!b.is_virtual)
                beams_.push_back(B{b.n1, b.n2, b.k, b.d, b.L, b.L, b.hydro, b.hydro_dir, b.hydro_speed_coupled, b.hydro_speed});
        bool any_driven = false;
        for (const SimWheel& w : m.wheel_list) if (w.propulsion != 0) any_driven = true;
        for (const SimWheel& w : m.wheel_list)
        {
            // у мода приводных колёс нет: тогда ведущими считаем все
            wheels_.push_back(W{w.axis1, w.axis2, w.base, w.rays, w.radius, w.mass,
                                any_driven ? w.propulsion : 1, w.braked, 0.0f});
        }
        steer_state_ = 0.0f;
        wheel_speed_ = 0.0f;
        cam_center_ = m.cam_center; cam_back_ = m.cam_back; cam_left_ = m.cam_left;
    }

    void step()
    {
        const float dt = kPhysicsDt;
        dbg = Dbg();

        // состояние руля (сглаживание как в RoR: ar_hydro_dir_state)
        {
            float diff = controls.steer - steer_state_;
            float rate = std::exp(-std::fmin(std::fabs(diff), 1.0f)) * diff;
            steer_state_ += 10.0f * dt * rate;
        }

        for (N& n : nodes_)
        {
            if (n.pos.y < 0.0f)
            {
                n.pos.y = 0.0f;
                float normal = std::fmax(0.0f, -n.force.y);   // сила, прижимающая узел к земле
                if (n.vel.y < 0.0f) n.vel.y = 0.0f;
                // трение Кулона: гасим скольжение, но не сильнее mu * N
                float need_x = -(n.mass * n.vel.x / dt + n.force.x);
                float need_z = -(n.mass * n.vel.z / dt + n.force.z);
                float need = std::sqrt(need_x * need_x + need_z * need_z);
                float maxf = (n.tyre ? engine.tyre_mu : engine.body_mu) * normal;
                float scale = need > maxf && need > 0.0f ? maxf / need : 1.0f;
                n.force.x += need_x * scale;
                n.force.z += need_z * scale;
                if (n.tyre) { dbg.tyre_contacts++; dbg.tyre_normal += normal; dbg.tyre_fx += need_x * scale; dbg.tyre_need += need_x; }
                else { dbg.body_contacts++; dbg.body_normal += normal; }
            }
            n.vel += n.force * (1.0f / n.mass) * dt;
            n.pos += n.vel * dt;
            n.force = V3{0.0f, n.mass * GRAVITY, 0.0f};
            float speed = approx_sqrt(dot(n.vel, n.vel));
            n.force += n.vel * (-DEFAULT_DRAG * speed);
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

        for (const B& b : beams_)
        {
            N& a = nodes_[b.n1]; N& c = nodes_[b.n2];
            V3 dis = a.pos - c.pos;
            float dislen = dot(dis, dis);
            float inv = fast_invSqrt(dislen);
            dislen *= inv;
            float v = dot(a.vel - c.vel, dis) * inv;
            float slen = -b.k * (dislen - b.L) - b.d * v;
            V3 f = dis * (slen * inv);
            a.force += f; c.force -= f;
        }

        applyWheels(dt);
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

            dbg.torque_sum += torque; if (torque != 0) dbg.driven++;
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

    std::vector<N> nodes_;
    std::vector<B> beams_;
    std::vector<W> wheels_;
    float steer_state_ = 0.0f;
    float wheel_speed_ = 0.0f;
    int cam_center_ = -1, cam_back_ = -1, cam_left_ = -1;
};

} // namespace mini
