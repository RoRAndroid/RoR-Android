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

// vehicle_ai.h — порт VehicleAI из RoR (движение по маршруту, преследование, объезд трафика, откат при застревании).
#pragma once

#include "mini_rig.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace rorai {

struct Waypoint
{
    float x = 0, y = 0, z = 0;
    float speedKmh = -1.0f; // -1 = использовать общую maxSpeedKmh
};

enum AIMode { AI_OFF = 0, AI_LOOP = 1, AI_CHASE = 2 };

class VehicleAI
{
public:
    AIMode mode = AI_OFF;
    float maxSpeedKmh = 45.0f;
    float accPower = 0.85f;
    size_t wpIdx = 0;

    void reset(AIMode m, float maxKmh = 45.0f)
    {
        mode = m;
        maxSpeedKmh = maxKmh;
        wpIdx = 0;
        stuckTimer_ = 0.0f;
        reverseTimer_ = 0.0f;
        reverseSteer_ = 1.0f;
    }

    void update(mini::RigSim& self, const std::vector<Waypoint>& route,
                const std::vector<const mini::RigSim*>& allActors,
                const mini::RigSim* chaseTarget, float dt)
    {
        if (mode == AI_OFF || self.nodeCount() == 0) return;

        if (self.hasEngine() && !self.engineRunning())
        {
            self.quickStartEngine();
        }

        float ox = 0, oy = 0, oz = 0, fx = -1, fy = 0, fz = 0, ux = 0, uy = 1, uz = 0, rx = 0, ry = 0, rz = -1;
        self.chassisFrame(ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz);
        float fl = std::hypot(fx, fz);
        if (fl > 1e-4f) { fx /= fl; fz /= fl; }
        float rl = std::hypot(rx, rz);
        if (rl > 1e-4f) { rx /= rl; rz /= rl; }

        mini::Stats st = self.stats();
        float fwdVel = st.vel_x * fx + st.vel_z * fz;
        float speedKmh = std::fabs(self.wheelSpeed()) * 3.6f;
        if (speedKmh < 0.5f) speedKmh = std::fabs(fwdVel) * 3.6f;

        float tgtX = ox + fx * 25.0f, tgtZ = oz + fz * 25.0f;
        float curMaxSpd = maxSpeedKmh;
        float turnAngleRad = 0.0f;

        if (mode == AI_CHASE && chaseTarget && chaseTarget != &self)
        {
            mini::Stats cs = chaseTarget->stats();
            tgtX = cs.com_x; tgtZ = cs.com_z;
            float targetSpd = std::hypot(cs.vel_x, cs.vel_z) * 3.6f;
            curMaxSpd = std::max(maxSpeedKmh, targetSpd + 20.0f);
        }
        else if (!route.empty())
        {
            if (wpIdx >= route.size()) wpIdx = 0;
            const Waypoint& cw = route[wpIdx];
            float reachDist = 5.5f;
            bool reached = (std::hypot(cw.x - ox, cw.z - oz) < reachDist);
            if (!reached)
            {
                const auto& nodes = self.nodes();
                for (size_t i = 0; i < nodes.size(); i += 6)
                {
                    if (std::hypot(cw.x - nodes[i].pos.x, cw.z - nodes[i].pos.z) < 4.5f)
                    { reached = true; break; }
                }
            }
            if (reached)
            {
                wpIdx = (wpIdx + 1) % route.size();
            }

            const Waypoint& cur = route[wpIdx];
            const Waypoint& prev = route[(wpIdx + route.size() - 1) % route.size()];
            const Waypoint& next = route[(wpIdx + 1) % route.size()];
            tgtX = cur.x; tgtZ = cur.z;

            if (cur.speedKmh > 0.0f) curMaxSpd = cur.speedKmh;
            else if (route.size() >= 3)
            {
                float d1x = cur.x - prev.x, d1z = cur.z - prev.z;
                float d2x = next.x - cur.x, d2z = next.z - cur.z;
                float l1 = std::hypot(d1x, d1z), l2 = std::hypot(d2x, d2z);
                if (l1 > 1.0f && l2 > 1.0f)
                {
                    float csA = std::max(-1.0f, std::min(1.0f, (d1x * d2x + d1z * d2z) / (l1 * l2)));
                    turnAngleRad = std::acos(csA);
                    float angleDeg = turnAngleRad * 57.29578f;
                    float distToTurn = std::hypot(cur.x - ox, cur.z - oz);
                    if (angleDeg > 15.0f && distToTurn < std::max(14.0f, speedKmh))
                    {
                        float t = std::min(1.0f, ((angleDeg - 10.0f) / 170.0f) * 1.4f);
                        float cornerLim = (1.0f - t) * 50.0f + t * 10.0f;
                        curMaxSpd = std::min(curMaxSpd, std::max(12.0f, cornerLim));
                    }
                }
            }
        }

        // Направление и руль (порт VehicleAI.cpp)
        float dx = tgtX - ox, dz = tgtZ - oz;
        float dl = std::hypot(dx, dz);
        float dirX = (dl > 1e-4f) ? (dx / dl) : fx;
        float dirZ = (dl > 1e-4f) ? (dz / dl) : fz;
        float dotFwd   = dirX * fx + dirZ * fz;
        float dotRight = dirX * rx + dirZ * rz;

        float steer = 0.0f;
        if (dotFwd < 0.0f) steer = (dotRight >= 0.0f) ? 1.0f : -1.0f;
        else steer = std::max(-1.0f, std::min(1.0f, dotRight * 1.85f));

        // Проверка препятствий / других машин впереди
        bool trafficStop = false, trafficSlow = false;
        float avoidBias = 0.0f;
        for (const mini::RigSim* other : allActors)
        {
            if (!other || other == &self) continue;
            mini::Stats os = other->stats();
            float ax = os.com_x - ox, az = os.com_z - oz;
            float dist = std::hypot(ax, az);
            if (dist < 0.5f || dist > std::max(18.0f, speedKmh * 1.1f)) continue;
            float af = (ax * fx + az * fz) / dist;
            float ar = (ax * rx + az * rz) / dist;
            if (af > 0.85f) // в конусе ~31 град впереди
            {
                if (mode == AI_CHASE && other == chaseTarget)
                {
                    if (dist < 6.5f) trafficStop = true;
                }
                else
                {
                    if (dist < 7.0f) trafficStop = true;
                    else if (dist < std::max(14.0f, speedKmh * 0.85f))
                    {
                        trafficSlow = true;
                        avoidBias = (ar >= 0.0f) ? -0.65f : 0.65f;
                    }
                }
            }
        }
        if (trafficSlow && std::fabs(steer) < 0.35f) steer = std::max(-1.0f, std::min(1.0f, steer + avoidBias));

        // Анти-застревание (если долго упираемся — сдаём назад и выворачиваем)
        if (reverseTimer_ > 0.0f)
        {
            reverseTimer_ -= (float)dt;
            self.controls.throttle = 0.65f;
            self.controls.brake = 0.0f;
            self.controls.steer = reverseSteer_;
            self.controls.reverse = true;
            self.controls.neutral = false;
            self.controls.handbrake = false;
            return;
        }
        if (!trafficStop && curMaxSpd > 5.0f && speedKmh < 1.5f)
        {
            stuckTimer_ += (float)dt;
            if (stuckTimer_ > 2.8f)
            {
                stuckTimer_ = 0.0f;
                reverseTimer_ = 1.6f;
                reverseSteer_ = (steer >= 0.0f) ? -1.0f : 1.0f;
                return;
            }
        }
        else
        {
            stuckTimer_ = std::max(0.0f, stuckTimer_ - (float)dt * 2.0f);
        }

        // Газ / Тормоз (порт VehicleAI.cpp)
        mini::Controls ctl;
        ctl.steer = steer;
        ctl.reverse = false;
        ctl.neutral = false;
        ctl.handbrake = false;

        if (trafficStop)
        {
            ctl.throttle = 0.0f;
            ctl.brake = 0.85f;
            ctl.handbrake = true;
        }
        else if (trafficSlow)
        {
            ctl.throttle = 0.0f;
            ctl.brake = 0.65f;
        }
        else if (std::fabs(steer) < 0.5f)
        {
            if (speedKmh < curMaxSpd - 1.0f) { ctl.brake = 0.0f; ctl.throttle = std::max(0.25f, accPower - turnAngleRad * 0.1f); }
            else if (speedKmh > curMaxSpd + 1.5f) { ctl.brake = 0.35f; ctl.throttle = 0.0f; }
            else { ctl.brake = 0.0f; ctl.throttle = 0.12f; }
        }
        else
        {
            if (speedKmh < curMaxSpd - 1.0f) { ctl.brake = 0.0f; ctl.throttle = accPower * 0.45f; }
            else if (speedKmh > curMaxSpd + 1.5f) { ctl.brake = 0.50f; ctl.throttle = 0.0f; }
            else { ctl.brake = 0.0f; ctl.throttle = 0.08f; }
        }
        self.controls = ctl;
    }

private:
    float stuckTimer_ = 0.0f;
    float reverseTimer_ = 0.0f;
    float reverseSteer_ = 1.0f;
};

inline std::vector<Waypoint> MakeDefaultLoop(float cx, float cz, float fx, float fz)
{
    float fl = std::hypot(fx, fz);
    if (fl > 1e-4f) { fx /= fl; fz /= fl; } else { fx = -1.0f; fz = 0.0f; }
    float rx = -fz, rz = fx;
    std::vector<Waypoint> out;
    // Прямоугольный овал со скруглением: вперёд 90м, направо 55м, назад, обратно
    auto add = [&](float fwd, float right, float spd) {
        out.push_back({cx + fx * fwd + rx * right, 0.0f, cz + fz * fwd + rz * right, spd});
    };
    add(28.0f,  0.0f,  45.0f);
    add(65.0f,  0.0f,  45.0f);
    add(88.0f, 16.0f,  26.0f);
    add(88.0f, 42.0f,  26.0f);
    add(65.0f, 56.0f,  45.0f);
    add(20.0f, 56.0f,  45.0f);
    add(-5.0f, 40.0f,  26.0f);
    add(-5.0f, 14.0f,  26.0f);
    return out;
}

inline bool SaveWaypoints(const std::string& path, const std::vector<Waypoint>& wps)
{
    std::ofstream f(path);
    if (!f) return false;
    for (const auto& w : wps) f << w.x << " " << w.y << " " << w.z << " " << w.speedKmh << "\n";
    return f.good();
}

inline bool LoadWaypoints(const std::string& path, std::vector<Waypoint>& wps)
{
    std::ifstream f(path);
    if (!f) return false;
    std::vector<Waypoint> tmp;
    std::string line;
    while (std::getline(f, line))
    {
        for (char& c : line) if (c == ',' || c == ';') c = ' ';
        std::istringstream iss(line);
        Waypoint w;
        if (iss >> w.x >> w.y >> w.z)
        {
            if (!(iss >> w.speedKmh)) w.speedKmh = -1.0f;
            tmp.push_back(w);
        }
    }
    if (tmp.size() < 2) return false;
    wps = std::move(tmp);
    return true;
}

} // namespace rorai
