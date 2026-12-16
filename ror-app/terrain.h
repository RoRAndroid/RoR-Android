// terrain.h — универсальный импорт карт RoR (.terrn2, .otc {X}/{Z}, blendmaps, .tobj rot_yxz/procedural_roads/trees, .odef, GPU VBO).
#pragma once

#include "mods.h"
#include "mini_rig.h"
#include "tex_loader.h"
#include "ogre_mesh.h"
#include <GLES2/gl2.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace rorterr {

struct StaticMeshSubGPU
{
    unsigned vbo = 0, ibo = 0;
    int idxCount = 0;
    unsigned texId = 0;
    float cr = 1.0f, cg = 1.0f, cb = 1.0f, ca = 1.0f;
    bool alphaTest = false;
    bool transparent = false;
    bool doubleSided = false;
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
    float modelMat[16];
};

struct LoadedTerrain
{
    bool loaded = false;
    std::string name = "Flat Arena";
    float startX = 0.0f, startY = 0.5f, startZ = 0.0f;
    mini::TerrainField field;

    unsigned vbo = 0, ibo = 0;
    int idxCount = 0;
    unsigned groundTex = 0;
    unsigned surveyTex = 0;
    bool hasCustomTex = false;
    int dbgMatsLoaded = 0, dbgTexOk = 0, dbgTexFail = 0;

    std::vector<unsigned> texIds;
    std::vector<StaticMeshProto> protos;
    std::vector<StaticObjectInst> objects;

    void destroyGL()
    {
        if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (ibo) { glDeleteBuffers(1, &ibo); ibo = 0; }
        if (groundTex) { glDeleteTextures(1, &groundTex); groundTex = 0; }
        if (surveyTex) { glDeleteTextures(1, &surveyTex); surveyTex = 0; }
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
        int texIdx = -1;
        float cr = 1.0f, cg = 1.0f, cb = 1.0f, ca = 1.0f;
        bool alphaTest = false;
        bool transparent = false;
        bool doubleSided = false;
        std::vector<float> vbuf;
        std::vector<uint16_t> ibuf;
    };
    struct Proto
    {
        std::vector<Sub> subs;
        mini::V3 localCenter{0, 0, 0};
        float boundRadius = 25.0f;
    };

    std::string name = "Flat Arena";
    float startX = 0.0f, startY = 0.5f, startZ = 0.0f;
    mini::TerrainField field;
    std::vector<float> terrVerts;
    std::vector<uint16_t> terrIdx;

    int groundW = 0, groundH = 0;
    std::vector<uint8_t> groundRgba;
    int surveyW = 0, surveyH = 0;
    std::vector<uint8_t> surveyRgba;
    bool hasCustomTex = false;

    int dbgMatsLoaded = 0, dbgTexOk = 0, dbgTexFail = 0;
    std::vector<Tex> texList;
    std::vector<Proto> protos;
    std::vector<StaticObjectInst> objects;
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
            if (v < 0.072f || (v > 0.423f && v < 0.495f)) { r = 122; g = 118; b = 108; } // обочина
            else if (v <= 0.423f)
            {
                uint32_t h = (uint32_t)(x * 73856093u ^ y * 19349663u);
                int n = (int)((h >> 16) & 15u) - 7;
                r = (uint8_t)(58 + n); g = (uint8_t)(60 + n); b = (uint8_t)(64 + n);
                if (std::fabs(v - 0.088f) < 0.010f || std::fabs(v - 0.407f) < 0.010f)
                { r = 215; g = 215; b = 210; } // белая краевая линия
                else if (std::fabs(v - 0.247f) < 0.012f && u < 0.55f)
                { r = 220; g = 185; b = 60; } // прерывистая осевая
            }
            else if (v < 0.745f) { r = 138; g = 138; b = 136; } // бетон моста
            else { r = 135; g = 88; b = 72; } // кирпичная стенка
            size_t i = (size_t)(y * S + x) * 4;
            pt.rgba[i + 0] = r; pt.rgba[i + 1] = g; pt.rgba[i + 2] = b; pt.rgba[i + 3] = 255;
        }
    }
}

inline void BuildTerrainCPU(PreparedTerrain& out, float tileWorldX, float tileWorldZ)
{
    if (!out.field.active || out.field.gridW < 2 || out.field.gridH < 2) return;
    const int maxDim = 241; // 241*241 = 58081 <= 65535 (uint16_t)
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
                                 float& cr, float& cg, float& cb, float& ca)
{
    outAlphaTest = false; outTransp = false; outDbl = false;
    cr = cg = cb = ca = 1.0f;
    if (matName.empty()) return -1;
    std::string key = tex::LowerStr(matName);
    std::string texFile;
    auto mit = mats.find(key);
    if (mit != mats.end())
    {
        if (mit->second.hasDiffuse)
        {
            cr = mit->second.dr; cg = mit->second.dg; cb = mit->second.db; ca = mit->second.da;
        }
        outAlphaTest = mit->second.alphaTest;
        outTransp = mit->second.transparent;
        outDbl = mit->second.doubleSided;
        texFile = mit->second.diffuseTex;
        if (!subAliases.empty())
        {
            std::string ltex = tex::LowerStr(texFile);
            for (const auto& al : subAliases)
            {
                if (texFile.empty() || tex::LowerStr(al.first) == ltex ||
                    tex::LowerStr(al.first).find("diff") != std::string::npos ||
                    tex::LowerStr(al.first).find("base") != std::string::npos)
                { texFile = al.second; break; }
            }
        }
        if (texFile.empty()) return -1;
    }
    else
    {
        if (!subAliases.empty()) texFile = subAliases[0].second;
        else texFile = matName;
    }

    int idx = LoadAndCacheTexCPU(e, baseDir, out, texMap, texFile, 512);
    if (idx >= 0 && !outTransp && !outAlphaTest && out.texList[idx].hasAlpha &&
        (key.find("tree") != std::string::npos || key.find("leaf") != std::string::npos || key.find("fence") != std::string::npos))
        outAlphaTest = true;
    return idx;
}

inline void PushColTriangle(mini::TerrainField& tf, mini::V3 p0, mini::V3 p1, mini::V3 p2)
{
    if (!std::isfinite(p0.x) || !std::isfinite(p0.y) || !std::isfinite(p0.z) ||
        !std::isfinite(p1.x) || !std::isfinite(p1.y) || !std::isfinite(p1.z) ||
        !std::isfinite(p2.x) || !std::isfinite(p2.y) || !std::isfinite(p2.z)) return;
    if (std::fabs(p0.x) > 1e5f || std::fabs(p0.y) > 1e5f || std::fabs(p0.z) > 1e5f) return;
    mini::V3 n = mini::norm(mini::cross(p1 - p0, p2 - p0));
    if (mini::dot(n, n) < 0.5f) return;
    mini::ColTri ct;
    ct.a = p0; ct.b = p1; ct.c = p2; ct.n = n;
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

// Генератор процедурных дорог по ProceduralRoad.cpp (TObj begin_procedural_roads и строки road*)
struct ProcRoadPt
{
    mini::V3 pos{0, 0, 0};
    ogremesh::M3 rot{{1,0,0},{0,1,0},{0,0,1}};
    float width = 10.0f, bwidth = 1.4f, bheight = 0.2f;
    int type = 0; // 0=auto, 1=flat, 2=left, 3=right, 4=both, 5=bridge, 6=monorail
    int pillar = 1;
};

struct ProcRoadObj
{
    bool collision = true;
    std::string customMat;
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
        int texIdx = -1;
        if (!ro.customMat.empty())
        {
            bool at=false, tr=false, db=false; float cr,cg,cb,ca;
            texIdx = ResolveMapMaterialCPU(e, baseDir, out, mats, texMap, ro.customMat, {}, at, tr, db, cr, cg, cb, ca);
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
            if (effType == 1) // FLAT
            {
                q[1] = pt.pos + pt.rot.mul({0, -ebh, ebw + ew * 0.5f}); q[0] = baseOf(q[1]);
                q[2] = pt.pos + pt.rot.mul({0, -ebh * 0.25f, ebw / 3.0f + ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, -ebh * 0.25f, -ebw / 3.0f - ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, -ebh, -ebw - ew * 0.5f}); q[7] = baseOf(q[6]);
            }
            else if (effType == 4) // BOTH
            {
                q[1] = pt.pos + pt.rot.mul({0, ebh, ebw + ew * 0.5f}); q[0] = baseOf(q[1]);
                q[2] = pt.pos + pt.rot.mul({0, ebh, ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, ebh, -ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, ebh, -ebw - ew * 0.5f}); q[7] = baseOf(q[6]);
            }
            else if (effType == 2) // LEFT
            {
                q[1] = pt.pos + pt.rot.mul({0, -ebh, ebw + ew * 0.5f}); q[0] = baseOf(q[1]);
                q[2] = pt.pos + pt.rot.mul({0, -ebh * 0.25f, ebw / 3.0f + ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, ebh, -ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, ebh, -ebw - ew * 0.5f}); q[7] = baseOf(q[6]);
            }
            else if (effType == 3) // RIGHT
            {
                q[1] = pt.pos + pt.rot.mul({0, ebh, ebw + ew * 0.5f}); q[0] = baseOf(q[1]);
                q[2] = pt.pos + pt.rot.mul({0, ebh, ew * 0.5f});
                q[3] = pt.pos + pt.rot.mul({0, 0, ew * 0.5f});
                q[4] = pt.pos + pt.rot.mul({0, 0, -ew * 0.5f});
                q[5] = pt.pos + pt.rot.mul({0, -ebh * 0.25f, -ebw / 3.0f - ew * 0.5f});
                q[6] = pt.pos + pt.rot.mul({0, -ebh, -ebw - ew * 0.5f}); q[7] = baseOf(q[6]);
            }
            else // BRIDGE / MONORAIL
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
                if (ro.collision && out.field.colTris.size() < 450000)
                    PushColTriangle(out.field, verts[a].p, verts[b].p, verts[c].p);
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

        // Режем на батчи <= 60000 вершин под uint16_t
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
    }
    out.dbgMatsLoaded = (int)mats.size();
    if (progress) *progress = 20;

    struct ODefColBox { float x0, x1, y0, y1, z0, z1, rx, ry, rz; };
    struct ODefData
    {
        int protoIdx = -1;
        bool valid = false;
        float sx = 1, sy = 1, sz = 1;
        bool modeStandard = false;
        std::vector<std::string> colMeshNames;
        std::vector<ODefColBox> colBoxes;
    };
    std::map<std::string, ODefData> odefCache;
    std::map<std::string, ogremesh::RawMesh> colMeshCache;

    auto uploadRawMeshProto = [&](const ogremesh::RawMesh& rm, float sx, float sy, float sz) -> int {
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
            sub.texIdx = ResolveMapMaterialCPU(e, baseDir, out, mats, texMap, sm.material, sm.texAliases,
                                               sub.alphaTest, sub.transparent, sub.doubleSided,
                                               sub.cr, sub.cg, sub.cb, sub.ca);
            sub.vbuf.resize(sm.verts.size() * 8);
            for (size_t i = 0; i < sm.verts.size(); i++)
            {
                const auto& v = sm.verts[i];
                float* d = &sub.vbuf[i * 8];
                d[0] = v.x; d[1] = v.y; d[2] = v.z;
                d[3] = v.nx; d[4] = v.ny; d[5] = v.nz;
                d[6] = v.u; d[7] = v.v;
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
            size_t sc = l.find("//"); if (sc != std::string::npos) l.resize(sc);
            std::string t = tex::TrimStr(l);
            if (!t.empty()) lines.push_back(t);
        }
        if (lines.empty()) { odefCache[key] = od; return nullptr; }
        size_t hdrIdx = 0;
        if (tex::LowerStr(lines[0]) == "lod" && lines.size() > 1) hdrIdx = 1;
        std::string visMesh = lines[hdrIdx];
        if (hdrIdx + 1 < lines.size())
        {
            std::string sl = lines[hdrIdx + 1];
            for (char& ch : sl) if (ch == ',') ch = ' ';
            std::istringstream sis(sl);
            float tx = 1, ty = 1, tz = 1;
            if ((sis >> tx >> ty >> tz) && std::isfinite(tx) && std::isfinite(ty) && std::isfinite(tz))
            { od.sx = tx; od.sy = ty; od.sz = tz; }
        }

        bool inBox = false;
        ODefColBox curBox{0,0,0,0,0,0,0,0,0};
        for (size_t li = hdrIdx + 1; li < lines.size(); li++)
        {
            std::string lt = tex::LowerStr(lines[li]);
            if (lt == "end") break;
            if (lt == "standard") { od.modeStandard = true; continue; }
            if (lt.rfind("mesh", 0) == 0 && lt.size() > 4 && (unsigned char)lt[4] <= ' ')
            {
                std::string cm = tex::TrimStr(lines[li].substr(4));
                if (!cm.empty()) od.colMeshNames.push_back(cm);
            }
            else if (lt == "beginbox") { inBox = true; curBox = {0,0,0,0,0,0,0,0,0}; }
            else if (lt == "endbox") { if (inBox) od.colBoxes.push_back(curBox); inBox = false; }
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
            }
        }

        if (tex::LowerStr(visMesh) != "none")
        {
            std::string mraw;
            ogremesh::RawMesh rm;
            if (ReadMapAssetRel(e, baseDir, visMesh, mraw) && ogremesh::ParseOgreMesh((const uint8_t*)mraw.data(), mraw.size(), rm))
                od.protoIdx = uploadRawMeshProto(rm, od.sx, od.sy, od.sz);
        }
        od.valid = (od.protoIdx >= 0 || !od.colMeshNames.empty() || !od.colBoxes.empty());
        odefCache[key] = od;
        return odefCache[key].valid ? &odefCache[key] : nullptr;
    };

    struct ObjLine { std::string line; bool rotYXZ; };
    struct TreeSpec { float yaw0, yaw1, sc0, sc1, hd, grid; std::string mesh, dens, col; };
    std::vector<ObjLine> allObjs;
    std::vector<ProcRoadObj> procRoads;
    std::vector<TreeSpec> trees;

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
            size_t sc = line.find("//"); if (sc != std::string::npos) line.resize(sc);
            size_t semi = line.find(';'); if (semi != std::string::npos) line.resize(semi);
            std::string t = tex::TrimStr(line);
            if (t.empty()) continue;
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
                if (lt.rfind("smoothing_num_splits", 0) == 0 || lt.rfind("custom_groundmodel", 0) == 0) continue;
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
            if (lt.rfind("collision-tris", 0) == 0 || lt.rfind("grass", 0) == 0 || lt.rfind("grid", 0) == 0 ||
                lt.rfind("set_default_rendering_distance", 0) == 0) continue;
            if (lt.rfind("trees", 0) == 0)
            {
                auto cols = SplitCSV(t.substr(5));
                if (cols.size() >= 8)
                {
                    TreeSpec ts;
                    ts.yaw0 = (float)std::atof(cols[0].c_str()); ts.yaw1 = (float)std::atof(cols[1].c_str());
                    ts.sc0 = (float)std::atof(cols[2].c_str());  ts.sc1 = (float)std::atof(cols[3].c_str());
                    ts.hd = (float)std::atof(cols[4].c_str());
                    std::istringstream sis(cols[7]);
                    std::string cmap, dummy;
                    sis >> ts.mesh >> cmap >> ts.dens >> ts.grid >> ts.col;
                    trees.push_back(ts);
                }
                continue;
            }

            auto cols = SplitCSV(t);
            if (cols.size() >= 7)
            {
                std::string objName; std::istringstream ois(cols[6]); ois >> objName;
                std::string lon = tex::LowerStr(objName);
                if (lon == "truck" || lon == "truck2" || lon == "load" || lon == "machine" || lon == "boat") continue;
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

    auto spawnOneInst = [&](const ODefData* od, float ox, float oy, float oz, float rx, float ry, float rz, bool rotYXZ) {
        // В RoR (TerrainObjectManager.cpp): rot * pitch(-90) если !standard
        ogremesh::M3 rotM = CalcTobjRotM3(rx, ry, rz, rotYXZ);
        if (!od->modeStandard)
            rotM = ogremesh::MulM3(rotM, ogremesh::EulerDegXYZ(-90.0f, 0.0f, 0.0f));
        mini::V3 c0 = rotM.c0 * od->sx, c1 = rotM.c1 * od->sy, c2 = rotM.c2 * od->sz;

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
            out.objects.push_back(inst);
        }

        for (const std::string& cmName : od->colMeshNames)
        {
            const ogremesh::RawMesh* cm = getColMesh(cmName);
            if (cm && out.field.colTris.size() < 450000)
            {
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
                        PushColTriangle(out.field, p0, p1, p2);
                    }
                }
            }
        }
        for (const auto& bx : od->colBoxes)
        {
            ogremesh::M3 bRot = ogremesh::EulerDegZYX(bx.rx, bx.ry, bx.rz);
            auto xf = [&](float x, float y, float z) {
                mini::V3 lp = bRot.mul({x, y, z});
                return c0 * lp.x + c1 * lp.y + c2 * lp.z + mini::V3{ox, oy, oz};
            };
            mini::V3 v000 = xf(bx.x0, bx.y0, bx.z0), v100 = xf(bx.x1, bx.y0, bx.z0);
            mini::V3 v010 = xf(bx.x0, bx.y1, bx.z0), v110 = xf(bx.x1, bx.y1, bx.z0);
            mini::V3 v001 = xf(bx.x0, bx.y0, bx.z1), v101 = xf(bx.x1, bx.y0, bx.z1);
            mini::V3 v011 = xf(bx.x0, bx.y1, bx.z1), v111 = xf(bx.x1, bx.y1, bx.z1);
            PushColTriangle(out.field, v010, v011, v111); PushColTriangle(out.field, v010, v111, v110);
            PushColTriangle(out.field, v000, v101, v001); PushColTriangle(out.field, v000, v100, v101);
            PushColTriangle(out.field, v001, v101, v111); PushColTriangle(out.field, v001, v111, v011);
            PushColTriangle(out.field, v100, v000, v010); PushColTriangle(out.field, v100, v010, v110);
            PushColTriangle(out.field, v101, v100, v110); PushColTriangle(out.field, v101, v110, v111);
            PushColTriangle(out.field, v000, v001, v011); PushColTriangle(out.field, v000, v011, v010);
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

        std::string objName, objType;
        std::istringstream ois(cols[6]);
        ois >> objName >> objType;
        if (objName.empty()) continue;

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
            spawnOneInst(od, ox, oy, oz, rx, ry, rz, allObjs[li].rotYXZ);
        }
    }

    if (progress) *progress = 82;
    BuildProceduralRoadsCPU(e, baseDir, out, mats, texMap, procRoads);

    // Процедурные деревья (trees) по densityMap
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
        float step = std::max(ts.grid > 1.0f ? ts.grid : 24.0f, 24.0f);
        float minStep = std::sqrt(out.field.worldX * out.field.worldZ / 800.0f);
        if (step < minStep) step = minStep;

        uint32_t rng = 9876543u;
        auto frand = [&]() { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) / 16777216.0f; };

        for (float x = 0; x < out.field.worldX && totalTreesPlaced < 1200; x += step)
        {
            for (float z = 0; z < out.field.worldZ && totalTreesPlaced < 1200; z += step)
            {
                int px = std::max(0, std::min(dw - 1, (int)(x / out.field.worldX * dw)));
                int py = std::max(0, std::min(dh - 1, (int)(z / out.field.worldZ * dh)));
                float dens = drgba[(size_t)(py * dw + px) * 4] / 255.0f;
                if (dens < 0.55f) continue;

                float nx = x + (frand() - 0.5f) * step * 0.6f;
                float nz = z + (frand() - 0.5f) * step * 0.6f;
                float ny = 0; mini::V3 gn;
                out.field.sample(nx, nz, ny, gn);
                float yaw = ts.yaw0 + frand() * (ts.yaw1 - ts.yaw0);
                float sc = std::max(0.1f, ts.sc0 + frand() * (ts.sc1 - ts.sc0));
                ogremesh::M3 rm3 = ogremesh::EulerDegXYZ(0.0f, yaw, 0.0f);
                mini::V3 c0 = rm3.c0 * sc, c1 = rm3.c1 * sc, c2 = rm3.c2 * sc;
                mini::V3 lc = out.protos[pIdx].localCenter;
                mini::V3 wc = c0 * lc.x + c1 * lc.y + c2 * lc.z + mini::V3{nx, ny, nz};

                StaticObjectInst inst;
                inst.protoIdx = pIdx;
                inst.cx = wc.x; inst.cy = wc.y; inst.cz = wc.z;
                inst.boundR = out.protos[pIdx].boundRadius * (sc / scMid);
                inst.modelMat[0]  = c0.x; inst.modelMat[1]  = c0.y; inst.modelMat[2]  = c0.z; inst.modelMat[3]  = 0;
                inst.modelMat[4]  = c1.x; inst.modelMat[5]  = c1.y; inst.modelMat[6]  = c1.z; inst.modelMat[7]  = 0;
                inst.modelMat[8]  = c2.x; inst.modelMat[9]  = c2.y; inst.modelMat[10] = c2.z; inst.modelMat[11] = 0;
                inst.modelMat[12] = nx;   inst.modelMat[13] = ny;   inst.modelMat[14] = nz;   inst.modelMat[15] = 1;
                out.objects.push_back(inst);
                totalTreesPlaced++;
            }
        }
    }

    if (progress) *progress = 92;
    out.field.buildColGrid();
    if (progress) *progress = 98;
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

    std::string otcFile;
    std::vector<std::string> tobjFiles;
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
            curSection = tex::LowerStr(t.substr(1, t.size() - 2));
            continue;
        }
        if (curSection == "objects")
        {
            size_t eq = t.find('=');
            std::string fn = tex::TrimStr(eq == std::string::npos ? t : t.substr(0, eq));
            if (!fn.empty()) tobjFiles.push_back(fn);
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = tex::LowerStr(tex::TrimStr(t.substr(0, eq)));
        std::string v = tex::TrimStr(t.substr(eq + 1));
        if (k == "name") out.name = v;
        else if (k == "geometryconfig") otcFile = v;
        else if (k == "startposition") ParseVec3Str(v, out.startX, out.startY, out.startZ);
        else if (k == "water") out.field.hasWater = (v == "1" || tex::LowerStr(v) == "true" || tex::LowerStr(v) == "yes");
        else if (k == "waterline") out.field.waterY = (float)std::atof(v.c_str());
    }
    if (otcFile.empty()) { CloseModZipCache(); outErr = "no GeometryConfig in .terrn2"; return false; }

    std::string otcTxt;
    if (!ReadMapAssetRel(e, baseDir, otcFile, otcTxt)) { CloseModZipCache(); outErr = "cannot read " + otcFile; return false; }

    float worldX = 1024.0f, worldY = 100.0f, worldZ = 1024.0f;
    int pagesX = 0, pagesZ = 0;
    int rawSize = 0, rawBpp = 2;
    bool flipX = false, flipY = false, isFlat = false;
    std::string pageFmt, hmName;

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
        else if (k == "pagesx") pagesX = std::max(0, std::min(3, std::atoi(v.c_str())));
        else if (k == "pagesz") pagesZ = std::max(0, std::min(3, std::atoi(v.c_str())));
        else if (k == "flat") isFlat = (v == "1" || tex::LowerStr(v) == "true");
        else if (k == "pagefileformat") pageFmt = v;
        else if (k == "heightmap.0.0.raw.size") rawSize = std::atoi(v.c_str());
        else if (k == "heightmap.0.0.raw.bpp") rawBpp = std::atoi(v.c_str());
        else if (k == "heightmap.0.0.flipx") flipX = (v == "1" || tex::LowerStr(v) == "true");
        else if (k == "heightmap.0.0.flipy") flipY = (v == "1" || tex::LowerStr(v) == "true");
        else if (k == "heightmap.0.0.filename") hmName = v;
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
    std::vector<LayerSpec> layers;
    std::string page0Name = makePageName(0, 0);
    std::string pageTxt;
    if (ReadMapAssetRel(e, baseDir, page0Name, pageTxt))
    {
        std::vector<std::string> lines;
        std::istringstream piss(pageTxt);
        while (std::getline(piss, line))
        {
            size_t sc = line.find_first_of(";#"); if (sc != std::string::npos) line.resize(sc);
            size_t sl = line.find("//"); if (sl != std::string::npos) line.resize(sl);
            std::string t = tex::TrimStr(line);
            if (!t.empty()) lines.push_back(t);
        }
        if (!lines.empty() && hmName.empty()) hmName = lines[0];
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
            if (!ls.diffTex.empty()) layers.push_back(ls);
        }
    }

    out.field.worldX = worldX;
    out.field.worldZ = worldZ;

    if (isFlat || worldY == 0.0f)
    {
        out.field.gridW = 2; out.field.gridH = 2;
        out.field.heights.assign(4, 0.0f);
    }
    else
    {
        std::string hmBytes;
        if (hmName.empty() || !ReadMapAssetRel(e, baseDir, hmName, hmBytes))
        {
            CloseModZipCache();
            outErr = "cannot load heightmap " + hmName;
            return false;
        }
        std::string lhm = tex::LowerStr(hmName);
        if (lhm.size() >= 4 && lhm.compare(lhm.size() - 4, 4, ".raw") == 0)
        {
            int bpp = (rawBpp == 1) ? 1 : 2;
            int n = rawSize > 1 ? rawSize : (int)std::round(std::sqrt((double)(hmBytes.size() / bpp)));
            if (n < 2 || (size_t)n * (size_t)n * (size_t)bpp > hmBytes.size())
            {
                CloseModZipCache();
                outErr = "invalid raw heightmap size";
                return false;
            }
            int step = 1;
            while ((n - 1) / step + 1 > 513) step *= 2;
            int gw = (n - 1) / step + 1;
            out.field.gridW = gw; out.field.gridH = gw;
            out.field.heights.resize((size_t)gw * (size_t)gw);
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
                    out.field.heights[(size_t)y * (size_t)gw + (size_t)x] = hNorm * worldY;
                }
            }
        }
        else
        {
            int iw = 0, ih = 0, comp = 0;
            stbi_us* p16 = stbi_load_16_from_memory((const stbi_uc*)hmBytes.data(), (int)hmBytes.size(), &iw, &ih, &comp, 1);
            if (!p16 || iw < 2 || ih < 2)
            {
                if (p16) stbi_image_free(p16);
                CloseModZipCache();
                outErr = "cannot decode image heightmap";
                return false;
            }
            int stepX = 1, stepY = 1;
            while ((iw - 1) / stepX + 1 > 513) stepX *= 2;
            while ((ih - 1) / stepY + 1 > 513) stepY *= 2;
            int gw = (iw - 1) / stepX + 1, gh = (ih - 1) / stepY + 1;
            out.field.gridW = gw; out.field.gridH = gh;
            out.field.heights.resize((size_t)gw * (size_t)gh);
            for (int y = 0; y < gh; y++)
            {
                int sy = std::min(ih - 1, y * stepY);
                int rrow = flipY ? (ih - 1 - sy) : sy;
                for (int x = 0; x < gw; x++)
                {
                    int sx = std::min(iw - 1, x * stepX);
                    int rcol = flipX ? (iw - 1 - sx) : sx;
                    float hNorm = (float)p16[(size_t)rrow * (size_t)iw + (size_t)rcol] / 65535.0f;
                    out.field.heights[(size_t)y * (size_t)gw + (size_t)x] = hNorm * worldY;
                }
            }
            stbi_image_free(p16);
        }
    }

    out.field.active = true;
    if (out.startX == 0.0f && out.startZ == 0.0f)
    {
        out.startX = worldX * 0.5f;
        out.startZ = worldZ * 0.5f;
    }
    if (progress) *progress = 10;

    // Загрузка / блендинг текстур земли
    float tileX = 24.0f, tileZ = 24.0f;
    bool hasBlends = false;
    for (size_t i = 1; i < layers.size(); i++)
        if (!layers[i].blendTex.empty()) { hasBlends = true; break; }

    if (layers.size() >= 2 && hasBlends)
    {
        struct DecTex { int w = 0, h = 0; std::vector<uint8_t> rgba; };
        auto decLayer = [&](const std::string& fn, int cap, DecTex& dt) {
            std::string b;
            bool ta = false;
            if (!fn.empty() && ReadMapAssetRel(e, baseDir, fn, b) &&
                tex::DecodeImage(b.data(), b.size(), dt.w, dt.h, ta, dt.rgba))
            {
                while (dt.w > cap || dt.h > cap) tex::Downsample2x(dt.w, dt.h, dt.rgba);
                return dt.w > 0 && dt.h > 0;
            }
            return false;
        };

        DecTex baseT;
        if (decLayer(layers[0].diffTex, 256, baseT))
        {
            const int S = 512;
            out.groundW = S; out.groundH = S;
            out.groundRgba.resize((size_t)S * S * 4, 255);
            for (int y = 0; y < S; y++)
            {
                float wz = ((float)y / (float)S) * worldZ;
                int ty = (int)std::floor((wz / layers[0].worldSize) * baseT.h) % baseT.h;
                if (ty < 0) ty += baseT.h;
                for (int x = 0; x < S; x++)
                {
                    float wx = ((float)x / (float)S) * worldX;
                    int tx = (int)std::floor((wx / layers[0].worldSize) * baseT.w) % baseT.w;
                    if (tx < 0) tx += baseT.w;
                    const uint8_t* sp = &baseT.rgba[(size_t)(ty * baseT.w + tx) * 4];
                    uint8_t* dp = &out.groundRgba[(size_t)(y * S + x) * 4];
                    dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255;
                }
            }
            for (size_t li = 1; li < layers.size(); li++)
            {
                DecTex lt, bt;
                if (layers[li].blendTex.empty() || !decLayer(layers[li].diffTex, 256, lt) || !decLayer(layers[li].blendTex, 512, bt))
                    continue;
                int ch = 0;
                if (layers[li].blendMode == 'G') ch = 1;
                else if (layers[li].blendMode == 'B') ch = 2;
                else if (layers[li].blendMode == 'A') ch = 3;
                float al = layers[li].alpha;
                for (int y = 0; y < S; y++)
                {
                    float fz = (float)y / (float)S;
                    int by = std::min(bt.h - 1, (int)(fz * bt.h));
                    int ty = (int)std::floor((fz * worldZ / layers[li].worldSize) * lt.h) % lt.h;
                    if (ty < 0) ty += lt.h;
                    for (int x = 0; x < S; x++)
                    {
                        float fx = (float)x / (float)S;
                        int bx = std::min(bt.w - 1, (int)(fx * bt.w));
                        float w = std::min(1.0f, (bt.rgba[(size_t)(by * bt.w + bx) * 4 + ch] / 255.0f) * al);
                        if (w <= 0.01f) continue;
                        int tx = (int)std::floor((fx * worldX / layers[li].worldSize) * lt.w) % lt.w;
                        if (tx < 0) tx += lt.w;
                        const uint8_t* sp = &lt.rgba[(size_t)(ty * lt.w + tx) * 4];
                        uint8_t* dp = &out.groundRgba[(size_t)(y * S + x) * 4];
                        for (int c = 0; c < 3; c++)
                            dp[c] = (uint8_t)(dp[c] * (1.0f - w) + sp[c] * w);
                    }
                }
            }
            tileX = worldX; tileZ = worldZ;
            out.hasCustomTex = true;
        }
    }
    else if (!layers.empty() && !layers[0].diffTex.empty())
    {
        tileX = tileZ = layers[0].worldSize;
        std::string texBytes;
        if (ReadMapAssetRel(e, baseDir, layers[0].diffTex, texBytes))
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

    // Генерируем топографическую обзорную карту 256x256 (Survey Map)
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

    BuildTerrainCPU(out, tileX, tileZ);
    LoadTerrainObjectsCPU(e, baseDir, out, tobjFiles, progress);
    CloseModZipCache();
    if (progress) *progress = 100;
    (void)pagesX; (void)pagesZ;
    return true;
}

inline void UploadTerrn2MapGL(PreparedTerrain&& prep, LoadedTerrain& out)
{
    out.destroyGL();
    out = LoadedTerrain();
    out.name = std::move(prep.name);
    out.startX = prep.startX; out.startY = prep.startY; out.startZ = prep.startZ;
    out.field = std::move(prep.field);
    out.hasCustomTex = prep.hasCustomTex;
    out.dbgMatsLoaded = prep.dbgMatsLoaded;
    out.dbgTexOk = prep.dbgTexOk;
    out.dbgTexFail = prep.dbgTexFail;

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

    out.texIds.resize(prep.texList.size(), 0);
    for (size_t i = 0; i < prep.texList.size(); i++)
    {
        if (prep.texList[i].ok)
        {
            while (prep.texList[i].w > 256 || prep.texList[i].h > 256)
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
            gs.alphaTest = ps.alphaTest;
            gs.transparent = ps.transparent;
            gs.doubleSided = ps.doubleSided;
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
        out.field = std::move(prep.field);
        out.hasCustomTex = prep.hasCustomTex;
        out.dbgMatsLoaded = prep.dbgMatsLoaded;
        out.dbgTexOk = prep.dbgTexOk;
        out.dbgTexFail = prep.dbgTexFail;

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
            while (prep.texList[i].w > 256 || prep.texList[i].h > 256)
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
            gs.alphaTest = ps.alphaTest;
            gs.transparent = ps.transparent;
            gs.doubleSided = ps.doubleSided;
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
