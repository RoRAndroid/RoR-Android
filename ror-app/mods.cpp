#include "mods.h"
#include "third_party/miniz.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef __ANDROID__
#include <android/asset_manager.h>
#endif

static std::string Lower(std::string s)
{
    for (char& c : s) { if (c == '\\') c = '/'; else c = (char)std::tolower((unsigned char)c); }
    return s;
}
static bool EndsWith(const std::string& s, const std::string& suf)
{
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}
static std::string BaseName(const std::string& p)
{
    size_t i = p.find_last_of("/\\");
    return i == std::string::npos ? p : p.substr(i + 1);
}
static std::string DirName(const std::string& p)
{
    size_t i = p.find_last_of("/\\");
    return i == std::string::npos ? "" : p.substr(0, i);
}

struct ZipCache
{
    std::mutex mtx;
    bool active = false;
    std::string path;
    mz_zip_archive zip{};
    std::unordered_map<std::string, mz_uint> byPath;
    std::unordered_map<std::string, mz_uint> byBase;

    void close()
    {
        if (active) { mz_zip_reader_end(&zip); active = false; }
        path.clear();
        byPath.clear();
        byBase.clear();
        std::memset(&zip, 0, sizeof(zip));
    }

    bool ensureOpen(const std::string& p)
    {
        if (active && path == p) return true;
        close();
        if (!mz_zip_reader_init_file(&zip, p.c_str(), 0)) return false;
        active = true;
        path = p;
        mz_uint n = mz_zip_reader_get_num_files(&zip);
        byPath.reserve(n);
        byBase.reserve(n);
        for (mz_uint i = 0; i < n; i++)
        {
            if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
            char name[512];
            if (!mz_zip_reader_get_filename(&zip, i, name, sizeof(name))) continue;
            std::string ln = Lower(name);
            byPath[ln] = i;
            byBase[Lower(BaseName(ln))] = i;
        }
        return true;
    }
};
static ZipCache g_zipCache;
#ifdef __ANDROID__
static AAssetManager* g_assetMgr = nullptr;
#endif

void SetModAssetManager(void* mgr)
{
#ifdef __ANDROID__
    g_assetMgr = static_cast<AAssetManager*>(mgr);
#else
    (void)mgr;
#endif
}

static bool ReadBuiltinFile(const std::string& relPath, std::string& outData)
{
    outData.clear();
#ifdef __ANDROID__
    if (!g_assetMgr) return false;
    AAsset* a = AAssetManager_open(g_assetMgr, relPath.c_str(), AASSET_MODE_BUFFER);
    if (!a) return false;
    off_t len = AAsset_getLength(a);
    if (len > 0)
    {
        outData.resize((size_t)len);
        AAsset_read(a, &outData[0], (size_t)len);
    }
    AAsset_close(a);
    return !outData.empty();
#else
    std::string p = relPath;
    if (p.rfind("ror_res/", 0) == 0) p = "ror-parser/rigs-of-rods/resources/" + p.substr(8);
    std::ifstream f(p, std::ios::binary);
    if (!f) f.open("../" + p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss; ss << f.rdbuf(); outData = ss.str();
    return !outData.empty();
#endif
}

static bool ReadBuiltinAssetByName(const std::string& assetName, std::string& outData)
{
    std::string bn = BaseName(assetName);
    std::string lbn = Lower(bn);
    static const char* prefixes[] = {"ror_res/", "ror_res/meshes/", "ror_res/textures/", "ror_res/materials/"};
    for (const char* p : prefixes)
    {
        if (ReadBuiltinFile(std::string(p) + bn, outData)) return true;
        if (lbn != bn && ReadBuiltinFile(std::string(p) + lbn, outData)) return true;
    }
    return false;
}

void CloseModZipCache()
{
    std::lock_guard<std::mutex> lk(g_zipCache.mtx);
    g_zipCache.close();
}

bool IsVehicleFile(const std::string& name)
{
    std::string l = Lower(name);
    static const char* ext[] = {".truck", ".car", ".trailer", ".load", ".machine", ".fixed"};
    for (const char* e : ext) if (EndsWith(l, e)) return true;
    return false;
}

bool IsTerrainFile(const std::string& name)
{
    return EndsWith(Lower(name), ".terrn2");
}

bool MakeDirs(const std::string& path)
{
    std::string cur;
    for (size_t i = 0; i <= path.size(); i++)
    {
        if (i == path.size() || path[i] == '/')
        {
            if (!cur.empty()) mkdir(cur.c_str(), 0777);
            if (i < path.size()) cur += '/';
        }
        else cur += path[i];
    }
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static void ScanZip(const std::string& path, ScanResult& out)
{
    out.zips++;
    mz_zip_archive zip; std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_file(&zip, path.c_str(), 0))
    {
        out.note += "cannot open " + BaseName(path) + "\n";
        out.zips_without_cars++;
        return;
    }
    int found = 0;
    mz_uint n = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < n; i++)
    {
        if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
        char name[512];
        if (!mz_zip_reader_get_filename(&zip, i, name, sizeof(name))) continue;
        if (IsVehicleFile(name))
        {
            ModEntry e; e.source = path; e.inner = name;
            e.label = BaseName(path) + " / " + name;
            out.entries.push_back(e);
            found++;
        }
        else if (IsTerrainFile(name))
        {
            ModEntry e; e.source = path; e.inner = name;
            e.label = BaseName(path) + " / " + name;
            out.terrains.push_back(e);
            found++;
        }
    }
    if (!found) out.zips_without_cars++;
    mz_zip_reader_end(&zip);
}

static void ScanDir(const std::string& dir, int depth, ScanResult& out)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::string> names;
    while (dirent* de = readdir(d))
    {
        std::string n = de->d_name;
        if (n == "." || n == "..") continue;
        names.push_back(n);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string& n : names)
    {
        std::string full = dir + "/" + n;
        struct stat st;
        if (stat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 2) ScanDir(full, depth + 1, out); continue; }
        std::string l = Lower(n);
        if (EndsWith(l, ".zip")) ScanZip(full, out);
        else if (IsVehicleFile(n))
        {
            ModEntry e; e.source = full; e.label = n;
            out.entries.push_back(e);
        }
        else if (IsTerrainFile(n))
        {
            ModEntry e; e.source = full; e.label = n;
            out.terrains.push_back(e);
        }
    }
}

ScanResult ScanMods(const std::vector<std::string>& dirs)
{
    CloseModZipCache();
    ScanResult r;
    for (const std::string& d : dirs) ScanDir(d, 0, r);
    return r;
}

bool ReadModEntry(const ModEntry& e, std::string& data, std::string& error)
{
    if (e.inner.empty())
    {
        std::ifstream f(e.source, std::ios::binary);
        if (!f) { error = "cannot open file"; return false; }
        std::stringstream ss; ss << f.rdbuf(); data = ss.str();
        return true;
    }
    std::lock_guard<std::mutex> lk(g_zipCache.mtx);
    if (!g_zipCache.ensureOpen(e.source)) { error = "cannot open zip"; return false; }
    auto it = g_zipCache.byPath.find(Lower(e.inner));
    size_t sz = 0;
    void* p = (it != g_zipCache.byPath.end())
        ? mz_zip_reader_extract_to_heap(&g_zipCache.zip, it->second, &sz, 0)
        : mz_zip_reader_extract_file_to_heap(&g_zipCache.zip, e.inner.c_str(), &sz, 0);
    if (!p) { error = "cannot extract " + e.inner; return false; }
    data.assign((const char*)p, sz);
    mz_free(p);
    return true;
}

bool ReadModAsset(const ModEntry& e, const std::string& assetName, std::string& outData)
{
    if (assetName.empty()) return false;
    std::string targetBase = Lower(BaseName(assetName));
    std::string targetPath = Lower(assetName);

    if (e.inner.empty())
    {
        std::string dir = DirName(e.source);
        std::string cand = dir.empty() ? assetName : (dir + "/" + assetName);
        std::ifstream f(cand, std::ios::binary);
        if (!f && !dir.empty())
        {
            DIR* d = opendir(dir.c_str());
            if (d)
            {
                while (dirent* de = readdir(d))
                {
                    if (Lower(de->d_name) == targetBase)
                    {
                        f.open(dir + "/" + de->d_name, std::ios::binary);
                        break;
                    }
                }
                closedir(d);
            }
        }
        if (!f) return ReadBuiltinAssetByName(assetName, outData);
        std::stringstream ss; ss << f.rdbuf(); outData = ss.str();
        return !outData.empty() || ReadBuiltinAssetByName(assetName, outData);
    }

    std::lock_guard<std::mutex> lk(g_zipCache.mtx);
    if (!g_zipCache.ensureOpen(e.source)) return false;
    int bestIdx = -1;
    auto it = g_zipCache.byPath.find(targetPath);
    if (it != g_zipCache.byPath.end()) bestIdx = (int)it->second;
    else
    {
        auto it2 = g_zipCache.byBase.find(targetBase);
        if (it2 != g_zipCache.byBase.end()) bestIdx = (int)it2->second;
    }
    bool ok = false;
    if (bestIdx >= 0)
    {
        size_t sz = 0;
        void* p = mz_zip_reader_extract_to_heap(&g_zipCache.zip, (mz_uint)bestIdx, &sz, 0);
        if (p) { outData.assign((const char*)p, sz); mz_free(p); ok = !outData.empty(); }
    }
    if (!ok) ok = ReadBuiltinAssetByName(assetName, outData);
    return ok;
}

void ReadModMaterials(const ModEntry& e, std::vector<std::string>& outScripts)
{
    outScripts.clear();
    static const char* builtinMats[] = {
        "ror_res/materials/ror.material",
        "ror_res/materials/general.material",
        "ror_res/materials/runway.material",
        "ror_res/materials/eurosigns.material",
        "ror_res/materials/trafficlights.material"
    };
    for (const char* bm : builtinMats)
    {
        std::string txt;
        if (ReadBuiltinFile(bm, txt)) outScripts.push_back(std::move(txt));
    }
    if (e.inner.empty())
    {
        std::string dir = DirName(e.source);
        if (dir.empty()) dir = ".";
        DIR* d = opendir(dir.c_str());
        if (!d) return;
        while (dirent* de = readdir(d))
        {
            if (!EndsWith(Lower(de->d_name), ".material")) continue;
            std::ifstream f(dir + "/" + de->d_name, std::ios::binary);
            if (f) { std::stringstream ss; ss << f.rdbuf(); outScripts.push_back(ss.str()); }
        }
        closedir(d);
        return;
    }

    std::lock_guard<std::mutex> lk(g_zipCache.mtx);
    if (!g_zipCache.ensureOpen(e.source)) return;
    for (const auto& kv : g_zipCache.byPath)
    {
        if (!EndsWith(kv.first, ".material")) continue;
        size_t sz = 0;
        void* p = mz_zip_reader_extract_to_heap(&g_zipCache.zip, kv.second, &sz, 0);
        if (p) { outScripts.emplace_back((const char*)p, sz); mz_free(p); }
    }
}


void ReadModSoundScripts(const ModEntry& e, std::vector<std::string>& outScripts)
{
    outScripts.clear();
    if (e.inner.empty())
    {
        std::string dir = DirName(e.source);
        if (dir.empty()) dir = ".";
        DIR* d = opendir(dir.c_str());
        if (!d) return;
        while (dirent* de = readdir(d))
        {
            if (!EndsWith(Lower(de->d_name), ".soundscript")) continue;
            std::ifstream f(dir + "/" + de->d_name, std::ios::binary);
            if (f) { std::stringstream ss; ss << f.rdbuf(); outScripts.push_back(ss.str()); }
        }
        closedir(d);
        return;
    }

    std::lock_guard<std::mutex> lk(g_zipCache.mtx);
    if (!g_zipCache.ensureOpen(e.source)) return;
    for (const auto& kv : g_zipCache.byPath)
    {
        if (!EndsWith(kv.first, ".soundscript")) continue;
        size_t sz = 0;
        void* p = mz_zip_reader_extract_to_heap(&g_zipCache.zip, kv.second, &sz, 0);
        if (p) { outScripts.emplace_back((const char*)p, sz); mz_free(p); }
    }
}
