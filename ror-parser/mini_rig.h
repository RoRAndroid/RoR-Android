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
    int skipped_beams = 0;       // балки, у которых не нашлись узлы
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
    bool finite = true;
};

class RigSim
{
public:
    struct N { V3 pos, vel, force; float mass; bool tyre; };
    struct B { int n1, n2; float k, d, L; };

    void init(const RigModel& m)
    {
        nodes_.clear(); beams_.clear();
        for (const SimNode& s : m.nodes)
            nodes_.push_back(N{{s.x, s.y, s.z}, {0, 0, 0}, {0, 0, 0}, s.mass, s.tyre});
        for (const SimBeam& b : m.beams)
            if (!b.is_virtual) beams_.push_back(B{b.n1, b.n2, b.k, b.d, b.L});
    }

    void step()
    {
        for (N& n : nodes_)
        {
            // земля: плоскость y = 0 (в RoR здесь запрос к карте и коллизиям)
            if (n.pos.y < 0.0f)
            {
                n.pos.y = 0.0f;
                if (n.vel.y < 0.0f) n.vel.y = 0.0f;
                n.vel.x *= 0.995f; n.vel.z *= 0.995f;
            }
            n.vel += n.force * (1.0f / n.mass) * kPhysicsDt;
            n.pos += n.vel * kPhysicsDt;
            n.force = V3{0.0f, n.mass * GRAVITY, 0.0f};
            float speed = approx_sqrt(dot(n.vel, n.vel));
            n.force += n.vel * (-DEFAULT_DRAG * speed);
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
    }

    Stats stats() const
    {
        Stats s; s.min_y = 1e9f; s.max_y = -1e9f; s.min_chassis_y = 1e9f;
        double msum = 0, mysum = 0;
        for (const N& n : nodes_)
        {
            if (!std::isfinite(n.pos.x) || !std::isfinite(n.pos.y) || !std::isfinite(n.pos.z)) s.finite = false;
            s.min_y = std::fmin(s.min_y, n.pos.y); s.max_y = std::fmax(s.max_y, n.pos.y);
            if (!n.tyre) s.min_chassis_y = std::fmin(s.min_chassis_y, n.pos.y);
            s.max_speed = std::fmax(s.max_speed, std::sqrt(dot(n.vel, n.vel)));
            msum += n.mass; mysum += (double)n.mass * n.pos.y;
        }
        s.com_y = msum > 0 ? (float)(mysum / msum) : 0.0f;
        return s;
    }

    size_t nodeCount() const { return nodes_.size(); }
    size_t beamCount() const { return beams_.size(); }
    const std::vector<N>& nodes() const { return nodes_; }
    const std::vector<B>& beams() const { return beams_; }

private:
    std::vector<N> nodes_;
    std::vector<B> beams_;
};

} // namespace mini
