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

// mods.h — поиск модов машин и карт (.terrn2), скинов (.skin), .addonpart/.tuneup, sectionConfigs, кэш mods_cache.json, [AssetPacks].
#pragma once
#include <string>
#include <utility>
#include <vector>

struct SkinInfo
{
    std::string name;
    std::string guid;
    std::string thumbnail;
    std::string source;
    std::vector<std::pair<std::string, std::string>> replaceTextures;
    std::vector<std::pair<std::string, std::string>> replaceMaterials;
};

struct AddonPartInfo
{
    std::string name;
    std::string guid;
    std::string source;
    std::string inner;
    std::string filename;
};

struct TuneupInfo
{
    std::string name;
    std::string guid;
    std::string source;
    std::string inner;
    std::vector<std::string> addons;
    std::vector<int> unwantedProps, unwantedFlex, unwantedExhausts;
};

struct ModEntry
{
    std::string label;
    std::string title;
    std::string source;
    std::string inner;
    std::string guid;
    std::string miniImage;
    int categoryId = -1;
    bool hideInChooser = false;
    std::vector<std::string> assetPackNames;
    std::vector<std::string> assetPacks;
    std::vector<std::string> sectionConfigs;
    std::vector<int> skinIndices;
    std::vector<int> addonIndices;
    std::vector<int> tuneupIndices;
};

struct ScanResult
{
    std::vector<ModEntry> entries;
    std::vector<ModEntry> terrains;
    std::vector<ModEntry> hidden;
    std::vector<SkinInfo> skins;
    std::vector<AddonPartInfo> addons;
    std::vector<TuneupInfo> tuneups;
    int zips = 0;
    int zips_without_cars = 0;
    int cache_hits = 0;
    std::string note;
};

void SetModAssetManager(void* mgr);
bool IsVehicleFile(const std::string& name);
bool IsTerrainFile(const std::string& name);
ScanResult ScanMods(const std::vector<std::string>& dirs, bool ignoreCache = false);
bool ReadModEntry(const ModEntry& e, std::string& data, std::string& error);
bool ReadArchiveOrFile(const std::string& source, const std::string& inner, std::string& outData);
bool ReadModAsset(const ModEntry& e, const std::string& assetName, std::string& outData);
bool ReadBuiltinAsset(const std::string& relPath, std::string& outData);
void ReadModMaterials(const ModEntry& e, std::vector<std::string>& outScripts);
void ReadModSoundScripts(const ModEntry& e, std::vector<std::string>& outScripts);
void CloseModZipCache();
bool MakeDirs(const std::string& path);
