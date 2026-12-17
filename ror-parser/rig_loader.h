// rig_loader.h — файл машины в памяти (+ addonparts/tuneup) -> модель для симулятора.
#pragma once
#include "mini_rig.h"
#include <string>
#include <vector>

struct LoadedRig
{
    bool ok = false;
    std::string error;
    std::string log;
    int warnings = 0, errors = 0;
    mini::RigModel model;
};

LoadedRig LoadRigFromMemory(const std::string& name, const std::string& data,
                            const std::string& sectionConfig = "",
                            const std::vector<std::string>& addonTexts = {},
                            const mini::TuneupOverrides* tuneup = nullptr);
