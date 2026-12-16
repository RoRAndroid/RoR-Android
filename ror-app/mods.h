// mods.h — поиск модов машин (.truck/.car/...) и карт (.terrn2), чтение ресурсов из .zip, папок и встроенных ассетов RoR.
#pragma once
#include <string>
#include <vector>

struct ModEntry
{
    std::string label;
    std::string source;
    std::string inner;
};

struct ScanResult
{
    std::vector<ModEntry> entries;
    std::vector<ModEntry> terrains;
    int zips = 0;
    int zips_without_cars = 0;
    std::string note;
};

void SetModAssetManager(void* mgr);
bool IsVehicleFile(const std::string& name);
bool IsTerrainFile(const std::string& name);
ScanResult ScanMods(const std::vector<std::string>& dirs);
bool ReadModEntry(const ModEntry& e, std::string& data, std::string& error);
bool ReadModAsset(const ModEntry& e, const std::string& assetName, std::string& outData);
void ReadModMaterials(const ModEntry& e, std::vector<std::string>& outScripts);
void ReadModSoundScripts(const ModEntry& e, std::vector<std::string>& outScripts);
void CloseModZipCache();
bool MakeDirs(const std::string& path);
