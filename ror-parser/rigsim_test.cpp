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

// rigsim_test.cpp
//
// Берёт .truck, разбирает его настоящим парсером RoR, собирает упрощённую
// модель (mini_spawner.cpp) и роняет её с высоты 5 см на плоскую землю.
// Печатает, устойчива ли модель и с какой скоростью считается физика.
//
// Запуск: rigsim_test машина.truck [секунд симуляции]

#include "Application.h"
#include "Console.h"
#include "RigDef_Parser.h"
#include "RigDef_File.h"
#include "mini_rig.h"
#include "ogre_min.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

mini::RigModel SpawnMini(RigDef::Document& doc, int* out_warnings);

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("Использование: %s машина.truck [секунд]\n", argv[0]); return 1; }
    const double sim_seconds = argc > 2 ? std::atof(argv[2]) : 4.0;

    std::ifstream f(argv[1], std::ios::binary);
    std::stringstream ss; ss << f.rdbuf();
    std::string data = ss.str();
    MemStream stream(argv[1], data.data(), data.size());

    RigDef::Parser parser;
    parser.Prepare();
    parser.ProcessOgreStream(&stream, "General");
    parser.Finalize();
    auto doc = parser.GetFile();

    int warnings = 0;
    mini::RigModel model = SpawnMini(*doc, &warnings);

    float total_mass = 0, min_x = 1e9f, max_x = -1e9f, min_y = 1e9f, max_y = -1e9f, min_z = 1e9f, max_z = -1e9f;
    for (auto& n : model.nodes)
    {
        total_mass += n.mass;
        min_x = std::fmin(min_x, n.x); max_x = std::fmax(max_x, n.x);
        min_y = std::fmin(min_y, n.y); max_y = std::fmax(max_y, n.y);
        min_z = std::fmin(min_z, n.z); max_z = std::fmax(max_z, n.z);
    }
    std::printf("== %s\n", model.name.c_str());
    std::printf("   узлов: %zu, балок: %zu (пропущено: %d), колёс: %d\n",
                model.nodes.size(), model.beams.size(), model.skipped_beams, model.wheels);
    std::printf("   сухая масса: %.0f кг, груз: %.0f кг, масса узлов в модели: %.0f кг\n", model.dry_mass, model.cargo_mass, total_mass);
    std::printf("   габариты в начале: по x %.2f м, высота %.2f м, по z %.2f м\n",
                max_x - min_x, max_y - min_y, max_z - min_z);

    mini::RigSim sim;
    sim.init(model);

    const int steps_per_report = 1000;   // 0.5 с симуляции
    const int total_steps = (int)(sim_seconds / mini::kPhysicsDt);
    std::printf("\n   время  | центр масс y | нижний узел кузова | макс. скорость узла\n");
    auto t0 = std::chrono::steady_clock::now();
    bool ok = true;
    for (int s = 1; s <= total_steps; s++)
    {
        sim.step();
        if (s % steps_per_report == 0)
        {
            mini::Stats st = sim.stats();
            std::printf("   %4.1f с  |   %7.3f м  |      %7.3f м     |   %9.3f м/с\n",
                        s * mini::kPhysicsDt, st.com_y, st.min_chassis_y, st.max_speed);
            if (!st.finite || st.max_speed > 1000.0f) { ok = false; break; }
        }
    }
    double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    mini::Stats end = sim.stats();
    std::printf("\n   итог: %s\n", (ok && end.finite) ? "модель устойчива (не развалилась)" : "НЕУСТОЙЧИВА (NaN или взрыв)");
    std::printf("   после %.1f с: высота верхнего узла %.2f м (в начале %.2f м)\n",
                sim_seconds, end.max_y, max_y);
    std::printf("   скорость расчёта: %.0f шагов/с (нужно 2000), то есть %.1fx реального времени\n",
                total_steps / elapsed, total_steps / elapsed / 2000.0);
    return ok ? 0 : 2;
}
