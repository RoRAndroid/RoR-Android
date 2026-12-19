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

#include "rig_loader.h"
#include "Application.h"
#include "Console.h"
#include "RigDef_Parser.h"
#include "RigDef_File.h"
#include "ogre_min.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <exception>
#include <sstream>

mini::RigModel SpawnMini(RigDef::Document& doc, int* out_warnings, std::string const& section_config = "",
                         const mini::TuneupOverrides* tuneup = nullptr);
namespace RoR { extern int g_warn, g_err; extern std::string g_parser_log; }

static std::string StripEndAndAppendAddons(const std::string& baseData,
                                           const std::vector<std::string>& addonTexts,
                                           mini::TuneupOverrides& ioTune)
{
    if (addonTexts.empty()) return baseData;
    std::istringstream iss(baseData);
    std::string out, line;
    bool hadEnd = false;
    while (std::getline(iss, line))
    {
        std::string t = line;
        while (!t.empty() && (unsigned char)t.back() <= ' ') t.pop_back();
        size_t a = 0; while (a < t.size() && (unsigned char)t[a] <= ' ') a++;
        std::string low = t.substr(a);
        for (char& c : low) c = (char)std::tolower((unsigned char)c);
        if (low == "end") { hadEnd = true; break; }
        out += line + "\n";
    }
    for (size_t i = 0; i < addonTexts.size(); i++)
    {
        out += "\nsection __addon_" + std::to_string(i) + "\n";
        std::istringstream aiss(addonTexts[i]);
        std::string al;
        while (std::getline(aiss, al))
        {
            std::string t = al;
            size_t a = 0; while (a < t.size() && (unsigned char)t[a] <= ' ') a++;
            std::string low = t.substr(a);
            for (char& c : low) c = (char)std::tolower((unsigned char)c);
            if (low.rfind("addonpart_unwanted_prop", 0) == 0)
            { ioTune.unwanted_props.push_back(std::atoi(low.substr(23).c_str())); continue; }
            if (low.rfind("addonpart_unwanted_flexbody", 0) == 0)
            { ioTune.unwanted_flex.push_back(std::atoi(low.substr(27).c_str())); continue; }
            if (low.rfind("addonpart_unwanted_exhaust", 0) == 0)
            { ioTune.unwanted_exhausts.push_back(std::atoi(low.substr(26).c_str())); continue; }
            if (low.rfind("addonpart_tweak_node", 0) == 0)
            {
                mini::TuneupOverrides::NodeTweak nt;
                std::istringstream ns(t.substr(a + 20));
                if (ns >> nt.node >> nt.x >> nt.y >> nt.z) ioTune.node_tweaks.push_back(nt);
                continue;
            }
            if (low.rfind("addonpart_", 0) == 0) continue;
            if (low == "end") continue;
            out += al + "\n";
        }
        out += "\nend_section\n";
    }
    if (hadEnd) out += "\nend\n";
    return out;
}

LoadedRig LoadRigFromMemory(const std::string& name, const std::string& data,
                            const std::string& sectionConfig,
                            const std::vector<std::string>& addonTexts,
                            const mini::TuneupOverrides* tuneup)
{
    LoadedRig r;
    RoR::g_warn = RoR::g_err = 0; RoR::g_parser_log.clear();
    try
    {
        mini::TuneupOverrides effTune = tuneup ? *tuneup : mini::TuneupOverrides{};
        std::string merged = StripEndAndAppendAddons(data, addonTexts, effTune);
        MemStream stream(name, merged.data(), merged.size());
        RigDef::Parser parser; parser.Prepare();
        parser.ProcessOgreStream(&stream, "General");
        parser.Finalize();
        auto doc = parser.GetFile();
        if (!doc) { r.error = "parser returned nothing"; return r; }
        int warn = 0;
        r.model = SpawnMini(*doc, &warn, sectionConfig, &effTune);
        r.model.orig_truck_name = name;
        r.model.orig_truck_text = merged;
        r.log = RoR::g_parser_log; r.warnings = RoR::g_warn; r.errors = RoR::g_err;
        if (r.model.nodes.empty()) { r.error = "no nodes in file"; return r; }
        if (r.model.wheels == 0) r.log += "note: no wheels found (not a car?)\n";
        r.ok = true;
    }
    catch (const std::exception& e) { r.error = std::string("error: ") + e.what(); }
    catch (...) { r.error = "unknown parser error"; }
    return r;
}
