// rig_loader.h — файл машины в памяти -> модель для симулятора.
#pragma once
#include "mini_rig.h"
#include <string>

struct LoadedRig
{
    bool ok = false;
    std::string error;     // причина неудачи (для показа пользователю)
    std::string log;       // первые сообщения парсера
    int warnings = 0, errors = 0;
    mini::RigModel model;
};

LoadedRig LoadRigFromMemory(const std::string& name, const std::string& data, const std::string& sectionConfig = "");
