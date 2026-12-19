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

// ttf_font.h — загрузка DejaVuSans.ttf через stb_truetype.h в GLES2-атлас (ASCII + Latin-1 + Кириллица).
#pragma once

#include "mods.h"
#include "third_party/stb_truetype.h"
#include <GLES2/gl2.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

class TtfFont
{
public:
    struct Glyph
    {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        float adv = 0;
    };

    unsigned tex = 0;
    float pxHeight = 26.0f;
    float ascentPx = 20.0f;
    float lineHeightPx = 28.0f;
    float capHeightPx = 19.0f;

    bool initFromBuiltin(const char* assetPath = "ror_res/fonts/DejaVuSans.ttf")
    {
        reset();
        std::string raw;
        if (!ReadBuiltinAsset(assetPath, raw) || raw.size() < 256) return false;
        std::vector<uint8_t> ttf(raw.begin(), raw.end());

        stbtt_fontinfo info{};
        if (!stbtt_InitFont(&info, ttf.data(), stbtt_GetFontOffsetForIndex(ttf.data(), 0)))
            return false;

        float sc = stbtt_ScaleForPixelHeight(&info, pxHeight);
        int asc = 0, desc = 0, gap = 0;
        stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
        ascentPx = (float)asc * sc;
        lineHeightPx = (float)(asc - desc + gap) * sc;

        int ax0 = 0, ay0 = 0, ax1 = 0, ay1 = 0;
        stbtt_GetCodepointBitmapBox(&info, 'A', sc, sc, &ax0, &ay0, &ax1, &ay1);
        capHeightPx = std::max(10.0f, (float)(-ay0));

        std::vector<uint32_t> cps;
        for (uint32_t c = 0x0020; c <= 0x007E; c++) cps.push_back(c);
        for (uint32_t c = 0x00A0; c <= 0x00FF; c++) cps.push_back(c);
        cps.push_back(0x0401); // Ё
        for (uint32_t c = 0x0410; c <= 0x044F; c++) cps.push_back(c); // А-Я, а-я
        cps.push_back(0x0451); // ё
        cps.push_back(0x2013); cps.push_back(0x2014); cps.push_back(0x2026); cps.push_back(0x2116);

        const int W = 512, H = 512;
        std::vector<uint8_t> rgba((size_t)W * H * 4, 0);
        int penX = 2, penY = 2, rowH = 0;

        for (uint32_t cp : cps)
        {
            int gidx = stbtt_FindGlyphIndex(&info, (int)cp);
            if (gidx == 0 && cp != 0x0020) continue;

            int adv = 0, lsb = 0;
            stbtt_GetGlyphHMetrics(&info, gidx, &adv, &lsb);

            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            stbtt_GetGlyphBitmapBox(&info, gidx, sc, sc, &x0, &y0, &x1, &y1);
            int gw = x1 - x0, gh = y1 - y0;

            Glyph g;
            g.adv = (float)adv * sc;
            g.x0 = (float)x0; g.y0 = (float)y0;
            g.x1 = (float)x1; g.y1 = (float)y1;

            if (gw > 0 && gh > 0)
            {
                if (penX + gw + 2 >= W) { penX = 2; penY += rowH + 2; rowH = 0; }
                if (penY + gh + 2 >= H) break;

                std::vector<uint8_t> bmp((size_t)gw * gh, 0);
                stbtt_MakeGlyphBitmap(&info, bmp.data(), gw, gh, gw, sc, sc, gidx);
                for (int yy = 0; yy < gh; yy++)
                {
                    for (int xx = 0; xx < gw; xx++)
                    {
                        size_t di = (size_t)((penY + yy) * W + (penX + xx)) * 4;
                        rgba[di + 0] = 255;
                        rgba[di + 1] = 255;
                        rgba[di + 2] = 255;
                        rgba[di + 3] = bmp[(size_t)yy * gw + xx];
                    }
                }
                g.u0 = (float)penX / (float)W;
                g.v0 = (float)penY / (float)H;
                g.u1 = (float)(penX + gw) / (float)W;
                g.v1 = (float)(penY + gh) / (float)H;
                penX += gw + 2;
                rowH = std::max(rowH, gh);
            }
            glyphs_[cp] = g;
        }

        glGenTextures(1, &tex);
        if (!tex) return false;
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        return true;
    }

    void reset()
    {
        if (tex) { glDeleteTextures(1, &tex); tex = 0; }
        glyphs_.clear();
    }

    void lostGL()
    {
        tex = 0;
        glyphs_.clear();
    }

    bool ready() const { return tex != 0 && !glyphs_.empty(); }

    static uint32_t nextUtf8(const char*& p, const char* end)
    {
        unsigned char c = (unsigned char)*p++;
        if (c < 0x80) return c;
        if ((c & 0xE0) == 0xC0 && p < end)
        {
            uint32_t r = ((uint32_t)(c & 0x1F) << 6) | ((uint32_t)((unsigned char)*p++) & 0x3F);
            return r;
        }
        if ((c & 0xF0) == 0xE0 && p + 1 < end)
        {
            uint32_t r = ((uint32_t)(c & 0x0F) << 12) | (((uint32_t)((unsigned char)p[0]) & 0x3F) << 6) | ((uint32_t)((unsigned char)p[1]) & 0x3F);
            p += 2;
            return r;
        }
        if ((c & 0xF8) == 0xF0 && p + 2 < end) { p += 3; return '?'; }
        return '?';
    }

    static void popUtf8Char(std::string& s)
    {
        while (!s.empty() && (((unsigned char)s.back() & 0xC0) == 0x80)) s.pop_back();
        if (!s.empty()) s.pop_back();
    }

    static size_t utf8Len(const std::string& s)
    {
        size_t n = 0;
        for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
        return n;
    }

    float drawScale(float userScale) const
    {
        return (7.8f / capHeightPx) * userScale;
    }

    float measureWidth(const std::string& s, float userScale) const
    {
        float ds = drawScale(userScale);
        float maxW = 0.0f, curW = 0.0f;
        const char* p = s.data();
        const char* end = p + s.size();
        auto qIt = glyphs_.find('?');
        while (p < end)
        {
            uint32_t cp = nextUtf8(p, end);
            if (cp == '\n') { maxW = std::max(maxW, curW); curW = 0.0f; continue; }
            if (cp == '\r') continue;
            auto it = glyphs_.find(cp);
            if (it == glyphs_.end()) it = qIt;
            if (it != glyphs_.end()) curW += it->second.adv * ds;
        }
        return std::max(maxW, curW);
    }

    void appendQuads(float x, float y, const std::string& s, float userScale,
                     float r, float g, float b, float a, std::vector<float>& outVerts) const
    {
        float ds = drawScale(userScale);
        float penX = x;
        float baseY = y + ascentPx * ds - (ascentPx - capHeightPx) * ds * 0.72f;
        float lineStep = lineHeightPx * ds * 0.92f;
        const char* p = s.data();
        const char* end = p + s.size();
        auto qIt = glyphs_.find('?');

        while (p < end)
        {
            uint32_t cp = nextUtf8(p, end);
            if (cp == '\n') { penX = x; baseY += lineStep; continue; }
            if (cp == '\r') continue;
            auto it = glyphs_.find(cp);
            if (it == glyphs_.end()) it = qIt;
            if (it == glyphs_.end()) continue;
            const Glyph& gl = it->second;
            if (gl.u1 > gl.u0 && gl.v1 > gl.v0)
            {
                float gx0 = penX + gl.x0 * ds;
                float gy0 = baseY + gl.y0 * ds;
                float gx1 = penX + gl.x1 * ds;
                float gy1 = baseY + gl.y1 * ds;
                float q[6][8] = {
                    {gx0, gy0, gl.u0, gl.v0, r, g, b, a},
                    {gx1, gy0, gl.u1, gl.v0, r, g, b, a},
                    {gx1, gy1, gl.u1, gl.v1, r, g, b, a},
                    {gx0, gy0, gl.u0, gl.v0, r, g, b, a},
                    {gx1, gy1, gl.u1, gl.v1, r, g, b, a},
                    {gx0, gy1, gl.u0, gl.v1, r, g, b, a}
                };
                outVerts.insert(outVerts.end(), &q[0][0], &q[0][0] + 48);
            }
            penX += gl.adv * ds;
        }
    }

private:
    std::unordered_map<uint32_t, Glyph> glyphs_;
};
