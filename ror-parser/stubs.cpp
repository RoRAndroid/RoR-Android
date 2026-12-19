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

