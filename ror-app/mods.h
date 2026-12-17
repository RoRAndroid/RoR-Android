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
