// tex_loader.h — декодер DDS (DXT1/DXT3/DXT5/DX10/RGBA), PNG/JPG/TGA/BMP (stb_image) и парсер .material.
#pragma once

#include <GLES2/gl2.h>
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <unordered_set>

#ifdef ROR_TEX_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#endif
#include "third_party/stb_image.h"

namespace tex {

struct MaterialInfo
{
    std::string name;
    std::string diffuseTex;
    std::string diffuseTexOn;
    float dr = 1.0f, dg = 1.0f, db = 1.0f, da = 1.0f;
    float er = 0.0f, eg = 0.0f, eb = 0.0f;
    bool hasDiffuse = false;
    bool hasEmissive = false;
    bool transparent = false;
    bool alphaTest = false;
    bool doubleSided = false;
    int alphaRejVal = 0;
};

struct LoadedTex
{
    unsigned glTex = 0;
    int w = 0, h = 0;
    bool hasAlpha = false;
};

inline std::string LowerStr(std::string s)
{
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

inline std::string TrimStr(const std::string& s)
{
    size_t a = 0;
    while (a < s.size() && (unsigned char)s[a] <= ' ') a++;
    size_t b = s.size();
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return s.substr(a, b - a);
}

inline uint16_t RdU16(const uint8_t* p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
inline uint32_t RdU32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

inline void Unpack565(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b)
{
    r = (uint8_t)(((c >> 11) & 31) * 255 / 31);
    g = (uint8_t)(((c >> 5) & 63) * 255 / 63);
    b = (uint8_t)((c & 31) * 255 / 31);
}

inline void DecodeDXTBlockColor(const uint8_t* blk, uint8_t rgba[16][4], bool dxt1Alpha)
{
    uint16_t c0 = RdU16(blk), c1 = RdU16(blk + 2);
    uint32_t bits = RdU32(blk + 4);
    uint8_t pal[4][4];
    Unpack565(c0, pal[0][0], pal[0][1], pal[0][2]); pal[0][3] = 255;
    Unpack565(c1, pal[1][0], pal[1][1], pal[1][2]); pal[1][3] = 255;
    if (!dxt1Alpha || c0 > c1)
    {
        for (int i = 0; i < 3; i++)
        {
            pal[2][i] = (uint8_t)((2 * pal[0][i] + pal[1][i] + 1) / 3);
            pal[3][i] = (uint8_t)((pal[0][i] + 2 * pal[1][i] + 1) / 3);
        }
        pal[2][3] = pal[3][3] = 255;
    }
    else
    {
        for (int i = 0; i < 3; i++) { pal[2][i] = (uint8_t)((pal[0][i] + pal[1][i]) / 2); pal[3][i] = 0; }
        pal[2][3] = 255; pal[3][3] = 0;
    }
    for (int i = 0; i < 16; i++)
    {
        uint32_t idx = (bits >> (i * 2)) & 3;
        rgba[i][0] = pal[idx][0]; rgba[i][1] = pal[idx][1]; rgba[i][2] = pal[idx][2];
        if (dxt1Alpha) rgba[i][3] = pal[idx][3];
    }
}

inline void Downsample2x(int& w, int& h, std::vector<uint8_t>& rgba)
{
    int nw = std::max(1, w / 2), nh = std::max(1, h / 2);
    std::vector<uint8_t> out((size_t)nw * (size_t)nh * 4);
    for (int y = 0; y < nh; y++)
    {
        int y0 = std::min(h - 1, y * 2), y1 = std::min(h - 1, y * 2 + 1);
        for (int x = 0; x < nw; x++)
        {
            int x0 = std::min(w - 1, x * 2), x1 = std::min(w - 1, x * 2 + 1);
            const uint8_t* p00 = &rgba[(size_t)(y0 * w + x0) * 4];
            const uint8_t* p10 = &rgba[(size_t)(y0 * w + x1) * 4];
            const uint8_t* p01 = &rgba[(size_t)(y1 * w + x0) * 4];
            const uint8_t* p11 = &rgba[(size_t)(y1 * w + x1) * 4];
            uint8_t* d = &out[(size_t)(y * nw + x) * 4];
            for (int c = 0; c < 4; c++)
                d[c] = (uint8_t)(((int)p00[c] + p10[c] + p01[c] + p11[c] + 2) >> 2);
        }
    }
    w = nw; h = nh;
    rgba.swap(out);
}

inline bool DecodeDDS(const uint8_t* data, size_t size, int& outW, int& outH, bool& outAlpha, std::vector<uint8_t>& outRgba)
{
    if (size < 128 || std::memcmp(data, "DDS ", 4) != 0) return false;
    int h = (int)RdU32(data + 12);
    int w = (int)RdU32(data + 16);
    uint32_t mipCount = RdU32(data + 28);
    uint32_t pfFlags = RdU32(data + 80);
    const char* fourCC = (const char*)(data + 84);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return false;

    size_t offset = 128;
    int dxtKind = 0; // 1=DXT1, 3=DXT3, 5=DXT5
    bool forceUncompRGBA = false, forceUncompBGRA = false;
    if (pfFlags & 0x4)
    {
        if (std::memcmp(fourCC, "DXT1", 4) == 0) dxtKind = 1;
        else if (std::memcmp(fourCC, "DXT3", 4) == 0) dxtKind = 3;
        else if (std::memcmp(fourCC, "DXT5", 4) == 0) dxtKind = 5;
        else if (std::memcmp(fourCC, "DX10", 4) == 0)
        {
            if (size < 148) return false;
            uint32_t dxgi = RdU32(data + 128);
            offset = 148;
            if (dxgi == 70 || dxgi == 71 || dxgi == 72) dxtKind = 1;
            else if (dxgi == 73 || dxgi == 74 || dxgi == 75) dxtKind = 3;
            else if (dxgi == 76 || dxgi == 77 || dxgi == 78) dxtKind = 5;
            else if (dxgi == 28 || dxgi == 29) forceUncompRGBA = true;
            else if (dxgi == 87 || dxgi == 88) forceUncompBGRA = true;
            else return false;
        }
        else return false;
    }

    if (dxtKind > 0)
    {
        size_t blkSize = (dxtKind == 1) ? 8 : 16;
        while ((w > 1024 || h > 1024) && mipCount > 1)
        {
            size_t lvlBytes = (size_t)((w + 3) / 4) * (size_t)((h + 3) / 4) * blkSize;
            if (offset + lvlBytes >= size) break;
            offset += lvlBytes;
            w = std::max(1, w / 2);
            h = std::max(1, h / 2);
            mipCount--;
        }
        int bxCount = (w + 3) / 4, byCount = (h + 3) / 4;
        if (offset + (size_t)bxCount * (size_t)byCount * blkSize > size) return false;

        outRgba.assign((size_t)w * (size_t)h * 4, 255);
        const uint8_t* src = data + offset;
        for (int by = 0; by < byCount; by++)
        {
            for (int bx = 0; bx < bxCount; bx++)
            {
                uint8_t blk[16][4];
                if (dxtKind == 1)
                {
                    DecodeDXTBlockColor(src, blk, true);
                    src += 8;
                }
                else if (dxtKind == 3)
                {
                    for (int i = 0; i < 8; i++)
                    {
                        uint8_t byte = src[i];
                        blk[i * 2][3] = (uint8_t)((byte & 0x0F) * 17);
                        blk[i * 2 + 1][3] = (uint8_t)((byte >> 4) * 17);
                    }
                    DecodeDXTBlockColor(src + 8, blk, false);
                    src += 16;
                }
                else
                {
                    uint8_t a[8];
                    a[0] = src[0]; a[1] = src[1];
                    if (a[0] > a[1])
                    {
                        for (int k = 1; k <= 6; k++) a[k + 1] = (uint8_t)(((7 - k) * a[0] + k * a[1]) / 7);
                    }
                    else
                    {
                        for (int k = 1; k <= 4; k++) a[k + 1] = (uint8_t)(((5 - k) * a[0] + k * a[1]) / 5);
                        a[6] = 0; a[7] = 255;
                    }
                    uint64_t abits = 0;
                    for (int k = 0; k < 6; k++) abits |= ((uint64_t)src[2 + k]) << (k * 8);
                    for (int i = 0; i < 16; i++) blk[i][3] = a[(abits >> (i * 3)) & 7];
                    DecodeDXTBlockColor(src + 8, blk, false);
                    src += 16;
                }

                for (int py = 0; py < 4; py++)
                {
                    int y = by * 4 + py; if (y >= h) continue;
                    for (int px = 0; px < 4; px++)
                    {
                        int x = bx * 4 + px; if (x >= w) continue;
                        uint8_t* dst = &outRgba[(size_t)(y * w + x) * 4];
                        const uint8_t* s = blk[py * 4 + px];
                        dst[0] = s[0]; dst[1] = s[1]; dst[2] = s[2]; dst[3] = s[3];
                    }
                }
            }
        }
    }
    else if ((pfFlags & 0x40) || forceUncompRGBA || forceUncompBGRA)
    {
        uint32_t bpp = (forceUncompRGBA || forceUncompBGRA) ? 32 : RdU32(data + 88);
        if (bpp != 24 && bpp != 32) return false;
        size_t bytesPerPx = bpp / 8;
        if (offset + (size_t)w * (size_t)h * bytesPerPx > size) return false;
        uint32_t rMask = RdU32(data + 92), bMask = RdU32(data + 100), aMask = RdU32(data + 104);
        bool bgr = forceUncompBGRA || (!forceUncompRGBA && (bMask == 0x000000FFu || rMask == 0x00FF0000u));
        bool hasAlpha = (bpp == 32) && (forceUncompRGBA || forceUncompBGRA || ((pfFlags & 0x1) && aMask != 0));
        outRgba.resize((size_t)w * (size_t)h * 4);
        const uint8_t* src = data + offset;
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
        {
            uint8_t c0 = src[i * bytesPerPx + 0], c1 = src[i * bytesPerPx + 1], c2 = src[i * bytesPerPx + 2];
            outRgba[i * 4 + 0] = bgr ? c2 : c0;
            outRgba[i * 4 + 1] = c1;
            outRgba[i * 4 + 2] = bgr ? c0 : c2;
            outRgba[i * 4 + 3] = hasAlpha ? src[i * bytesPerPx + 3] : 255;
        }
    }
    else if (pfFlags & 0x20000)
    {
        uint32_t bpp = RdU32(data + 88);
        if (bpp != 8 && bpp != 16) return false;
        size_t bytesPerPx = bpp / 8;
        if (offset + (size_t)w * (size_t)h * bytesPerPx > size) return false;
        outRgba.resize((size_t)w * (size_t)h * 4);
        const uint8_t* src = data + offset;
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
        {
            uint8_t l = src[i * bytesPerPx];
            outRgba[i * 4 + 0] = l;
            outRgba[i * 4 + 1] = l;
            outRgba[i * 4 + 2] = l;
            outRgba[i * 4 + 3] = (bpp == 16) ? src[i * bytesPerPx + 1] : 255;
        }
    }
    else return false;

    while (w > 1024 || h > 1024) Downsample2x(w, h, outRgba);
    outAlpha = false;
    for (size_t i = 3; i < outRgba.size(); i += 4)
        if (outRgba[i] < 250) { outAlpha = true; break; }
    outW = w; outH = h;
    return true;
}

inline bool DecodeImage(const void* data, size_t size, int& outW, int& outH, bool& outAlpha, std::vector<uint8_t>& outRgba)
{
    if (!data || size < 4) return false;
    if (DecodeDDS((const uint8_t*)data, size, outW, outH, outAlpha, outRgba)) return true;
    int w = 0, h = 0, comp = 0;
    stbi_uc* img = stbi_load_from_memory((const stbi_uc*)data, (int)size, &w, &h, &comp, 4);
    if (!img || w <= 0 || h <= 0) { if (img) stbi_image_free(img); return false; }
    outRgba.assign(img, img + (size_t)w * (size_t)h * 4);
    stbi_image_free(img);
    while (w > 1024 || h > 1024) Downsample2x(w, h, outRgba);
    outAlpha = false;
    for (size_t i = 3; i < outRgba.size(); i += 4)
        if (outRgba[i] < 250) { outAlpha = true; break; }
    outW = w; outH = h;
    return true;
}

inline int NearestPOT(int v)
{
    int p = 4;
    while (p < v && p < 1024) p <<= 1;
    if (p > 4 && (p - v) > (v - (p >> 1))) p >>= 1;
    return std::max(4, std::min(1024, p));
}

inline void ResampleRGBA(int w, int h, const std::vector<uint8_t>& src, int nw, int nh, std::vector<uint8_t>& dst)
{
    dst.resize((size_t)nw * (size_t)nh * 4);
    for (int y = 0; y < nh; y++)
    {
        float sy = ((float)y + 0.5f) * (float)h / (float)nh - 0.5f;
        int y0 = std::max(0, std::min(h - 1, (int)std::floor(sy)));
        int y1 = std::min(h - 1, y0 + 1);
        float fy = std::max(0.0f, sy - (float)y0);
        for (int x = 0; x < nw; x++)
        {
            float sx = ((float)x + 0.5f) * (float)w / (float)nw - 0.5f;
            int x0 = std::max(0, std::min(w - 1, (int)std::floor(sx)));
            int x1 = std::min(w - 1, x0 + 1);
            float fx = std::max(0.0f, sx - (float)x0);
            const uint8_t* p00 = &src[(size_t)(y0 * w + x0) * 4];
            const uint8_t* p10 = &src[(size_t)(y0 * w + x1) * 4];
            const uint8_t* p01 = &src[(size_t)(y1 * w + x0) * 4];
            const uint8_t* p11 = &src[(size_t)(y1 * w + x1) * 4];
            uint8_t* d = &dst[(size_t)(y * nw + x) * 4];
            for (int c = 0; c < 4; c++)
            {
                float top = p00[c] * (1.0f - fx) + p10[c] * fx;
                float bot = p01[c] * (1.0f - fx) + p11[c] * fx;
                d[c] = (uint8_t)std::max(0, std::min(255, (int)std::round(top * (1.0f - fy) + bot * fy)));
            }
        }
    }
}

inline void PreparePOTRGBA(int& w, int& h, std::vector<uint8_t>& rgba)
{
    if (w <= 0 || h <= 0 || rgba.size() < (size_t)w * (size_t)h * 4) return;
    bool pot = ((w & (w - 1)) == 0) && ((h & (h - 1)) == 0);
    if (!pot)
    {
        int nw = NearestPOT(w), nh = NearestPOT(h);
        std::vector<uint8_t> potBuf;
        ResampleRGBA(w, h, rgba, nw, nh, potBuf);
        w = nw; h = nh;
        rgba.swap(potBuf);
    }
}

inline unsigned UploadPreparedGL(int w, int h, const std::vector<uint8_t>& rgba)
{
    if (w <= 0 || h <= 0 || rgba.size() < (size_t)w * (size_t)h * 4) return 0;
    unsigned id = 0;
    glGenTextures(1, &id);
    if (!id) return 0;
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    if (w >= 4 && h >= 4)
    {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    else
    {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}

inline unsigned UploadTextureGL(int w, int h, const std::vector<uint8_t>& rgba)
{
    if (w <= 0 || h <= 0 || rgba.size() < (size_t)w * (size_t)h * 4) return 0;
    bool pot = ((w & (w - 1)) == 0) && ((h & (h - 1)) == 0);
    if (!pot)
    {
        std::vector<uint8_t> tmp = rgba;
        PreparePOTRGBA(w, h, tmp);
        return UploadPreparedGL(w, h, tmp);
    }
    return UploadPreparedGL(w, h, rgba);
}

inline std::vector<std::string> TokenizeOgreLine(const std::string& line)
{
    std::vector<std::string> toks;
    size_t i = 0, n = line.size();
    while (i < n)
    {
        while (i < n && (unsigned char)line[i] <= ' ') i++;
        if (i >= n) break;
        char c = line[i];
        if (c == '{' || c == '}' || c == ':')
        {
            toks.push_back(std::string(1, c));
            i++;
        }
        else if (c == '"')
        {
            i++;
            size_t st = i;
            while (i < n && line[i] != '"') i++;
            toks.push_back(line.substr(st, i - st));
            if (i < n && line[i] == '"') i++;
        }
        else
        {
            size_t st = i;
            while (i < n && (unsigned char)line[i] > ' ' && line[i] != '{' && line[i] != '}' && line[i] != ':' && line[i] != '"') i++;
            toks.push_back(line.substr(st, i - st));
        }
    }
    return toks;
}

inline void ParseOgreMaterialScript(const std::string& script, std::map<std::string, MaterialInfo>& out)
{
    std::istringstream iss(script);
    std::string rawLine;
    int depth = 0;
    bool inMat = false;
    bool pendingMat = false;
    bool inBlkCmt = false;
    MaterialInfo cur;
    std::map<std::string, std::string> aliases;
    std::string curUnit;
    int techIdx = -1, passIdx = -1;
    bool pendingTech = false, pendingPass = false;
    std::unordered_set<std::string> seenInScript;

    while (std::getline(iss, rawLine))
    {
        std::string line;
        bool inQ = false;
        for (size_t i = 0; i < rawLine.size(); i++)
        {
            char c = rawLine[i];
            char nx = (i + 1 < rawLine.size()) ? rawLine[i + 1] : 0;
            if (inBlkCmt)
            {
                if (c == '*' && nx == '/') { inBlkCmt = false; i++; }
                continue;
            }
            if (!inQ && c == '/' && nx == '*') { inBlkCmt = true; i++; continue; }
            if (!inQ && c == '/' && nx == '/') break;
            if (c == '"') inQ = !inQ;
            line.push_back(c);
        }

        auto toks = TokenizeOgreLine(line);
        if (toks.empty()) continue;

        if (!inMat && !pendingMat && LowerStr(toks[0]) == "material" && toks.size() >= 2)
        {
            cur = MaterialInfo();
            aliases.clear();
            curUnit.clear();
            techIdx = -1; passIdx = -1;
            pendingTech = pendingPass = false;
            std::string name = toks[1];
            std::string parent;
            for (size_t ti = 2; ti < toks.size(); ti++)
            {
                if (toks[ti] == ":" && ti + 1 < toks.size()) { parent = toks[ti + 1]; break; }
            }
            if (!parent.empty())
            {
                auto pit = out.find(LowerStr(parent));
                if (pit != out.end()) cur = pit->second;
            }
            cur.name = name;
            pendingMat = true;
            for (const std::string& tk : toks)
            {
                if (tk == "{") { depth++; inMat = true; pendingMat = false; }
                else if (tk == "}" && inMat)
                {
                    depth--;
                    if (depth <= 0) { depth = 0; if (!cur.name.empty()) { std::string lk = LowerStr(cur.name); if (seenInScript.insert(lk).second) out[lk] = cur; } inMat = false; }
                }
            }
            continue;
        }

        std::string kw = LowerStr(toks[0]);
        if (inMat && depth == 1 && kw == "technique") { techIdx++; passIdx = -1; pendingTech = true; }
        if (inMat && depth == 2 && kw == "pass")      { passIdx++; pendingPass = true; }

        for (const std::string& tk : toks)
        {
            if (tk == "{")
            {
                if (pendingMat) { inMat = true; pendingMat = false; }
                if (pendingTech) pendingTech = false;
                if (pendingPass) pendingPass = false;
                depth++;
            }
            else if (tk == "}")
            {
                depth--;
                if (inMat && depth == 2) curUnit.clear();
                if (inMat && depth <= 0)
                {
                    depth = 0;
                    if (!cur.name.empty()) { std::string lk = LowerStr(cur.name); if (seenInScript.insert(lk).second) out[lk] = cur; }
                    inMat = false;
                }
            }
        }

        if (!inMat) continue;
        if (kw == "set_texture_alias" && toks.size() >= 3)
        {
            std::string ak = LowerStr(toks[1]), av = toks[2];
            aliases[ak] = av;
            if (cur.diffuseTex.empty() || ak.find("diff") != std::string::npos || ak.find("base") != std::string::npos)
                cur.diffuseTex = av;
            continue;
        }
        // Игнорируем 2-й и последующие technique/pass (specular add pass, shadow_caster и т.п.),
        // чтобы не затирать базовую текстуру, diffuse и прозрачность!
        if (techIdx > 0 || passIdx > 0) continue;

        if (kw == "texture_unit")
        {
            curUnit = (toks.size() >= 2 && toks[1] != "{") ? LowerStr(toks[1]) : "";
        }
        else if (kw == "texture" && toks.size() >= 2)
        {
            std::string tex = toks[1];
            if (tex != "{")
            {
                auto ait = aliases.find(LowerStr(tex));
                if (ait != aliases.end()) tex = ait->second;
                bool isSpec = curUnit.find("spec") != std::string::npos || curUnit.find("norm") != std::string::npos || curUnit.find("bump") != std::string::npos;
                bool isDiffUnit = !isSpec && (curUnit.empty() ||
                    curUnit.find("diff") != std::string::npos ||
                    curUnit.find("base") != std::string::npos ||
                    curUnit.find("albedo") != std::string::npos ||
                    curUnit.find("col") != std::string::npos);
                if (cur.diffuseTex.empty() || isDiffUnit)
                    cur.diffuseTex = tex;
            }
        }
        else if (kw == "anim_texture" && toks.size() >= 3)
        {
            // Формат 1: anim_texture base.png 2 0  -> base_0.png, base_1.png
            // Формат 2: anim_texture f0.png f1.png 0 -> f0.png, f1.png
            bool isNumFrames = (toks.size() >= 4 && !toks[2].empty() && std::isdigit((unsigned char)toks[2][0]) && toks[2].find('.') == std::string::npos);
            if (isNumFrames)
            {
                std::string base = toks[1];
                size_t dp = base.find_last_of('.');
                if (dp != std::string::npos)
                {
                    cur.diffuseTex = base.substr(0, dp) + "_0" + base.substr(dp);
                    cur.diffuseTexOn = base.substr(0, dp) + "_1" + base.substr(dp);
                }
                else
                {
                    cur.diffuseTex = base + "_0";
                    cur.diffuseTexOn = base + "_1";
                }
            }
            else
            {
                cur.diffuseTex = toks[1];
                if (toks.size() >= 4 && toks[2].find('.') != std::string::npos) cur.diffuseTexOn = toks[2];
            }
        }
        else if (kw == "diffuse" && toks.size() >= 4)
        {
            if (LowerStr(toks[1]) != "vertexcolour" && LowerStr(toks[1]) != "vertexcolor")
            {
                char* e1 = nullptr;
                float r = std::strtof(toks[1].c_str(), &e1);
                if (e1 != toks[1].c_str())
                {
                    cur.dr = std::max(0.0f, std::min(1.5f, r));
                    cur.dg = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[2].c_str())));
                    cur.db = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[3].c_str())));
                    cur.da = (toks.size() >= 5) ? std::max(0.0f, std::min(1.0f, (float)std::atof(toks[4].c_str()))) : 1.0f;
                    cur.hasDiffuse = true;
                }
            }
        }
        else if (kw == "emissive" && toks.size() >= 4)
        {
            if (LowerStr(toks[1]) != "vertexcolour" && LowerStr(toks[1]) != "vertexcolor")
            {
                char* e1 = nullptr;
                float r = std::strtof(toks[1].c_str(), &e1);
                if (e1 != toks[1].c_str())
                {
                    cur.er = std::max(0.0f, std::min(1.5f, r));
                    cur.eg = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[2].c_str())));
                    cur.eb = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[3].c_str())));
                    cur.hasEmissive = (cur.er + cur.eg + cur.eb > 0.05f);
                }
            }
        }
        else if (kw == "scene_blend" && toks.size() >= 2)
        {
            std::string b = LowerStr(toks[1]);
            if ((b == "alpha_blend" || b == "add" || b == "src_alpha") && cur.alphaRejVal < 64)
                cur.transparent = true;
        }
        else if (kw == "alpha_rejection")
        {
            cur.alphaTest = true;
            for (size_t ti = 1; ti < toks.size(); ti++)
            {
                if (!toks[ti].empty() && std::isdigit((unsigned char)toks[ti][0]))
                { cur.alphaRejVal = std::atoi(toks[ti].c_str()); break; }
            }
            if (cur.alphaRejVal >= 64) cur.transparent = false;
        }
        else if (kw == "cull_hardware" && toks.size() >= 2 && LowerStr(toks[1]) == "none")
        {
            cur.doubleSided = true;
        }
    }
}

} // namespace tex
