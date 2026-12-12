// Заглушки игровых глобальных объектов, нужные парсеру при линковке.
#include "Application.h"
#include "CVar.h"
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
