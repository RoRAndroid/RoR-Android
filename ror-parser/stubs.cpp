// Заглушки игровых глобальных объектов, нужные парсеру при линковке.
#include "Application.h"
#include "CVar.h"
#include "Console.h"
#include <cstdio>
namespace RoR {
void Log(const char*) {}
namespace App {
static CVar g_stats("diag_rig_log_node_stats", "diag_rig_log_node_stats", 0);
static CVar g_import("diag_rig_log_node_import", "diag_rig_log_node_import", 0);
CVar* diag_rig_log_node_stats = &g_stats;
CVar* diag_rig_log_node_import = &g_import;
AppContext* GetAppContext() { return nullptr; }
}
}

// Заглушка игровой консоли: парсер шлёт сюда предупреждения.
namespace RoR {
int g_warn = 0, g_err = 0;
std::string g_parser_log;   // первые сообщения парсера (для показа в приложении)
void Console::putMessage(MessageArea, MessageType type, std::string const& msg, std::string)
{
    if (type == CONSOLE_SYSTEM_ERROR) { g_err++; } else { g_warn++; }
    if (g_warn + g_err <= 8) g_parser_log += std::string(type == CONSOLE_SYSTEM_ERROR ? "ERR: " : "warn: ") + msg + "\n";
    if (g_warn + g_err <= 8) std::fprintf(stderr, "  [parser %s] %s\n", type == CONSOLE_SYSTEM_ERROR ? "ERR " : "warn", msg.c_str());
}
namespace App {
static char g_dummy[sizeof(Console)];
Console* GetConsole() { return reinterpret_cast<Console*>(g_dummy); }
}
}

