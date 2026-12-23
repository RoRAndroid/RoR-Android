/*
    This file is part of RoR Android (Android port of Rigs of Rods).
    Copyright 2025-2026 RoR Android Contributors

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
    std::string name, parentName, diffuseTex, diffuseTexOn, diffuseAlias, damagedTex, specTex;
    std::map<std::string, std::string> aliases;
    float dr = 1, dg = 1, db = 1, da = 1, er = 0, eg = 0, eb = 0, sr = 0, sg = 0, sb = 0, shininess = 36.0f, scrollU = 0, scrollV = 0;
    bool hasDiffuse = false, hasEmissive = false, hasSpecular = false, hasEnvMap = false, hasShader = false;
    bool transparent = false, alphaTest = false, doubleSided = false, vertexColor = false;
    bool depthWriteExplicit = false, depthWriteOn = true;
    bool hasOwnDiffuseTex = false, hasOwnSpecTex = false, hasOwnDiffuseCol = false, hasOwnSpecCol = false, hasOwnBlend = false, hasOwnAlphaRej = false, hasOwnCull = false;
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

inline uint8_t ExtractMaskChan(uint32_t px, uint32_t mask)
{
    if (!mask) return 0;
    uint32_t t = mask; int sh = 0;
    while ((t & 1u) == 0) { t >>= 1; sh++; }
    return (uint8_t)(((uint64_t)((px & mask) >> sh) * 255ull + (t >> 1)) / t);
}

inline bool DecodeDDS(const uint8_t* data, size_t size, int& outW, int& outH, bool& outAlpha, std::vector<uint8_t>& outRgba)
{
    if (size < 128 || std::memcmp(data, "DDS ", 4) != 0) return false;
    int h = (int)RdU32(data + 12), w = (int)RdU32(data + 16);
    uint32_t mipCount = std::max(1u, RdU32(data + 28)), pfFlags = RdU32(data + 80);
    const char* fourCC = (const char*)(data + 84);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return false;

    size_t offset = 128; int dxtKind = 0; bool premul = false, forceRGBA = false, forceBGRA = false;
    if (pfFlags & 0x4)
    {
        if (!std::memcmp(fourCC, "DXT1", 4)) dxtKind = 1;
        else if (!std::memcmp(fourCC, "DXT2", 4)) { dxtKind = 3; premul = true; }
        else if (!std::memcmp(fourCC, "DXT3", 4)) dxtKind = 3;
        else if (!std::memcmp(fourCC, "DXT4", 4)) { dxtKind = 5; premul = true; }
        else if (!std::memcmp(fourCC, "DXT5", 4)) dxtKind = 5;
        else if (!std::memcmp(fourCC, "DX10", 4))
        {
            if (size < 148) return false;
            uint32_t dxgi = RdU32(data + 128); offset = 148;
            if (dxgi >= 70 && dxgi <= 72) dxtKind = 1;
            else if (dxgi >= 73 && dxgi <= 75) dxtKind = 3;
            else if (dxgi >= 76 && dxgi <= 78) dxtKind = 5;
            else if (dxgi == 28 || dxgi == 29) forceRGBA = true;
            else if (dxgi == 87 || dxgi == 88) forceBGRA = true;
            else return false;
        }
        else return false;
    }

    if (dxtKind > 0)
    {
        size_t blkSize = (dxtKind == 1) ? 8 : 16;
        while ((w > 1024 || h > 1024) && mipCount > 1)
        {
            size_t lb = (size_t)std::max(1, (w + 3) / 4) * (size_t)std::max(1, (h + 3) / 4) * blkSize;
            if (offset + lb >= size) break;
            offset += lb; w = std::max(1, w / 2); h = std::max(1, h / 2); mipCount--;
        }
        int bxC = std::max(1, (w + 3) / 4), byC = std::max(1, (h + 3) / 4);
        if (offset + blkSize > size || offset + (size_t)bxC * byC * blkSize > size + blkSize * 4) return false;
        outRgba.assign((size_t)w * h * 4, 255);
        const uint8_t *src = data + offset, *end = data + size;
        for (int by = 0; by < byC; by++) for (int bx = 0; bx < bxC; bx++)
        {
            if (src + blkSize > end) break;
            uint8_t blk[16][4];
            if (dxtKind == 1) { DecodeDXTBlockColor(src, blk, true); src += 8; }
            else if (dxtKind == 3)
            {
                for (int i = 0; i < 8; i++) { blk[i*2][3] = (src[i] & 0x0F)*17; blk[i*2+1][3] = (src[i] >> 4)*17; }
                DecodeDXTBlockColor(src + 8, blk, false); src += 16;
            }
            else
            {
                uint8_t a[8] = {src[0], src[1]};
                if (a[0] > a[1]) for (int k = 1; k <= 6; k++) a[k+1] = (uint8_t)(((7-k)*a[0]+k*a[1])/7);
                else { for (int k = 1; k <= 4; k++) a[k+1] = (uint8_t)(((5-k)*a[0]+k*a[1])/5); a[6]=0; a[7]=255; }
                uint64_t ab = 0; for (int k = 0; k < 6; k++) ab |= ((uint64_t)src[2+k]) << (k*8);
                for (int i = 0; i < 16; i++) blk[i][3] = a[(ab >> (i*3)) & 7];
                DecodeDXTBlockColor(src + 8, blk, false); src += 16;
            }
            for (int py = 0; py < 4; py++) { int y = by*4+py; if (y >= h) continue;
                for (int px = 0; px < 4; px++) { int x = bx*4+px; if (x >= w) continue;
                    uint8_t *d = &outRgba[(size_t)(y*w+x)*4], *q = blk[py*4+px], al = q[3];
                    if (premul && al > 0 && al < 255) { d[0]=std::min(255,q[0]*255/al); d[1]=std::min(255,q[1]*255/al); d[2]=std::min(255,q[2]*255/al); }
                    else { d[0]=q[0]; d[1]=q[1]; d[2]=q[2]; }
                    d[3]=al;
                }
            }
        }
    }
    else if ((pfFlags & 0x40) || forceRGBA || forceBGRA)
    {
        uint32_t bpp = (forceRGBA || forceBGRA) ? 32 : RdU32(data + 88);
        if (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) return false;
        size_t bpx = bpp / 8;
        if (offset + (size_t)w * h * bpx > size) return false;
        uint32_t rm = RdU32(data+92), gm = RdU32(data+96), bm = RdU32(data+100), am = RdU32(data+104);
        if (forceRGBA) { rm=0xFFu; gm=0xFF00u; bm=0xFF0000u; am=0xFF000000u; }
        else if (forceBGRA) { bm=0xFFu; gm=0xFF00u; rm=0xFF0000u; am=0xFF000000u; }
        else if (!rm && !gm && !bm) {
            if (bpp==16) { rm=0xF800u; gm=0x07E0u; bm=0x001Fu; }
            else if (bpp>=24) { rm=0xFF0000u; gm=0xFF00u; bm=0xFFu; }
            else { rm=0xE0u; gm=0x1Cu; bm=0x03u; }
        }
        bool hasA = ((pfFlags & 0x1) || forceRGBA || forceBGRA) && am;
        outRgba.resize((size_t)w * h * 4);
        const uint8_t* src = data + offset;
        for (size_t i = 0; i < (size_t)w * h; i++)
        {
            uint32_t px = 0; for (size_t b = 0; b < bpx; b++) px |= ((uint32_t)src[i*bpx+b]) << (b*8);
            outRgba[i*4+0] = ExtractMaskChan(px, rm); outRgba[i*4+1] = ExtractMaskChan(px, gm);
            outRgba[i*4+2] = ExtractMaskChan(px, bm); outRgba[i*4+3] = hasA ? ExtractMaskChan(px, am) : 255;
        }
    }
    else if (pfFlags & 0x2)
    {
        if (RdU32(data+88) != 8 || offset + (size_t)w*h > size) return false;
        outRgba.resize((size_t)w*h*4); const uint8_t* src = data + offset;
        for (size_t i = 0; i < (size_t)w*h; i++) { outRgba[i*4]=outRgba[i*4+1]=outRgba[i*4+2]=255; outRgba[i*4+3]=src[i]; }
    }
    else if (pfFlags & 0x20000)
    {
        uint32_t bpp = RdU32(data+88); if (bpp != 8 && bpp != 16) return false;
        size_t bpx = bpp/8; if (offset + (size_t)w*h*bpx > size) return false;
        uint32_t rm = RdU32(data+92), am = RdU32(data+104);
        outRgba.resize((size_t)w*h*4); const uint8_t* src = data + offset;
        for (size_t i = 0; i < (size_t)w*h; i++) {
            uint32_t px = (bpp==16) ? RdU16(src+i*2) : src[i];
            uint8_t l = rm ? ExtractMaskChan(px, rm) : src[i*bpx];
            uint8_t a = am ? ExtractMaskChan(px, am) : (bpp==16 ? src[i*bpx+1] : 255);
            outRgba[i*4]=outRgba[i*4+1]=outRgba[i*4+2]=l; outRgba[i*4+3]=a;
        }
    }
    else return false;

    while (w > 1024 || h > 1024) Downsample2x(w, h, outRgba);
    outAlpha = false;
    for (size_t i = 3; i < outRgba.size(); i += 4) if (outRgba[i] < 250) { outAlpha = true; break; }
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
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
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
    std::istringstream iss(script); std::string rawLine, curUnit, curAlias;
    int depth = 0, techIdx = -1, passIdx = -1, progDepth = -1;
    bool inMat = false, pendingMat = false, inBlk = false, pTech = false, pPass = false, pProg = false, p0Tex = false, uEnv = false, uSpec = false, uNonDiff = false;
    MaterialInfo cur; std::unordered_set<std::string> seen;
    auto commit = [&]() { if (!cur.name.empty()) { std::string lk = LowerStr(cur.name); if (seen.insert(lk).second) out[lk] = cur; } };

    while (std::getline(iss, rawLine))
    {
        std::string line; bool inQ = false;
        for (size_t i = 0; i < rawLine.size(); i++) {
            char c = rawLine[i], nx = (i+1 < rawLine.size()) ? rawLine[i+1] : 0;
            if (inBlk) { if (c=='*' && nx=='/') { inBlk = false; i++; } continue; }
            if (!inQ && c=='/' && nx=='*') { inBlk = true; i++; continue; }
            if (!inQ && c=='/' && nx=='/') break;
            if (c=='"') inQ = !inQ; line.push_back(c);
        }
        auto toks = TokenizeOgreLine(line); if (toks.empty()) continue;
        std::string kw = LowerStr(toks[0]);
        if (!inMat && !pendingMat && kw == "import") continue;

        bool isAbs = (!inMat && !pendingMat && kw == "abstract" && toks.size() >= 3 && LowerStr(toks[1]) == "material");
        bool isReg = (!inMat && !pendingMat && kw == "material" && toks.size() >= 2);
        if (isAbs || isReg)
        {
            size_t ni = isAbs ? 2 : 1;
            cur = MaterialInfo(); curUnit.clear(); curAlias.clear(); uEnv = uSpec = uNonDiff = false;
            techIdx = passIdx = progDepth = -1; pTech = pPass = pProg = p0Tex = false;
            cur.name = toks[ni];
            for (size_t ti = ni + 1; ti < toks.size(); ti++) if (toks[ti] == ":" && ti+1 < toks.size()) { cur.parentName = toks[ti+1]; break; }
            pendingMat = true;
            for (const auto& tk : toks) {
                if (tk == "{") { depth++; inMat = true; pendingMat = false; }
                else if (tk == "}" && inMat && --depth <= 0) { depth = 0; commit(); inMat = false; }
            }
            continue;
        }
        if (inMat && depth == 1 && kw == "technique") { techIdx++; passIdx = -1; pTech = true; }
        if (inMat && depth == 2 && kw == "pass")      { passIdx++; pPass = true; }
        if (inMat && depth == 3 && (kw == "vertex_program_ref" || kw == "fragment_program_ref" || kw == "shadow_caster_vertex_program_ref")) { cur.hasShader = true; pProg = true; }
        for (const auto& tk : toks) {
            if (tk == "{") { if (pendingMat) { inMat=true; pendingMat=false; } pTech=pPass=false; if (pProg) { progDepth=depth+1; pProg=false; } depth++; }
            else if (tk == "}") { if (progDepth>0 && depth==progDepth) progDepth=-1; depth--; if (inMat && depth==2) { curUnit.clear(); curAlias.clear(); uEnv=uSpec=uNonDiff=false; } if (inMat && depth<=0) { depth=0; commit(); inMat=false; } }
        }
        if (!inMat || progDepth > 0) continue;
        if (kw == "set_texture_alias" && toks.size() >= 3) {
            std::string ak = LowerStr(toks[1]), av = toks[2]; cur.aliases[ak] = av;
            if ((!cur.diffuseAlias.empty() && ak == cur.diffuseAlias) || ((ak.find("diff")!=std::string::npos || ak.find("base")!=std::string::npos || ak.find("albedo")!=std::string::npos || ak.find("main")!=std::string::npos) && ak.find("spec")==std::string::npos && ak.find("norm")==std::string::npos && ak.find("bump")==std::string::npos && ak.find("ao")==std::string::npos))
            { cur.diffuseTex = av; cur.hasOwnDiffuseTex = true; }
            if (ak.find("spec") != std::string::npos) { cur.specTex = av; cur.hasOwnSpecTex = true; }
            continue;
        }
        if (techIdx > 0 || (passIdx > 0 && (p0Tex || cur.hasOwnDiffuseTex))) continue;
        if (kw == "texture_unit") {
            curUnit = (toks.size()>=2 && toks[1]!="{") ? LowerStr(toks[1]) : ""; curAlias.clear();
            uEnv = (curUnit.find("env")!=std::string::npos || curUnit.find("cube")!=std::string::npos);
            uSpec = (curUnit.find("spec")!=std::string::npos);
            uNonDiff = uEnv || uSpec || curUnit.find("norm")!=std::string::npos || curUnit.find("bump")!=std::string::npos || curUnit.find("aomap")!=std::string::npos || curUnit=="ao";
        } else if (kw == "texture_alias" && toks.size() >= 2) {
            curAlias = LowerStr(toks[1]);
            if (curAlias.find("env")!=std::string::npos || curAlias.find("cube")!=std::string::npos) { uEnv = uNonDiff = true; }
            else if (curAlias.find("spec")!=std::string::npos) { uSpec = uNonDiff = true; }
            else if (curAlias.find("norm")!=std::string::npos || curAlias.find("bump")!=std::string::npos || curAlias.find("aomap")!=std::string::npos || curAlias=="ao" || curAlias.find("height")!=std::string::npos) { uNonDiff = true; }
        }
        else if (kw == "cubic_texture" || kw == "env_map") { uEnv = uNonDiff = true; cur.hasEnvMap = true; }
        else if (kw == "scroll_anim" && toks.size() >= 3 && !uNonDiff) { cur.scrollU = (float)std::atof(toks[1].c_str()); cur.scrollV = (float)std::atof(toks[2].c_str()); }
        else if (kw == "texture" && toks.size() >= 2) {
            std::string tx = toks[1];
            if (tx != "{") {
                auto ait = cur.aliases.find(LowerStr(tx)); if (ait != cur.aliases.end()) tx = ait->second;
                if (uSpec && cur.specTex.empty()) { cur.specTex = tx; cur.hasOwnSpecTex = true; }
                if (!uEnv) {
                    bool isDU = !uNonDiff && (curUnit.empty() || curUnit.find("diff")!=std::string::npos || curUnit.find("base")!=std::string::npos || curUnit.find("albedo")!=std::string::npos || curUnit.find("col")!=std::string::npos);
                    if (cur.diffuseTex.empty() || isDU) { cur.diffuseTex = tx; cur.hasOwnDiffuseTex = true; if (!curAlias.empty()) cur.diffuseAlias = curAlias; if (passIdx==0) p0Tex = true; }
                }
            }
        } else if (kw == "anim_texture" && toks.size() >= 3 && !uNonDiff) {
            bool nf = (toks.size()>=4 && !toks[2].empty() && std::isdigit((unsigned char)toks[2][0]) && toks[2].find('.')==std::string::npos);
            if (nf) { std::string b = toks[1]; size_t dp = b.find_last_of('.'); cur.diffuseTex = dp!=std::string::npos ? (b.substr(0,dp)+"_0"+b.substr(dp)) : (b+"_0"); cur.diffuseTexOn = dp!=std::string::npos ? (b.substr(0,dp)+"_1"+b.substr(dp)) : (b+"_1"); }
            else { cur.diffuseTex = toks[1]; if (toks.size()>=4 && toks[2].find('.')!=std::string::npos) cur.diffuseTexOn = toks[2]; }
            cur.hasOwnDiffuseTex = true;
        } else if ((kw == "diffuse" || kw == "ambient") && toks.size() >= 2) {
            std::string t1 = LowerStr(toks[1]);
            if (t1 == "vertexcolour" || t1 == "vertexcolor") cur.vertexColor = true;
            else if (kw == "diffuse" && toks.size() >= 4) {
                char* e1 = nullptr; float r = std::strtof(toks[1].c_str(), &e1);
                if (e1 != toks[1].c_str()) {
                    cur.dr = std::max(0.0f, std::min(1.5f, r)); cur.dg = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[2].c_str())));
                    cur.db = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[3].c_str())));
                    cur.da = (toks.size()>=5) ? std::max(0.0f, std::min(1.0f, (float)std::atof(toks[4].c_str()))) : 1.0f;
                    cur.hasDiffuse = cur.hasOwnDiffuseCol = true;
                }
            }
        } else if (kw == "specular" && toks.size() >= 4) {
            char* e1 = nullptr; float r = std::strtof(toks[1].c_str(), &e1);
            if (e1 != toks[1].c_str()) {
                cur.sr = std::max(0.0f, std::min(1.5f, r));
                cur.sg = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[2].c_str())));
                cur.sb = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[3].c_str())));
                float sh = (toks.size() >= 6) ? (float)std::atof(toks[5].c_str()) : ((toks.size() >= 5) ? (float)std::atof(toks[4].c_str()) : 36.0f);
                cur.shininess = std::max(4.0f, std::min(128.0f, sh > 1.0f ? sh : 36.0f));
                cur.hasSpecular = cur.hasOwnSpecCol = ((cur.sr + cur.sg + cur.sb) > 0.05f);
            }
        } else if (kw == "emissive" && toks.size() >= 4 && LowerStr(toks[1]) != "vertexcolour" && LowerStr(toks[1]) != "vertexcolor") {
            char* e1 = nullptr; float r = std::strtof(toks[1].c_str(), &e1);
            if (e1 != toks[1].c_str()) {
                cur.er = std::max(0.0f, std::min(1.5f, r)); cur.eg = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[2].c_str())));
                cur.eb = std::max(0.0f, std::min(1.5f, (float)std::atof(toks[3].c_str()))); cur.hasEmissive = (cur.er+cur.eg+cur.eb > 0.05f);
            }
        } else if (kw == "depth_write" && toks.size() >= 2) {
            cur.depthWriteExplicit = true; cur.depthWriteOn = (LowerStr(toks[1]) != "off" && LowerStr(toks[1]) != "false");
            if (cur.depthWriteOn) cur.transparent = false;
        } else if (kw == "scene_blend" && toks.size() >= 2) {
            std::string b = LowerStr(toks[1]);
            if ((b == "alpha_blend" || b == "add" || b == "src_alpha") && cur.alphaRejVal < 64) {
                cur.hasOwnBlend = true;
                cur.transparent = !(cur.depthWriteExplicit && cur.depthWriteOn) && !(cur.hasShader && !cur.depthWriteExplicit);
            }
        } else if (kw == "alpha_rejection") {
            cur.alphaTest = cur.hasOwnAlphaRej = true;
            for (size_t ti = 1; ti < toks.size(); ti++) if (!toks[ti].empty() && std::isdigit((unsigned char)toks[ti][0])) { cur.alphaRejVal = std::atoi(toks[ti].c_str()); break; }
            if (cur.alphaRejVal >= 64) cur.transparent = false;
        } else if (kw == "cull_hardware" && toks.size() >= 2) {
            cur.hasOwnCull = true; cur.doubleSided = (LowerStr(toks[1]) == "none");
        }
    }
}

inline void ResolveMaterialNode(std::map<std::string, MaterialInfo>& mats, std::map<std::string, int>& st, const std::string& k, int dep)
{
    if (dep > 16 || st[k] != 0) return;
    st[k] = 1;
    auto it = mats.find(k); if (it == mats.end()) { st[k] = 2; return; }
    MaterialInfo& m = it->second;
    if (!m.parentName.empty()) {
        std::string pk = LowerStr(m.parentName); auto pit = mats.find(pk);
        if (pit != mats.end()) {
            ResolveMaterialNode(mats, st, pk, dep + 1);
            const MaterialInfo& p = pit->second;
            for (const auto& pak : p.aliases) if (m.aliases.find(pak.first) == m.aliases.end()) m.aliases[pak.first] = pak.second;
            if (!m.hasOwnDiffuseTex && m.diffuseTex.empty()) { m.diffuseTex = p.diffuseTex; m.diffuseTexOn = p.diffuseTexOn; }
            if (m.diffuseAlias.empty()) m.diffuseAlias = p.diffuseAlias;
            if (!m.hasOwnSpecTex && m.specTex.empty()) m.specTex = p.specTex;
            if (!m.hasOwnDiffuseCol && p.hasDiffuse) { m.dr = p.dr; m.dg = p.dg; m.db = p.db; m.da = p.da; m.hasDiffuse = true; }
            if (!m.hasOwnSpecCol && p.hasSpecular) { m.sr = p.sr; m.sg = p.sg; m.sb = p.sb; m.shininess = p.shininess; m.hasSpecular = true; }
            m.hasEnvMap = m.hasEnvMap || p.hasEnvMap;
            if (!m.hasEmissive && p.hasEmissive) { m.er = p.er; m.eg = p.eg; m.eb = p.eb; m.hasEmissive = true; }
            if (m.scrollU == 0 && m.scrollV == 0) { m.scrollU = p.scrollU; m.scrollV = p.scrollV; }
            if (!m.hasOwnBlend && !m.depthWriteExplicit) { m.transparent = p.transparent; m.depthWriteExplicit = p.depthWriteExplicit; m.depthWriteOn = p.depthWriteOn; }
            if (!m.hasOwnAlphaRej) { m.alphaTest = p.alphaTest; m.alphaRejVal = p.alphaRejVal; }
            if (!m.hasOwnCull) m.doubleSided = p.doubleSided;
            m.vertexColor = m.vertexColor || p.vertexColor; m.hasShader = m.hasShader || p.hasShader;
        }
    }
    if (!m.diffuseAlias.empty()) { auto ait = m.aliases.find(m.diffuseAlias); if (ait != m.aliases.end()) m.diffuseTex = ait->second; }
    for (const auto& akv : m.aliases) if (m.diffuseTex.empty() && (akv.first.find("diff")!=std::string::npos || akv.first.find("base")!=std::string::npos || akv.first.find("albedo")!=std::string::npos)) m.diffuseTex = akv.second;
    if (m.depthWriteExplicit && m.depthWriteOn) m.transparent = false;
    else if (m.hasShader && !m.depthWriteExplicit && m.da >= 0.99f && LowerStr(m.name).find("transparent") == std::string::npos) m.transparent = false;
    st[k] = 2;
}

inline void ResolveMaterialInheritance(std::map<std::string, MaterialInfo>& mats)
{
    std::map<std::string, int> st; std::vector<std::string> ks; ks.reserve(mats.size());
    for (const auto& kv : mats) ks.push_back(kv.first);
    for (const auto& k : ks) ResolveMaterialNode(mats, st, k, 0);
}
} // namespace tex
