#pragma once
#include "RefCountingObject.h"
#include "RigDef_Prerequisites.h"
#include "SkinFileFormat.h"
#include "TuneupFileFormat.h"
#include "ForwardDeclarations.h"
#include <string>
namespace RoR {
class CacheEntry : public RefCountingObject<CacheEntry> {
public:
    std::string fname, dname, resource_group, fext, sectionconfig, categoryname, resource_bundle_path;
    RigDef::DocumentPtr actor_def;
    SkinDocumentPtr skin_def;
    TuneupDefPtr addonpart_data_only;
};
class CacheSystem {
public:
    bool checkResourceLoaded(std::string const&, std::string const& = "") { return false; }
    CacheEntryPtr FindEntryByFilename(int, bool, std::string const&) { return nullptr; }
    void LoadResource(CacheEntryPtr) {}
    void LoadAssetPack(CacheEntryPtr, std::string const& = "") {}
};
}
