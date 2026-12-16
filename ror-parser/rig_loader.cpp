#include "rig_loader.h"
#include "Application.h"
#include "Console.h"
#include "RigDef_Parser.h"
#include "RigDef_File.h"
#include "ogre_min.h"
#include <exception>

mini::RigModel SpawnMini(RigDef::Document& doc, int* out_warnings, std::string const& section_config = "");
namespace RoR { extern int g_warn, g_err; extern std::string g_parser_log; }

LoadedRig LoadRigFromMemory(const std::string& name, const std::string& data, const std::string& sectionConfig)
{
    LoadedRig r;
    RoR::g_warn = RoR::g_err = 0; RoR::g_parser_log.clear();
    try
    {
        MemStream stream(name, data.data(), data.size());
        RigDef::Parser parser; parser.Prepare();
        parser.ProcessOgreStream(&stream, "General");
        parser.Finalize();
        auto doc = parser.GetFile();
        if (!doc) { r.error = "parser returned nothing"; return r; }
        int warn = 0;
        r.model = SpawnMini(*doc, &warn, sectionConfig);
        r.log = RoR::g_parser_log; r.warnings = RoR::g_warn; r.errors = RoR::g_err;
        if (r.model.nodes.empty()) { r.error = "no nodes in file"; return r; }
        if (r.model.wheels == 0) r.log += "note: no wheels found (not a car?)\n";
        r.ok = true;
    }
    catch (const std::exception& e) { r.error = std::string("error: ") + e.what(); }
    catch (...) { r.error = "unknown parser error"; }
    return r;
}
