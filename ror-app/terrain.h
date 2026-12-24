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

// terrain.h — импорт карт RoR (.terrn2, multi-page .otc {X}-{Z}, blendmaps, .tobj, .odef, телепорты, GPU VBO).
#pragma once

#include "mods.h"
#include "mini_rig.h"
#include "tex_loader.h"
#include "ogre_mesh.h"
#include "character_anim.h"
#include "third_party/stb_truetype.h"
#ifdef STB_TRUETYPE_IMPLEMENTATION
#undef STB_TRUETYPE_IMPLEMENTATION
#endif
#include <GLES2/gl2.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace rorterr {

struct StaticMeshSubGPU
{
    unsigned vbo = 0, ibo = 0; int idxCount = 0; unsigned texId = 0;
    float cr = 1, cg = 1, cb = 1, ca = 1, scrollU = 0, scrollV = 0, alphaCut = 0.35f;
    bool alphaTest = false, transparent = false, doubleSided = false, vertexColor = false;
};

struct StaticMeshProto
{
    std::vector<StaticMeshSubGPU> subs;
    mini::V3 localCenter{0, 0, 0};
    float boundRadius = 25.0f;
};

struct StaticObjectInst
{
    int protoIdx = -1;
    float cx = 0, cy = 0, cz = 0;
    float boundR = 25.0f;
    float tintR = 1.0f, tintG = 1.0f, tintB = 1.0f;
    int overrideTexIdx = -1;
    unsigned overrideTexId = 0;
    float modelMat[16];
};

struct TerrainSkelAnim
{
    rorchar::CharacterModel model;
    int animIdx = 0;
    float speed = 1.0f;
    float time = 0.0f;
    float cx = 0, cy = 0, cz = 0;
    float boundR = 25.0f;
    int texIdx = -1;
    unsigned texId = 0;
    float cr = 1, cg = 1, cb = 1, ca = 1;
    bool doubleSided = false, alphaTest = false;
    float modelMat[16];
    mutable std::vector<float> dynVerts12;
};

struct TerrainLight
{
    bool isSpot = false;
    float x = 0, y = 0, z = 0;
    float dx = 0, dy = -1, dz = 0;
    float r = 1, g = 1, b = 1;
    float range = 10.0f;
    float innerDeg = 20.0f, outerDeg = 40.0f;
};

struct TerrainEmitter
{
    float x = 0, y = 0, z = 0;
    float scale = 1.0f;
    std::string instanceName, templateName;
};

struct TerrainSound
{
    float x = 0, y = 0, z = 0;
    std::string name;
};

struct TerrainLocalizer
{
    int type = 0; // 0=VOR, 1=NDB, 2=V, 3=H
    float x = 0, y = 0, z = 0;
    float fx = 0, fy = 0, fz = 1;
};

struct TerrainEventBox
{
    std::string eventName, instanceName, reverbPreset;
    int filter = 0;
    float x = 0, y = 0, z = 0;
    float minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;
    bool virt = true;
};

struct TerrainAnimRef
{
    int instIdx = -1;
    float speedMin = 1.0f, speedMax = 1.0f;
    std::string animName;
};

struct TerrainTexPrint
{
    int instIdx = -1;
    float x = 0, y = 0, w = 1, h = 1;
    float r = 1, g = 1, b = 1, a = 1;
    char option = 'l';
    int fontSize = 24, fontDpi = 96;
    std::string fontName, text;
};

struct PredefinedActor
{
    int type = 0; // 0=truck, 1=truck2, 2=load, 3=machine, 4=boat
    float x = 0, y = 0, z = 0;
    float yawDeg = 0.0f;
    std::string filename;
};

struct Telepoint
{
    float x = 0, y = 0, z = 0;
    std::string name;
};

struct RaceCheckpoint { float x = 0, y = 0, z = 0; };
struct RaceDef
{
    std::string name;
    int laps = 0;
    std::vector<RaceCheckpoint> checkpoints;
};

struct LoadedTerrain
{
    bool loaded = false;
    std::string name = "Flat Arena";
    float startX = 0.0f, startY = 0.5f, startZ = 0.0f;
    float startYaw = 0.0f;
    float waterBottomY = -100.0f;
    float ambR = 1.0f, ambG = 1.0f, ambB = 1.0f;
    bool hasCustomAmbient = false;
    mini::TerrainField field;

    unsigned vbo = 0, ibo = 0;
    int idxCount = 0;
    unsigned groundTex = 0;
    unsigned splatTex = 0;
    unsigned detailTex[4] = {0, 0, 0, 0};
    int numDetails = 0;
    bool useSplat = false;
    float layerScales[5] = {24.0f, 24.0f, 24.0f, 24.0f, 24.0f};
    unsigned surveyTex = 0;
    bool surveyIsFbo = false;
    bool hasCustomTex = false;
    int dbgMatsLoaded = 0, dbgTexOk = 0, dbgTexFail = 0;

    std::vector<unsigned> texIds;
    std::vector<StaticMeshProto> protos;
    std::vector<StaticObjectInst> objects;
    std::vector<Telepoint> telepoints;
    std::vector<RaceDef> races;
    std::vector<TerrainLight> lights;
    std::vector<TerrainEmitter> emitters;
    std::vector<TerrainSound> objSounds;
    std::vector<TerrainLocalizer> localizers;
    std::vector<TerrainEventBox> eventBoxes;
    std::vector<TerrainAnimRef> anims;
    std::vector<TerrainTexPrint> texPrints;
    std::vector<PredefinedActor> predefinedActors;
    std::vector<TerrainSkelAnim> skelAnims;

    void destroyGL()
    {
        if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (ibo) { glDeleteBuffers(1, &ibo); ibo = 0; }
        if (groundTex) { glDeleteTextures(1, &groundTex); groundTex = 0; }
        if (splatTex) { glDeleteTextures(1, &splatTex); splatTex = 0; }
        for (int i = 0; i < 4; i++) if (detailTex[i]) { glDeleteTextures(1, &detailTex[i]); detailTex[i] = 0; }
        numDetails = 0; useSplat = false;
        if (surveyTex) { glDeleteTextures(1, &surveyTex); surveyTex = 0; }
        surveyIsFbo = false;
        for (auto& pr : protos)
            for (auto& s : pr.subs)
            {
                if (s.vbo) glDeleteBuffers(1, &s.vbo);
                if (s.ibo) glDeleteBuffers(1, &s.ibo);
            }
        for (unsigned id : texIds)
            if (id) glDeleteTextures(1, &id);
        texIds.clear();
        protos.clear();
        objects.clear();
        lights.clear();
        emitters.clear();
        objSounds.clear();
        localizers.clear();
        eventBoxes.clear();
        anims.clear();
        texPrints.clear();
        predefinedActors.clear();
        skelAnims.clear();
        idxCount = 0;
    }
};

struct PreparedTerrain
{
    struct Tex
    {
        int w = 0, h = 0;
        bool hasAlpha = false;
        bool ok = false;
        std::vector<uint8_t> rgba;
    };
    struct Sub
    {
        int texIdx = -1; float cr = 1, cg = 1, cb = 1, ca = 1, scrollU = 0, scrollV = 0, alphaCut = 0.35f;
        bool alphaTest = false, transparent = false, doubleSided = false, vertexColor = false;
        std::vector<float> vbuf; std::vector<uint16_t> ibuf;
    };
    struct Proto
    {
        std::vector<Sub> subs;
        mini::V3 localCenter{0, 0, 0};
        float boundRadius = 25.0f;
    };

    std::string name = "Flat Arena";
    float startX = 0.0f, startY = 0.5f, startZ = 0.0f;
    float startYaw = 0.0f;
    float waterBottomY = -100.0f;
    mini::TerrainField field;
    std::vector<float> terrVerts;
    std::vector<uint16_t> terrIdx;

    int groundW = 0, groundH = 0;
    std::vector<uint8_t> groundRgba;
    bool useSplat = false;
    int splatW = 0, splatH = 0;
    std::vector<uint8_t> splatRgba;
    int numDetails = 0;
    float layerScales[5] = {24.0f, 24.0f, 24.0f, 24.0f, 24.0f};
    int detW[4] = {0, 0, 0, 0}, detH[4] = {0, 0, 0, 0};
    std::vector<uint8_t> detRgba[4];
    int surveyW = 0, surveyH = 0;
    std::vector<uint8_t> surveyRgba;
    bool hasCustomTex = false;

    std::map<std::string, mini::GroundModel> gmDict;
    float ambR = 1.0f, ambG = 1.0f, ambB = 1.0f;
    bool hasCustomAmbient = false;
    int dbgMatsLoaded = 0, dbgTexOk = 0, dbgTexFail = 0;
    std::vector<Tex> texList;
    std::vector<Proto> protos;
    std::vector<StaticObjectInst> objects;
    std::vector<Telepoint> telepoints;
    std::vector<RaceDef> races;
    std::vector<TerrainLight> lights;
    std::vector<TerrainEmitter> emitters;
    std::vector<TerrainSound> objSounds;
    std::vector<TerrainLocalizer> localizers;
    std::vector<TerrainEventBox> eventBoxes;
    std::vector<TerrainAnimRef> anims;
    std::vector<TerrainTexPrint> texPrints;
    std::vector<PredefinedActor> predefinedActors;
    std::vector<TerrainSkelAnim> skelAnims;
};

inline std::vector<std::string> SplitCSV(const std::string& s)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s)
    {
        if (c == ',' || c == '\t')
        {
            out.push_back(tex::TrimStr(cur));
            cur.clear();
        }
        else cur.push_back(c);
    }
    out.push_back(tex::TrimStr(cur));
    return out;
}

inline void ParseVec3Str(const std::string& s, float& x, float& y, float& z)
{
    std::string clean = s;
    for (char& c : clean) if (c == ',') c = ' ';
    std::istringstream iss(clean);
    iss >> x >> y >> z;
}

inline void ReplaceAllStr(std::string& s, const std::string& from, const std::string& to)
{
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos)
    {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
}

inline bool ReadMapAssetRel(const ModEntry& e, const std::string& baseDir, const std::string& asset, std::string& out)
{
    if (asset.empty()) return false;
    if (!baseDir.empty() && ReadModAsset(e, baseDir + "/" + asset, out)) return true;
    return ReadModAsset(e, asset, out);
}

inline unsigned MakeProceduralGrassTex()
{
    const int S = 128;
    std::vector<uint8_t> px(S * S * 4);
    uint32_t seed = 1234567;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (seed >> 16) & 255u; };
    for (int y = 0; y < S; y++)
    {
        for (int x = 0; x < S; x++)
        {
            float n = (float)rnd() / 255.0f;
            float grid = ((x % 32 == 0) || (y % 32 == 0)) ? 0.90f : 1.0f;
            int r = (int)((64.0f + n * 24.0f) * grid);
            int g = (int)((112.0f + n * 34.0f) * grid);
            int b = (int)((54.0f + n * 18.0f) * grid);
            size_t i = (size_t)(y * S + x) * 4;
            px[i + 0] = (uint8_t)std::min(255, r);
            px[i + 1] = (uint8_t)std::min(255, g);
            px[i + 2] = (uint8_t)std::min(255, b);
            px[i + 3] = 255;
        }
    }
    return tex::UploadTextureGL(S, S, px);
}

inline void MakeProceduralRoadAtlas(PreparedTerrain::Tex& pt)
{
    const int S = 256;
    pt.w = S; pt.h = S; pt.hasAlpha = false; pt.ok = true;
    pt.rgba.resize((size_t)S * S * 4);
    for (int y = 0; y < S; y++)
    {
        float v = (float)y / (float)(S - 1);
        for (int x = 0; x < S; x++)
        {
            float u = (float)x / (float)(S - 1);
            uint8_t r = 72, g = 75, b = 78;
            if (v < 0.072f || (v > 0.423f && v < 0.495f)) { r = 122; g = 118; b = 108; }
            else if (v <= 0.423f)
            {
                uint32_t h = (uint32_t)(x * 73856093u ^ y * 19349663u);
                int n = (int)((h >> 16) & 15u) - 7;
                r = (uint8_t)(58 + n); g = (uint8_t)(60 + n); b = (uint8_t)(64 + n);
                if (std::fabs(v - 0.088f) < 0.010f || std::fabs(v - 0.407f) < 0.010f)
                { r = 215; g = 215; b = 210; }
                else if (std::fabs(v - 0.247f) < 0.012f && u < 0.55f)
                { r = 220; g = 185; b = 60; }
            }
            else if (v < 0.745f) { r = 138; g = 138; b = 136; }
            else { r = 135; g = 88; b = 72; }
            size_t i = (size_t)(y * S + x) * 4;
            pt.rgba[i + 0] = r; pt.rgba[i + 1] = g; pt.rgba[i + 2] = b; pt.rgba[i + 3] = 255;
        }
    }
}

inline void BuildTerrainCPU(PreparedTerrain& out, float tileWorldX, float tileWorldZ)
{
    if (!out.field.active || out.field.gridW < 2 || out.field.gridH < 2) return;
    const int maxDim = 241;
    int gw = std::min(out.field.gridW, maxDim);
    int gh = std::min(out.field.gridH, maxDim);
    float wx = out.field.worldX, wz = out.field.worldZ;
    float tx = tileWorldX > 0.5f ? tileWorldX : 24.0f;
    float tz = tileWorldZ > 0.5f ? tileWorldZ : 24.0f;

    out.terrVerts.resize((size_t)gw * (size_t)gh * 8);
    for (int j = 0; j < gh; j++)
    {
        float fz = (float)j / (float)(gh - 1);
        float z = fz * wz;
        for (int i = 0; i < gw; i++)
        {
            float fx = (float)i / (float)(gw - 1);
            float x = fx * wx;
            float y = 0.0f; mini::V3 n{0, 1, 0};
            out.field.sample(x, z, y, n);
            float* d = &out.terrVerts[((size_t)j * gw + i) * 8];
            d[0] = x; d[1] = y; d[2] = z;
            d[3] = n.x; d[4] = n.y; d[5] = n.z;
            d[6] = x / tx; d[7] = z / tz;
        }
    }

    out.terrIdx.resize((size_t)(gw - 1) * (size_t)(gh - 1) * 6);
    size_t p = 0;
    for (int j = 0; j < gh - 1; j++)
    {
        for (int i = 0; i < gw - 1; i++)
        {
            uint16_t a = (uint16_t)(j * gw + i);
            uint16_t b = (uint16_t)(j * gw + i + 1);
            uint16_t c = (uint16_t)((j + 1) * gw + i);
            uint16_t d = (uint16_t)((j + 1) * gw + i + 1);
            out.terrIdx[p++] = a; out.terrIdx[p++] = c; out.terrIdx[p++] = b;
            out.terrIdx[p++] = b; out.terrIdx[p++] = c; out.terrIdx[p++] = d;
        }
    }
}

inline int LoadAndCacheTexCPU(const ModEntry& e, const std::string& baseDir, PreparedTerrain& out,
                                std::map<std::string, int>& texMap, const std::string& texFile,
                                int maxDimLimit = 512)
{
    if (texFile.empty()) return -1;
    std::string tkey = tex::LowerStr(texFile);
    auto tit = texMap.find(tkey);
    if (tit != texMap.end()) return tit->second;

    PreparedTerrain::Tex pt;
    std::string raw;
    bool ok = ReadMapAssetRel(e, baseDir, texFile, raw);
    if (!ok)
    {
        size_t sl = texFile.find_last_of("/\\");
        std::string base = (sl == std::string::npos) ? texFile : texFile.substr(sl + 1);
        if (base != texFile) ok = ReadMapAssetRel(e, baseDir, base, raw);
        if (!ok)
        {
            size_t dp = base.find_last_of('.');
            std::string stem = (dp == std::string::npos) ? base : base.substr(0, dp);
            static const char* exts[] = {".dds", ".png", ".jpg", ".jpeg", ".tga"};
            for (const char* ex : exts)
                if (ReadMapAssetRel(e, baseDir, stem + ex, raw)) { ok = true; break; }
        }
    }
    if (ok)
    {
        if (tex::DecodeImage(raw.data(), raw.size(), pt.w, pt.h, pt.hasAlpha, pt.rgba))
        {
            while (pt.w > maxDimLimit || pt.h > maxDimLimit) tex::Downsample2x(pt.w, pt.h, pt.rgba);
            tex::PreparePOTRGBA(pt.w, pt.h, pt.rgba);
            pt.ok = (pt.w > 0 && pt.h > 0 && !pt.rgba.empty());
        }
    }
    int idx = -1;
    if (pt.ok)
    {
        out.dbgTexOk++;
        idx = (int)out.texList.size();
        out.texList.push_back(std::move(pt));
    }
    else
    {
        out.dbgTexFail++;
    }
    texMap[tkey] = idx;
    return idx;
}

inline int ResolveMapMaterialCPU(const ModEntry& e, const std::string& baseDir, PreparedTerrain& out,
                                 const std::map<std::string, tex::MaterialInfo>& mats,
                                 std::map<std::string, int>& texMap,
                                 const std::string& matName,
                                 const std::vector<std::pair<std::string, std::string>>& subAliases,
                                 bool& outAlphaTest, bool& outTransp, bool& outDbl,
                                 bool& outVertCol, float& outScrollU, float& outScrollV,
                                 float& cr, float& cg, float& cb, float& ca, float* outAlphaCut = nullptr)
{
    outAlphaTest = outTransp = outDbl = outVertCol = false; outScrollU = outScrollV = 0.0f; if (outAlphaCut) *outAlphaCut = 0.35f;
    cr = cg = cb = ca = 1.0f;
    if (matName.empty()) return -1;
    std::string key = tex::LowerStr(matName), texFile;
    auto mit = mats.find(key);
    if (mit != mats.end())
    {
        if (mit->second.hasDiffuse) { cr = mit->second.dr; cg = mit->second.dg; cb = mit->second.db; ca = mit->second.da; }
        outAlphaTest = mit->second.alphaTest; outTransp = mit->second.transparent; outDbl = mit->second.doubleSided; if (outAlphaCut) *outAlphaCut = mit->second.alphaCut;
        outVertCol = mit->second.vertexColor; outScrollU = mit->second.scrollU; outScrollV = mit->second.scrollV;
        texFile = mit->second.diffuseTex;
        if (!subAliases.empty())
        {
            std::string ltex = tex::LowerStr(texFile);
            std::string lda = tex::LowerStr(mit->second.diffuseAlias);
            for (const auto& al : subAliases)
            {
                std::string la = tex::LowerStr(al.first);
                if (tex::IsNonDiffAliasOrUnit(la)) continue;
                if ((!lda.empty() && la == lda) || (!ltex.empty() && la == ltex) || tex::IsDiffAliasOrUnit(la) || (texFile.empty() && !la.empty()))
                { texFile = al.second; break; }
            }
        }
        if (texFile.empty()) return -1;
    }
    else
    {
        if (!subAliases.empty()) texFile = subAliases[0].second;
        else {
            texFile = matName;
            for (const char* mk : {"/texface/", "/solid/tex/", "/alpha/tex/", "/tex/"}) {
                size_t mp = key.find(mk);
                if (mp != std::string::npos) {
                    texFile = matName.substr(mp + std::strlen(mk));
                    size_t sl = texFile.find('/'); if (sl != std::string::npos) texFile = texFile.substr(0, sl);
                    break;
                }
            }
        }
    }

    int idx = LoadAndCacheTexCPU(e, baseDir, out, texMap, texFile, 512);
    if (idx >= 0 && !outTransp && !outAlphaTest && out.texList[idx].hasAlpha &&
        (key.find("tree") != std::string::npos || key.find("leaf") != std::string::npos || key.find("fence") != std::string::npos))
        outAlphaTest = true;
    return idx;
}

inline void ParseGroundModelsTxt(const std::string& txt, std::map<std::string, mini::GroundModel>& outMap);

inline uint8_t EnsureFieldGroundModel(PreparedTerrain& out, const std::string& rawName, const char* fallback = "concrete")
{
    std::string nm = tex::LowerStr(tex::TrimStr(rawName.empty() ? fallback : rawName));
    if (nm.empty()) nm = fallback;
    for (size_t i = 0; i < out.field.groundModelNames.size(); i++)
        if (out.field.groundModelNames[i] == nm) return (uint8_t)i;
    auto it = out.gmDict.find(nm);
    if (it == out.gmDict.end()) it = out.gmDict.find(fallback);
    if (it == out.gmDict.end()) it = out.gmDict.find("concrete");
    if (it == out.gmDict.end()) it = out.gmDict.begin();
    mini::GroundModel gm = (it != out.gmDict.end()) ? it->second : mini::GroundModel{};
    if (out.field.groundModels.size() < 250)
    {
        out.field.groundModels.push_back(gm);
        out.field.groundModelNames.push_back(nm);
        return (uint8_t)(out.field.groundModels.size() - 1);
    }
    return 0;
}

inline void PushColTriangle(mini::TerrainField& tf, mini::V3 p0, mini::V3 p1, mini::V3 p2, uint8_t gmIdx = 0)
{
    if (!std::isfinite(p0.x) || !std::isfinite(p0.y) || !std::isfinite(p0.z) ||
        !std::isfinite(p1.x) || !std::isfinite(p1.y) || !std::isfinite(p1.z) ||
        !std::isfinite(p2.x) || !std::isfinite(p2.y) || !std::isfinite(p2.z)) return;
    if (std::fabs(p0.x) > 1e5f || std::fabs(p0.y) > 1e5f || std::fabs(p0.z) > 1e5f) return;
    mini::V3 n = mini::norm(mini::cross(p1 - p0, p2 - p0));
    if (mini::dot(n, n) < 0.5f) return;
    mini::ColTri ct;
    ct.a = p0; ct.b = p1; ct.c = p2; ct.n = n; ct.gmIdx = gmIdx;
    ct.minX = std::fmin(p0.x, std::fmin(p1.x, p2.x)); ct.maxX = std::fmax(p0.x, std::fmax(p1.x, p2.x));
    ct.minY = std::fmin(p0.y, std::fmin(p1.y, p2.y)); ct.maxY = std::fmax(p0.y, std::fmax(p1.y, p2.y));
    ct.minZ = std::fmin(p0.z, std::fmin(p1.z, p2.z)); ct.maxZ = std::fmax(p0.z, std::fmax(p1.z, p2.z));
    tf.colTris.push_back(ct);
}

inline ogremesh::M3 CalcTobjRotM3(float rx, float ry, float rz, bool rotYXZ)
{
    if (rotYXZ)
    {
        return ogremesh::MulM3(
            ogremesh::MulM3(ogremesh::EulerDegXYZ(0, ry, 0), ogremesh::EulerDegXYZ(rx, 0, 0)),
            ogremesh::EulerDegXYZ(0, 0, rz));
    }
    return ogremesh::EulerDegXYZ(rx, ry, rz);
}

struct ProcRoadPt
{
    mini::V3 pos{0, 0, 0};
    ogremesh::M3 rot{{1,0,0},{0,1,0},{0,0,1}};
    float width = 10.0f, bwidth = 1.4f, bheight = 0.2f;
    int type = 0;
    int pillar = 1;
};

struct ProcRoadObj
{
    bool collision = true;
    std::string customMat;
    std::string customGroundModel;
    std::vector<ProcRoadPt> pts;
};

inline void BuildProceduralRoadsCPU(const ModEntry& e, const std::string& baseDir, PreparedTerrain& out,
                                    const std::map<std::string, tex::MaterialInfo>& mats,
                                    std::map<std::string, int>& texMap,
                                    const std::vector<ProcRoadObj>& roads)
{
    if (roads.empty()) return;
    int defaultAtlasIdx = -1;

    for (const ProcRoadObj& ro : roads)
    {
        if (ro.pts.size() < 2) continue;
        uint8_t roadGmIdx = EnsureFieldGroundModel(out, ro.customGroundModel.empty() ? "asphalt" : ro.customGroundModel, "asphalt");
        int texIdx = -1;
        if (!ro.customMat.empty())
        {
            bool at=false, tr=false, db=false, vc=false; float su=0, sv=0, cr,cg,cb,ca;
            texIdx = ResolveMapMaterialCPU(e, baseDir, out, mats, texMap, ro.customMat, {}, at, tr, db, vc, su, sv, cr, cg, cb, ca);
        }
        if (texIdx < 0)
        {
            if (defaultAtlasIdx < 0)
            {
                PreparedTerrain::Tex at;
                MakeProceduralRoadAtlas(at);
                defaultAtlasIdx = (int)out.texList.size();
                out.texList.push_back(std::move(at));
            }
            texIdx = defaultAtlasIdx;
        }

        struct RVert { mini::V3 p; float u, v; };
        std::vector<RVert> verts;
        std::vector<uint32_t> tris;

        auto sampleH = [&](float x, float z) {
            float gy = 0.0f; mini::V3 gn;
            out.field.sample(x, z, gy, gn);
            return gy;
        };
        auto baseOf = [&](mini::V3 p) {
            float y = sampleH(p.x, p.z) - 0.02f;
            if (y > p.y) y = p.y - 0.02f;
            return mini::V3{p.x, y, p.z};
        };
        auto computePts = [&](mini::V3 q[8], const ProcRoadPt& pt, int& effType, float& ew, float& ebw, float& ebh) {
            effType = pt.type; ew = pt.width; ebw = pt.bwidth; ebh = pt.bheight;
            if (effType == 0)
            {
                ew = 10.0f; ebw = 1.4f; ebh = 0.2f;
                mini::V3 lv = pt.pos + pt.rot.mul({0, 0, ebw + ew * 0.5f});
                mini::V3 rv = pt.pos + pt.rot.mul({0, 0, -ebw - ew * 0.5f});
                float dl = lv.y - sampleH(lv.x, lv.z);
                float dr = rv.y - sampleH(rv.x, rv.z);
                if (dl < ebh + 0.1f && dr < ebh + 0.1f) effType = 1;
                else if (dl < ebh + 0.1f && dr >= ebh + 0.1f && dr < 4.0f) effType = 2;
                else if (dl >= ebh + 0.1f && dl < 4.0f && dr < ebh + 0.1f) effType = 3;
                else if (dl >= ebh + 0.1f && dl < 4.0f && dr >= ebh + 0.1f && dr < 4.0f) effType = 4;
                else effType = 5;
                if (effType != 1) { ew = 10.0f; ebw = 0.4f; ebh = 0.5f; }
            }
            if (effType == 1)
            {
                q[1] = pt.pos + pt.rot.mul({0, -ebh, ebw + ew * 0.5f}); q[0] = baseOf(q[1]);
                q[2] = pt.pos + pt.rot.mul({0, -ebh * 0.25f, ebw / 3.0f + ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, -ebh * 0.25f, -ebw / 3.0f - ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, -ebh, -ebw - ew * 0.5f}); q[7] = baseOf(q[6]);
            }
            else if (effType == 4)
            {
                q[1] = pt.pos + pt.rot.mul({0, ebh, ebw + ew * 0.5f}); q[0] = baseOf(q[1]);
                q[2] = pt.pos + pt.rot.mul({0, ebh, ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, ebh, -ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, ebh, -ebw - ew * 0.5f}); q[7] = baseOf(q[6]);
            }
            else if (effType == 2)
            {
                q[1] = pt.pos + pt.rot.mul({0, -ebh, ebw + ew * 0.5f}); q[0] = baseOf(q[1]);
                q[2] = pt.pos + pt.rot.mul({0, -ebh * 0.25f, ebw / 3.0f + ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, ebh, -ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, ebh, -ebw - ew * 0.5f}); q[7] = baseOf(q[6]);
            }
            else if (effType == 3)
            {
                q[1] = pt.pos + pt.rot.mul({0, ebh, ebw + ew * 0.5f}); q[0] = baseOf(q[1]);
                q[2] = pt.pos + pt.rot.mul({0, ebh, ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, -ebh * 0.25f, -ebw / 3.0f - ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, -ebh, -ebw - ew * 0.5f}); q[7] = baseOf(q[6]);
            }
            else
            {
                float bot = (effType == 6) ? -1.4f : -0.4f;
                q[0] = pt.pos + pt.rot.mul({0, bot, ebw + ew * 0.5f});
                q[1] = pt.pos + pt.rot.mul({0, ebh, ebw + ew * 0.5f});
                q[2] = pt.pos + pt.rot.mul({0, ebh, ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, ebh, -ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, ebh, -ebw - ew * 0.5f});
                q[7] = pt.pos + pt.rot.mul({0, bot, -ebw - ew * 0.5f});
            }
        };

        auto addQuad = [&](mini::V3 p1, mini::V3 p2, mini::V3 p3, mini::V3 p4, int fitMode, mini::V3 pos, mini::V3 lpos, bool flip = false) {
            float v1 = 0.072f, v2 = 0.423f;
            if (fitMode == 1) { v1 = 0.001f; v2 = 0.036f; }
            else if (fitMode == 2) { v1 = 0.036f; v2 = 0.072f; }
            else if (fitMode == 3) { v1 = 0.423f; v2 = 0.458f; }
            else if (fitMode == 4) { v1 = 0.458f; v2 = 0.493f; }
            else if (fitMode == 5) { v1 = 0.50f; v2 = 0.74f; }
            else if (fitMode == 6) { v1 = 0.75f; v2 = 0.99f; }

            mini::V3 dir = lpos - pos; dir.y = 0;
            float segLen = std::sqrt(mini::dot(dir, dir));
            if (segLen < 0.05f) segLen = 5.0f;
            float uSpan = segLen / 10.0f;

            uint32_t base = (uint32_t)verts.size();
            verts.push_back({p1, 0.0f, v1});
            verts.push_back({p2, uSpan, v1});
            verts.push_back({p3, uSpan, v2});
            verts.push_back({p4, 0.0f, v2});

            auto pushT = [&](uint32_t a, uint32_t b, uint32_t c) {
                tris.push_back(a); tris.push_back(b); tris.push_back(c);
                if (ro.collision && out.field.colTris.size() < 1200000)
                    PushColTriangle(out.field, verts[a].p, verts[b].p, verts[c].p, roadGmIdx);
            };
            if (flip) { pushT(base, base+1, base+3); pushT(base+1, base+2, base+3); }
            else      { pushT(base, base+1, base+2); pushT(base, base+2, base+3); }
            if (fitMode == 0 && out.surveyW > 0 && out.surveyH > 0 && out.surveyRgba.size() == (size_t)out.surveyW * out.surveyH * 4)
            {
                auto stamp = [&](mini::V3 a, mini::V3 b) {
                    int steps = 12;
                    for (int s = 0; s <= steps; s++)
                    {
                        float t = (float)s / (float)steps;
                        float wx = a.x + (b.x - a.x) * t, wz = a.z + (b.z - a.z) * t;
                        int px = (int)(wx / std::fmax(1.0f, out.field.worldX) * out.surveyW);
                        int py = (int)(wz / std::fmax(1.0f, out.field.worldZ) * out.surveyH);
                        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++)
                        {
                            int sx = px + dx, sy = py + dy;
                            if (sx >= 0 && sx < out.surveyW && sy >= 0 && sy < out.surveyH)
                            {
                                size_t idx = (size_t)(sy * out.surveyW + sx) * 4;
                                out.surveyRgba[idx + 0] = 62; out.surveyRgba[idx + 1] = 64; out.surveyRgba[idx + 2] = 68;
                            }
                        }
                    }
                };
                stamp(p1, p2); stamp(p4, p3); stamp((p1 + p4) * 0.5f, (p2 + p3) * 0.5f);
            }
        };

        mini::V3 pts[8], lpts[8];
        int ltype = 1; float lw = 10, lbw = 1.4f, lbh = 0.2f;
        ProcRoadPt p0 = ro.pts[0];
        if (p0.type == 6) p0.pos.y += 2.0f;
        computePts(lpts, p0, ltype, lw, lbw, lbh);
        addQuad(lpts[0], lpts[1], lpts[2], lpts[3], 5, p0.pos, p0.pos);
        addQuad(lpts[0], lpts[3], lpts[4], lpts[7], 5, p0.pos, p0.pos);
        addQuad(lpts[4], lpts[5], lpts[6], lpts[7], 5, p0.pos, p0.pos);
        mini::V3 lastPos = p0.pos;

        for (size_t i = 1; i < ro.pts.size(); i++)
        {
            ProcRoadPt pt = ro.pts[i];
            if (pt.type == 6) pt.pos.y += 2.0f;
            int et = 1; float ew = 10, ebw = 1.4f, ebh = 0.2f;
            computePts(pts, pt, et, ew, ebw, ebh);

            addQuad(pts[4], lpts[4], lpts[3], pts[3], (et == 6) ? 5 : 0, pt.pos, lastPos);
            if (et == 1 && ltype == 1)
            {
                addQuad(pts[5], lpts[5], lpts[4], pts[4], 3, pt.pos, lastPos);
                addQuad(pts[3], lpts[3], lpts[2], pts[2], 2, pt.pos, lastPos);
                addQuad(pts[6], lpts[6], lpts[5], pts[5], 4, pt.pos, lastPos);
                addQuad(pts[2], lpts[2], lpts[1], pts[1], 1, pt.pos, lastPos);
            }
            else
            {
                addQuad(pts[5], lpts[5], lpts[4], pts[4], 5, pt.pos, lastPos, (et == 1 || et == 2));
                addQuad(pts[3], lpts[3], lpts[2], pts[2], 5, pt.pos, lastPos, !(et == 1 || et == 3));
                addQuad(pts[6], lpts[6], lpts[5], pts[5], 5, pt.pos, lastPos, (et == 1 || et == 2));
                addQuad(pts[2], lpts[2], lpts[1], pts[1], 5, pt.pos, lastPos, !(et == 1 || et == 3));
            }
            if (et == 5 || ltype == 5 || et == 6 || ltype == 6)
            {
                addQuad(pts[1], lpts[1], lpts[0], pts[0], 5, pt.pos, lastPos);
                addQuad(lpts[6], pts[6], lpts[7], lpts[7], 5, pt.pos, lastPos);
                addQuad(pts[0], lpts[0], lpts[7], lpts[7], 5, pt.pos, lastPos, true);
            }
            else
            {
                addQuad(pts[1], lpts[1], lpts[0], pts[0], 6, pt.pos, lastPos);
                addQuad(lpts[6], pts[6], lpts[7], lpts[7], 6, pt.pos, lastPos);
            }
            if ((et == 5 || et == 6) && pt.pillar > 0)
            {
                mini::V3 mid = (lpts[0] + lpts[7] + pts[1] + pts[6]) * 0.25f;
                float len = mid.y - sampleH(mid.x, mid.z) + 5.0f;
                float w2 = std::min(5.0f, std::max(0.25f, len / 30.0f));
                if (et == 6) w2 = 0.25f;
                if (len > 0.5f)
                {
                    addQuad(mid + mini::V3{-w2,-len,-w2}, mid + mini::V3{-w2,0,-w2}, mid + mini::V3{w2,0,-w2}, mid + mini::V3{w2,-len,-w2}, 5, pt.pos, lastPos);
                    addQuad(mid + mini::V3{w2,-len,w2}, mid + mini::V3{w2,0,w2}, mid + mini::V3{-w2,0,w2}, mid + mini::V3{-w2,-len,w2}, 5, pt.pos, lastPos);
                    addQuad(mid + mini::V3{-w2,-len,w2}, mid + mini::V3{-w2,0,w2}, mid + mini::V3{-w2,0,-w2}, mid + mini::V3{-w2,-len,-w2}, 5, pt.pos, lastPos);
                    addQuad(mid + mini::V3{w2,-len,-w2}, mid + mini::V3{w2,0,-w2}, mid + mini::V3{w2,0,w2}, mid + mini::V3{w2,-len,w2}, 5, pt.pos, lastPos);
                }
            }
            for (int k = 0; k < 8; k++) lpts[k] = pts[k];
            lastPos = pt.pos; ltype = et;
        }
        addQuad(lpts[7], lpts[6], lpts[5], lpts[4], 5, lastPos, lastPos);
        addQuad(lpts[7], lpts[4], lpts[3], lpts[0], 5, lastPos, lastPos);
        addQuad(lpts[3], lpts[2], lpts[1], lpts[0], 5, lastPos, lastPos);

        if (verts.empty() || tris.empty()) continue;

        std::vector<mini::V3> norms(verts.size(), {0, 0, 0});
        for (size_t k = 0; k + 2 < tris.size(); k += 3)
        {
            mini::V3 fn = mini::norm(mini::cross(verts[tris[k+1]].p - verts[tris[k]].p, verts[tris[k+2]].p - verts[tris[k]].p));
            norms[tris[k]] = norms[tris[k]] + fn;
            norms[tris[k+1]] = norms[tris[k+1]] + fn;
            norms[tris[k+2]] = norms[tris[k+2]] + fn;
        }
        for (mini::V3& n : norms)
        {
            float l = std::sqrt(mini::dot(n, n));
            n = (l > 1e-4f) ? (n * (1.0f / l)) : mini::V3{0, 1, 0};
        }

        PreparedTerrain::Proto proto;
        mini::V3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f};
        for (const auto& v : verts)
        {
            mn.x = std::fmin(mn.x, v.p.x); mx.x = std::fmax(mx.x, v.p.x);
            mn.y = std::fmin(mn.y, v.p.y); mx.y = std::fmax(mx.y, v.p.y);
            mn.z = std::fmin(mn.z, v.p.z); mx.z = std::fmax(mx.z, v.p.z);
        }
        proto.localCenter = (mn + mx) * 0.5f;
        float maxR2 = 1.0f;
        for (const auto& v : verts)
        {
            mini::V3 d = v.p - proto.localCenter;
            maxR2 = std::fmax(maxR2, mini::dot(d, d));
        }
        proto.boundRadius = std::sqrt(maxR2);

        PreparedTerrain::Sub sub;
        sub.texIdx = texIdx;
        std::vector<int> remap(verts.size(), -1);
        size_t vc = 0;
        for (size_t k = 0; k + 2 < tris.size(); k += 3)
        {
            if (vc + 3 > 60000)
            {
                if (!sub.ibuf.empty()) proto.subs.push_back(std::move(sub));
                sub = PreparedTerrain::Sub();
                sub.texIdx = texIdx;
                std::fill(remap.begin(), remap.end(), -1);
                vc = 0;
            }
            for (int t = 0; t < 3; t++)
            {
                uint32_t vi = tris[k + t];
                if (remap[vi] < 0)
                {
                    remap[vi] = (int)vc++;
                    sub.vbuf.push_back(verts[vi].p.x); sub.vbuf.push_back(verts[vi].p.y); sub.vbuf.push_back(verts[vi].p.z);
                    sub.vbuf.push_back(norms[vi].x);   sub.vbuf.push_back(norms[vi].y);   sub.vbuf.push_back(norms[vi].z);
                    sub.vbuf.push_back(verts[vi].u);   sub.vbuf.push_back(verts[vi].v);
                    sub.vbuf.push_back(1.0f); sub.vbuf.push_back(1.0f); sub.vbuf.push_back(1.0f); sub.vbuf.push_back(1.0f);
                }
                sub.ibuf.push_back((uint16_t)remap[vi]);
            }
        }
        if (!sub.ibuf.empty()) proto.subs.push_back(std::move(sub));

        int pIdx = (int)out.protos.size();
        out.protos.push_back(std::move(proto));

        StaticObjectInst inst;
        inst.protoIdx = pIdx;
        inst.cx = out.protos[pIdx].localCenter.x;
        inst.cy = out.protos[pIdx].localCenter.y;
        inst.cz = out.protos[pIdx].localCenter.z;
        inst.boundR = out.protos[pIdx].boundRadius;
        std::memset(inst.modelMat, 0, sizeof(inst.modelMat));
        inst.modelMat[0] = inst.modelMat[5] = inst.modelMat[10] = inst.modelMat[15] = 1.0f;
        out.objects.push_back(inst);
    }
}

inline void LoadTerrainObjectsCPU(const ModEntry& e, const std::string& baseDir, PreparedTerrain& out,
                                  const std::vector<std::string>& tobjFiles, std::atomic<int>* progress)
{
    if (tobjFiles.empty()) return;
    std::map<std::string, tex::MaterialInfo> mats;
    std::map<std::string, int> texMap;
    {
        std::vector<std::string> matScripts;
        ReadModMaterials(e, matScripts);
        for (const std::string& ms : matScripts) tex::ParseOgreMaterialScript(ms, mats);
        tex::ResolveMaterialInheritance(mats);
    }
    out.dbgMatsLoaded = (int)mats.size();
    if (progress) *progress = 20;

    struct ODefColBox { float x0, x1, y0, y1, z0, z1, rx, ry, rz; bool virt = false; bool isRot = false; std::string eventName, reverbPreset; int eventFilter = 0; };
    struct ODefColMesh { std::string name; std::string groundModel = "concrete"; };
    struct ODefLight { bool isSpot = false; float x, y, z, dx, dy, dz, r, g, b, range, innerDeg, outerDeg; };
    struct ODefParticle { float scale, x, y, z; std::string instanceName, templateName; };
    struct ODefAnim { float speedMin, speedMax; std::string name; };
    struct ODefTexPrint { float x, y, w, h, r, g, b, a; char option; int fontSize, fontDpi; std::string fontName, text; };
    struct ODefData
    {
        int protoIdx = -1;
        bool valid = false;
        float sx = 1, sy = 1, sz = 1;
        bool modeStandard = false;
        std::string visMeshName;
        std::string overrideMat;
        std::vector<ODefColMesh> colMeshes;
        std::vector<ODefColBox> colBoxes;
        std::vector<ODefLight> lights;
        std::vector<ODefParticle> particles;
        std::vector<std::string> sounds;
        std::vector<int> localizers;
        std::vector<ODefAnim> anims;
        std::vector<ODefTexPrint> texPrints;
    };
    std::map<std::string, ODefData> odefCache;
    std::map<std::string, ogremesh::RawMesh> colMeshCache;

    auto uploadRawMeshProto = [&](const ogremesh::RawMesh& rm, float sx, float sy, float sz,
                                  const std::string& overrideMat = "") -> int {
        PreparedTerrain::Proto proto;
        float minX = 1e9f, minY = 1e9f, minZ = 1e9f;
        float maxX = -1e9f, maxY = -1e9f, maxZ = -1e9f;
        bool hasVerts = false;
        for (const auto& sm : rm.subs)
            for (const auto& v : sm.verts)
            {
                hasVerts = true;
                minX = std::fmin(minX, v.x); maxX = std::fmax(maxX, v.x);
                minY = std::fmin(minY, v.y); maxY = std::fmax(maxY, v.y);
                minZ = std::fmin(minZ, v.z); maxZ = std::fmax(maxZ, v.z);
            }
        if (hasVerts)
            proto.localCenter = {(minX + maxX) * 0.5f, (minY + maxY) * 0.5f, (minZ + maxZ) * 0.5f};

        float maxR2 = 1.0f;
        for (const auto& sm : rm.subs)
        {
            PreparedTerrain::Sub sub;
            const std::string& useMat = overrideMat.empty() ? sm.material : overrideMat;
            sub.texIdx = ResolveMapMaterialCPU(e, baseDir, out, mats, texMap, useMat, sm.texAliases,
                                               sub.alphaTest, sub.transparent, sub.doubleSided,
                                               sub.vertexColor, sub.scrollU, sub.scrollV, sub.cr, sub.cg, sub.cb, sub.ca, &sub.alphaCut);
            sub.vbuf.resize(sm.verts.size() * 12);
            for (size_t i = 0; i < sm.verts.size(); i++)
            {
                const auto& v = sm.verts[i];
                float* d = &sub.vbuf[i * 12];
                d[0]=v.x; d[1]=v.y; d[2]=v.z; d[3]=v.nx; d[4]=v.ny; d[5]=v.nz;
                d[6]=v.u; d[7]=v.v; d[8]=v.r; d[9]=v.g; d[10]=v.b; d[11]=v.a;
                float dx = v.x - proto.localCenter.x;
                float dy = v.y - proto.localCenter.y;
                float dz = v.z - proto.localCenter.z;
                maxR2 = std::fmax(maxR2, dx * dx + dy * dy + dz * dz);
            }
            sub.ibuf = sm.indices;
            proto.subs.push_back(std::move(sub));
        }
        proto.boundRadius = std::sqrt(maxR2) * std::max({std::fabs(sx), std::fabs(sy), std::fabs(sz)});
        int idx = (int)out.protos.size();
        out.protos.push_back(std::move(proto));
        return idx;
    };

    auto getColMesh = [&](const std::string& mname) -> const ogremesh::RawMesh* {
        if (mname.empty()) return nullptr;
        std::string key = tex::LowerStr(mname);
        auto it = colMeshCache.find(key);
        if (it != colMeshCache.end()) return it->second.subs.empty() ? nullptr : &it->second;
        ogremesh::RawMesh rm;
        std::string raw;
        if (ReadMapAssetRel(e, baseDir, mname, raw) && !raw.empty())
            ogremesh::ParseOgreMesh((const uint8_t*)raw.data(), raw.size(), rm);
        colMeshCache[key] = std::move(rm);
        return colMeshCache[key].subs.empty() ? nullptr : &colMeshCache[key];
    };

    auto getODef = [&](const std::string& odefName) -> const ODefData* {
        std::string key = tex::LowerStr(odefName);
        auto it = odefCache.find(key);
        if (it != odefCache.end()) return it->second.valid ? &it->second : nullptr;

        ODefData od;
        std::string txt;
        if (!ReadMapAssetRel(e, baseDir, odefName + ".odef", txt))
        {
            odefCache[key] = od;
            return nullptr;
        }
        std::vector<std::string> lines;
        std::istringstream iss(txt);
        std::string l;
        while (std::getline(iss, l))
        {
            std::string t = tex::TrimStr(l);
            if (t.empty() || t[0] == '/' || t[0] == ';') continue;
            lines.push_back(t);
        }
        if (lines.empty()) { odefCache[key] = od; return nullptr; }
        size_t hdrIdx = 0;
        if (tex::LowerStr(lines[0]) == "lod" && lines.size() > 1) hdrIdx = 1;
        std::string visMesh = lines[hdrIdx];
        bool hasScaleLine = false;
        if (hdrIdx + 1 < lines.size())
        {
            std::string sl = lines[hdrIdx + 1];
            for (char& ch : sl) if (ch == ',') ch = ' ';
            std::istringstream sis(sl);
            float tx = 1, ty = 1, tz = 1;
            if ((sis >> tx >> ty >> tz) && std::isfinite(tx) && std::isfinite(ty) && std::isfinite(tz))
            { od.sx = tx; od.sy = ty; od.sz = tz; hasScaleLine = true; }
        }

        bool inBox = false, inMesh = false;
        ODefColBox curBox{};
        std::string curMeshName, curMeshGm = "concrete";
        for (size_t li = hdrIdx + (hasScaleLine ? 2 : 1); li < lines.size(); li++)
        {
            std::string lt = tex::LowerStr(lines[li]);
            if (lt == "end") break;
            if (lt == "standard") { od.modeStandard = true; continue; }
            if (lt.rfind("localizer-", 0) == 0)
            {
                std::string ls = lt.substr(10);
                if (ls.rfind("vor", 0) == 0) od.localizers.push_back(0);
                else if (ls.rfind("ndb", 0) == 0) od.localizers.push_back(1);
                else if (ls.rfind("v", 0) == 0) od.localizers.push_back(2);
                else if (ls.rfind("h", 0) == 0) od.localizers.push_back(3);
                continue;
            }
            if (lt.rfind("sound", 0) == 0 && lt.size() > 5 && (unsigned char)lt[5] <= ' ')
            {
                char tmp[201] = "";
                if (std::sscanf(lines[li].c_str() + 5, " %200s", tmp) == 1) od.sounds.push_back(tmp);
                continue;
            }
            if (lt.rfind("particlesystem", 0) == 0 && lt.size() > 14 && (unsigned char)lt[14] <= ' ')
            {
                ODefParticle ps{}; char in[201] = "", tn[201] = "";
                if (std::sscanf(lines[li].c_str() + 14, " %f, %f, %f, %f, %200s %200s",
                                &ps.scale, &ps.x, &ps.y, &ps.z, in, tn) == 6)
                { ps.instanceName = in; ps.templateName = tn; od.particles.push_back(ps); }
                continue;
            }
            if (lt.rfind("playanimation", 0) == 0 && lt.size() > 13 && (unsigned char)lt[13] <= ' ')
            {
                ODefAnim an{}; char nm[201] = "";
                if (std::sscanf(lines[li].c_str() + 13, " %f, %f, %200s", &an.speedMin, &an.speedMax, nm) == 3)
                { an.name = nm; od.anims.push_back(an); }
                continue;
            }
            if (lt.rfind("drawtextonmeshtexture", 0) == 0 && lt.size() > 21 && (unsigned char)lt[21] <= ' ')
            {
                ODefTexPrint tp{}; char fn[201] = "", tx[501] = "";
                if (std::sscanf(lines[li].c_str() + 21, " %f, %f, %f, %f, %f, %f, %f, %f, %c, %d, %d, %200s %500s",
                                &tp.x, &tp.y, &tp.w, &tp.h, &tp.r, &tp.g, &tp.b, &tp.a,
                                &tp.option, &tp.fontSize, &tp.fontDpi, fn, tx) == 13)
                { tp.fontName = fn; tp.text = tx; od.texPrints.push_back(tp); }
                continue;
            }
            if (lt.rfind("spotlight", 0) == 0 && lt.size() > 9 && (unsigned char)lt[9] <= ' ')
            {
                ODefLight sl{}; sl.isSpot = true;
                if (std::sscanf(lines[li].c_str() + 9, " %f, %f, %f, %f, %f, %f, %f, %f, %f, %f, %f, %f",
                                &sl.x, &sl.y, &sl.z, &sl.dx, &sl.dy, &sl.dz,
                                &sl.r, &sl.g, &sl.b, &sl.range, &sl.innerDeg, &sl.outerDeg) == 12)
                    od.lights.push_back(sl);
                continue;
            }
            if (lt.rfind("pointlight", 0) == 0 && lt.size() > 10 && (unsigned char)lt[10] <= ' ')
            {
                ODefLight pl{}; pl.isSpot = false;
                if (std::sscanf(lines[li].c_str() + 10, " %f, %f, %f, %f, %f, %f, %f, %f, %f, %f",
                                &pl.x, &pl.y, &pl.z, &pl.dx, &pl.dy, &pl.dz,
                                &pl.r, &pl.g, &pl.b, &pl.range) == 10)
                    od.lights.push_back(pl);
                continue;
            }
            if (lt.rfind("setmeshmaterial", 0) == 0 && lt.size() > 15 && (unsigned char)lt[15] <= ' ')
            {
                od.overrideMat = tex::TrimStr(lines[li].substr(15));
                continue;
            }
            if (lt.rfind("frictionconfig", 0) == 0 && lt.size() > 14 && (unsigned char)lt[14] <= ' ')
            {
                std::string fcfg = tex::TrimStr(lines[li].substr(14));
                std::string ftxt;
                if (!fcfg.empty() && ReadMapAssetRel(e, baseDir, fcfg, ftxt))
                    ParseGroundModelsTxt(ftxt, out.gmDict);
                continue;
            }
            if ((lt.rfind("stdfriction", 0) == 0 || lt.rfind("usefriction", 0) == 0) && lt.size() > 11 && (unsigned char)lt[11] <= ' ')
            {
                std::istringstream fis(lines[li].substr(11));
                std::string gmName;
                if (fis >> gmName) curMeshGm = tex::LowerStr(gmName);
                continue;
            }
            if (lt == "beginmesh") { inMesh = true; curMeshName.clear(); curMeshGm = "concrete"; continue; }
            if (lt == "endmesh")
            {
                if (inMesh && !curMeshName.empty()) od.colMeshes.push_back({curMeshName, curMeshGm});
                inMesh = false; curMeshName.clear(); curMeshGm = "concrete";
                continue;
            }
            if (lt.rfind("mesh", 0) == 0 && lt.size() > 4 && (unsigned char)lt[4] <= ' ')
            {
                std::istringstream mis(lines[li].substr(4));
                std::string cm;
                if (mis >> cm && !cm.empty())
                {
                    if (inMesh) curMeshName = cm;
                    else od.colMeshes.push_back({cm, curMeshGm});
                }
            }
            else if (lt == "beginbox") { inBox = true; curBox = ODefColBox{}; }
            else if (lt == "endbox")
            {
                if (inBox && curBox.x0 <= curBox.x1 && curBox.y0 <= curBox.y1 && curBox.z0 <= curBox.z1 &&
                    (!curBox.virt || !curBox.eventName.empty()))
                    od.colBoxes.push_back(curBox);
                inBox = false;
            }
            else if (inBox && lt.rfind("event", 0) == 0 && lt.size() > 5 && (unsigned char)lt[5] <= ' ')
            {
                char en[201] = "", et[101] = "";
                std::sscanf(lines[li].c_str() + 5, " %200s %100s", en, et);
                curBox.eventName = en;
                std::string let = tex::LowerStr(et);
                if (let.rfind("avatar", 0) == 0) curBox.eventFilter = 1;
                else if (let.rfind("truck_wheels", 0) == 0) curBox.eventFilter = 2;
                else if (let.rfind("truck", 0) == 0) curBox.eventFilter = 3;
                else if (let.rfind("airplane", 0) == 0) curBox.eventFilter = 4;
                else if (let.rfind("boat", 0) == 0) curBox.eventFilter = 5;
                else curBox.eventFilter = 0;
            }
            else if (inBox && lt.rfind("reverb_preset", 0) == 0 && lt.size() > 13 && (unsigned char)lt[13] <= ' ')
            {
                char rp[128] = "";
                if (std::sscanf(lines[li].c_str() + 13, " %127s", rp) == 1) curBox.reverbPreset = rp;
            }
            else if (inBox && lt.rfind("boxcoords", 0) == 0)
            {
                std::string rest = lines[li].substr(9);
                for (char& c : rest) if (c == ',') c = ' ';
                std::istringstream bis(rest);
                bis >> curBox.x0 >> curBox.x1 >> curBox.y0 >> curBox.y1 >> curBox.z0 >> curBox.z1;
            }
            else if (inBox && lt.rfind("rotate", 0) == 0)
            {
                ParseVec3Str(lines[li].substr(6), curBox.rx, curBox.ry, curBox.rz);
                curBox.isRot = true;
            }
            else if (inBox && lt == "virtual")
            {
                curBox.virt = true;
            }
        }

        if (tex::LowerStr(visMesh) != "none")
        {
            od.visMeshName = visMesh;
            std::string mraw;
            ogremesh::RawMesh rm;
            if (ReadMapAssetRel(e, baseDir, visMesh, mraw) && ogremesh::ParseOgreMesh((const uint8_t*)mraw.data(), mraw.size(), rm))
                od.protoIdx = uploadRawMeshProto(rm, od.sx, od.sy, od.sz, od.overrideMat);
        }
        od.valid = (od.protoIdx >= 0 || !od.colMeshes.empty() || !od.colBoxes.empty());
        odefCache[key] = od;
        return odefCache[key].valid ? &odefCache[key] : nullptr;
    };

    struct ObjLine { std::string line; bool rotYXZ; };
    struct RawTobjCp { int num; float x, y, z; };
    std::map<std::string, std::vector<RawTobjCp>> tobjRaces;
    struct TreeSpec { float yaw0, yaw1, sc0, sc1, hd, grid; std::string mesh, cmap, dens, col; };
    struct GrassSpec {
        int range = 80;
        float swaySpeed = 0, swayLen = 0, swayDist = 0, density = 1.0f;
        float minX = 0.5f, minY = 0.5f, maxX = 1.5f, maxY = 1.5f;
        int fadeTech = 0; float minH = -1000.0f, maxH = 10000.0f; int tech = 0;
        std::string mat, cmap, dens;
    };
    struct GridSpec { float x = 0, y = 0, z = 0; };
    std::vector<ObjLine> allObjs;
    std::vector<ProcRoadObj> procRoads;
    std::vector<TreeSpec> trees;
    std::vector<GrassSpec> grasses;
    std::vector<GridSpec> grids;

    auto roadTypeFromStr = [](const std::string& s) -> int {
        std::string l = tex::LowerStr(s);
        if (l == "flat" || l == "road") return 1;
        if (l == "left" || l == "roadborderleft") return 2;
        if (l == "right" || l == "roadborderright") return 3;
        if (l == "both" || l == "roadborderboth") return 4;
        if (l == "bridge" || l == "bridge_no_pillars" || l == "roadbridge" || l == "roadbridgenopillar") return 5;
        if (l == "monorail" || l == "monorail2") return 6;
        return 0;
    };

    for (const std::string& tf : tobjFiles)
    {
        std::string tobjTxt;
        if (!ReadMapAssetRel(e, baseDir, tf, tobjTxt)) continue;
        std::istringstream tiss(tobjTxt);
        std::string line;
        bool inProcRoad = false, rotYXZ = false;
        ProcRoadObj curProc;
        ProcRoadObj legacyRoad;
        mini::V3 lastLegPos{1e9f, 1e9f, 1e9f};
        float lrx=0, lry=0, lrz=0; int legBlocks=0;

        auto flushLegacy = [&]() {
            if (legBlocks > 0 && !legacyRoad.pts.empty())
            {
                ogremesh::M3 rm = CalcTobjRotM3(lrx, lry, lrz, rotYXZ);
                ProcRoadPt endPt;
                endPt.pos = lastLegPos + rm.mul({10.0f, 0.0f, 0.9f});
                endPt.rot = rm; endPt.type = 1; endPt.width = 8.0f; endPt.bwidth = 1.4f; endPt.bheight = 0.2f;
                legacyRoad.pts.push_back(endPt);
                procRoads.push_back(std::move(legacyRoad));
            }
            legacyRoad = ProcRoadObj();
            legBlocks = 0;
        };

        while (std::getline(tiss, line))
        {
            std::string t = tex::TrimStr(line);
            if (t.empty() || t[0] == '/' || t[0] == ';') continue;
            std::string lt = tex::LowerStr(t);
            if (lt == "end") break;
            if (lt.rfind("rot_yxz", 0) == 0) { rotYXZ = true; continue; }
            if (lt.rfind("begin_procedural_roads", 0) == 0) { inProcRoad = true; curProc = ProcRoadObj(); continue; }
            if (lt.rfind("end_procedural_roads", 0) == 0)
            {
                if (inProcRoad && curProc.pts.size() >= 2) procRoads.push_back(std::move(curProc));
                inProcRoad = false;
                continue;
            }
            if (inProcRoad)
            {
                if (lt.rfind("smoothing_num_splits", 0) == 0) continue;
                if (lt.rfind("custom_groundmodel", 0) == 0 && lt.size() > 18 && (unsigned char)lt[18] <= ' ')
                {
                    std::istringstream gis(t.substr(18));
                    gis >> curProc.customGroundModel;
                    continue;
                }
                if (lt.rfind("collision_enabled", 0) == 0)
                {
                    std::string v = tex::LowerStr(tex::TrimStr(t.substr(17)));
                    curProc.collision = (v == "1" || v == "true" || v == "yes");
                    continue;
                }
                if (lt.rfind("custom_material", 0) == 0)
                {
                    curProc.customMat = tex::TrimStr(t.substr(15));
                    continue;
                }
                auto cols = SplitCSV(t);
                if (cols.size() >= 10)
                {
                    ProcRoadPt rp;
                    rp.pos = {(float)std::atof(cols[0].c_str()), (float)std::atof(cols[1].c_str()), (float)std::atof(cols[2].c_str())};
                    rp.rot = CalcTobjRotM3((float)std::atof(cols[3].c_str()), (float)std::atof(cols[4].c_str()), (float)std::atof(cols[5].c_str()), rotYXZ);
                    rp.width = (float)std::atof(cols[6].c_str());
                    rp.bwidth = (float)std::atof(cols[7].c_str());
                    rp.bheight = (float)std::atof(cols[8].c_str());
                    std::string rtype; std::istringstream ris(cols[9]); ris >> rtype;
                    rp.type = roadTypeFromStr(rtype);
                    rp.pillar = (tex::LowerStr(rtype) == "bridge_no_pillars" || tex::LowerStr(rtype) == "monorail2") ? 0 : 1;
                    curProc.pts.push_back(rp);
                }
                continue;
            }
            if (lt.rfind("collision-tris", 0) == 0 || lt.rfind("set_default_rendering_distance", 0) == 0) continue;
            if (lt.rfind("grid", 0) == 0 && lt.size() > 4 && (unsigned char)lt[4] <= ' ')
            {
                GridSpec gs{};
                ParseVec3Str(t.substr(4), gs.x, gs.y, gs.z);
                grids.push_back(gs);
                continue;
            }
            if (lt.rfind("grass2", 0) == 0 && lt.size() > 6 && (unsigned char)lt[6] <= ' ')
            {
                GrassSpec g{}; char m[201]="", cm[201]="", dm[201]="";
                if (std::sscanf(t.c_str() + 6, " %d, %f, %f, %f, %f, %f, %f, %f, %f, %d, %f, %f, %d, %200s %200s %200s",
                                &g.range, &g.swaySpeed, &g.swayLen, &g.swayDist, &g.density,
                                &g.minX, &g.minY, &g.maxX, &g.maxY, &g.fadeTech, &g.minH, &g.maxH, &g.tech, m, cm, dm) >= 14)
                { g.mat = m; g.cmap = cm; g.dens = dm; grasses.push_back(g); }
                continue;
            }
            if (lt.rfind("grass", 0) == 0 && lt.size() > 5 && (unsigned char)lt[5] <= ' ')
            {
                GrassSpec g{}; char m[201]="", cm[201]="", dm[201]="";
                if (std::sscanf(t.c_str() + 5, " %d, %f, %f, %f, %f, %f, %f, %f, %f, %d, %f, %f, %200s %200s %200s",
                                &g.range, &g.swaySpeed, &g.swayLen, &g.swayDist, &g.density,
                                &g.minX, &g.minY, &g.maxX, &g.maxY, &g.fadeTech, &g.minH, &g.maxH, m, cm, dm) >= 13)
                { g.mat = m; g.cmap = cm; g.dens = dm; grasses.push_back(g); }
                continue;
            }
            if (lt.rfind("trees", 0) == 0 && lt.size() > 5 && (unsigned char)lt[5] <= ' ')
            {
                auto cols = SplitCSV(t.substr(5));
                if (cols.size() >= 8)
                {
                    TreeSpec ts;
                    ts.yaw0 = (float)std::atof(cols[0].c_str()); ts.yaw1 = (float)std::atof(cols[1].c_str());
                    ts.sc0 = (float)std::atof(cols[2].c_str());  ts.sc1 = (float)std::atof(cols[3].c_str());
                    ts.hd = (float)std::atof(cols[4].c_str());
                    std::istringstream sis(cols[7]);
                    sis >> ts.mesh >> ts.cmap >> ts.dens >> ts.grid >> ts.col;
                    trees.push_back(ts);
                }
                continue;
            }

            auto cols = SplitCSV(t);
            if (cols.size() >= 7)
            {
                std::string objName, objType;
                std::istringstream ois(cols[6]);
                ois >> objName >> objType;
                std::string lon = tex::LowerStr(objName);
                if (lon == "truck" || lon == "truck2" || lon == "load" || lon == "machine" || lon == "boat")
                {
                    if (!objType.empty())
                    {
                        PredefinedActor pa;
                        pa.type = (lon == "truck") ? 0 : (lon == "truck2") ? 1 : (lon == "load") ? 2 : (lon == "machine") ? 3 : 4;
                        pa.x = (float)std::atof(cols[0].c_str());
                        pa.y = (float)std::atof(cols[1].c_str());
                        pa.z = (float)std::atof(cols[2].c_str());
                        float rx = (float)std::atof(cols[3].c_str()), ry = (float)std::atof(cols[4].c_str()), rz = (float)std::atof(cols[5].c_str());
                        ogremesh::M3 rm = CalcTobjRotM3(rx, ry, rz, rotYXZ);
                        // Extract yaw in degrees (RoR forward = -X)
                        pa.yawDeg = std::atan2(rm.c0.z, rm.c0.x) * 57.2957795f;
                        pa.filename = objType;
                        out.predefinedActors.push_back(pa);
                    }
                    continue;
                }
                if (lon == "road" || lon == "roadborderleft" || lon == "roadborderright" ||
                    lon == "roadborderboth" || lon == "roadbridge" || lon == "roadbridgenopillar")
                {
                    mini::V3 p{(float)std::atof(cols[0].c_str()), (float)std::atof(cols[1].c_str()), (float)std::atof(cols[2].c_str())};
                    float rx = (float)std::atof(cols[3].c_str()), ry = (float)std::atof(cols[4].c_str()), rz = (float)std::atof(cols[5].c_str());
                    mini::V3 d = p - lastLegPos;
                    if (legBlocks > 0 && std::sqrt(mini::dot(d, d)) > 20.0f) flushLegacy();
                    ProcRoadPt rp;
                    rp.pos = p; rp.rot = CalcTobjRotM3(rx, ry, rz, rotYXZ);
                    rp.width = 8.0f; rp.bwidth = 1.4f; rp.bheight = 0.2f;
                    rp.type = (lon == "road") ? 1 : 0;
                    rp.pillar = (lon == "roadbridgenopillar") ? 0 : 1;
                    legacyRoad.pts.push_back(rp);
                    lastLegPos = p; lrx = rx; lry = ry; lrz = rz; legBlocks++;
                    continue;
                }
            }
            allObjs.push_back({t, rotYXZ});
        }
        flushLegacy();
    }

    auto spawnOneInst = [&](const ODefData* od, float ox, float oy, float oz, float rx, float ry, float rz, bool /*rotYXZ*/, const std::string& instName = "") {
        // Original TerrainObjectManager::LoadTerrainObject always uses XYZ Euler (rot_yxz only affects roads/actors).
        ogremesh::M3 objRot = ogremesh::EulerDegXYZ(rx, ry, rz);
        ogremesh::M3 rotM = od->modeStandard ? objRot : ogremesh::MulM3(objRot, ogremesh::EulerDegXYZ(-90.0f, 0.0f, 0.0f));
        mini::V3 c0 = rotM.c0 * od->sx, c1 = rotM.c1 * od->sy, c2 = rotM.c2 * od->sz;

        int spawnedInstIdx = -1;
        if (od->protoIdx >= 0)
        {
            StaticObjectInst inst;
            inst.protoIdx = od->protoIdx;
            inst.boundR = out.protos[od->protoIdx].boundRadius;
            mini::V3 lc = out.protos[od->protoIdx].localCenter;
            mini::V3 wc = c0 * lc.x + c1 * lc.y + c2 * lc.z + mini::V3{ox, oy, oz};
            inst.cx = wc.x; inst.cy = wc.y; inst.cz = wc.z;
            inst.modelMat[0]  = c0.x; inst.modelMat[1]  = c0.y; inst.modelMat[2]  = c0.z; inst.modelMat[3]  = 0;
            inst.modelMat[4]  = c1.x; inst.modelMat[5]  = c1.y; inst.modelMat[6]  = c1.z; inst.modelMat[7]  = 0;
            inst.modelMat[8]  = c2.x; inst.modelMat[9]  = c2.y; inst.modelMat[10] = c2.z; inst.modelMat[11] = 0;
            inst.modelMat[12] = ox;   inst.modelMat[13] = oy;   inst.modelMat[14] = oz;   inst.modelMat[15] = 1;
            spawnedInstIdx = (int)out.objects.size();
            out.objects.push_back(inst);
        }
        // Export ODef effects (matches TerrainObjectManager.cpp)
        for (const auto& ol : od->lights)
        {
            mini::V3 wp = c0 * ol.x + c1 * ol.y + c2 * ol.z + mini::V3{ox, oy, oz};
            mini::V3 wd = mini::norm(rotM.mul({ol.dx, ol.dy, ol.dz}));
            out.lights.push_back({ol.isSpot, wp.x, wp.y, wp.z, wd.x, wd.y, wd.z, ol.r, ol.g, ol.b, ol.range, ol.innerDeg, ol.outerDeg});
        }
        for (const auto& op : od->particles)
        {
            mini::V3 wp = c0 * op.x + c1 * op.y + c2 * op.z + mini::V3{ox, oy, oz};
            out.emitters.push_back({wp.x, wp.y, wp.z, op.scale, instName.empty() ? op.instanceName : instName, op.templateName});
        }
        for (const auto& sn : od->sounds)
            out.objSounds.push_back({ox, oy, oz, sn});
        for (int lt : od->localizers)
        {
            mini::V3 fw = objRot.mul({0, 0, 1});
            out.localizers.push_back({lt, ox, oy, oz, fw.x, fw.y, fw.z});
        }
        if (!od->anims.empty() && spawnedInstIdx >= 0 && out.skelAnims.size() < 12 && !od->visMeshName.empty())
        {
            size_t dp = od->visMeshName.find_last_of('.');
            std::string skName = (dp != std::string::npos ? od->visMeshName.substr(0, dp) : od->visMeshName) + ".skeleton";
            std::string mraw, sraw;
            if (ReadMapAssetRel(e, baseDir, od->visMeshName, mraw) && ReadMapAssetRel(e, baseDir, skName, sraw))
            {
                TerrainSkelAnim tsa;
                if (tsa.model.loadMesh((const uint8_t*)mraw.data(), mraw.size()) &&
                    tsa.model.loadSkeleton((const uint8_t*)sraw.data(), sraw.size()) &&
                    tsa.model.loaded && !tsa.model.bones.empty() && !tsa.model.anims.empty())
                {
                    const auto& an = od->anims[0];
                    tsa.animIdx = tsa.model.findAnim(an.name.c_str());
                    if (tsa.animIdx < 0) tsa.animIdx = 0;
                    tsa.speed = (an.speedMin != an.speedMax) ? ((an.speedMin + an.speedMax) * 0.5f) : an.speedMin;
                    const auto& inst = out.objects[spawnedInstIdx];
                    tsa.cx = inst.cx; tsa.cy = inst.cy; tsa.cz = inst.cz; tsa.boundR = inst.boundR;
                    std::memcpy(tsa.modelMat, inst.modelMat, sizeof(tsa.modelMat));
                    if (od->protoIdx >= 0 && !out.protos[od->protoIdx].subs.empty())
                    {
                        const auto& sub0 = out.protos[od->protoIdx].subs[0];
                        tsa.texIdx = sub0.texIdx; tsa.cr = sub0.cr; tsa.cg = sub0.cg; tsa.cb = sub0.cb; tsa.ca = sub0.ca;
                        tsa.doubleSided = sub0.doubleSided; tsa.alphaTest = sub0.alphaTest;
                    }
                    out.skelAnims.push_back(std::move(tsa));
                    out.objects.pop_back(); // replaced by skinned animated instance
                    spawnedInstIdx = -1;
                }
            }
        }
        for (const auto& an : od->anims)
            if (spawnedInstIdx >= 0) out.anims.push_back({spawnedInstIdx, an.speedMin, an.speedMax, an.name});
        for (const auto& tp : od->texPrints)
            if (spawnedInstIdx >= 0) out.texPrints.push_back({spawnedInstIdx, tp.x, tp.y, tp.w, tp.h, tp.r, tp.g, tp.b, tp.a, tp.option, tp.fontSize, tp.fontDpi, tp.fontName, tp.text == "{{argument1}}" ? instName : tp.text});

        for (const ODefColMesh& cme : od->colMeshes)
        {
            const ogremesh::RawMesh* cm = getColMesh(cme.name);
            if (cm && out.field.colTris.size() < 1200000)
            {
                uint8_t gmIdx = EnsureFieldGroundModel(out, cme.groundModel, "concrete");
                for (const auto& sm : cm->subs)
                {
                    for (size_t k = 0; k + 2 < sm.indices.size(); k += 3)
                    {
                        const auto& v0 = sm.verts[sm.indices[k + 0]];
                        const auto& v1 = sm.verts[sm.indices[k + 1]];
                        const auto& v2 = sm.verts[sm.indices[k + 2]];
                        mini::V3 p0 = c0 * v0.x + c1 * v0.y + c2 * v0.z + mini::V3{ox, oy, oz};
                        mini::V3 p1 = c0 * v1.x + c1 * v1.y + c2 * v1.z + mini::V3{ox, oy, oz};
                        mini::V3 p2 = c0 * v2.x + c1 * v2.y + c2 * v2.z + mini::V3{ox, oy, oz};
                        PushColTriangle(out.field, p0, p1, p2, gmIdx);
                    }
                }
            }
        }
        // Original Collisions::addCollisionBox: scale first, self-rotate XYZ around selfcenter, then global objRot (NO pitch(-90)!).
        uint8_t boxGmIdx = EnsureFieldGroundModel(out, "concrete", "concrete");
        for (const auto& bx : od->colBoxes)
        {
            mini::V3 relo{bx.x0 * od->sx, bx.y0 * od->sy, bx.z0 * od->sz};
            mini::V3 rehi{bx.x1 * od->sx, bx.y1 * od->sy, bx.z1 * od->sz};
            mini::V3 selfC = (relo + rehi) * 0.5f;
            ogremesh::M3 bRot = ogremesh::EulerDegXYZ(bx.rx, bx.ry, bx.rz);
            auto xf = [&](float x, float y, float z) {
                mini::V3 lp{x * od->sx, y * od->sy, z * od->sz};
                if (bx.isRot) lp = bRot.mul(lp - selfC) + selfC;
                return objRot.mul(lp) + mini::V3{ox, oy, oz};
            };
            mini::V3 v000 = xf(bx.x0, bx.y0, bx.z0), v100 = xf(bx.x1, bx.y0, bx.z0);
            if (!bx.eventName.empty())
            {
                TerrainEventBox eb;
                eb.eventName = bx.eventName; eb.instanceName = instName; eb.reverbPreset = bx.reverbPreset;
                eb.filter = bx.eventFilter; eb.virt = bx.virt;
                eb.x = ox; eb.y = oy; eb.z = oz;
                eb.minX = relo.x; eb.maxX = rehi.x; eb.minY = relo.y; eb.maxY = rehi.y; eb.minZ = relo.z; eb.maxZ = rehi.z;
                out.eventBoxes.push_back(eb);
            }
            if (bx.virt) continue;
            mini::V3 v010 = xf(bx.x0, bx.y1, bx.z0), v110 = xf(bx.x1, bx.y1, bx.z0);
            mini::V3 v001 = xf(bx.x0, bx.y0, bx.z1), v101 = xf(bx.x1, bx.y0, bx.z1);
            mini::V3 v011 = xf(bx.x0, bx.y1, bx.z1), v111 = xf(bx.x1, bx.y1, bx.z1);
            PushColTriangle(out.field, v010, v011, v111, boxGmIdx); PushColTriangle(out.field, v010, v111, v110, boxGmIdx);
            PushColTriangle(out.field, v000, v101, v001, boxGmIdx); PushColTriangle(out.field, v000, v100, v101, boxGmIdx);
            PushColTriangle(out.field, v001, v101, v111, boxGmIdx); PushColTriangle(out.field, v001, v111, v011, boxGmIdx);
            PushColTriangle(out.field, v100, v000, v010, boxGmIdx); PushColTriangle(out.field, v100, v010, v110, boxGmIdx);
            PushColTriangle(out.field, v101, v100, v110, boxGmIdx); PushColTriangle(out.field, v101, v110, v111, boxGmIdx);
            PushColTriangle(out.field, v000, v001, v011, boxGmIdx); PushColTriangle(out.field, v000, v011, v010, boxGmIdx);
        }
    };

    for (size_t li = 0; li < allObjs.size(); li++)
    {
        if (progress && !allObjs.empty())
            *progress = 20 + (int)((li * 60) / allObjs.size());

        auto cols = SplitCSV(allObjs[li].line);
        if (cols.size() < 7) continue;
        float ox = (float)std::atof(cols[0].c_str());
        float oy = (float)std::atof(cols[1].c_str());
        float oz = (float)std::atof(cols[2].c_str());
        float rx = (float)std::atof(cols[3].c_str());
        float ry = (float)std::atof(cols[4].c_str());
        float rz = (float)std::atof(cols[5].c_str());

        std::string objName, objType, objInst;
        std::istringstream ois(cols[6]);
        ois >> objName >> objType >> objInst;
        if (objName.empty()) continue;
        {
            std::string lo = tex::LowerStr(objInst);
            if (lo.rfind("checkpoint|", 0) == 0) {
                std::istringstream cps(lo.substr(11)); std::string sRid, sCid, sAlt;
                if (std::getline(cps, sRid, '|') && std::getline(cps, sCid, '|')) {
                    std::getline(cps, sAlt, '|');
                    int cid = std::atoi(sCid.c_str()), alt = sAlt.empty() ? 0 : std::atoi(sAlt.c_str());
                    if (!sRid.empty() && alt == 0) tobjRaces[sRid].push_back({cid, ox, oy, oz});
                }
            }
        }

        const ODefData* od = getODef(objName);
        if (!od) continue;

        if (tex::LowerStr(objType) == "grid")
        {
            for (int gx = 0; gx < 500; gx += 50)
                for (int gz = 0; gz < 500; gz += 50)
                    spawnOneInst(od, ox + gx, oy, oz + gz, rx, ry, rz, allObjs[li].rotYXZ);
        }
        else
        {
            spawnOneInst(od, ox, oy, oz, rx, ry, rz, allObjs[li].rotYXZ, objInst);
        }
    }

    for (auto& kv : tobjRaces) {
        if (kv.second.size() < 2) continue;
        std::sort(kv.second.begin(), kv.second.end(), [](const RawTobjCp& a, const RawTobjCp& b){ return a.num < b.num; });
        RaceDef rd; rd.name = "Race " + kv.first;
        for (const auto& c : kv.second) rd.checkpoints.push_back({c.x, c.y, c.z});
        out.races.push_back(std::move(rd));
    }
    if (progress) *progress = 82;
    BuildProceduralRoadsCPU(e, baseDir, out, mats, texMap, procRoads);

    int totalTreesPlaced = 0;
    for (const TreeSpec& ts : trees)
    {
        if (totalTreesPlaced >= 1200 || ts.mesh.empty() || ts.dens.empty() || tex::LowerStr(ts.dens) == "none") continue;
        std::string mraw, dbytes;
        ogremesh::RawMesh rm;
        if (!ReadMapAssetRel(e, baseDir, ts.mesh, mraw) || !ogremesh::ParseOgreMesh((const uint8_t*)mraw.data(), mraw.size(), rm)) continue;
        int dw = 0, dh = 0; bool da = false; std::vector<uint8_t> drgba;
        if (!ReadMapAssetRel(e, baseDir, ts.dens, dbytes) || !tex::DecodeImage(dbytes.data(), dbytes.size(), dw, dh, da, drgba)) continue;

        float scMid = std::max(0.1f, (ts.sc0 + ts.sc1) * 0.5f);
        int pIdx = uploadRawMeshProto(rm, scMid, scMid, scMid);
        int cw = 0, ch = 0; bool ca = false; std::vector<uint8_t> crgba;
        bool hasCmap = false;
        if (!ts.cmap.empty() && tex::LowerStr(ts.cmap) != "none")
        {
            std::string cbytes;
            if (ReadMapAssetRel(e, baseDir, ts.cmap, cbytes) && tex::DecodeImage(cbytes.data(), cbytes.size(), cw, ch, ca, crgba) && cw > 0 && ch > 0)
                hasCmap = true;
        }
        const ogremesh::RawMesh* treeCol = (!ts.col.empty() && tex::LowerStr(ts.col) != "none") ? getColMesh(ts.col) : nullptr;
        uint8_t treeGmIdx = EnsureFieldGroundModel(out, "concrete", "concrete");
        bool gridMode = (ts.grid > 0.0f);
        float step = gridMode ? ts.grid : ((ts.grid < 0.0f) ? -ts.grid : 10.0f);
        float minStep = std::sqrt(std::max(1.0f, out.field.worldX * out.field.worldZ) / 900.0f);
        if (step < minStep) step = minStep;

        uint32_t rng = 9876543u;
        auto frand = [&]() { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) / 16777216.0f; };
        auto placeTree = [&](float nx, float nz, float yaw, float sc) {
            float ny = 0; mini::V3 gn;
            out.field.sample(nx, nz, ny, gn);
            ogremesh::M3 rm3 = ogremesh::EulerDegXYZ(0.0f, yaw, 0.0f);
            mini::V3 c0 = rm3.c0 * sc, c1 = rm3.c1 * sc, c2 = rm3.c2 * sc;
            mini::V3 lc = out.protos[pIdx].localCenter;
            mini::V3 wc = c0 * lc.x + c1 * lc.y + c2 * lc.z + mini::V3{nx, ny, nz};
            StaticObjectInst inst;
            inst.protoIdx = pIdx;
            inst.cx = wc.x; inst.cy = wc.y; inst.cz = wc.z;
            inst.boundR = out.protos[pIdx].boundRadius * (sc / scMid);
            if (hasCmap)
            {
                int cx = std::max(0, std::min(cw - 1, (int)(nx / std::max(1.0f, out.field.worldX) * cw)));
                int cz = std::max(0, std::min(ch - 1, (int)(nz / std::max(1.0f, out.field.worldZ) * ch)));
                const uint8_t* cp = &crgba[(size_t)(cz * cw + cx) * 4];
                inst.tintR = cp[0] / 255.0f; inst.tintG = cp[1] / 255.0f; inst.tintB = cp[2] / 255.0f;
            }
            inst.modelMat[0]  = c0.x; inst.modelMat[1]  = c0.y; inst.modelMat[2]  = c0.z; inst.modelMat[3]  = 0;
            inst.modelMat[4]  = c1.x; inst.modelMat[5]  = c1.y; inst.modelMat[6]  = c1.z; inst.modelMat[7]  = 0;
            inst.modelMat[8]  = c2.x; inst.modelMat[9]  = c2.y; inst.modelMat[10] = c2.z; inst.modelMat[11] = 0;
            inst.modelMat[12] = nx;   inst.modelMat[13] = ny;   inst.modelMat[14] = nz;   inst.modelMat[15] = 1;
            out.objects.push_back(inst);
            if (treeCol && out.field.colTris.size() < 1200000)
            {
                float csc = gridMode ? (sc * 0.1f) : sc;
                mini::V3 cc0 = rm3.c0 * csc, cc1 = rm3.c1 * csc, cc2 = rm3.c2 * csc;
                for (const auto& sm : treeCol->subs)
                    for (size_t k = 0; k + 2 < sm.indices.size(); k += 3)
                    {
                        const auto& v0 = sm.verts[sm.indices[k + 0]];
                        const auto& v1 = sm.verts[sm.indices[k + 1]];
                        const auto& v2 = sm.verts[sm.indices[k + 2]];
                        PushColTriangle(out.field,
                            cc0 * v0.x + cc1 * v0.y + cc2 * v0.z + mini::V3{nx, ny, nz},
                            cc0 * v1.x + cc1 * v1.y + cc2 * v1.z + mini::V3{nx, ny, nz},
                            cc0 * v2.x + cc1 * v2.y + cc2 * v2.z + mini::V3{nx, ny, nz}, treeGmIdx);
                    }
            }
            totalTreesPlaced++;
        };

        for (float x = 0; x < out.field.worldX && totalTreesPlaced < 1200; x += step)
        {
            for (float z = 0; z < out.field.worldZ && totalTreesPlaced < 1200; z += step)
            {
                int px = std::max(0, std::min(dw - 1, (int)(x / std::max(1.0f, out.field.worldX) * dw)));
                int py = std::max(0, std::min(dh - 1, (int)(z / std::max(1.0f, out.field.worldZ) * dh)));
                float dens = drgba[(size_t)(py * dw + px) * 4] / 255.0f;
                if (gridMode)
                {
                    if (dens < 0.8f) continue;
                    placeTree(x + step * 0.5f, z + step * 0.5f, ts.yaw0 + frand() * (ts.yaw1 - ts.yaw0), std::max(0.1f, ts.sc0 + frand() * (ts.sc1 - ts.sc0)));
                }
                else
                {
                    float hd = (ts.hd < 0.0f) ? (frand() * (-ts.hd)) : (ts.hd > 0.0f ? ts.hd : 1.0f);
                    int num = std::min(4, (int)(hd * dens));
                    for (int k = 0; k < num && totalTreesPlaced < 1200; k++)
                        placeTree(x + frand() * step, z + frand() * step, ts.yaw0 + frand() * (ts.yaw1 - ts.yaw0), std::max(0.1f, ts.sc0 + frand() * (ts.sc1 - ts.sc0)));
                }
            }
        }
    }

    // Reference grids from TObj 'grid X, Y, Z' (matches GenerateGridAndPutToScene in TerrainObjectManager.cpp)
    for (const GridSpec& gs : grids)
    {
        PreparedTerrain::Proto gp;
        gp.localCenter = {0, 0.05f, 0}; gp.boundRadius = 36.0f;
        PreparedTerrain::Sub sub;
        sub.texIdx = -1; sub.doubleSided = true; sub.vertexColor = true;
        auto pushStrip = [&](float x0, float z0, float x1, float z1, float hw, float r, float g, float b) {
            float dx = x1 - x0, dz = z1 - z0, l = std::sqrt(dx * dx + dz * dz);
            if (l < 1e-4f) return;
            float nx = -dz / l * hw, nz = dx / l * hw, y = 0.05f;
            uint16_t base = (uint16_t)(sub.vbuf.size() / 12);
            float pts[4][2] = {{x0 - nx, z0 - nz}, {x0 + nx, z0 + nz}, {x1 + nx, z1 + nz}, {x1 - nx, z1 - nz}};
            for (int k = 0; k < 4; k++)
            {
                sub.vbuf.push_back(pts[k][0]); sub.vbuf.push_back(y); sub.vbuf.push_back(pts[k][1]);
                sub.vbuf.push_back(0); sub.vbuf.push_back(1); sub.vbuf.push_back(0);
                sub.vbuf.push_back(0); sub.vbuf.push_back(0);
                sub.vbuf.push_back(r); sub.vbuf.push_back(g); sub.vbuf.push_back(b); sub.vbuf.push_back(1);
            }
            sub.ibuf.push_back(base); sub.ibuf.push_back(base + 1); sub.ibuf.push_back(base + 2);
            sub.ibuf.push_back(base); sub.ibuf.push_back(base + 2); sub.ibuf.push_back(base + 3);
        };
        const float half = 25.0f;
        for (int i = 0; i <= 50; i++)
        {
            float c = -half + (float)i;
            bool mid = (i == 25);
            pushStrip(-half, c, half, c, mid ? 0.08f : 0.03f, mid ? 1.0f : 0.25f, mid ? 0.1f : 0.25f, mid ? 0.1f : 0.25f);
            pushStrip(c, -half, c, half, mid ? 0.08f : 0.03f, mid ? 0.1f : 0.25f, mid ? 0.1f : 0.25f, mid ? 1.0f : 0.25f);
        }
        gp.subs.push_back(std::move(sub));
        int pIdx = (int)out.protos.size();
        out.protos.push_back(std::move(gp));
        StaticObjectInst inst;
        inst.protoIdx = pIdx; inst.cx = gs.x; inst.cy = gs.y + 0.05f; inst.cz = gs.z; inst.boundR = 36.0f;
        std::memset(inst.modelMat, 0, sizeof(inst.modelMat));
        inst.modelMat[0] = inst.modelMat[5] = inst.modelMat[10] = inst.modelMat[15] = 1.0f;
        inst.modelMat[12] = gs.x; inst.modelMat[13] = gs.y; inst.modelMat[14] = gs.z;
        out.objects.push_back(inst);
    }

    // Chunked grass / grass2 cross-quads (matches TObj GrassSpec, no collisions, mobile-friendly cap)
    int totalGrassPlaced = 0;
    const int kMaxGrassTotal = 6000;
    for (const GrassSpec& gs : grasses)
    {
        if (totalGrassPlaced >= kMaxGrassTotal || gs.mat.empty()) continue;
        bool at=false, tr=false, db=false, vc=false; float su=0, sv=0, cr=1, cg=1, cb=1, ca=1;
        int texIdx = ResolveMapMaterialCPU(e, baseDir, out, mats, texMap, gs.mat, {}, at, tr, db, vc, su, sv, cr, cg, cb, ca);
        if (texIdx < 0) continue;
        int dw = 0, dh = 0; bool da = false; std::vector<uint8_t> drgba;
        bool hasDens = false;
        if (!gs.dens.empty() && tex::LowerStr(gs.dens) != "none")
        {
            std::string b;
            if (ReadMapAssetRel(e, baseDir, gs.dens, b) && tex::DecodeImage(b.data(), b.size(), dw, dh, da, drgba) && dw > 0 && dh > 0)
                hasDens = true;
        }
        int cw = 0, ch = 0; bool ca2 = false; std::vector<uint8_t> crgba;
        bool hasCol = false;
        if (!gs.cmap.empty() && tex::LowerStr(gs.cmap) != "none")
        {
            std::string b;
            if (ReadMapAssetRel(e, baseDir, gs.cmap, b) && tex::DecodeImage(b.data(), b.size(), cw, ch, ca2, crgba) && cw > 0 && ch > 0)
                hasCol = true;
        }
        float step = std::max(3.0f, std::sqrt(std::max(1.0f, out.field.worldX * out.field.worldZ) / 3500.0f));
        const float chunkSz = 100.0f;
        struct ChunkBuf { float minX=1e9f, minY=1e9f, minZ=1e9f, maxX=-1e9f, maxY=-1e9f, maxZ=-1e9f; std::vector<float> vbuf; std::vector<uint16_t> ibuf; };
        std::map<std::pair<int,int>, ChunkBuf> chunks;
        uint32_t rng = 1357911u;
        auto frand = [&]() { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) / 16777216.0f; };
        for (float x = 0; x < out.field.worldX && totalGrassPlaced < kMaxGrassTotal; x += step)
        {
            for (float z = 0; z < out.field.worldZ && totalGrassPlaced < kMaxGrassTotal; z += step)
            {
                if (hasDens)
                {
                    int px = std::max(0, std::min(dw - 1, (int)(x / std::max(1.0f, out.field.worldX) * dw)));
                    int pz = std::max(0, std::min(dh - 1, (int)(z / std::max(1.0f, out.field.worldZ) * dh)));
                    if (drgba[(size_t)(pz * dw + px) * 4] < 96) continue;
                }
                float gx = x + (frand() - 0.5f) * step * 0.8f;
                float gz = z + (frand() - 0.5f) * step * 0.8f;
                float gy = 0; mini::V3 gn; out.field.sample(gx, gz, gy, gn);
                if (gy < gs.minH || gy > gs.maxH) continue;
                if (out.field.hasWater && gy < out.field.waterY) continue;
                float gw = std::max(0.2f, gs.minX + frand() * (gs.maxX - gs.minX));
                float gh = std::max(0.2f, gs.minY + frand() * (gs.maxY - gs.minY));
                float r = cr, g = cg, b = cb;
                if (hasCol)
                {
                    int cx = std::max(0, std::min(cw - 1, (int)(gx / std::max(1.0f, out.field.worldX) * cw)));
                    int cz = std::max(0, std::min(ch - 1, (int)(gz / std::max(1.0f, out.field.worldZ) * ch)));
                    const uint8_t* cp = &crgba[(size_t)(cz * cw + cx) * 4];
                    r *= cp[0] / 255.0f; g *= cp[1] / 255.0f; b *= cp[2] / 255.0f;
                }
                auto& cbk = chunks[{(int)(gx / chunkSz), (int)(gz / chunkSz)}];
                if (cbk.vbuf.size() / 12 + 8 > 60000) continue;
                float yaw = frand() * 3.14159265f;
                for (int q = 0; q < 2; q++)
                {
                    float a = yaw + q * 1.5707963f;
                    float dx = std::cos(a) * gw * 0.5f, dz = std::sin(a) * gw * 0.5f;
                    uint16_t base = (uint16_t)(cbk.vbuf.size() / 12);
                    float vp[4][5] = {
                        {gx - dx, gy,      gz - dz, 0.0f, 1.0f},
                        {gx + dx, gy,      gz + dz, 1.0f, 1.0f},
                        {gx + dx, gy + gh, gz + dz, 1.0f, 0.0f},
                        {gx - dx, gy + gh, gz - dz, 0.0f, 0.0f}
                    };
                    for (int k = 0; k < 4; k++)
                    {
                        cbk.vbuf.push_back(vp[k][0]); cbk.vbuf.push_back(vp[k][1]); cbk.vbuf.push_back(vp[k][2]);
                        cbk.vbuf.push_back(0); cbk.vbuf.push_back(1); cbk.vbuf.push_back(0);
                        cbk.vbuf.push_back(vp[k][3]); cbk.vbuf.push_back(vp[k][4]);
                        cbk.vbuf.push_back(r); cbk.vbuf.push_back(g); cbk.vbuf.push_back(b); cbk.vbuf.push_back(1.0f);
                        cbk.minX = std::fmin(cbk.minX, vp[k][0]); cbk.maxX = std::fmax(cbk.maxX, vp[k][0]);
                        cbk.minY = std::fmin(cbk.minY, vp[k][1]); cbk.maxY = std::fmax(cbk.maxY, vp[k][1]);
                        cbk.minZ = std::fmin(cbk.minZ, vp[k][2]); cbk.maxZ = std::fmax(cbk.maxZ, vp[k][2]);
                    }
                    cbk.ibuf.push_back(base); cbk.ibuf.push_back(base + 1); cbk.ibuf.push_back(base + 2);
                    cbk.ibuf.push_back(base); cbk.ibuf.push_back(base + 2); cbk.ibuf.push_back(base + 3);
                }
                totalGrassPlaced++;
            }
        }
        for (auto& kv : chunks)
        {
            if (kv.second.ibuf.empty()) continue;
            PreparedTerrain::Proto gp;
            float cx = (kv.second.minX + kv.second.maxX) * 0.5f;
            float cy = (kv.second.minY + kv.second.maxY) * 0.5f;
            float cz = (kv.second.minZ + kv.second.maxZ) * 0.5f;
            float hx = (kv.second.maxX - kv.second.minX) * 0.5f;
            float hy = (kv.second.maxY - kv.second.minY) * 0.5f;
            float hz = (kv.second.maxZ - kv.second.minZ) * 0.5f;
            gp.localCenter = {cx, cy, cz};
            gp.boundRadius = std::sqrt(hx*hx + hy*hy + hz*hz) + 1.0f;
            PreparedTerrain::Sub sub;
            sub.texIdx = texIdx; sub.alphaTest = true; sub.doubleSided = true; sub.vertexColor = true;
            sub.vbuf = std::move(kv.second.vbuf); sub.ibuf = std::move(kv.second.ibuf);
            gp.subs.push_back(std::move(sub));
            int pIdx = (int)out.protos.size();
            out.protos.push_back(std::move(gp));
            StaticObjectInst inst;
            inst.protoIdx = pIdx; inst.cx = cx; inst.cy = cy; inst.cz = cz; inst.boundR = out.protos[pIdx].boundRadius;
            std::memset(inst.modelMat, 0, sizeof(inst.modelMat));
            inst.modelMat[0] = inst.modelMat[5] = inst.modelMat[10] = inst.modelMat[15] = 1.0f;
            out.objects.push_back(inst);
        }
    }

    // Render drawTextOnMeshTexture onto cloned per-instance RGBA textures (cap 32)
    if (!out.texPrints.empty())
    {
        std::string fontBytes;
        stbtt_fontinfo finfo{};
        bool fontOk = false;
        if (ReadBuiltinAsset("ror_res/fonts/DejaVuSans.ttf", fontBytes) && !fontBytes.empty())
            fontOk = (stbtt_InitFont(&finfo, (const unsigned char*)fontBytes.data(), 0) != 0);
        if (fontOk)
        {
            int tpDone = 0;
            for (const auto& tp : out.texPrints)
            {
                if (tpDone >= 32) break;
                if (tp.instIdx < 0 || tp.instIdx >= (int)out.objects.size()) continue;
                auto& inst = out.objects[tp.instIdx];
                if (inst.protoIdx < 0 || inst.protoIdx >= (int)out.protos.size() || out.protos[inst.protoIdx].subs.empty()) continue;
                int srcIdx = inst.overrideTexIdx >= 0 ? inst.overrideTexIdx : out.protos[inst.protoIdx].subs[0].texIdx;
                PreparedTerrain::Tex copyTex;
                if (srcIdx >= 0 && srcIdx < (int)out.texList.size() && out.texList[srcIdx].ok)
                    copyTex = out.texList[srcIdx];
                else { copyTex.w = 256; copyTex.h = 256; copyTex.ok = true; copyTex.rgba.assign(256*256*4, 255); }

                std::string txt = tp.text;
                for (char& ch : txt) if (ch == '_') ch = ' ';
                float bx = tp.x * copyTex.w, by = tp.y * copyTex.h;
                float bw = std::max(8.0f, tp.w * copyTex.w), bh = std::max(8.0f, tp.h * copyTex.h);
                float pxH = std::max(8.0f, std::min(bh * 0.85f, (float)std::max(8, tp.fontSize)));
                float sc = stbtt_ScaleForPixelHeight(&finfo, pxH);
                int asc = 0, desc = 0, gap = 0;
                stbtt_GetFontVMetrics(&finfo, &asc, &desc, &gap);
                float totW = 0.0f;
                for (unsigned char ch : txt) { int adv=0,lsb=0; stbtt_GetCodepointHMetrics(&finfo, ch, &adv, &lsb); totW += adv * sc; }
                float penX = bx;
                if (tp.option == 'c' || tp.option == 'C') penX = bx + (bw - totW) * 0.5f;
                else if (tp.option == 'r' || tp.option == 'R') penX = bx + (bw - totW);
                float baseY = by + (bh + (asc - desc) * sc) * 0.5f + desc * sc;
                uint8_t cr = (uint8_t)std::max(0, std::min(255, (int)(tp.r * 255.0f)));
                uint8_t cg = (uint8_t)std::max(0, std::min(255, (int)(tp.g * 255.0f)));
                uint8_t cb = (uint8_t)std::max(0, std::min(255, (int)(tp.b * 255.0f)));
                float ga = std::max(0.0f, std::min(1.0f, tp.a));
                for (unsigned char ch : txt)
                {
                    int x0=0,y0=0,x1=0,y1=0,adv=0,lsb=0;
                    stbtt_GetCodepointHMetrics(&finfo, ch, &adv, &lsb);
                    stbtt_GetCodepointBitmapBox(&finfo, ch, sc, sc, &x0, &y0, &x1, &y1);
                    int gw = x1 - x0, gh = y1 - y0;
                    if (gw > 0 && gh > 0)
                    {
                        std::vector<uint8_t> bmp((size_t)gw * gh);
                        stbtt_MakeCodepointBitmap(&finfo, bmp.data(), gw, gh, gw, sc, sc, ch);
                        for (int yy = 0; yy < gh; yy++)
                        {
                            int dy = (int)baseY + y0 + yy;
                            if (dy < 0 || dy >= copyTex.h) continue;
                            for (int xx = 0; xx < gw; xx++)
                            {
                                int dx = (int)penX + x0 + xx;
                                if (dx < 0 || dx >= copyTex.w) continue;
                                float a = (bmp[(size_t)yy * gw + xx] / 255.0f) * ga;
                                if (a <= 0.01f) continue;
                                uint8_t* dp = &copyTex.rgba[(size_t)(dy * copyTex.w + dx) * 4];
                                dp[0] = (uint8_t)(dp[0] * (1.0f - a) + cr * a);
                                dp[1] = (uint8_t)(dp[1] * (1.0f - a) + cg * a);
                                dp[2] = (uint8_t)(dp[2] * (1.0f - a) + cb * a);
                            }
                        }
                    }
                    penX += adv * sc;
                }
                int newIdx = (int)out.texList.size();
                out.texList.push_back(std::move(copyTex));
                inst.overrideTexIdx = newIdx;
                tpDone++;
            }
        }
    }

    if (progress) *progress = 92;
    out.field.buildColGrid();
    if (progress) *progress = 98;
}

inline bool DecodeHeightmapPage(const ModEntry& e, const std::string& baseDir, const std::string& hmName,
                                 int rawSize, int rawBpp, bool flipX, bool flipY, float worldY,
                                 int& outW, int& outH, std::vector<float>& outHts)
{
    std::string hmBytes;
    if (hmName.empty() || !ReadMapAssetRel(e, baseDir, hmName, hmBytes)) return false;
    std::string lhm = tex::LowerStr(hmName);
    if (lhm.size() >= 4 && lhm.compare(lhm.size() - 4, 4, ".raw") == 0)
    {
        int bpp = (rawBpp == 1) ? 1 : 2;
        int n = rawSize > 1 ? rawSize : (int)std::round(std::sqrt((double)(hmBytes.size() / bpp)));
        if (n < 2 || (size_t)n * (size_t)n * (size_t)bpp > hmBytes.size()) return false;
        int step = 1;
        while ((n - 1) / step + 1 > 257) step *= 2;
        int gw = (n - 1) / step + 1;
        outW = gw; outH = gw;
        outHts.resize((size_t)gw * (size_t)gw);
        const uint8_t* ptr = (const uint8_t*)hmBytes.data();
        for (int y = 0; y < gw; y++)
        {
            int sy = std::min(n - 1, y * step);
            int rrow = flipY ? (n - 1 - sy) : sy;
            for (int x = 0; x < gw; x++)
            {
                int sx = std::min(n - 1, x * step);
                int rcol = flipX ? (n - 1 - sx) : sx;
                size_t idx = (size_t)rrow * (size_t)n + (size_t)rcol;
                float hNorm = (bpp == 2)
                    ? ((float)((uint16_t)ptr[idx * 2] | ((uint16_t)ptr[idx * 2 + 1] << 8)) / 65535.0f)
                    : ((float)ptr[idx] / 255.0f);
                outHts[(size_t)y * (size_t)gw + (size_t)x] = hNorm * worldY;
            }
        }
        return true;
    }

    int iw = 0, ih = 0, comp = 0;
    stbi_us* p16 = stbi_load_16_from_memory((const stbi_uc*)hmBytes.data(), (int)hmBytes.size(), &iw, &ih, &comp, 1);
    if (!p16 || iw < 2 || ih < 2) { if (p16) stbi_image_free(p16); return false; }
    int stepX = 1, stepY = 1;
    while ((iw - 1) / stepX + 1 > 257) stepX *= 2;
    while ((ih - 1) / stepY + 1 > 257) stepY *= 2;
    int gw = (iw - 1) / stepX + 1, gh = (ih - 1) / stepY + 1;
    outW = gw; outH = gh;
    outHts.resize((size_t)gw * (size_t)gh);
    for (int y = 0; y < gh; y++)
    {
        int sy = std::min(ih - 1, y * stepY);
        int rrow = flipY ? (ih - 1 - sy) : sy;
        for (int x = 0; x < gw; x++)
        {
            int sx = std::min(iw - 1, x * stepX);
            int rcol = flipX ? (iw - 1 - sx) : sx;
            float hNorm = (float)p16[(size_t)rrow * (size_t)iw + (size_t)rcol] / 65535.0f;
            outHts[(size_t)y * (size_t)gw + (size_t)x] = hNorm * worldY;
        }
    }
    stbi_image_free(p16);
    return true;
}


inline void ParseGroundModelsTxt(const std::string& txt, std::map<std::string, mini::GroundModel>& outMap)
{
    std::istringstream iss(txt);
    std::string line, curSec;
    mini::GroundModel cur;
    auto flush = [&]() {
        if (!curSec.empty() && curSec != "general") outMap[curSec] = cur;
    };
    while (std::getline(iss, line))
    {
        size_t sc = line.find_first_of(";#"); if (sc != std::string::npos) line.resize(sc);
        size_t sl = line.find("//"); if (sl != std::string::npos) line.resize(sl);
        std::string t = tex::TrimStr(line);
        if (t.empty()) continue;
        if (t.front() == '[' && t.back() == ']')
        {
            flush();
            curSec = tex::LowerStr(tex::TrimStr(t.substr(1, t.size() - 2)));
            cur = mini::GroundModel();
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = tex::LowerStr(tex::TrimStr(t.substr(0, eq)));
        float val = (float)std::atof(tex::TrimStr(t.substr(eq + 1)).c_str());
        if (k == "adhesion velocity") cur.va = val;
        else if (k == "static friction coefficient") cur.ms = val;
        else if (k == "sliding friction coefficient") cur.mc = val;
        else if (k == "hydrodynamic friction") cur.t2 = val;
        else if (k == "stribeck velocity") cur.vs = val;
        else if (k == "alpha") cur.alpha = val;
        else if (k == "strength") cur.strength = val;
        else if (k == "fluid density") cur.fluid_density = val;
        else if (k == "flow consistency index") cur.flow_consistency_index = val;
        else if (k == "flow behavior index") cur.flow_behavior_index = val;
        else if (k == "solid ground level") cur.solid_ground_level = val;
        else if (k == "drag anisotropy") cur.drag_anisotropy = val;
    }
    flush();
}

inline std::string GuessGroundModelFromTex(const std::string& texName)
{
    std::string l = tex::LowerStr(texName);
    if (l.find("asphalt") != std::string::npos || l.find("road") != std::string::npos ||
        l.find("tarmac") != std::string::npos || l.find("concrete") != std::string::npos || l.find("pave") != std::string::npos)
        return "asphalt";
    if (l.find("mud") != std::string::npos) return "mud";
    if (l.find("sand") != std::string::npos || l.find("desert") != std::string::npos || l.find("beach") != std::string::npos)
        return "sand";
    if (l.find("snow") != std::string::npos) return "snow";
    if (l.find("ice") != std::string::npos) return "ice";
    if (l.find("gravel") != std::string::npos || l.find("dirt") != std::string::npos || l.find("trail") != std::string::npos)
        return "gravel";
    if (l.find("rock") != std::string::npos || l.find("stone") != std::string::npos || l.find("cliff") != std::string::npos)
        return "rock";
    return "grass";
}

inline void LoadGroundModelsAndLanduse(const ModEntry& e, const std::string& baseDir,
                                       const std::string& tractionCfg, const std::vector<std::string>& layerDiffs,
                                       PreparedTerrain& out)
{
    std::map<std::string, mini::GroundModel> gmDict;
    std::string baseGm;
    if (ReadBuiltinAsset("ror_res/config/ground_models.cfg", baseGm))
        ParseGroundModelsTxt(baseGm, gmDict);
    std::string mapGm;
    if (ReadMapAssetRel(e, baseDir, "ground_models.cfg", mapGm))
        ParseGroundModelsTxt(mapGm, gmDict);

    if (gmDict.empty())
    {
        gmDict["asphalt"] = mini::GroundModel{};
        mini::GroundModel gr; gr.ms = 0.85f; gr.mc = 0.60f; gr.t2 = 0.05f; gmDict["grass"] = gr;
    }
    for (const auto& kv : gmDict) out.gmDict[kv.first] = kv.second;

    auto getGmIdx = [&](const std::string& name) -> uint8_t {
        return EnsureFieldGroundModel(out, name, "asphalt");
    };

    if (!tractionCfg.empty())
    {
        std::string ltxt;
        if (ReadMapAssetRel(e, baseDir, tractionCfg, ltxt))
        {
            std::string defName = "asphalt", texName;
            struct ColMap { int r, g, b; uint8_t idx; };
            std::vector<ColMap> cmap;
            std::istringstream iss(ltxt);
            std::string line, sec;
            while (std::getline(iss, line))
            {
                size_t sc = line.find_first_of(";#"); if (sc != std::string::npos) line.resize(sc);
                std::string t = tex::TrimStr(line);
                if (t.empty()) continue;
                if (t.front() == '[' && t.back() == ']') { sec = tex::LowerStr(tex::TrimStr(t.substr(1, t.size()-2))); continue; }
                size_t eq = t.find('=');
                if (eq == std::string::npos) continue;
                std::string k = tex::TrimStr(t.substr(0, eq)), v = tex::TrimStr(t.substr(eq + 1));
                std::string lk = tex::LowerStr(k);
                if (lk == "texture") texName = v;
                else if (lk == "default_ground_model" || lk == "default") defName = v;
                else
                {
                    int r = 0, g = 0, b = 0;
                    std::string ck = k; for (char& ch : ck) if (ch == ',') ch = ' ';
                    if (std::sscanf(ck.c_str(), "%d %d %d", &r, &g, &b) == 3)
                        cmap.push_back({r, g, b, getGmIdx(v)});
                    else if (k.rfind("0x", 0) == 0 && k.size() >= 8)
                    {
                        unsigned hex = (unsigned)std::strtoul(k.c_str() + 2, nullptr, 16);
                        cmap.push_back({(int)((hex >> 16) & 255), (int)((hex >> 8) & 255), (int)(hex & 255), getGmIdx(v)});
                    }
                }
            }
            uint8_t defIdx = getGmIdx(defName);
            std::string imgBytes;
            int iw = 0, ih = 0; bool ia = false; std::vector<uint8_t> irgba;
            if (!texName.empty() && ReadMapAssetRel(e, baseDir, texName, imgBytes) &&
                tex::DecodeImage(imgBytes.data(), imgBytes.size(), iw, ih, ia, irgba) && iw > 0 && ih > 0)
            {
                while (iw > 512 || ih > 512) tex::Downsample2x(iw, ih, irgba);
                out.field.landuseW = iw; out.field.landuseH = ih;
                out.field.landuseIdx.assign((size_t)iw * (size_t)ih, defIdx);
                if (!cmap.empty())
                {
                    for (size_t i = 0; i < (size_t)iw * (size_t)ih; i++)
                    {
                        int r = irgba[i * 4 + 0], g = irgba[i * 4 + 1], b = irgba[i * 4 + 2];
                        int bestD = 3000; uint8_t bestI = defIdx;
                        for (const auto& cm : cmap)
                        {
                            int d = (r - cm.r) * (r - cm.r) + (g - cm.g) * (g - cm.g) + (b - cm.b) * (b - cm.b);
                            if (d < bestD) { bestD = d; bestI = cm.idx; }
                        }
                        out.field.landuseIdx[i] = bestI;
                    }
                }
                return;
            }
        }
    }

    if (!layerDiffs.empty())
    {
        uint8_t baseIdx = getGmIdx(GuessGroundModelFromTex(layerDiffs[0]));
        if (out.useSplat && out.splatW > 0 && out.splatH > 0 && !out.splatRgba.empty())
        {
            const int LW = 256, LH = 256;
            uint8_t detIdx[4] = {baseIdx, baseIdx, baseIdx, baseIdx};
            for (int k = 0; k < out.numDetails && k + 1 < (int)layerDiffs.size(); k++)
                detIdx[k] = getGmIdx(GuessGroundModelFromTex(layerDiffs[k + 1]));
            out.field.landuseW = LW; out.field.landuseH = LH;
            out.field.landuseIdx.assign((size_t)LW * LH, baseIdx);
            for (int y = 0; y < LH; y++)
            {
                int sy = std::min(out.splatH - 1, (y * out.splatH) / LH);
                for (int x = 0; x < LW; x++)
                {
                    int sx = std::min(out.splatW - 1, (x * out.splatW) / LW);
                    const uint8_t* sw = &out.splatRgba[(size_t)(sy * out.splatW + sx) * 4];
                    uint8_t bestW = 110, bestIdx = baseIdx;
                    for (int k = 0; k < out.numDetails; k++)
                        if (sw[k] > bestW) { bestW = sw[k]; bestIdx = detIdx[k]; }
                    out.field.landuseIdx[(size_t)y * LW + x] = bestIdx;
                }
            }
        }
        else
        {
            out.field.landuseW = 1; out.field.landuseH = 1;
            out.field.landuseIdx = {baseIdx};
        }
    }
}

inline bool PrepareTerrn2Map(const ModEntry& e, PreparedTerrain& out, std::string& outErr,
                             std::atomic<int>* progress = nullptr)
{
    out = PreparedTerrain();
    if (progress) *progress = 2;
    std::string terrnTxt;
    if (!ReadModEntry(e, terrnTxt, outErr)) { CloseModZipCache(); return false; }

    std::string baseDir;
    if (!e.inner.empty())
    {
        size_t sl = e.inner.find_last_of("/\\");
        if (sl != std::string::npos) baseDir = e.inner.substr(0, sl);
    }

    std::string otcFile, navMapImg, tractionMapFile;
    std::vector<std::string> tobjFiles, raceFiles, scriptFiles;
    std::map<int, Telepoint> numberedTps;
    std::map<int, bool> numberedTpHasPos;
    std::string curSection;
    std::istringstream iss(terrnTxt);
    std::string line;
    while (std::getline(iss, line))
    {
        size_t sc = line.find_first_of(";#"); if (sc != std::string::npos) line.resize(sc);
        size_t sl = line.find("//"); if (sl != std::string::npos) line.resize(sl);
        std::string t = tex::TrimStr(line);
        if (t.empty()) continue;
        if (t.front() == '[' && t.back() == ']')
        {
            curSection = tex::LowerStr(tex::TrimStr(t.substr(1, t.size() - 2)));
            continue;
        }
        if (curSection == "objects")
        {
            size_t eq = t.find('=');
            std::string fn = tex::TrimStr(eq == std::string::npos ? t : t.substr(0, eq));
            if (!fn.empty()) tobjFiles.push_back(fn);
            continue;
        }
        if (curSection == "races")
        {
            size_t eq = t.find('=');
            std::string fn = tex::TrimStr(eq == std::string::npos ? t : t.substr(0, eq));
            if (!fn.empty()) raceFiles.push_back(fn);
            continue;
        }
        if (curSection == "scripts")
        {
            size_t eq = t.find('=');
            std::string fn = tex::TrimStr(eq == std::string::npos ? t : t.substr(0, eq));
            if (!fn.empty()) scriptFiles.push_back(fn);
            continue;
        }
        if (curSection == "teleport" || curSection == "telepoints")
        {
            size_t eq = t.find('=');
            if (eq != std::string::npos)
            {
                std::string rawK = tex::TrimStr(t.substr(0, eq));
                std::string k = tex::LowerStr(rawK);
                std::string v = tex::TrimStr(t.substr(eq + 1));
                if (k == "navigationmapimage") { navMapImg = v; continue; }
                int tpNum = 0; char tpProp[32] = {};
                if (std::sscanf(k.c_str(), "telepoint%d/%31s", &tpNum, tpProp) == 2 && tpNum >= 1)
                {
                    std::string prop(tpProp);
                    if (prop == "position")
                    {
                        float x = 0, y = 0, z = 0;
                        std::string clean = v; for (char& c : clean) if (c == ',') c = ' ';
                        std::istringstream pis(clean);
                        if (pis >> x >> y >> z)
                        {
                            auto& tp = numberedTps[tpNum];
                            tp.x = x; tp.y = y; tp.z = z;
                            if (tp.name.empty()) tp.name = "Telepoint " + std::to_string(tpNum);
                            numberedTpHasPos[tpNum] = true;
                        }
                    }
                    else if (prop == "name")
                    {
                        numberedTps[tpNum].name = v;
                    }
                    continue;
                }
                auto cols = SplitCSV(v);
                if (cols.size() >= 3)
                {
                    Telepoint tp;
                    tp.x = (float)std::atof(cols[0].c_str());
                    tp.y = (float)std::atof(cols[1].c_str());
                    tp.z = (float)std::atof(cols[2].c_str());
                    tp.name = (cols.size() >= 4 && !cols[3].empty()) ? cols[3] : rawK;
                    out.telepoints.push_back(tp);
                }
            }
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = tex::LowerStr(tex::TrimStr(t.substr(0, eq)));
        std::string v = tex::TrimStr(t.substr(eq + 1));
        if (k == "name") out.name = v;
        else if (k == "geometryconfig") otcFile = v;
        else if (k == "tractionmap" || k == "landuseconfig") tractionMapFile = v;
        else if (k == "startposition") ParseVec3Str(v, out.startX, out.startY, out.startZ);
        else if (k == "startrotation")
        {
            float rx = 0, ry = 0, rz = 0;
            ParseVec3Str(v, rx, ry, rz);
            float sr = (std::fabs(ry) > 1e-4f) ? ry : rx;
            out.startYaw = 180.0f - sr;
        }
        else if (k == "gravity")
        {
            float gv = (float)std::atof(v.c_str());
            if (std::isfinite(gv) && std::fabs(gv) > 0.01f) out.field.gravity = gv;
        }
        else if (k == "ambientcolor")
        {
            ParseVec3Str(v, out.ambR, out.ambG, out.ambB);
            out.hasCustomAmbient = true;
        }
        else if (k == "water") out.field.hasWater = (v == "1" || tex::LowerStr(v) == "true" || tex::LowerStr(v) == "yes");
        else if (k == "waterline") out.field.waterY = (float)std::atof(v.c_str());
        else if (k == "waterbottomline") out.waterBottomY = (float)std::atof(v.c_str());
    }
    for (const auto& kv : numberedTps)
        if (numberedTpHasPos[kv.first]) out.telepoints.push_back(kv.second);
    if (otcFile.empty()) { CloseModZipCache(); outErr = "no GeometryConfig in .terrn2"; return false; }

    std::string otcTxt;
    if (!ReadMapAssetRel(e, baseDir, otcFile, otcTxt)) { CloseModZipCache(); outErr = "cannot read " + otcFile; return false; }

    float worldX = 1024.0f, worldY = 100.0f, worldZ = 1024.0f;
    int pagesX = 0, pagesZ = 0;
    int rawSize = 0, rawBpp = 2;
    bool flipX = false, flipY = false, isFlat = false;
    std::string pageFmt, hmName00;

    std::map<std::pair<int, int>, std::string> hmByPage;
    std::map<std::pair<int, int>, bool> flipXByPage, flipYByPage;
    std::map<std::pair<int, int>, int> rawSizeByPage, rawBppByPage;

    std::istringstream oiss(otcTxt);
    while (std::getline(oiss, line))
    {
        size_t sc = line.find_first_of(";#"); if (sc != std::string::npos) line.resize(sc);
        std::string t = tex::TrimStr(line);
        if (t.empty() || t.front() == '[') continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = tex::LowerStr(tex::TrimStr(t.substr(0, eq)));
        std::string v = tex::TrimStr(t.substr(eq + 1));
        if (k == "worldsizex") worldX = (float)std::atof(v.c_str());
        else if (k == "worldsizey") worldY = (float)std::atof(v.c_str());
        else if (k == "worldsizez") worldZ = (float)std::atof(v.c_str());
        else if (k == "worldsize" && worldX == 1024.0f) { worldX = worldZ = (float)std::atof(v.c_str()); }
        else if (k == "pagesx") pagesX = std::max(0, std::min(7, std::atoi(v.c_str())));
        else if (k == "pagesz") pagesZ = std::max(0, std::min(7, std::atoi(v.c_str())));
        else if (k == "flat") isFlat = (v == "1" || tex::LowerStr(v) == "true");
        else if (k == "pagefileformat") pageFmt = v;
        else if (k.rfind("heightmap.", 0) == 0)
        {
            int px = 0, pz = 0; char prop[64] = {};
            if (std::sscanf(k.c_str(), "heightmap.%d.%d.%63s", &px, &pz, prop) == 3)
            {
                std::string sp(prop);
                if (sp == "raw.size") { rawSizeByPage[{px, pz}] = std::atoi(v.c_str()); if (px==0&&pz==0) rawSize = std::atoi(v.c_str()); }
                else if (sp == "raw.bpp") { rawBppByPage[{px, pz}] = std::atoi(v.c_str()); if (px==0&&pz==0) rawBpp = std::atoi(v.c_str()); }
                else if (sp == "flipx") { bool b = (v=="1"||tex::LowerStr(v)=="true"); flipXByPage[{px, pz}] = b; if (px==0&&pz==0) flipX = b; }
                else if (sp == "flipy") { bool b = (v=="1"||tex::LowerStr(v)=="true"); flipYByPage[{px, pz}] = b; if (px==0&&pz==0) flipY = b; }
                else if (sp == "filename") { hmByPage[{px, pz}] = v; if (px==0&&pz==0) hmName00 = v; }
            }
        }
    }

    auto makePageName = [&](int px, int pz) {
        std::string pn = pageFmt;
        if (pn.empty())
        {
            size_t dotPos = otcFile.find_last_of('.');
            std::string stem = (dotPos == std::string::npos) ? otcFile : otcFile.substr(0, dotPos);
            pn = stem + "-page-{X}-{Z}.otc";
        }
        std::string sx = std::to_string(px), sz = std::to_string(pz);
        ReplaceAllStr(pn, "{X}", sx); ReplaceAllStr(pn, "{x}", sx); ReplaceAllStr(pn, "{0}", sx);
        ReplaceAllStr(pn, "{Z}", sz); ReplaceAllStr(pn, "{z}", sz); ReplaceAllStr(pn, "{1}", sz);
        ReplaceAllStr(pn, "{Y}", sz); ReplaceAllStr(pn, "{y}", sz);
        return pn;
    };

    struct LayerSpec { float worldSize = 24.0f; std::string diffTex, blendTex; char blendMode = 'R'; float alpha = 1.0f; };
    struct PageSpec { std::string hmName; std::vector<LayerSpec> layers; };
    std::map<std::pair<int, int>, PageSpec> pages;

    int maxPx = pagesX, maxPz = pagesZ;
    for (int pz = 0; pz <= pagesZ; pz++)
    {
        for (int px = 0; px <= pagesX; px++)
        {
            std::string pName = makePageName(px, pz);
            std::string pTxt;
            if (!ReadMapAssetRel(e, baseDir, pName, pTxt)) continue;
            PageSpec ps;
            std::vector<std::string> lines;
            std::istringstream piss(pTxt);
            while (std::getline(piss, line))
            {
                std::string t = tex::TrimStr(line);
                if (t.empty() || t[0] == ';' || t[0] == '/' || t[0] == '#') continue;
                lines.push_back(t);
            }
            if (!lines.empty()) ps.hmName = lines[0];
            for (size_t li = 2; li < lines.size(); li++)
            {
                auto cols = SplitCSV(lines[li]);
                if (cols.empty()) continue;
                LayerSpec ls;
                if (std::atof(cols[0].c_str()) > 0.1) ls.worldSize = (float)std::atof(cols[0].c_str());
                if (cols.size() >= 2) ls.diffTex = cols[1];
                if (cols.size() >= 4) ls.blendTex = cols[3];
                if (cols.size() >= 5 && !cols[4].empty()) ls.blendMode = (char)std::toupper((unsigned char)cols[4][0]);
                if (cols.size() >= 6 && !cols[5].empty())
                {
                    float a = (float)std::atof(cols[5].c_str());
                    ls.alpha = (a > 0.0f && a <= 1.5f) ? a : 1.0f;
                }
                if (!ls.diffTex.empty()) ps.layers.push_back(ls);
            }
            pages[{px, pz}] = std::move(ps);
            maxPx = std::max(maxPx, px);
            maxPz = std::max(maxPz, pz);
        }
    }

    int numPagesX = maxPx + 1;
    int numPagesZ = maxPz + 1;
    out.field.worldX = worldX;
    out.field.worldZ = worldZ;

    if (isFlat || worldY == 0.0f)
    {
        out.field.gridW = 2; out.field.gridH = 2;
        out.field.heights.assign(4, 0.0f);
    }
    else if (numPagesX == 1 && numPagesZ == 1)
    {
        std::string hm = !hmName00.empty() ? hmName00 : (pages.count({0,0}) ? pages[{0,0}].hmName : "");
        if (!DecodeHeightmapPage(e, baseDir, hm, rawSize, rawBpp, flipX, flipY, worldY,
                                 out.field.gridW, out.field.gridH, out.field.heights))
        {
            CloseModZipCache();
            outErr = "cannot load heightmap " + hm;
            return false;
        }
    }
    else
    {
        struct PageHM { int w = 0, h = 0; std::vector<float> hts; };
        std::map<std::pair<int, int>, PageHM> hms;
        int cellW = 0, cellH = 0;
        for (int pz = 0; pz < numPagesZ; pz++)
        {
            for (int px = 0; px < numPagesX; px++)
            {
                std::string hm = hmByPage.count({px, pz}) ? hmByPage[{px, pz}] : (pages.count({px, pz}) ? pages[{px, pz}].hmName : "");
                if (hm.empty()) continue;
                int rs = rawSizeByPage.count({px, pz}) ? rawSizeByPage[{px, pz}] : rawSize;
                int rb = rawBppByPage.count({px, pz}) ? rawBppByPage[{px, pz}] : rawBpp;
                bool fx = flipXByPage.count({px, pz}) ? flipXByPage[{px, pz}] : flipX;
                bool fy = flipYByPage.count({px, pz}) ? flipYByPage[{px, pz}] : flipY;
                PageHM ph;
                if (DecodeHeightmapPage(e, baseDir, hm, rs, rb, fx, fy, worldY, ph.w, ph.h, ph.hts))
                {
                    if (cellW == 0) { cellW = ph.w; cellH = ph.h; }
                    hms[{px, pz}] = std::move(ph);
                }
            }
        }
        if (hms.empty() || cellW < 2 || cellH < 2)
        {
            CloseModZipCache();
            outErr = "cannot load multi-page heightmap";
            return false;
        }
        const int totW = numPagesX * (cellW - 1) + 1;
        const int totH = numPagesZ * (cellH - 1) + 1;
        out.field.gridW = totW; out.field.gridH = totH;
        out.field.heights.assign((size_t)totW * (size_t)totH, 0.0f);
        for (const auto& kv : hms)
        {
            int px = kv.first.first, pz = kv.first.second;
            const PageHM& ph = kv.second;
            int ox = px * (cellW - 1), oz = pz * (cellH - 1);
            for (int y = 0; y < ph.h && oz + y < totH; y++)
                for (int x = 0; x < ph.w && ox + x < totW; x++)
                    out.field.heights[(size_t)(oz + y) * totW + (size_t)(ox + x)] = ph.hts[(size_t)y * ph.w + x];
        }
    }

    out.field.active = true;
    if (out.startX == 0.0f && out.startZ == 0.0f)
    {
        out.startX = worldX * 0.5f;
        out.startZ = worldZ * 0.5f;
    }
    if (progress) *progress = 10;

    // Сборка единой текстуры земли (с поддержкой мультистраниц)
    float tileX = 24.0f, tileZ = 24.0f;
    const auto& layers0 = pages.count({0, 0}) ? pages[{0, 0}].layers : std::vector<LayerSpec>{};
    bool hasAnyBlends = false;
    for (const auto& kv : pages)
        for (size_t i = 1; i < kv.second.layers.size(); i++)
            if (!kv.second.layers[i].blendTex.empty()) { hasAnyBlends = true; break; }

    if (hasAnyBlends && numPagesX == 1 && numPagesZ == 1 && !layers0.empty())
    {
        auto loadLayerTex = [&](const std::string& fn, int cap, int& ow, int& oh, std::vector<uint8_t>& orgba) -> bool {
            std::string b; bool ta = false;
            if (!fn.empty() && ReadMapAssetRel(e, baseDir, fn, b) &&
                tex::DecodeImage(b.data(), b.size(), ow, oh, ta, orgba))
            {
                while (ow > cap || oh > cap) tex::Downsample2x(ow, oh, orgba);
                tex::PreparePOTRGBA(ow, oh, orgba);
                return ow > 0 && oh > 0 && !orgba.empty();
            }
            ow = oh = 0; orgba.clear();
            return false;
        };

        if (loadLayerTex(layers0[0].diffTex, 512, out.groundW, out.groundH, out.groundRgba))
        {
            out.layerScales[0] = std::max(1.0f, layers0[0].worldSize);
            out.hasCustomTex = true;
            const int SS = 512;
            out.splatW = SS; out.splatH = SS;
            out.splatRgba.assign((size_t)SS * SS * 4, 0);

            int slot = 0;
            for (size_t li = 1; li < layers0.size() && slot < 4; li++)
            {
                if (layers0[li].blendTex.empty()) continue;
                int bw = 0, bh = 0; std::vector<uint8_t> brgba;
                if (!loadLayerTex(layers0[li].blendTex, 512, bw, bh, brgba)) continue;
                if (!loadLayerTex(layers0[li].diffTex, 512, out.detW[slot], out.detH[slot], out.detRgba[slot])) continue;
                out.layerScales[slot + 1] = std::max(1.0f, layers0[li].worldSize);

                int ch = 0;
                if (layers0[li].blendMode == 'G') ch = 1;
                else if (layers0[li].blendMode == 'B') ch = 2;
                else if (layers0[li].blendMode == 'A') ch = 3;
                float al = layers0[li].alpha;
                uint8_t maxSeen = 0;
                for (int y = 0; y < SS; y++)
                {
                    int by = std::min(bh - 1, (y * bh) / SS);
                    for (int x = 0; x < SS; x++)
                    {
                        int bx = std::min(bw - 1, (x * bw) / SS);
                        float w = std::min(1.0f, (brgba[(size_t)(by * bw + bx) * 4 + ch] / 255.0f) * al);
                        uint8_t q = (uint8_t)std::round(w * 255.0f);
                        if (q > maxSeen) maxSeen = q;
                        out.splatRgba[(size_t)(y * SS + x) * 4 + slot] = q;
                    }
                }
                if (maxSeen > 2) slot++;
                else { out.detW[slot] = out.detH[slot] = 0; out.detRgba[slot].clear(); }
            }
            out.numDetails = slot;
            out.useSplat = (slot > 0);
            tileX = tileZ = out.layerScales[0];
        }
    }
    else if (hasAnyBlends || (numPagesX > 1 || numPagesZ > 1))
    {
        struct DecTex { int w = 0, h = 0; std::vector<uint8_t> rgba; };
        std::map<std::string, DecTex> decCache;
        auto getDec = [&](const std::string& fn, int cap) -> const DecTex* {
            if (fn.empty()) return nullptr;
            std::string k = tex::LowerStr(fn) + "#" + std::to_string(cap);
            auto it = decCache.find(k);
            if (it != decCache.end()) return it->second.w > 0 ? &it->second : nullptr;
            DecTex dt;
            std::string b; bool ta = false;
            if (ReadMapAssetRel(e, baseDir, fn, b) && tex::DecodeImage(b.data(), b.size(), dt.w, dt.h, ta, dt.rgba))
                while (dt.w > cap || dt.h > cap) tex::Downsample2x(dt.w, dt.h, dt.rgba);
            else { dt.w = 0; dt.h = 0; dt.rgba.clear(); }
            decCache[k] = std::move(dt);
            return decCache[k].w > 0 ? &decCache[k] : nullptr;
        };

        const int S = (numPagesX > 1 || numPagesZ > 1) ? 2048 : 512;
        out.groundW = S; out.groundH = S;
        out.groundRgba.assign((size_t)S * S * 4, 255);
        int cellS_X = std::max(1, S / numPagesX);
        int cellS_Z = std::max(1, S / numPagesZ);
        float pageWX = worldX / (float)numPagesX;
        float pageWZ = worldZ / (float)numPagesZ;
        bool paintedAny = false;

        for (int pz = 0; pz < numPagesZ; pz++)
        {
            for (int px = 0; px < numPagesX; px++)
            {
                const auto& pls = pages.count({px, pz}) ? pages[{px, pz}].layers : layers0;
                if (pls.empty()) continue;
                const DecTex* baseT = getDec(pls[0].diffTex, 256);
                if (!baseT) continue;
                paintedAny = true;

                int xStart = px * cellS_X, xEnd = (px == numPagesX - 1) ? S : (px + 1) * cellS_X;
                int zStart = pz * cellS_Z, zEnd = (pz == numPagesZ - 1) ? S : (pz + 1) * cellS_Z;

                for (int y = zStart; y < zEnd; y++)
                {
                    float lz = ((float)(y - zStart) / (float)std::max(1, zEnd - zStart)) * pageWZ;
                    int ty = (int)std::floor((lz / pls[0].worldSize) * baseT->h) % baseT->h;
                    if (ty < 0) ty += baseT->h;
                    for (int x = xStart; x < xEnd; x++)
                    {
                        float lx = ((float)(x - xStart) / (float)std::max(1, xEnd - xStart)) * pageWX;
                        int tx = (int)std::floor((lx / pls[0].worldSize) * baseT->w) % baseT->w;
                        if (tx < 0) tx += baseT->w;
                        const uint8_t* sp = &baseT->rgba[(size_t)(ty * baseT->w + tx) * 4];
                        uint8_t* dp = &out.groundRgba[(size_t)(y * S + x) * 4];
                        dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255;
                    }
                }

                for (size_t li = 1; li < pls.size(); li++)
                {
                    if (pls[li].blendTex.empty()) continue;
                    const DecTex* lt = getDec(pls[li].diffTex, 256);
                    const DecTex* bt = getDec(pls[li].blendTex, 512);
                    if (!lt || !bt) continue;
                    int ch = 0;
                    if (pls[li].blendMode == 'G') ch = 1;
                    else if (pls[li].blendMode == 'B') ch = 2;
                    else if (pls[li].blendMode == 'A') ch = 3;
                    float al = pls[li].alpha;
                    for (int y = zStart; y < zEnd; y++)
                    {
                        float fz = (float)(y - zStart) / (float)std::max(1, zEnd - zStart);
                        int by = std::min(bt->h - 1, (int)(fz * bt->h));
                        int ty = (int)std::floor((fz * pageWZ / pls[li].worldSize) * lt->h) % lt->h;
                        if (ty < 0) ty += lt->h;
                        for (int x = xStart; x < xEnd; x++)
                        {
                            float fx = (float)(x - xStart) / (float)std::max(1, xEnd - xStart);
                            int bx = std::min(bt->w - 1, (int)(fx * bt->w));
                            float w = std::min(1.0f, (bt->rgba[(size_t)(by * bt->w + bx) * 4 + ch] / 255.0f) * al);
                            if (w <= 0.01f) continue;
                            int tx = (int)std::floor((fx * pageWX / pls[li].worldSize) * lt->w) % lt->w;
                            if (tx < 0) tx += lt->w;
                            const uint8_t* sp = &lt->rgba[(size_t)(ty * lt->w + tx) * 4];
                            uint8_t* dp = &out.groundRgba[(size_t)(y * S + x) * 4];
                            for (int c = 0; c < 3; c++)
                                dp[c] = (uint8_t)(dp[c] * (1.0f - w) + sp[c] * w);
                        }
                    }
                }
            }
        }
        if (paintedAny)
        {
            tileX = worldX; tileZ = worldZ;
            out.hasCustomTex = true;
        }
        else
        {
            out.groundW = out.groundH = 0;
            out.groundRgba.clear();
        }
    }
    else if (!layers0.empty() && !layers0[0].diffTex.empty())
    {
        tileX = tileZ = layers0[0].worldSize;
        std::string texBytes;
        if (ReadMapAssetRel(e, baseDir, layers0[0].diffTex, texBytes))
        {
            bool ta = false;
            if (tex::DecodeImage(texBytes.data(), texBytes.size(), out.groundW, out.groundH, ta, out.groundRgba))
            {
                tex::PreparePOTRGBA(out.groundW, out.groundH, out.groundRgba);
                out.hasCustomTex = (out.groundW > 0 && out.groundH > 0 && !out.groundRgba.empty());
            }
        }
    }
    if (progress) *progress = 15;

    // NavigationMapImage из [Teleport] или фоллбэк 256x256 топокарты (поверх которой при загрузке ляжет FBO top-down)
    bool hasNavImg = false;
    if (!navMapImg.empty())
    {
        std::string nbytes; bool na = false;
        if (ReadMapAssetRel(e, baseDir, navMapImg, nbytes) &&
            tex::DecodeImage(nbytes.data(), nbytes.size(), out.surveyW, out.surveyH, na, out.surveyRgba))
        {
            tex::PreparePOTRGBA(out.surveyW, out.surveyH, out.surveyRgba);
            hasNavImg = (out.surveyW > 0 && out.surveyH > 0);
        }
    }
    if (!hasNavImg)
    {
        const int SS = 256;
        out.surveyW = SS; out.surveyH = SS;
        out.surveyRgba.resize((size_t)SS * SS * 4, 255);
        for (int sy = 0; sy < SS; sy++)
        {
            float wz = ((float)sy + 0.5f) / (float)SS * worldZ;
            for (int sx = 0; sx < SS; sx++)
            {
                float wx = ((float)sx + 0.5f) / (float)SS * worldX;
                float hy = 0.0f; mini::V3 gn{0, 1, 0};
                out.field.sample(wx, wz, hy, gn);
                float shade = 0.52f + 0.48f * std::fmax(0.0f, gn.x * 0.45f + gn.y * 0.80f + gn.z * 0.38f);
                float r = 74.0f, g = 114.0f, b = 62.0f;
                if (out.hasCustomTex && out.groundW > 0 && out.groundH > 0 && !out.groundRgba.empty())
                {
                    int gx = (int)(wx / std::fmax(1.0f, tileX) * out.groundW) % out.groundW;
                    int gz = (int)(wz / std::fmax(1.0f, tileZ) * out.groundH) % out.groundH;
                    if (gx < 0) gx += out.groundW;
                    if (gz < 0) gz += out.groundH;
                    const uint8_t* sp = &out.groundRgba[(size_t)(gz * out.groundW + gx) * 4];
                    r = sp[0]; g = sp[1]; b = sp[2];
                    if (out.useSplat && out.splatW > 0 && out.splatH > 0)
                    {
                        int spx = std::min(out.splatW - 1, std::max(0, (int)(wx / std::fmax(1.0f, worldX) * out.splatW)));
                        int spy = std::min(out.splatH - 1, std::max(0, (int)(wz / std::fmax(1.0f, worldZ) * out.splatH)));
                        const uint8_t* sw = &out.splatRgba[(size_t)(spy * out.splatW + spx) * 4];
                        for (int k = 0; k < out.numDetails; k++)
                        {
                            float w = sw[k] / 255.0f;
                            if (w <= 0.01f || out.detW[k] <= 0 || out.detRgba[k].empty()) continue;
                            float sc = out.layerScales[k + 1];
                            int dx = (int)(wx / std::fmax(1.0f, sc) * out.detW[k]) % out.detW[k];
                            int dz = (int)(wz / std::fmax(1.0f, sc) * out.detH[k]) % out.detH[k];
                            if (dx < 0) dx += out.detW[k];
                            if (dz < 0) dz += out.detH[k];
                            const uint8_t* dp = &out.detRgba[k][(size_t)(dz * out.detW[k] + dx) * 4];
                            r = r * (1.0f - w) + dp[0] * w;
                            g = g * (1.0f - w) + dp[1] * w;
                            b = b * (1.0f - w) + dp[2] * w;
                        }
                    }
                }
                r *= shade; g *= shade; b *= shade;
                if (out.field.hasWater && hy < out.field.waterY)
                {
                    float depth = std::fmin(1.0f, (out.field.waterY - hy) * 0.08f);
                    r = r * (0.25f - 0.15f * depth) + 28.0f * (0.75f + 0.15f * depth);
                    g = g * (0.25f - 0.15f * depth) + 78.0f * (0.75f + 0.15f * depth);
                    b = b * (0.25f - 0.15f * depth) + 148.0f * (0.75f + 0.15f * depth);
                }
                size_t idx = (size_t)(sy * SS + sx) * 4;
                out.surveyRgba[idx + 0] = (uint8_t)std::fmax(0.0f, std::fmin(255.0f, r));
                out.surveyRgba[idx + 1] = (uint8_t)std::fmax(0.0f, std::fmin(255.0f, g));
                out.surveyRgba[idx + 2] = (uint8_t)std::fmax(0.0f, std::fmin(255.0f, b));
                out.surveyRgba[idx + 3] = 255;
            }
        }
    }

    std::vector<std::string> ldiffs;
    for (const auto& ls : layers0) ldiffs.push_back(ls.diffTex);
    LoadGroundModelsAndLanduse(e, baseDir, tractionMapFile, ldiffs, out);
    BuildTerrainCPU(out, tileX, tileZ);
    LoadTerrainObjectsCPU(e, baseDir, out, tobjFiles, progress);

    // Оригинальные гонки из [Races] (.racetrack) и [Scripts] (.as)
    for (const std::string& rf : raceFiles) {
        std::string rtxt;
        if (!ReadMapAssetRel(e, baseDir, rf, rtxt)) continue;
        RaceDef rd; rd.name = rf; bool inCp = false;
        std::istringstream riss(rtxt); std::string rl;
        struct RawCp { int num, alt; float x, y, z; };
        std::vector<RawCp> rcs;
        while (std::getline(riss, rl)) {
            size_t sc = rl.find("//"); if (sc != std::string::npos) rl.resize(sc);
            std::string tr = tex::TrimStr(rl), lr = tex::LowerStr(tr);
            if (tr.empty()) continue;
            if (lr == "begin_checkpoints") { inCp = true; continue; }
            if (lr == "end_checkpoints")   { inCp = false; continue; }
            if (lr.rfind("racetrack_name", 0) == 0) {
                std::string v = tex::TrimStr(tr.substr(14));
                if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size()-2);
                if (!v.empty()) rd.name = v;
            } else if (lr.rfind("racetrack_laps", 0) == 0) {
                rd.laps = std::atoi(tr.substr(14).c_str());
            } else if (inCp) {
                std::string clean = tr; for (char& c : clean) if (c == ',') c = ' ';
                std::istringstream cis(clean); RawCp c{};
                if (cis >> c.num >> c.alt >> c.x >> c.y >> c.z && c.alt == 0) rcs.push_back(c);
            }
        }
        std::sort(rcs.begin(), rcs.end(), [](const RawCp& a, const RawCp& b){ return a.num < b.num; });
        for (const auto& c : rcs) rd.checkpoints.push_back({c.x, c.y, c.z});
        if (rd.checkpoints.size() >= 2) out.races.push_back(std::move(rd));
    }
    for (const std::string& sf : scriptFiles) {
        std::string stxt;
        if (!ReadMapAssetRel(e, baseDir, sf, stxt)) continue;
        std::string ltxt = tex::LowerStr(stxt);
        if (ltxt.find("addcheckpoint") == std::string::npos && ltxt.find("addrace") == std::string::npos) continue;
        RaceDef rd; rd.name = sf;
        size_t pos = 0;
        while ((pos = stxt.find('{', pos)) != std::string::npos) {
            size_t end = stxt.find('}', pos);
            if (end == std::string::npos) break;
            std::string inner = stxt.substr(pos + 1, end - pos - 1);
            if (inner.find('{') == std::string::npos) {
                for (char& ch : inner) if (ch == ',') ch = ' ';
                std::istringstream vis(inner); float x=0,y=0,z=0,rx=0,ry=0,rz=0;
                if (vis >> x >> y >> z >> rx >> ry >> rz && std::isfinite(x) && std::isfinite(y) && std::isfinite(z))
                    rd.checkpoints.push_back({x, y, z});
            }
            pos = end + 1;
        }
        if (rd.checkpoints.size() >= 2) out.races.push_back(std::move(rd));
    }
    CloseModZipCache();
    if (progress) *progress = 100;
    return true;
}

inline unsigned UploadSplatTexGL(int w, int h, const std::vector<uint8_t>& rgba)
{
    if (w <= 0 || h <= 0 || rgba.size() < (size_t)w * (size_t)h * 4) return 0;
    unsigned id = 0;
    glGenTextures(1, &id);
    if (!id) return 0;
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}

inline void UploadTerrn2MapGL(PreparedTerrain&& prep, LoadedTerrain& out)
{
    out.destroyGL();
    out = LoadedTerrain();
    out.name = std::move(prep.name);
    out.startX = prep.startX; out.startY = prep.startY; out.startZ = prep.startZ;
    out.startYaw = prep.startYaw;
    out.waterBottomY = prep.waterBottomY;
    out.ambR = prep.ambR; out.ambG = prep.ambG; out.ambB = prep.ambB;
    out.hasCustomAmbient = prep.hasCustomAmbient;
    out.field = std::move(prep.field);
    out.hasCustomTex = prep.hasCustomTex;
    out.dbgMatsLoaded = prep.dbgMatsLoaded;
    out.dbgTexOk = prep.dbgTexOk;
    out.dbgTexFail = prep.dbgTexFail;
    out.telepoints = std::move(prep.telepoints);
    out.races = std::move(prep.races);
    out.lights = std::move(prep.lights);
    out.emitters = std::move(prep.emitters);
    out.objSounds = std::move(prep.objSounds);
    out.localizers = std::move(prep.localizers);
    out.eventBoxes = std::move(prep.eventBoxes);
    out.anims = std::move(prep.anims);
    out.texPrints = std::move(prep.texPrints);
    out.predefinedActors = std::move(prep.predefinedActors);
    out.skelAnims = std::move(prep.skelAnims);

    if (!prep.terrVerts.empty() && !prep.terrIdx.empty())
    {
        glGenBuffers(1, &out.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, out.vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(prep.terrVerts.size() * sizeof(float)), prep.terrVerts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);

        glGenBuffers(1, &out.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(prep.terrIdx.size() * sizeof(uint16_t)), prep.terrIdx.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        out.idxCount = (int)prep.terrIdx.size();
    }
    std::vector<float>().swap(prep.terrVerts);
    std::vector<uint16_t>().swap(prep.terrIdx);

    if (out.hasCustomTex && !prep.groundRgba.empty())
        out.groundTex = tex::UploadPreparedGL(prep.groundW, prep.groundH, prep.groundRgba);
    std::vector<uint8_t>().swap(prep.groundRgba);
    if (!out.groundTex)
    {
        out.groundTex = MakeProceduralGrassTex();
        out.hasCustomTex = false;
    }
    if (prep.surveyW > 0 && prep.surveyH > 0 && !prep.surveyRgba.empty())
        out.surveyTex = tex::UploadPreparedGL(prep.surveyW, prep.surveyH, prep.surveyRgba);
    std::vector<uint8_t>().swap(prep.surveyRgba);
    out.useSplat = prep.useSplat;
    out.numDetails = prep.numDetails;
    for (int i = 0; i < 5; i++) out.layerScales[i] = prep.layerScales[i];
    if (prep.useSplat && !prep.splatRgba.empty())
        out.splatTex = UploadSplatTexGL(prep.splatW, prep.splatH, prep.splatRgba);
    std::vector<uint8_t>().swap(prep.splatRgba);
    for (int i = 0; i < prep.numDetails && i < 4; i++) {
        if (!prep.detRgba[i].empty())
            out.detailTex[i] = tex::UploadPreparedGL(prep.detW[i], prep.detH[i], prep.detRgba[i]);
        std::vector<uint8_t>().swap(prep.detRgba[i]);
    }

    out.texIds.resize(prep.texList.size(), 0);
    for (size_t i = 0; i < prep.texList.size(); i++)
    {
        if (prep.texList[i].ok)
        {
            while (prep.texList[i].w > 512 || prep.texList[i].h > 512)
                tex::Downsample2x(prep.texList[i].w, prep.texList[i].h, prep.texList[i].rgba);
            out.texIds[i] = tex::UploadPreparedGL(prep.texList[i].w, prep.texList[i].h, prep.texList[i].rgba);
        }
        std::vector<uint8_t>().swap(prep.texList[i].rgba);
    }

    out.protos.reserve(prep.protos.size());
    for (auto& p : prep.protos)
    {
        StaticMeshProto gp;
        gp.localCenter = p.localCenter;
        gp.boundRadius = p.boundRadius;
        gp.subs.reserve(p.subs.size());
        for (auto& ps : p.subs)
        {
            StaticMeshSubGPU gs;
            gs.texId = (ps.texIdx >= 0 && ps.texIdx < (int)out.texIds.size()) ? out.texIds[ps.texIdx] : 0;
            gs.cr = ps.cr; gs.cg = ps.cg; gs.cb = ps.cb; gs.ca = ps.ca;
            gs.scrollU = ps.scrollU; gs.scrollV = ps.scrollV;
            gs.alphaTest = ps.alphaTest; gs.alphaCut = ps.alphaCut; gs.transparent = ps.transparent; gs.doubleSided = ps.doubleSided; gs.vertexColor = ps.vertexColor;
            if (!ps.vbuf.empty() && !ps.ibuf.empty())
            {
                glGenBuffers(1, &gs.vbo);
                glBindBuffer(GL_ARRAY_BUFFER, gs.vbo);
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(ps.vbuf.size() * sizeof(float)), ps.vbuf.data(), GL_STATIC_DRAW);
                glBindBuffer(GL_ARRAY_BUFFER, 0);

                glGenBuffers(1, &gs.ibo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gs.ibo);
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ps.ibuf.size() * sizeof(uint16_t)), ps.ibuf.data(), GL_STATIC_DRAW);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
                gs.idxCount = (int)ps.ibuf.size();
            }
            std::vector<float>().swap(ps.vbuf);
            std::vector<uint16_t>().swap(ps.ibuf);
            gp.subs.push_back(gs);
        }
        out.protos.push_back(std::move(gp));
    }
    out.objects = std::move(prep.objects);
    for (auto& inst : out.objects)
        if (inst.overrideTexIdx >= 0 && inst.overrideTexIdx < (int)out.texIds.size())
            inst.overrideTexId = out.texIds[inst.overrideTexIdx];
    for (auto& sa : out.skelAnims)
        if (sa.texIdx >= 0 && sa.texIdx < (int)out.texIds.size())
            sa.texId = out.texIds[sa.texIdx];
    out.loaded = true;
}

struct TerrainUploadState
{
    std::unique_ptr<PreparedTerrain> prep;
    bool started = false;
    size_t texCursor = 0;
    size_t protoCursor = 0;
    void reset() { prep.reset(); started = false; texCursor = 0; protoCursor = 0; }
};

inline bool StepTerrn2UploadGL(TerrainUploadState& st, LoadedTerrain& out,
                               int maxTexPerStep = 6, int maxProtosPerStep = 20)
{
    if (!st.prep) return true;
    PreparedTerrain& prep = *st.prep;
    if (!st.started)
    {
        out.destroyGL();
        out = LoadedTerrain();
        out.name = std::move(prep.name);
        out.startX = prep.startX; out.startY = prep.startY; out.startZ = prep.startZ;
        out.startYaw = prep.startYaw;
        out.waterBottomY = prep.waterBottomY;
        out.ambR = prep.ambR; out.ambG = prep.ambG; out.ambB = prep.ambB;
        out.hasCustomAmbient = prep.hasCustomAmbient;
        out.field = std::move(prep.field);
        out.hasCustomTex = prep.hasCustomTex;
        out.dbgMatsLoaded = prep.dbgMatsLoaded;
        out.dbgTexOk = prep.dbgTexOk;
        out.dbgTexFail = prep.dbgTexFail;
        out.telepoints = std::move(prep.telepoints);
        out.races = std::move(prep.races);
        out.lights = std::move(prep.lights);
        out.emitters = std::move(prep.emitters);
        out.objSounds = std::move(prep.objSounds);
        out.localizers = std::move(prep.localizers);
        out.eventBoxes = std::move(prep.eventBoxes);
        out.anims = std::move(prep.anims);
        out.texPrints = std::move(prep.texPrints);
        out.predefinedActors = std::move(prep.predefinedActors);
        out.skelAnims = std::move(prep.skelAnims);

        if (!prep.terrVerts.empty() && !prep.terrIdx.empty())
        {
            glGenBuffers(1, &out.vbo);
            glBindBuffer(GL_ARRAY_BUFFER, out.vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(prep.terrVerts.size() * sizeof(float)), prep.terrVerts.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ARRAY_BUFFER, 0);

            glGenBuffers(1, &out.ibo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out.ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(prep.terrIdx.size() * sizeof(uint16_t)), prep.terrIdx.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
            out.idxCount = (int)prep.terrIdx.size();
        }
        std::vector<float>().swap(prep.terrVerts);
        std::vector<uint16_t>().swap(prep.terrIdx);

        if (out.hasCustomTex && !prep.groundRgba.empty())
            out.groundTex = tex::UploadPreparedGL(prep.groundW, prep.groundH, prep.groundRgba);
        std::vector<uint8_t>().swap(prep.groundRgba);
        if (!out.groundTex)
        {
            out.groundTex = MakeProceduralGrassTex();
            out.hasCustomTex = false;
        }
        if (prep.surveyW > 0 && prep.surveyH > 0 && !prep.surveyRgba.empty())
            out.surveyTex = tex::UploadPreparedGL(prep.surveyW, prep.surveyH, prep.surveyRgba);
        std::vector<uint8_t>().swap(prep.surveyRgba);
        out.useSplat = prep.useSplat;
        out.numDetails = prep.numDetails;
        for (int i = 0; i < 5; i++) out.layerScales[i] = prep.layerScales[i];
        if (prep.useSplat && !prep.splatRgba.empty())
            out.splatTex = UploadSplatTexGL(prep.splatW, prep.splatH, prep.splatRgba);
        std::vector<uint8_t>().swap(prep.splatRgba);
        for (int i = 0; i < prep.numDetails && i < 4; i++) {
            if (!prep.detRgba[i].empty())
                out.detailTex[i] = tex::UploadPreparedGL(prep.detW[i], prep.detH[i], prep.detRgba[i]);
            std::vector<uint8_t>().swap(prep.detRgba[i]);
        }

        out.texIds.resize(prep.texList.size(), 0);
        out.protos.reserve(prep.protos.size());
        st.texCursor = 0; st.protoCursor = 0; st.started = true;
        return false;
    }

    int tDone = 0;
    while (st.texCursor < prep.texList.size() && tDone < maxTexPerStep)
    {
        size_t i = st.texCursor++;
        if (prep.texList[i].ok)
        {
            while (prep.texList[i].w > 512 || prep.texList[i].h > 512)
                tex::Downsample2x(prep.texList[i].w, prep.texList[i].h, prep.texList[i].rgba);
            out.texIds[i] = tex::UploadPreparedGL(prep.texList[i].w, prep.texList[i].h, prep.texList[i].rgba);
        }
        std::vector<uint8_t>().swap(prep.texList[i].rgba);
        tDone++;
    }
    if (st.texCursor < prep.texList.size()) return false;

    int pDone = 0;
    while (st.protoCursor < prep.protos.size() && pDone < maxProtosPerStep)
    {
        auto& p = prep.protos[st.protoCursor++];
        StaticMeshProto gp;
        gp.localCenter = p.localCenter;
        gp.boundRadius = p.boundRadius;
        gp.subs.reserve(p.subs.size());
        for (auto& ps : p.subs)
        {
            StaticMeshSubGPU gs;
            gs.texId = (ps.texIdx >= 0 && ps.texIdx < (int)out.texIds.size()) ? out.texIds[ps.texIdx] : 0;
            gs.cr = ps.cr; gs.cg = ps.cg; gs.cb = ps.cb; gs.ca = ps.ca;
            gs.scrollU = ps.scrollU; gs.scrollV = ps.scrollV;
            gs.alphaTest = ps.alphaTest; gs.alphaCut = ps.alphaCut; gs.transparent = ps.transparent; gs.doubleSided = ps.doubleSided; gs.vertexColor = ps.vertexColor;
            if (!ps.vbuf.empty() && !ps.ibuf.empty())
            {
                glGenBuffers(1, &gs.vbo);
                glBindBuffer(GL_ARRAY_BUFFER, gs.vbo);
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(ps.vbuf.size() * sizeof(float)), ps.vbuf.data(), GL_STATIC_DRAW);
                glBindBuffer(GL_ARRAY_BUFFER, 0);

                glGenBuffers(1, &gs.ibo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gs.ibo);
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ps.ibuf.size() * sizeof(uint16_t)), ps.ibuf.data(), GL_STATIC_DRAW);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
                gs.idxCount = (int)ps.ibuf.size();
            }
            std::vector<float>().swap(ps.vbuf);
            std::vector<uint16_t>().swap(ps.ibuf);
            gp.subs.push_back(gs);
        }
        out.protos.push_back(std::move(gp));
        pDone++;
    }
    if (st.protoCursor < prep.protos.size()) return false;

    out.objects = std::move(prep.objects);
    for (auto& inst : out.objects)
        if (inst.overrideTexIdx >= 0 && inst.overrideTexIdx < (int)out.texIds.size())
            inst.overrideTexId = out.texIds[inst.overrideTexIdx];
    for (auto& sa : out.skelAnims)
        if (sa.texIdx >= 0 && sa.texIdx < (int)out.texIds.size())
            sa.texId = out.texIds[sa.texIdx];
    out.loaded = true;
    st.reset();
    return true;
}

inline bool LoadTerrn2Map(const ModEntry& e, LoadedTerrain& out, std::string& outErr)
{
    PreparedTerrain prep;
    if (!PrepareTerrn2Map(e, prep, outErr)) return false;
    UploadTerrn2MapGL(std::move(prep), out);
    return true;
}

} // namespace rorterr
