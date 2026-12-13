#include "mods.h"
#include "third_party/miniz.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <sys/types.h>

static std::string Lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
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

bool IsVehicleFile(const std::string& name)
{
    std::string l = Lower(name);
    static const char* ext[] = {".truck", ".car", ".trailer", ".load", ".machine", ".fixed"};
    for (const char* e : ext) if (EndsWith(l, e)) return true;
    return false;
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
        if (!IsVehicleFile(name)) continue;
        ModEntry e;
        e.source = path; e.inner = name;
        e.label = BaseName(path) + " / " + name;
        out.entries.push_back(e);
        found++;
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
    }
}

ScanResult ScanMods(const std::vector<std::string>& dirs)
{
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
    mz_zip_archive zip; std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_file(&zip, e.source.c_str(), 0)) { error = "cannot open zip"; return false; }
    size_t sz = 0;
    void* p = mz_zip_reader_extract_file_to_heap(&zip, e.inner.c_str(), &sz, 0);
    if (!p) { error = "cannot extract " + e.inner; mz_zip_reader_end(&zip); return false; }
    data.assign((const char*)p, sz);
    mz_free(p);
    mz_zip_reader_end(&zip);
    return true;
}
