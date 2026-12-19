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

#include <string>
// drive_test.cpp
//
// Сценарий езды без экрана: машина стоит 2 с, разгоняется, поворачивает,
// тормозит и немного едет назад. Печатает скорость, курс и устойчивость.
//
// Запуск: drive_test машина.truck

#include "Application.h"
#include "Console.h"
#include "RigDef_Parser.h"
#include "RigDef_File.h"
#include "mini_rig.h"
#include "ogre_min.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

mini::RigModel SpawnMini(RigDef::Document& doc, int* out_warnings);

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("Использование: %s машина.truck\n", argv[0]); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    std::stringstream ss; ss << f.rdbuf();
    std::string data = ss.str();
    MemStream stream(argv[1], data.data(), data.size());
    RigDef::Parser parser; parser.Prepare();
    parser.ProcessOgreStream(&stream, "General"); parser.Finalize();
    auto doc = parser.GetFile();
    int warn = 0;
    mini::RigModel model = SpawnMini(*doc, &warn);

    int hydros = 0, hydro_dir = 0;
    for (auto& b : model.beams) { if (b.hydro) hydros++; if (b.hydro_dir) hydro_dir++; }
    int driven = 0, braked = 0;
    for (auto& w : model.wheel_list) { if (w.propulsion) driven++; if (w.braked) braked++; }
    std::printf("== %s: узлов %zu, балок %zu, колёс %d (ведущих %d, с тормозом %d), руль-гидравлик %d из %d\n",
                model.name.c_str(), model.nodes.size(), model.beams.size(), model.wheels, driven, braked, hydro_dir, hydros);

    auto has = [&](const char* a) { for (int i = 2; i < argc; i++) if (std::string(argv[i]) == a) return true; return false; };
    mini::RigSim sim;
    if (has("drag=ror")) sim.drag_mode = mini::RigSim::DRAG_ROR;
    if (has("nocourse")) sim.course = false;
    sim.init(model);
    std::printf("   сопротивление: %.5f на узел (всего %.2f Н/(м/с)^2), препятствий %zu\n", sim.dragPerNode(), sim.dragPerNode() * model.nodes.size(), sim.obstacles.size());
    float fx, fz; sim.forward(fx, fz);
    std::printf("   направление вперёд: (%.2f, %.2f)\n\n", fx, fz);
    std::printf("   время | действие       | скорость км/ч | вдоль / поперёк (м) | руль | обод м/с | об/мин | передача\n");

    struct Phase { const char* name; double until; mini::Controls c; };
    mini::Controls idle; mini::Controls gas; gas.throttle = 1.0f;
    mini::Controls gas_left = gas; gas_left.steer = -1.0f;
    mini::Controls gas_right = gas; gas_right.steer = 1.0f;
    mini::Controls brake; brake.brake = 1.0f;
    mini::Controls rev; rev.throttle = 1.0f; rev.reverse = true;
    Phase phases_full[] = {
        {"стоит", 2.0, idle}, {"газ", 8.0, gas}, {"газ + руль влево", 11.0, gas_left},
        {"газ + руль вправо", 14.0, gas_right}, {"тормоз", 18.0, brake}, {"задний ход", 21.0, rev}, {"стоит", 22.5, idle},
    };
    // режим «accel»: только прямой разгон, чтобы увидеть разгон до 100 км/ч и максимальную скорость
    Phase phases_accel[] = {{"стоит", 1.0, idle}, {"газ", 41.0, gas}, {"тормоз", 46.0, brake}};
    bool accel_mode = has("accel");
    bool crash_mode = has("crash");
    Phase phases_crash[] = {{"стоит", 1.0, idle}, {"газ", 22.0, gas}, {"стоит", 26.0, idle}};
    Phase* phases = crash_mode ? phases_crash : accel_mode ? phases_accel : phases_full;
    size_t nphases = crash_mode ? 3 : accel_mode ? 3 : 7;
    const double print_step = crash_mode ? 0.5 : 1.0;

    mini::Stats s0 = sim.stats();
    float start_x = s0.com_x, start_z = s0.com_z;
    int steps_total = 0;
    auto t0 = std::chrono::steady_clock::now();
    bool ok = true;
    double next_print = 1.0;   // шаг печати задаётся ниже
    double t = 0;
    double t100 = -1;
    for (size_t pi = 0; pi < nphases; pi++)
    {
        const Phase& ph = phases[pi];
        sim.controls = ph.c;
        while (t < ph.until)
        {
            sim.step(); steps_total++; t += mini::kPhysicsDt;
            if (accel_mode && t100 < 0 && (steps_total % 100) == 0)
            {
                mini::Stats q = sim.stats();
                if ((q.vel_x * fx + q.vel_z * fz) * 3.6f >= 100.0f) t100 = t - 1.0;
            }
            if (t >= next_print)
            {
                mini::Stats st = sim.stats();
                float vf = st.vel_x * fx + st.vel_z * fz;
                float dx = st.com_x - start_x, dz = st.com_z - start_z;
                std::printf("   %5.1f | %-14s | %9.1f     | %7.1f / %7.1f      | %5.2f | %6.2f | %6.0f | %d\n",
                            t, ph.name, vf * 3.6f, dx * fx + dz * fz, dx * (-fz) + dz * fx, sim.steerState(), sim.wheelSpeed(), sim.engineRpm(), sim.gear());
                if (!st.finite || st.max_speed > 200.0f) { ok = false; }
                if (crash_mode) std::printf("         сломано балок: %d\n", sim.brokenBeams());
                next_print += print_step;
            }
            if (!ok) break;
        }
        if (!ok) break;
    }
    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("\n   итог: %s; считалось %.1f с симуляции за %.2f с (%.1fx реального времени)\n",
                ok ? "устойчиво" : "НЕУСТОЙЧИВО", t, el, t / el);
    if (accel_mode) std::printf("   разгон 0-100 км/ч: %s\n", t100 > 0 ? (std::to_string(t100) + " с").c_str() : "не достигнуто");
    return ok ? 0 : 2;
}
