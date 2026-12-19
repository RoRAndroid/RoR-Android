#pragma once
#include <string>
namespace RoR {
static const char PATH_SLASH = '/';
inline std::string PathCombine(std::string a, std::string b) { return a.empty()?b:(a+"/"+b); }
struct Path {
    static std::string CombinePath(std::string a, std::string b) { return PathCombine(a, b); }
    static bool FileExists(std::string const&) { return false; }
    static bool FileExists(const char*) { return false; }
    static bool FolderExists(std::string const&) { return false; }
    static std::string GetParentDirectory(std::string const& p) { auto i=p.find_last_of("/\\"); return i==std::string::npos?"":p.substr(0,i); }
    static bool CreateFolder(std::string const&) { return false; }
};
}
