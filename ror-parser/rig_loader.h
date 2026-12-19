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
