// Тестовый драйвер: прогоняет .truck через настоящий парсер RigDef из Rigs of Rods.
#include "Application.h"
#include "Console.h"
#include "RigDef_Parser.h"
#include "RigDef_File.h"
#include <OgreDataStream.h>
#include <cstdio>
#include <fstream>
#include <sstream>

// Заглушки игровой консоли: парсер шлёт сюда предупреждения.
namespace RoR {
static int g_warn = 0, g_err = 0;
void Console::putMessage(MessageArea, MessageType type, std::string const& msg, std::string)
{
    if (type == CONSOLE_SYSTEM_ERROR) { g_err++; } else { g_warn++; }
    if (g_warn + g_err <= 8) std::fprintf(stderr, "  [parser %s] %s\n", type == CONSOLE_SYSTEM_ERROR ? "ERR " : "warn", msg.c_str());
}
namespace App {
static char g_dummy[sizeof(Console)];
Console* GetConsole() { return reinterpret_cast<Console*>(g_dummy); }
}
}

int main(int argc, char** argv)
{
    for (int a = 1; a < argc; a++)
    {
        std::ifstream f(argv[a], std::ios::binary);
        std::stringstream ss; ss << f.rdbuf();
        std::string data = ss.str();
        Ogre::MemoryDataStream stream(argv[a], data.data(), data.size());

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
