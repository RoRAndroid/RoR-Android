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
#include <OgreDataStream.h>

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
    Ogre::MemoryDataStream stream(argv[1], data.data(), data.size());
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

    mini::RigSim sim; sim.init(model);
    float fx, fz; sim.forward(fx, fz);
    std::printf("   направление вперёд: (%.2f, %.2f)\n\n", fx, fz);
    std::printf("   время | действие       | скорость км/ч | вдоль / поперёк (м) | руль | обод м/с\n");

    struct Phase { const char* name; double until; mini::Controls c; };
    mini::Controls idle; mini::Controls gas; gas.throttle = 1.0f;
    mini::Controls gas_left = gas; gas_left.steer = -1.0f;
    mini::Controls gas_right = gas; gas_right.steer = 1.0f;
    mini::Controls brake; brake.brake = 1.0f;
    mini::Controls rev; rev.throttle = 1.0f; rev.reverse = true;
    Phase phases[] = {
        {"стоит", 2.0, idle}, {"газ", 8.0, gas}, {"газ + руль влево", 11.0, gas_left},
        {"газ + руль вправо", 14.0, gas_right}, {"тормоз", 18.0, brake}, {"задний ход", 21.0, rev}, {"стоит", 22.5, idle},
    };

    mini::Stats s0 = sim.stats();
    float start_x = s0.com_x, start_z = s0.com_z;
    int steps_total = 0;
    auto t0 = std::chrono::steady_clock::now();
    bool ok = true;
    double next_print = 1.0;
    double t = 0;
    for (const Phase& ph : phases)
    {
        sim.controls = ph.c;
        while (t < ph.until)
        {
            sim.step(); steps_total++; t += mini::kPhysicsDt;
            if (t >= next_print)
            {
                mini::Stats st = sim.stats();
                float vf = st.vel_x * fx + st.vel_z * fz;
                float dx = st.com_x - start_x, dz = st.com_z - start_z;
                std::printf("   %5.1f | %-14s | %9.1f     | %7.1f / %7.1f      | %5.2f | %6.2f\n",
                            t, ph.name, vf * 3.6f, dx * fx + dz * fz, dx * (-fz) + dz * fx, sim.steerState(), sim.wheelSpeed());
                if (!st.finite || st.max_speed > 200.0f) { ok = false; }
                next_print += 1.0;
            }
            if (!ok) break;
        }
        if (!ok) break;
    }
    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("\n   итог: %s; считалось %.1f с симуляции за %.2f с (%.1fx реального времени)\n",
                ok ? "устойчиво" : "НЕУСТОЙЧИВО", t, el, t / el);
    return ok ? 0 : 2;
}
