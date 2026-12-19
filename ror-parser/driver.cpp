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

// Тестовый драйвер: прогоняет .truck через настоящий парсер RigDef из Rigs of Rods.
#include "Application.h"
#include "Console.h"
#include "RigDef_Parser.h"
#include "RigDef_File.h"
#include "ogre_min.h"
#include <cstdio>
#include <fstream>
#include <sstream>

namespace RoR { extern int g_warn, g_err; }

int main(int argc, char** argv)
{
    for (int a = 1; a < argc; a++)
    {
        std::ifstream f(argv[a], std::ios::binary);
        std::stringstream ss; ss << f.rdbuf();
        std::string data = ss.str();
        MemStream stream(argv[a], data.data(), data.size());

        RigDef::Parser parser;
        parser.Prepare();
        parser.ProcessOgreStream(&stream, "General");
        parser.Finalize();
        auto doc = parser.GetFile();
        auto& m = *doc->root_module;

        size_t wheel_nodes = 0, wheel_beams = 0;
        for (auto& w : m.meshwheels2) { wheel_nodes += 2 * w.num_rays; wheel_beams += 8 * w.num_rays; }

        std::printf("== %s\n", argv[a]);
        std::printf("   название: %s\n", doc->name.c_str());
        std::printf("   узлов (явно): %zu, балок (явно): %zu\n", m.nodes.size(), m.beams.size());
        std::printf("   амортизаторов: %zu, гидравлики: %zu, колёс meshwheels2: %zu, wheels: %zu, wheels2: %zu\n",
                    m.shocks.size(), m.hydros.size(), m.meshwheels2.size(), m.wheels.size(), m.wheels2.size());
        size_t cabs = 0; for (auto& sm : m.submeshes) cabs += sm.cab_triangles.size();
        std::printf("   треугольников кабины: %zu\n", cabs);
        std::printf("   оценка с колёсами meshwheels2: узлов %zu, балок %zu\n",
                    m.nodes.size() + wheel_nodes, m.beams.size() + m.shocks.size() + m.hydros.size() + wheel_beams);
        std::printf("   сообщений парсера: предупреждений %d, ошибок %d\n", RoR::g_warn, RoR::g_err);
    }
    return 0;
}
