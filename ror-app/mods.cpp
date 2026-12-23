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

#include "mods.h"
#include "third_party/miniz.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <sys/stat.h>
#include <sys/types.h>
#include <unordered_map>
#include <unordered_set>
#ifdef __ANDROID__
#include <android/asset_manager.h>
#endif

namespace {

std::string Lower(std::string s)
{
    for (char& c : s) { if (c == '\\') c = '/'; else c = (char)std::tolower((unsigned char)c); }
    return s;
}

std::string Trim(const std::string& s)
{
    size_t a = 0;
    while (a < s.size() && (unsigned char)s[a] <= ' ') a++;
    size_t b = s.size();
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return s.substr(a, b - a);
}

bool EndsWith(const std::string& s, const std::string& suf)
{
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

std::string BaseName(const std::string& p)
{
    size_t i = p.find_last_of("/\\");
    return i == std::string::npos ? p : p.substr(i + 1);
}

std::string DirName(const std::string& p)
{
    size_t i = p.find_last_of("/\\");
    return i == std::string::npos ? "" : p.substr(0, i);
}

std::string StripBom(const std::string& s)
{
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        return s.substr(3);
    return s;
}

std::string NormalizeRel(std::string s)
{
    s = Lower(std::move(s));
    while (s.rfind("./", 0) == 0) s.erase(0, 2);
    while (!s.empty() && s.front() == '/') s.erase(0, 1);
    return s;
}

std::string StripComments(const std::string& line)
{
    size_t p1 = line.find(';');
    size_t p2 = line.find("//");
    size_t p = std::min(p1, p2);
    return (p == std::string::npos) ? line : line.substr(0, p);
}

struct ZipSlot
{
    bool active = false;
    std::string path;
    uint64_t lastTick = 0;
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
};

struct ZipCache
{
    static constexpr size_t kMaxSlots = 8;
    std::mutex mtx;
    uint64_t tick = 0;
    ZipSlot slots[kMaxSlots];

    void closeAll()
    {
        for (size_t i = 0; i < kMaxSlots; i++) slots[i].close();
    }

    ZipSlot* ensureOpen(const std::string& p)
    {
        for (size_t i = 0; i < kMaxSlots; i++)
        {
            if (slots[i].active && slots[i].path == p)
            {
                slots[i].lastTick = ++tick;
                return &slots[i];
            }
        }
        size_t victim = 0;
        for (size_t i = 0; i < kMaxSlots; i++)
        {
            if (!slots[i].active) { victim = i; break; }
            if (slots[i].lastTick < slots[victim].lastTick) victim = i;
        }
        slots[victim].close();
        if (!mz_zip_reader_init_file(&slots[victim].zip, p.c_str(), 0)) return nullptr;
        slots[victim].active = true;
        slots[victim].path = p;
        slots[victim].lastTick = ++tick;

        mz_uint n = mz_zip_reader_get_num_files(&slots[victim].zip);
        slots[victim].byPath.reserve(n);
        slots[victim].byBase.reserve(n);
        for (mz_uint i = 0; i < n; i++)
        {
            if (mz_zip_reader_is_file_a_directory(&slots[victim].zip, i)) continue;
            char name[512];
            if (!mz_zip_reader_get_filename(&slots[victim].zip, i, name, sizeof(name))) continue;
            std::string ln = NormalizeRel(name);
            slots[victim].byPath[ln] = i;
            std::string bn = Lower(BaseName(ln));
            if (slots[victim].byBase.find(bn) == slots[victim].byBase.end())
                slots[victim].byBase[bn] = i;
        }
        return &slots[victim];
    }
};

ZipCache g_zipCache;
#ifdef __ANDROID__
AAssetManager* g_assetMgr = nullptr;
#endif

bool ReadZipMember(const std::string& zipPath, const std::string& memberName, bool allowBaseFallback, std::string& outData)
{
    std::lock_guard<std::mutex> lk(g_zipCache.mtx);
    ZipSlot* slot = g_zipCache.ensureOpen(zipPath);
    if (!slot) return false;
    std::string targetPath = NormalizeRel(memberName);
    int idx = -1;
    auto it = slot->byPath.find(targetPath);
    if (it != slot->byPath.end()) idx = (int)it->second;
    else if (allowBaseFallback)
    {
        auto it2 = slot->byBase.find(Lower(BaseName(targetPath)));
        if (it2 != slot->byBase.end()) idx = (int)it2->second;
    }
    if (idx < 0) return false;
    size_t sz = 0;
    void* p = mz_zip_reader_extract_to_heap(&slot->zip, (mz_uint)idx, &sz, 0);
    if (!p) return false;
    outData.assign((const char*)p, sz);
    mz_free(p);
    return !outData.empty();
}

void CollectZipFilesByExt(const std::string& zipPath, const std::string& ext, std::vector<std::string>& outScripts)
{
    std::lock_guard<std::mutex> lk(g_zipCache.mtx);
    ZipSlot* slot = g_zipCache.ensureOpen(zipPath);
    if (!slot) return;
    std::vector<std::pair<std::string, mz_uint>> matches;
    for (const auto& kv : slot->byPath)
        if (EndsWith(kv.first, ext)) matches.emplace_back(kv.first, kv.second);
    std::sort(matches.begin(), matches.end(), [](const auto& a, const auto& b){ return a.first < b.first; });
    for (const auto& kv : matches)
    {
        size_t sz = 0;
        void* p = mz_zip_reader_extract_to_heap(&slot->zip, kv.second, &sz, 0);
        if (p) { outScripts.emplace_back((const char*)p, sz); mz_free(p); }
    }
}

bool FindFileCaseInsensitiveRec(const std::string& dir, const std::string& targetBase, int depth, std::string& outPath)
{
    if (depth > 4) return false;
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    std::vector<std::string> subdirs;
    while (dirent* de = readdir(d))
    {
        std::string n = de->d_name;
        if (n == "." || n == "..") continue;
        std::string full = dir + "/" + n;
        struct stat st;
        if (stat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { subdirs.push_back(full); continue; }
        if (Lower(n) == targetBase) { outPath = full; closedir(d); return true; }
    }
    closedir(d);
    std::sort(subdirs.begin(), subdirs.end());
    for (const auto& sd : subdirs)
        if (FindFileCaseInsensitiveRec(sd, targetBase, depth + 1, outPath)) return true;
    return false;
}

bool ReadFromDiskDir(const std::string& dir, const std::string& assetName, std::string& outData)
{
    std::string normAsset = assetName;
    for (char& c : normAsset) if (c == '\\') c = '/';
    std::string cand = dir.empty() ? normAsset : (dir + "/" + normAsset);
    std::ifstream f(cand, std::ios::binary);
    if (!f && !dir.empty())
    {
        // Try case-insensitive component-by-component walk first, then recursive basename search
        std::string cur = dir;
        bool ok = true;
        size_t p0 = 0;
        while (p0 < normAsset.size())
        {
            while (p0 < normAsset.size() && normAsset[p0] == '/') p0++;
            if (p0 >= normAsset.size()) break;
            size_t p1 = normAsset.find('/', p0);
            if (p1 == std::string::npos) p1 = normAsset.size();
            std::string seg = Lower(normAsset.substr(p0, p1 - p0));
            p0 = p1;
            DIR* d = opendir(cur.c_str());
            if (!d) { ok = false; break; }
            std::string found;
            while (dirent* de = readdir(d))
                if (Lower(de->d_name) == seg) { found = de->d_name; break; }
            closedir(d);
            if (found.empty()) { ok = false; break; }
            cur += "/" + found;
        }
        if (ok && cur != dir) f.open(cur, std::ios::binary);
        if (!f)
        {
            std::string foundPath;
            if (FindFileCaseInsensitiveRec(dir, Lower(BaseName(normAsset)), 0, foundPath))
                f.open(foundPath, std::ios::binary);
        }
    }
    if (!f) return false;
    std::stringstream ss; ss << f.rdbuf();
    outData = ss.str();
    return !outData.empty();
}

void CollectDirFilesByExtRec(const std::string& dir, const std::string& ext, int depth, std::vector<std::string>& outPaths)
{
    if (depth > 4) return;
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (dirent* de = readdir(d))
    {
        std::string n = de->d_name;
        if (n == "." || n == "..") continue;
        std::string full = dir + "/" + n;
        struct stat st;
        if (stat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) CollectDirFilesByExtRec(full, ext, depth + 1, outPaths);
        else if (EndsWith(Lower(n), ext)) outPaths.push_back(full);
    }
    closedir(d);
}

void CollectDirFilesByExt(const std::string& dir, const std::string& ext, std::vector<std::string>& outScripts)
{
    std::string dpath = dir.empty() ? "." : dir;
    std::vector<std::string> paths;
    CollectDirFilesByExtRec(dpath, ext, 0, paths);
    std::sort(paths.begin(), paths.end());
    for (const auto& fp : paths)
    {
        std::ifstream f(fp, std::ios::binary);
        if (f) { std::stringstream ss; ss << f.rdbuf(); outScripts.push_back(ss.str()); }
    }
}

bool ReadBuiltinFile(const std::string& relPath, std::string& outData)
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

bool ReadBuiltinAssetByName(const std::string& assetName, std::string& outData)
{
    std::string bn = BaseName(assetName);
    std::string lbn = Lower(bn);
    static const char* prefixes[] = {
        "ror_res/", "ror_res/meshes/", "ror_res/textures/", "ror_res/materials/",
        "ror_res/managed_materials/", "ror_res/managed_materials/texture/",
        "ror_res/paged/", "ror_res/icons/", "ror_res/dashboards/", "ror_res/config/", "ror_res/airfoils/"
    };
    for (const char* p : prefixes)
    {
        if (ReadBuiltinFile(std::string(p) + bn, outData)) return true;
        if (lbn != bn && ReadBuiltinFile(std::string(p) + lbn, outData)) return true;
    }
#ifdef __ANDROID__
    if (g_assetMgr && (EndsWith(lbn, ".afl") || lbn.find('.') == std::string::npos))
    {
        AAssetDir* ad = AAssetManager_openDir(g_assetMgr, "ror_res/airfoils");
        if (ad)
        {
            std::string target = EndsWith(lbn, ".afl") ? lbn : (lbn + ".afl");
            std::string matched;
            while (const char* fn = AAssetDir_getNextFileName(ad))
            {
                if (Lower(fn) == target) { matched = fn; break; }
            }
            AAssetDir_close(ad);
            if (!matched.empty() && ReadBuiltinFile("ror_res/airfoils/" + matched, outData)) return true;
        }
    }
#endif
    return false;
}

void ParseSkinFile(const std::string& raw, const std::string& srcPath, std::vector<SkinInfo>& outSkins)
{
    std::istringstream iss(StripBom(raw));
    std::string line, pendingName;
    bool inBlock = false;
    SkinInfo cur;
    while (std::getline(iss, line))
    {
        std::string t = Trim(StripComments(line));
        if (t.empty()) continue;
        if (!inBlock)
        {
            size_t ob = t.find('{');
            if (ob != std::string::npos)
            {
                std::string nm = Trim(t.substr(0, ob));
                cur = SkinInfo();
                cur.name = nm.empty() ? pendingName : nm;
                cur.source = srcPath;
                inBlock = true;
                pendingName.clear();
            }
            else pendingName = t;
            continue;
        }
        if (t[0] == '}')
        {
            if (!cur.name.empty() && (!cur.replaceTextures.empty() || !cur.replaceMaterials.empty()))
                outSkins.push_back(std::move(cur));
            inBlock = false; pendingName.clear(); continue;
        }
        size_t eq = t.find('=');
        std::string k, v;
        if (eq != std::string::npos) { k = Lower(Trim(t.substr(0, eq))); v = Trim(t.substr(eq + 1)); }
        else { size_t sp = t.find_first_of(" \t"); if (sp == std::string::npos) continue; k = Lower(Trim(t.substr(0, sp))); v = Trim(t.substr(sp + 1)); }
        if (k == "guid") {
            std::string gv; for (char ch : v) if (ch != '{' && ch != '}') gv.push_back((char)std::tolower((unsigned char)ch));
            gv = Trim(gv); if (!gv.empty()) cur.guid = cur.guid.empty() ? gv : (cur.guid + "|" + gv);
        }
        else if (k == "preview" || k == "thumbnail") cur.thumbnail = v;
        else if (k == "replacetexture" || k == "replacematerial")
        {
            size_t cm = v.find(',');
            if (cm != std::string::npos)
            {
                std::string a = Trim(v.substr(0, cm)), b = Trim(v.substr(cm + 1));
                if (!a.empty() && !b.empty())
                {
                    if (k == "replacetexture") cur.replaceTextures.push_back({a, b});
                    else cur.replaceMaterials.push_back({a, b});
                }
            }
        }
    }
}

void ParseAddonPartMeta(const std::string& raw, const std::string& src, const std::string& inner, std::vector<AddonPartInfo>& out)
{
    AddonPartInfo ap;
    ap.source = src; ap.inner = inner;
    ap.filename = BaseName(inner.empty() ? src : inner);
    ap.name = ap.filename;
    std::istringstream iss(StripBom(raw));
    std::string line;
    while (std::getline(iss, line))
    {
        std::string t = Trim(StripComments(line));
        if (t.empty()) continue;
        std::string l = Lower(t);
        if (l.rfind("addonpart_name", 0) == 0 && l.size() > 14 && (unsigned char)l[14] <= ' ')
            ap.name = Trim(t.substr(14));
        else if (l.rfind("addonpart_guid", 0) == 0 && l.size() > 14 && (unsigned char)l[14] <= ' ')
            ap.guid = Lower(Trim(t.substr(14)));
    }
    out.push_back(std::move(ap));
}

void ParseTuneupMeta(const std::string& raw, const std::string& src, const std::string& inner, std::vector<TuneupInfo>& out)
{
    TuneupInfo tu;
    tu.source = src; tu.inner = inner;
    tu.name = BaseName(inner.empty() ? src : inner);
    std::istringstream iss(StripBom(raw));
    std::string line;
    while (std::getline(iss, line))
    {
        std::string t = Trim(StripComments(line));
        if (t.empty()) continue;
        size_t eq = t.find('=');
        std::string k, v;
        if (eq != std::string::npos) { k = Lower(Trim(t.substr(0, eq))); v = Trim(t.substr(eq + 1)); }
        else
        {
            std::istringstream lss(t); lss >> k;
            std::getline(lss, v); v = Trim(v);
            k = Lower(k);
        }
        if (k == "name" && !v.empty()) tu.name = v;
        else if ((k == "guid" || k == "target_guid") && !v.empty()) tu.guid = Lower(v);
        else if ((k == "addonpart" || k == "use_addonpart") && !v.empty()) tu.addons.push_back(v);
        else if (k == "unwanted_prop" && !v.empty()) tu.unwantedProps.push_back(std::atoi(v.c_str()));
        else if (k == "unwanted_flexbody" && !v.empty()) tu.unwantedFlex.push_back(std::atoi(v.c_str()));
        else if (k == "unwanted_exhaust" && !v.empty()) tu.unwantedExhausts.push_back(std::atoi(v.c_str()));
    }
    out.push_back(std::move(tu));
}

void ParseVehicleMeta(const std::string& raw, ModEntry& out)
{
    std::istringstream iss(StripBom(raw));
    std::string line;
    bool gotTitle = false;
    bool inAssetPacks = false;
    while (std::getline(iss, line))
    {
        std::string t = Trim(line);
        if (t.empty() || t[0] == ';' || t.rfind("//", 0) == 0) continue;
        if (!gotTitle)
        {
            out.title = t.size() > 120 ? t.substr(0, 120) : t;
            gotTitle = true;
            continue;
        }
        std::string clean = Trim(StripComments(t));
        if (clean.empty()) continue;
        std::string l = Lower(clean);
        if (l == "hideinchooser")
        {
            out.hideInChooser = true;
        }
        else if (l.rfind("guid", 0) == 0 && l.size() > 4 && (unsigned char)l[4] <= ' ')
        {
            out.guid = Lower(Trim(clean.substr(4)));
        }
        else if (l.rfind("section ", 0) == 0 || l.rfind("section\t", 0) == 0)
        {
            std::string secName = Trim(clean.substr(7));
            if (!secName.empty() && Lower(secName) != "default")
            {
                bool dup = false;
                for (const auto& sc : out.sectionConfigs) if (sc == secName) { dup = true; break; }
                if (!dup) out.sectionConfigs.push_back(secName);
            }
        }
        else if (l == "assetpacks")
        {
            inAssetPacks = true;
        }
        else if (l == "end_assetpacks" || l == "end")
        {
            inAssetPacks = false;
        }
        else if (inAssetPacks)
        {
            if (EndsWith(l, ".zip")) out.assetPackNames.push_back(clean);
            else inAssetPacks = false;
        }
    }
}

void ParseTerrainMeta(const std::string& raw, ModEntry& out)
{
    std::istringstream iss(StripBom(raw));
    std::string line, sec;
    while (std::getline(iss, line))
    {
        size_t sc = line.find_first_of(";#"); if (sc != std::string::npos) line.resize(sc);
        size_t sl = line.find("//"); if (sl != std::string::npos) line.resize(sl);
        std::string t = Trim(line);
        if (t.empty()) continue;
        if (t.front() == '[' && t.back() == ']')
        {
            sec = Lower(Trim(t.substr(1, t.size() - 2)));
            continue;
        }
        if (sec == "assetpacks")
        {
            size_t eq = t.find('=');
            std::string pack = Trim(eq == std::string::npos ? t : t.substr(0, eq));
            if (!pack.empty()) out.assetPackNames.push_back(pack);
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = Lower(Trim(t.substr(0, eq)));
        std::string v = Trim(t.substr(eq + 1));
        if (k == "name" && !v.empty()) out.title = v;
        else if (k == "guid" && !v.empty()) out.guid = Lower(v);
        else if (k == "categoryid") out.categoryId = std::atoi(v.c_str());
    }
}

std::string FindMiniInMap(const std::unordered_map<std::string, std::string>& origByLower, const std::string& innerPath)
{
    std::string ni = NormalizeRel(innerPath);
    std::string bn = Lower(BaseName(ni));
    size_t dot = ni.find_last_of('.');
    std::string stem = (dot == std::string::npos) ? ni : ni.substr(0, dot);
    size_t bdot = bn.find_last_of('.');
    std::string bstem = (bdot == std::string::npos) ? bn : bn.substr(0, bdot);

    static const char* exts[] = {".png", ".jpg", ".jpeg", ".dds"};
    for (const char* ex : exts)
    {
        std::string cands[] = {ni + "-mini" + ex, stem + "-mini" + ex, bn + "-mini" + ex, bstem + "-mini" + ex};
        for (const std::string& c : cands)
        {
            auto it = origByLower.find(c);
            if (it != origByLower.end()) return it->second;
        }
    }
    return "";
}

std::string FindMiniOnDisk(const std::string& fullPath)
{
    std::string dir = DirName(fullPath);
    std::string bn = BaseName(fullPath);
    size_t dot = bn.find_last_of('.');
    std::string bstem = (dot == std::string::npos) ? bn : bn.substr(0, dot);
    std::string lbn = Lower(bn), lstem = Lower(bstem);
    DIR* d = opendir(dir.empty() ? "." : dir.c_str());
    if (!d) return "";
    std::string found;
    while (dirent* de = readdir(d))
    {
        std::string ln = Lower(de->d_name);
        static const char* exts[] = {".png", ".jpg", ".jpeg", ".dds"};
        for (const char* ex : exts)
            if (ln == lbn + "-mini" + ex || ln == lstem + "-mini" + ex) { found = de->d_name; break; }
        if (!found.empty()) break;
    }
    closedir(d);
    return found;
}

struct CachedSource
{
    std::string path;
    int64_t size = 0;
    int64_t mtime = 0;
    bool isZip = false;
    bool hasItems = false;
    std::vector<ModEntry> vehicles;
    std::vector<ModEntry> terrains;
    std::vector<SkinInfo> skins;
    std::vector<AddonPartInfo> addons;
    std::vector<TuneupInfo> tuneups;
};

struct JsonMini
{
    enum Type { J_NULL = 0, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } type = J_NULL;
    bool b = false;
    int64_t n = 0;
    std::string s;
    std::vector<JsonMini> arr;
    std::map<std::string, JsonMini> obj;

    const JsonMini* get(const char* k) const
    {
        if (type != J_OBJ) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
    std::string str(const char* k) const { const auto* v = get(k); return (v && v->type == J_STR) ? v->s : ""; }
    int64_t i64(const char* k, int64_t def = 0) const { const auto* v = get(k); return (v && v->type == J_NUM) ? v->n : def; }
    bool flag(const char* k, bool def = false) const { const auto* v = get(k); return (v && v->type == J_BOOL) ? v->b : def; }
};

struct JsonReader
{
    const char* p = nullptr;
    const char* end = nullptr;
    int depth = 0;

    void ws() { while (p < end && (unsigned char)*p <= ' ') p++; }

    bool str(std::string& out)
    {
        if (p >= end || *p != '"') return false;
        p++; out.clear();
        while (p < end)
        {
            char c = *p++;
            if (c == '"') return true;
            if (c == '\\')
            {
                if (p >= end) return false;
                char e = *p++;
                switch (e)
                {
                case '"': case '\\': case '/': out.push_back(e); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default: out.push_back(e); break;
                }
            }
            else out.push_back(c);
        }
        return false;
    }

    bool val(JsonMini& out)
    {
        if (depth > 24) return false;
        ws();
        if (p >= end) return false;
        char c = *p;
        if (c == '"') { out.type = JsonMini::J_STR; return str(out.s); }
        if (c == '{')
        {
            p++; depth++; out.type = JsonMini::J_OBJ; ws();
            if (p < end && *p == '}') { p++; depth--; return true; }
            while (p < end)
            {
                ws(); std::string k; if (!str(k)) { depth--; return false; }
                ws(); if (p >= end || *p != ':') { depth--; return false; }
                p++; JsonMini v; if (!val(v)) { depth--; return false; }
                out.obj.emplace(std::move(k), std::move(v));
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == '}') { p++; depth--; return true; }
                depth--; return false;
            }
            depth--; return false;
        }
        if (c == '[')
        {
            p++; depth++; out.type = JsonMini::J_ARR; ws();
            if (p < end && *p == ']') { p++; depth--; return true; }
            while (p < end)
            {
                JsonMini v; if (!val(v)) { depth--; return false; }
                out.arr.push_back(std::move(v));
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == ']') { p++; depth--; return true; }
                depth--; return false;
            }
            depth--; return false;
        }
        if (end - p >= 4 && std::memcmp(p, "true", 4) == 0)  { p += 4; out.type = JsonMini::J_BOOL; out.b = true; return true; }
        if (end - p >= 5 && std::memcmp(p, "false", 5) == 0) { p += 5; out.type = JsonMini::J_BOOL; out.b = false; return true; }
        if (end - p >= 4 && std::memcmp(p, "null", 4) == 0)  { p += 4; out.type = JsonMini::J_NULL; return true; }
        if (c == '-' || (c >= '0' && c <= '9'))
        {
            char* ep = nullptr;
            out.n = (int64_t)std::strtoll(p, &ep, 10);
            if (ep == p) return false;
            p = ep; out.type = JsonMini::J_NUM; return true;
        }
        return false;
    }
};

std::string JsonEsc(const std::string& s)
{
    std::string out = "\"";
    for (unsigned char c : s)
    {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 32) continue;
        else out.push_back((char)c);
    }
    out.push_back('"');
    return out;
}

bool LoadCacheFile(const std::vector<std::string>& dirs, std::unordered_map<std::string, CachedSource>& outMap)
{
    for (auto it = dirs.rbegin(); it != dirs.rend(); ++it)
    {
        std::ifstream f(*it + "/mods_cache.json", std::ios::binary);
        if (!f) continue;
        std::stringstream ss; ss << f.rdbuf();
        std::string txt = ss.str();
        JsonReader jr{txt.data(), txt.data() + txt.size(), 0};
        JsonMini doc;
        if (!jr.val(doc) || doc.i64("version") != 4) return false;
        const JsonMini* srcs = doc.get("sources");
        if (!srcs || srcs->type != JsonMini::J_ARR) return false;
        for (const auto& s : srcs->arr)
        {
            CachedSource cs;
            cs.path = s.str("path");
            if (cs.path.empty()) continue;
            cs.size = s.i64("size");
            cs.mtime = s.i64("mtime");
            cs.isZip = s.flag("zip");
            cs.hasItems = s.flag("has");
            auto readArr = [&](const char* key, std::vector<ModEntry>& dst) {
                const JsonMini* arr = s.get(key);
                if (!arr || arr->type != JsonMini::J_ARR) return;
                for (const auto& item : arr->arr)
                {
                    ModEntry e;
                    e.source = cs.path;
                    e.title = item.str("title");
                    e.inner = item.str("inner");
                    e.label = item.str("label");
                    e.guid = item.str("guid");
                    e.miniImage = item.str("mini");
                    e.categoryId = (int)item.i64("cat", -1);
                    e.hideInChooser = item.flag("hide");
                    if (const JsonMini* pk = item.get("packs"))
                        for (const auto& p : pk->arr)
                            if (p.type == JsonMini::J_STR && !p.s.empty()) e.assetPackNames.push_back(p.s);
                    if (const JsonMini* sc = item.get("secs"))
                        for (const auto& p : sc->arr)
                            if (p.type == JsonMini::J_STR && !p.s.empty()) e.sectionConfigs.push_back(p.s);
                    dst.push_back(std::move(e));
                }
            };
            readArr("vehicles", cs.vehicles);
            readArr("terrains", cs.terrains);
            if (const JsonMini* skArr = s.get("skins"))
            {
                for (const auto& sk : skArr->arr)
                {
                    SkinInfo si;
                    si.name = sk.str("name"); si.guid = sk.str("guid"); si.thumbnail = sk.str("thumb"); si.source = cs.path;
                    if (const JsonMini* rt = sk.get("rt"))
                        for (size_t k = 0; k + 1 < rt->arr.size(); k += 2) si.replaceTextures.push_back({rt->arr[k].s, rt->arr[k + 1].s});
                    if (const JsonMini* rm = sk.get("rm"))
                        for (size_t k = 0; k + 1 < rm->arr.size(); k += 2) si.replaceMaterials.push_back({rm->arr[k].s, rm->arr[k + 1].s});
                    if (!si.name.empty()) cs.skins.push_back(std::move(si));
                }
            }
            if (const JsonMini* apArr = s.get("addons"))
            {
                for (const auto& ap : apArr->arr)
                {
                    AddonPartInfo ai;
                    ai.name = ap.str("name"); ai.guid = ap.str("guid"); ai.inner = ap.str("inner");
                    ai.filename = ap.str("fn"); ai.source = cs.path;
                    if (!ai.name.empty()) cs.addons.push_back(std::move(ai));
                }
            }
            if (const JsonMini* tuArr = s.get("tuneups"))
            {
                for (const auto& tu : tuArr->arr)
                {
                    TuneupInfo ti;
                    ti.name = tu.str("name"); ti.guid = tu.str("guid"); ti.inner = tu.str("inner"); ti.source = cs.path;
                    if (const JsonMini* ad = tu.get("ads"))
                        for (const auto& a : ad->arr) if (a.type == JsonMini::J_STR) ti.addons.push_back(a.s);
                    if (const JsonMini* up = tu.get("up"))
                        for (const auto& a : up->arr) ti.unwantedProps.push_back((int)a.n);
                    if (const JsonMini* uf = tu.get("uf"))
                        for (const auto& a : uf->arr) ti.unwantedFlex.push_back((int)a.n);
                    if (const JsonMini* ue = tu.get("ue"))
                        for (const auto& a : ue->arr) ti.unwantedExhausts.push_back((int)a.n);
                    if (!ti.name.empty()) cs.tuneups.push_back(std::move(ti));
                }
            }
            outMap[cs.path] = std::move(cs);
        }
        return true;
    }
    return false;
}

void SaveCacheFile(const std::vector<std::string>& dirs, const std::vector<CachedSource>& sources)
{
    for (auto it = dirs.rbegin(); it != dirs.rend(); ++it)
    {
        std::ofstream f(*it + "/mods_cache.json", std::ios::binary);
        if (!f) continue;
        f << "{\"version\":4,\"sources\":[";
        for (size_t i = 0; i < sources.size(); i++)
        {
            const auto& cs = sources[i];
            if (i > 0) f << ",";
            f << "{\"path\":" << JsonEsc(cs.path)
              << ",\"size\":" << cs.size
              << ",\"mtime\":" << cs.mtime
              << ",\"zip\":" << (cs.isZip ? "true" : "false")
              << ",\"has\":" << (cs.hasItems ? "true" : "false");
            auto writeArr = [&](const char* key, const std::vector<ModEntry>& arr) {
                f << ",\"" << key << "\":[";
                for (size_t j = 0; j < arr.size(); j++)
                {
                    const auto& e = arr[j];
                    if (j > 0) f << ",";
                    f << "{\"title\":" << JsonEsc(e.title)
                      << ",\"inner\":" << JsonEsc(e.inner)
                      << ",\"label\":" << JsonEsc(e.label)
                      << ",\"guid\":" << JsonEsc(e.guid)
                      << ",\"mini\":" << JsonEsc(e.miniImage)
                      << ",\"cat\":" << e.categoryId
                      << ",\"hide\":" << (e.hideInChooser ? "true" : "false")
                      << ",\"packs\":[";
                    for (size_t k = 0; k < e.assetPackNames.size(); k++)
                        f << (k > 0 ? "," : "") << JsonEsc(e.assetPackNames[k]);
                    f << "],\"secs\":[";
                    for (size_t k = 0; k < e.sectionConfigs.size(); k++)
                        f << (k > 0 ? "," : "") << JsonEsc(e.sectionConfigs[k]);
                    f << "]}";
                }
                f << "]";
            };
            writeArr("vehicles", cs.vehicles);
            writeArr("terrains", cs.terrains);
            f << ",\"skins\":[";
            for (size_t j = 0; j < cs.skins.size(); j++)
            {
                const auto& si = cs.skins[j];
                if (j > 0) f << ",";
                f << "{\"name\":" << JsonEsc(si.name) << ",\"guid\":" << JsonEsc(si.guid) << ",\"thumb\":" << JsonEsc(si.thumbnail) << ",\"rt\":[";
                for (size_t k = 0; k < si.replaceTextures.size(); k++)
                    f << (k > 0 ? "," : "") << JsonEsc(si.replaceTextures[k].first) << "," << JsonEsc(si.replaceTextures[k].second);
                f << "],\"rm\":[";
                for (size_t k = 0; k < si.replaceMaterials.size(); k++)
                    f << (k > 0 ? "," : "") << JsonEsc(si.replaceMaterials[k].first) << "," << JsonEsc(si.replaceMaterials[k].second);
                f << "]}";
            }
            f << "],\"addons\":[";
            for (size_t j = 0; j < cs.addons.size(); j++)
            {
                const auto& ai = cs.addons[j];
                if (j > 0) f << ",";
                f << "{\"name\":" << JsonEsc(ai.name) << ",\"guid\":" << JsonEsc(ai.guid) << ",\"inner\":" << JsonEsc(ai.inner) << ",\"fn\":" << JsonEsc(ai.filename) << "}";
            }
            f << "],\"tuneups\":[";
            for (size_t j = 0; j < cs.tuneups.size(); j++)
            {
                const auto& ti = cs.tuneups[j];
                if (j > 0) f << ",";
                f << "{\"name\":" << JsonEsc(ti.name) << ",\"guid\":" << JsonEsc(ti.guid) << ",\"inner\":" << JsonEsc(ti.inner) << ",\"ads\":[";
                for (size_t k = 0; k < ti.addons.size(); k++) f << (k > 0 ? "," : "") << JsonEsc(ti.addons[k]);
                f << "],\"up\":[";
                for (size_t k = 0; k < ti.unwantedProps.size(); k++) f << (k > 0 ? "," : "") << ti.unwantedProps[k];
                f << "],\"uf\":[";
                for (size_t k = 0; k < ti.unwantedFlex.size(); k++) f << (k > 0 ? "," : "") << ti.unwantedFlex[k];
                f << "],\"ue\":[";
                for (size_t k = 0; k < ti.unwantedExhausts.size(); k++) f << (k > 0 ? "," : "") << ti.unwantedExhausts[k];
                f << "]}";
            }
            f << "]}";
        }
        f << "]}\n";
        if (f.good()) return;
    }
}

void ScanZipFresh(const std::string& path, CachedSource& cs, ScanResult& out)
{
    cs.isZip = true;
    mz_zip_archive zip; std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_file(&zip, path.c_str(), 0))
    {
        out.note += "cannot open " + BaseName(path) + "\n";
        return;
    }
    mz_uint n = mz_zip_reader_get_num_files(&zip);
    std::vector<std::pair<mz_uint, std::string>> vehFiles, terrFiles, skinFiles, addonFiles, tuneFiles;
    std::unordered_map<std::string, std::string> origByLower;
    origByLower.reserve(n);

    for (mz_uint i = 0; i < n; i++)
    {
        if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
        char name[512];
        if (!mz_zip_reader_get_filename(&zip, i, name, sizeof(name))) continue;
        std::string sname(name);
        std::string ls = Lower(sname);
        origByLower[NormalizeRel(sname)] = sname;
        if (IsVehicleFile(sname)) vehFiles.push_back({i, sname});
        else if (IsTerrainFile(sname)) terrFiles.push_back({i, sname});
        else if (EndsWith(ls, ".skin")) skinFiles.push_back({i, sname});
        else if (EndsWith(ls, ".addonpart")) addonFiles.push_back({i, sname});
        else if (EndsWith(ls, ".tuneup")) tuneFiles.push_back({i, sname});
    }

    std::string zipBase = BaseName(path);
    for (const auto& vf : vehFiles)
    {
        ModEntry e; e.source = path; e.inner = vf.second;
        size_t sz = 0;
        void* p = mz_zip_reader_extract_to_heap(&zip, vf.first, &sz, 0);
        if (p)
        {
            std::string txt((const char*)p, std::min<size_t>(sz, 524288));
            mz_free(p);
            ParseVehicleMeta(txt, e);
        }
        e.miniImage = FindMiniInMap(origByLower, vf.second);
        e.label = e.title.empty() ? (zipBase + " / " + vf.second) : (e.title + " (" + BaseName(vf.second) + ")");
        cs.vehicles.push_back(std::move(e));
    }
    for (const auto& tf : terrFiles)
    {
        ModEntry e; e.source = path; e.inner = tf.second;
        size_t sz = 0;
        void* p = mz_zip_reader_extract_to_heap(&zip, tf.first, &sz, 0);
        if (p)
        {
            std::string txt((const char*)p, std::min<size_t>(sz, 65536));
            mz_free(p);
            ParseTerrainMeta(txt, e);
        }
        e.miniImage = FindMiniInMap(origByLower, tf.second);
        e.label = e.title.empty() ? (zipBase + " / " + tf.second) : (e.title + " (" + zipBase + ")");
        cs.terrains.push_back(std::move(e));
    }
    for (const auto& sf : skinFiles)
    {
        size_t sz = 0; void* p = mz_zip_reader_extract_to_heap(&zip, sf.first, &sz, 0);
        if (p) { std::string txt((const char*)p, sz); mz_free(p); ParseSkinFile(txt, path, cs.skins); }
    }
    for (const auto& af : addonFiles)
    {
        size_t sz = 0; void* p = mz_zip_reader_extract_to_heap(&zip, af.first, &sz, 0);
        if (p) { std::string txt((const char*)p, std::min<size_t>(sz, 65536)); mz_free(p); ParseAddonPartMeta(txt, path, af.second, cs.addons); }
    }
    for (const auto& tuf : tuneFiles)
    {
        size_t sz = 0; void* p = mz_zip_reader_extract_to_heap(&zip, tuf.first, &sz, 0);
        if (p) { std::string txt((const char*)p, std::min<size_t>(sz, 65536)); mz_free(p); ParseTuneupMeta(txt, path, tuf.second, cs.tuneups); }
    }
    cs.hasItems = !cs.vehicles.empty() || !cs.terrains.empty() || !cs.skins.empty() || !cs.addons.empty() || !cs.tuneups.empty();
    mz_zip_reader_end(&zip);
}

void ScanLooseFileFresh(const std::string& path, int kind, CachedSource& cs)
{
    cs.isZip = false;
    std::ifstream f(path, std::ios::binary);
    std::string txt;
    if (f)
    {
        txt.resize(524288);
        f.read(&txt[0], (std::streamsize)txt.size());
        txt.resize((size_t)f.gcount());
    }
    if (kind == 2) { ParseSkinFile(txt, DirName(path), cs.skins); cs.hasItems = !cs.skins.empty(); return; }
    if (kind == 3) { ParseAddonPartMeta(txt, path, "", cs.addons); cs.hasItems = !cs.addons.empty(); return; }
    if (kind == 4) { ParseTuneupMeta(txt, path, "", cs.tuneups); cs.hasItems = !cs.tuneups.empty(); return; }

    ModEntry e; e.source = path;
    std::string fn = BaseName(path);
    if (kind == 1)
    {
        ParseTerrainMeta(txt, e);
        e.miniImage = FindMiniOnDisk(path);
        e.label = e.title.empty() ? fn : (e.title + " (" + fn + ")");
        cs.terrains.push_back(std::move(e));
    }
    else
    {
        ParseVehicleMeta(txt, e);
        e.miniImage = FindMiniOnDisk(path);
        e.label = e.title.empty() ? fn : (e.title + " (" + fn + ")");
        cs.vehicles.push_back(std::move(e));
    }
    cs.hasItems = true;
}

void CollectDirEntries(const std::string& dir, int depth, bool onlyIndexZips,
                       std::unordered_set<std::string>& seenPaths,
                       std::unordered_map<std::string, std::string>& zipIndex,
                       const std::unordered_map<std::string, CachedSource>& oldCache,
                       bool ignoreCache,
                       std::vector<CachedSource>& outSources,
                       bool& cacheDirty,
                       ScanResult& out)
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
        if (S_ISDIR(st.st_mode))
        {
            if (depth < 2)
                CollectDirEntries(full, depth + 1, onlyIndexZips, seenPaths, zipIndex, oldCache, ignoreCache, outSources, cacheDirty, out);
            continue;
        }
        std::string l = Lower(n);
        bool isZip = EndsWith(l, ".zip") || EndsWith(l, ".skinzip");
        if (isZip)
        {
            std::string lbase = Lower(n);
            if (zipIndex.find(lbase) == zipIndex.end()) zipIndex[lbase] = full;
        }
        if (onlyIndexZips) continue;
        if (!seenPaths.insert(full).second) continue;

        bool isVeh = !isZip && IsVehicleFile(n);
        bool isTerr = !isZip && IsTerrainFile(n);
        bool isSkin = !isZip && EndsWith(l, ".skin");
        bool isAddon = !isZip && EndsWith(l, ".addonpart");
        bool isTune = !isZip && EndsWith(l, ".tuneup");
        if (!isZip && !isVeh && !isTerr && !isSkin && !isAddon && !isTune) continue;

        int64_t fsize = (int64_t)st.st_size;
        int64_t fmtime = (int64_t)st.st_mtime;

        if (!ignoreCache)
        {
            auto it = oldCache.find(full);
            if (it != oldCache.end() && it->second.size == fsize && it->second.mtime == fmtime)
            {
                if (isZip) { out.zips++; if (!it->second.hasItems) out.zips_without_cars++; }
                out.cache_hits++;
                outSources.push_back(it->second);
                continue;
            }
        }

        cacheDirty = true;
        CachedSource cs;
        cs.path = full; cs.size = fsize; cs.mtime = fmtime;
        if (isZip)
        {
            out.zips++;
            ScanZipFresh(full, cs, out);
            if (!cs.hasItems) out.zips_without_cars++;
        }
        else
        {
            int k = isTerr ? 1 : (isSkin ? 2 : (isAddon ? 3 : (isTune ? 4 : 0)));
            ScanLooseFileFresh(full, k, cs);
        }
        outSources.push_back(std::move(cs));
    }
}

} // namespace

void SetModAssetManager(void* mgr)
{
#ifdef __ANDROID__
    g_assetMgr = static_cast<AAssetManager*>(mgr);
#else
    (void)mgr;
#endif
}

bool ReadBuiltinAsset(const std::string& relPath, std::string& outData) { return ReadBuiltinFile(relPath, outData); }

void CloseModZipCache()
{
    std::lock_guard<std::mutex> lk(g_zipCache.mtx);
    g_zipCache.closeAll();
}

bool IsVehicleFile(const std::string& name)
{
    std::string l = Lower(name);
    static const char* ext[] = {".truck", ".car", ".boat", ".airplane", ".trailer", ".load", ".train"};
    for (const char* e : ext) if (EndsWith(l, e)) return true;
    return false;
}

bool IsTerrainFile(const std::string& name) { return EndsWith(Lower(name), ".terrn2"); }

bool MakeDirs(const std::string& path)
{
    std::string cur;
    for (size_t i = 0; i <= path.size(); i++)
    {
        if (i == path.size() || path[i] == '/') { if (!cur.empty()) mkdir(cur.c_str(), 0777); if (i < path.size()) cur += '/'; }
        else cur += path[i];
    }
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

ScanResult ScanMods(const std::vector<std::string>& dirs, bool ignoreCache)
{
    CloseModZipCache();
    ScanResult r;
    std::unordered_map<std::string, CachedSource> oldCache;
    if (!ignoreCache) LoadCacheFile(dirs, oldCache);

    std::unordered_set<std::string> seenPaths;
    std::unordered_map<std::string, std::string> zipIndex;
    std::vector<CachedSource> newSources;
    bool cacheDirty = ignoreCache;

    for (const std::string& d : dirs)
        CollectDirEntries(d, 0, false, seenPaths, zipIndex, oldCache, ignoreCache, newSources, cacheDirty, r);

    std::unordered_set<std::string> extraDirs;
    for (const std::string& d : dirs) { std::string par = DirName(d); if (!par.empty()) extraDirs.insert(par + "/assetpacks"); }
    for (const std::string& ad : extraDirs)
        CollectDirEntries(ad, 0, true, seenPaths, zipIndex, oldCache, ignoreCache, newSources, cacheDirty, r);

    if (newSources.size() != oldCache.size()) cacheDirty = true;
    if (cacheDirty) SaveCacheFile(dirs, newSources);

    auto resolvePacks = [&](ModEntry& e) {
        e.assetPacks.clear();
        for (const std::string& pn : e.assetPackNames)
        {
            std::string lp = Lower(BaseName(pn));
            auto it = zipIndex.find(lp);
            if (it != zipIndex.end() && it->second != e.source) e.assetPacks.push_back(it->second);
        }
    };

    for (const CachedSource& cs : newSources)
    {
        for (const SkinInfo& si : cs.skins) r.skins.push_back(si);
        for (const AddonPartInfo& ai : cs.addons) r.addons.push_back(ai);
        for (const TuneupInfo& ti : cs.tuneups) r.tuneups.push_back(ti);
        for (ModEntry e : cs.vehicles)
        {
            resolvePacks(e);
            if (e.hideInChooser) r.hidden.push_back(std::move(e));
            else r.entries.push_back(std::move(e));
        }
        for (ModEntry e : cs.terrains) { resolvePacks(e); r.terrains.push_back(std::move(e)); }
    }

    for (ModEntry& e : r.entries)
    {
        std::string esrc = e.inner.empty() ? DirName(e.source) : e.source;
        for (size_t si = 0; si < r.skins.size(); si++)
        {
            const SkinInfo& sk = r.skins[si];
            if (!e.guid.empty() && !sk.guid.empty()) {
                bool matched = (sk.guid == e.guid);
                if (!matched) {
                    std::istringstream gss(sk.guid); std::string tok;
                    while (std::getline(gss, tok, '|')) {
                        for (size_t c0=0, c1=0; c0 <= tok.size(); c0 = c1 + 1) {
                            c1 = tok.find(',', c0); if (c1 == std::string::npos) c1 = tok.size();
                            if (Trim(tok.substr(c0, c1 - c0)) == e.guid) { matched = true; break; }
                        }
                        if (matched) break;
                    }
                }
                if (matched) e.skinIndices.push_back((int)si);
            }
            else if (sk.guid.empty() && sk.source == esrc) e.skinIndices.push_back((int)si);
        }
        for (size_t ai = 0; ai < r.addons.size(); ai++)
        {
            const AddonPartInfo& ap = r.addons[ai];
            std::string asrc = ap.inner.empty() ? DirName(ap.source) : ap.source;
            if (!e.guid.empty() && !ap.guid.empty()) { if (ap.guid == e.guid) e.addonIndices.push_back((int)ai); }
            else if (ap.guid.empty() && asrc == esrc) e.addonIndices.push_back((int)ai);
        }
        for (size_t ti = 0; ti < r.tuneups.size(); ti++)
        {
            const TuneupInfo& tu = r.tuneups[ti];
            std::string tsrc = tu.inner.empty() ? DirName(tu.source) : tu.source;
            if (!e.guid.empty() && !tu.guid.empty()) { if (tu.guid == e.guid) e.tuneupIndices.push_back((int)ti); }
            else if (tu.guid.empty() && tsrc == esrc) e.tuneupIndices.push_back((int)ti);
        }
    }

    std::sort(r.entries.begin(), r.entries.end(), [](const ModEntry& a, const ModEntry& b) { return Lower(a.label) < Lower(b.label); });
    std::sort(r.terrains.begin(), r.terrains.end(), [](const ModEntry& a, const ModEntry& b) { return Lower(a.label) < Lower(b.label); });
    return r;
}

bool ReadArchiveOrFile(const std::string& source, const std::string& inner, std::string& outData)
{
    if (inner.empty())
    {
        std::ifstream f(source, std::ios::binary);
        if (!f) return false;
        std::stringstream ss; ss << f.rdbuf(); outData = ss.str();
        return !outData.empty();
    }
    return ReadZipMember(source, inner, false, outData);
}

bool ReadModEntry(const ModEntry& e, std::string& data, std::string& error)
{
    if (!ReadArchiveOrFile(e.source, e.inner, data))
    {
        error = e.inner.empty() ? "cannot open file" : ("cannot extract " + e.inner);
        return false;
    }
    return true;
}

bool ReadModAsset(const ModEntry& e, const std::string& assetName, std::string& outData)
{
    outData.clear();
    if (assetName.empty()) return false;
    if (e.inner.empty()) { if (ReadFromDiskDir(DirName(e.source), assetName, outData)) return true; }
    else { if (ReadZipMember(e.source, assetName, true, outData)) return true; }

    for (const std::string& pack : e.assetPacks)
    {
        if (EndsWith(Lower(pack), ".zip") || EndsWith(Lower(pack), ".skinzip")) { if (ReadZipMember(pack, assetName, true, outData)) return true; }
        else if (ReadFromDiskDir(pack, assetName, outData)) return true;
    }
    return ReadBuiltinAssetByName(assetName, outData);
}

void ReadModMaterials(const ModEntry& e, std::vector<std::string>& outScripts)
{
    outScripts.clear(); std::unordered_set<std::string> loaded;
    auto addB = [&](const std::string& rel) {
        if (!loaded.insert(Lower(rel)).second) return;
        std::string txt; if (ReadBuiltinFile(rel, txt)) outScripts.push_back(std::move(txt));
    };
    static const char* bm[] = {
        "ror_res/managed_materials/managed_mats.material",
        "ror_res/managed_materials/managed_mats_vehicles.material",
        "ror_res/managed_materials/managed_mats_vehicles_nicemetal.material",
        "ror_res/managed_materials/managed_mats_vehicles_transparent.material",
        "ror_res/managed_materials/managed_mats_vehicles_transparent_nicemetal.material",
        "ror_res/managed_materials/managed_submesh.material",
        "ror_res/managed_materials/texture/texture_manager.material",
        "ror_res/materials/ror.material",
        "ror_res/materials/general.material",
        "ror_res/materials/runway.material",
        "ror_res/materials/eurosigns.material",
        "ror_res/materials/trafficlights.material"
    };
    for (const char* p : bm) addB(p);
    static const char* bDirs[] = {"ror_res/materials","ror_res/managed_materials","ror_res/managed_materials/texture","ror_res/managed_materials/flexmesh","ror_res/managed_materials/mesh"};
#ifdef __ANDROID__
    if (g_assetMgr) for (const char* bd : bDirs) if (AAssetDir* ad = AAssetManager_openDir(g_assetMgr, bd)) {
        while (const char* fn = AAssetDir_getNextFileName(ad)) if (EndsWith(Lower(fn), ".material")) addB(std::string(bd)+"/"+fn);
        AAssetDir_close(ad);
    }
#else
    for (const char* bd : bDirs) {
        std::string sub = std::string("ror-parser/rigs-of-rods/resources/") + (std::strlen(bd)>8 ? bd+8 : "");
        size_t b4 = outScripts.size(); CollectDirFilesByExt(sub, ".material", outScripts);
        if (outScripts.size() == b4) CollectDirFilesByExt("../" + sub, ".material", outScripts);
    }
#endif
    if (e.inner.empty()) CollectDirFilesByExt(DirName(e.source), ".material", outScripts); else CollectZipFilesByExt(e.source, ".material", outScripts);
    for (const std::string& pack : e.assetPacks) {
        if (EndsWith(Lower(pack), ".zip") || EndsWith(Lower(pack), ".skinzip")) CollectZipFilesByExt(pack, ".material", outScripts);
        else CollectDirFilesByExt(pack, ".material", outScripts);
    }
}

void ReadModSoundScripts(const ModEntry& e, std::vector<std::string>& outScripts)
{
    outScripts.clear();
    if (e.inner.empty()) CollectDirFilesByExt(DirName(e.source), ".soundscript", outScripts);
    else CollectZipFilesByExt(e.source, ".soundscript", outScripts);
    for (const std::string& pack : e.assetPacks)
    {
        if (EndsWith(Lower(pack), ".zip") || EndsWith(Lower(pack), ".skinzip")) CollectZipFilesByExt(pack, ".soundscript", outScripts);
        else CollectDirFilesByExt(pack, ".soundscript", outScripts);
    }
}
