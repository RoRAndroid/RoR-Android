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

// ogre_mesh.h — парсер OGRE .mesh v1.x и скиннинг FlexBody / FlexMeshWheel / PropRuntime (руль, педали, стрелки, КПП).
#pragma once

#include "mini_rig.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace ogremesh {

struct MeshVert
{
    float x = 0, y = 0, z = 0, nx = 0, ny = 1, nz = 0, u = 0, v = 0, u1 = 0, v1 = 0, r = 1, g = 1, b = 1, a = 1;
};

struct RawSubMesh
{
    std::string material;
    std::vector<std::pair<std::string, std::string>> texAliases;
    std::vector<MeshVert> verts;
    std::vector<uint32_t> origVertIdx;
    std::vector<uint16_t> indices;
};

struct RawMesh
{
    std::vector<RawSubMesh> subs;
};

namespace detail {

inline uint16_t U16(const uint8_t* p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
inline uint32_t U32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
inline float F32(const uint8_t* p) { float f; std::memcpy(&f, p, 4); return f; }

inline std::string ReadOgreStr(const uint8_t* data, size_t end, size_t& pos)
{
    std::string s;
    while (pos < end)
    {
        char c = (char)data[pos++];
        if (c == '\n') break;
        if (c != '\r') s.push_back(c);
    }
    return s;
}

struct Elem { uint16_t src, type, sem, off, idx; };

inline bool ParseGeometry(const uint8_t* data, size_t start, size_t end, std::vector<MeshVert>& out)
{
    if (start + 4 > end) return false;
    uint32_t vCount = U32(data + start);
    if (vCount == 0 || vCount > 2000000) return false;
    size_t pos = start + 4;

    std::vector<Elem> elems;
    std::vector<std::pair<uint16_t, std::pair<uint16_t, size_t>>> bufs;

    while (pos + 6 <= end)
    {
        uint16_t cid = U16(data + pos);
        uint32_t clen = U32(data + pos + 2);
        if (clen < 6 || pos + clen > end) break;
        size_t subEnd = pos + clen;
        size_t subPos = pos + 6;

        if (cid == 0x5100)
        {
            while (subPos + 6 <= subEnd)
            {
                uint16_t eid = U16(data + subPos);
                uint32_t elen = U32(data + subPos + 2);
                if (elen < 6 || subPos + elen > subEnd) break;
                if (eid == 0x5110 && subPos + 16 <= subEnd)
                {
                    Elem e;
                    e.src = U16(data + subPos + 6);
                    e.type = U16(data + subPos + 8);
                    e.sem = U16(data + subPos + 10);
                    e.off = U16(data + subPos + 12);
                    e.idx = U16(data + subPos + 14);
                    elems.push_back(e);
                }
                subPos += elen;
            }
        }
        else if (cid == 0x5200 && subPos + 4 <= subEnd)
        {
            uint16_t bindIdx = U16(data + subPos);
            uint16_t vSize = U16(data + subPos + 2);
            subPos += 4;
            if (subPos + 6 <= subEnd && U16(data + subPos) == 0x5210)
            {
                uint32_t dlen = U32(data + subPos + 2);
                if (dlen >= 6 && subPos + dlen <= subEnd)
                    bufs.push_back({bindIdx, {vSize, subPos + 6}});
            }
        }
        pos = subEnd;
    }

    bool hasUV0 = false, hasUV1 = false;
    out.assign(vCount, MeshVert{});
    for (const Elem& e : elems)
    {
        if (e.sem != 1 && e.sem != 4 && e.sem != 5 && (e.sem != 7 || e.idx > 1)) continue;
        size_t dataOff = 0; uint16_t vSize = 0; bool found = false;
        for (const auto& b : bufs) if (b.first == e.src) { vSize = b.second.first; dataOff = b.second.second; found = true; break; }
        if (!found || vSize == 0) continue;
        if (e.sem == 7 && e.idx == 0) hasUV0 = true;
        if (e.sem == 7 && e.idx == 1) hasUV1 = true;

        for (uint32_t i = 0; i < vCount; i++)
        {
            size_t vp = dataOff + (size_t)i * vSize + e.off;
            if (e.sem == 1 && e.type == 2 && vp + 12 <= end) { out[i].x = F32(data+vp); out[i].y = F32(data+vp+4); out[i].z = F32(data+vp+8); }
            else if (e.sem == 4 && e.type == 2 && vp + 12 <= end) { out[i].nx = F32(data+vp); out[i].ny = F32(data+vp+4); out[i].nz = F32(data+vp+8); }
            else if (e.sem == 5) {
                if ((e.type == 4 || e.type == 9) && vp + 4 <= end) { out[i].r=data[vp]/255.f; out[i].g=data[vp+1]/255.f; out[i].b=data[vp+2]/255.f; out[i].a=data[vp+3]/255.f; }
                else if (e.type == 10 && vp + 4 <= end) { out[i].b=data[vp]/255.f; out[i].g=data[vp+1]/255.f; out[i].r=data[vp+2]/255.f; out[i].a=data[vp+3]/255.f; }
                else if ((e.type == 2 || e.type == 3) && vp + 12 <= end) { out[i].r=F32(data+vp); out[i].g=F32(data+vp+4); out[i].b=F32(data+vp+8); out[i].a=(e.type==3 && vp+16<=end)?F32(data+vp+12):1.f; }
            }
            else if (e.sem == 7) {
                float tu = 0, tv = 0;
                if (e.type == 0 && vp + 4 <= end) tu = F32(data+vp);
                else if ((e.type == 1 || e.type == 2 || e.type == 3) && vp + 8 <= end) { tu = F32(data+vp); tv = F32(data+vp+4); }
                if (e.idx == 0) { out[i].u = tu; out[i].v = tv; } else { out[i].u1 = tu; out[i].v1 = tv; }
            }
        }
    }
    if (!hasUV0 && hasUV1) for (auto& mv : out) { mv.u = mv.u1; mv.v = mv.v1; }
    return true;
}

} // namespace detail

inline bool ParseOgreMesh(const uint8_t* data, size_t size, RawMesh& out)
{
    using namespace detail;
    out.subs.clear();
    if (!data || size < 16 || U16(data) != 0x1000) return false;
    size_t pos = 2;
    ReadOgreStr(data, size, pos);

    if (pos + 7 > size || U16(data + pos) != 0x3000) return false;
    // В моделях [MeshSerializer_v1.30] clen у 0x3000 и 0x4000 бывает кривым, поэтому читаем чанки последовательно до size
    pos += 7; // 6B header + 1B skeletallyAnimated

    std::vector<MeshVert> sharedVerts;
    while (pos + 6 <= size)
    {
        uint16_t cid = U16(data + pos);
        uint32_t clen = U32(data + pos + 2);

        if (cid == 0x5000)
        {
            if (clen < 6 || pos + clen > size) break;
            ParseGeometry(data, pos + 6, pos + clen, sharedVerts);
            pos += clen;
        }
        else if (cid == 0x4000)
        {
            size_t sp = pos + 6;
            std::string mat = ReadOgreStr(data, size, sp);
            if (sp + 6 > size) break;
            bool useShared = data[sp++] != 0;
            uint32_t idxCount = U32(data + sp); sp += 4;
            bool idx32 = data[sp++] != 0;
            size_t idxBytes = (size_t)idxCount * (idx32 ? 4u : 2u);
            if (sp + idxBytes > size) break;

            std::vector<uint32_t> rawIdx(idxCount);
            if (idx32)
            {
                for (uint32_t i = 0; i < idxCount; i++) { rawIdx[i] = U32(data + sp); sp += 4; }
            }
            else
            {
                for (uint32_t i = 0; i < idxCount; i++) { rawIdx[i] = U16(data + sp); sp += 2; }
            }

            std::vector<MeshVert> localVerts;
            std::vector<std::pair<std::string, std::string>> aliases;
            uint16_t opType = 4;
            while (sp + 6 <= size)
            {
                uint16_t scid = U16(data + sp);
                if (scid != 0x5000 && scid != 0x4010 && scid != 0x4100 && scid != 0x4200)
                    break; // начался следующий верхнеуровневый чанк
                uint32_t sclen = U32(data + sp + 2);
                if (sclen < 6 || sp + sclen > size) break;
                if (scid == 0x5000 && !useShared)
                    ParseGeometry(data, sp + 6, sp + sclen, localVerts);
                else if (scid == 0x4010 && sp + 8 <= sp + sclen)
                    opType = U16(data + sp + 6);
                else if (scid == 0x4200)
                {
                    size_t ap = sp + 6;
                    std::string al = ReadOgreStr(data, sp + sclen, ap);
                    std::string tx = ReadOgreStr(data, sp + sclen, ap);
                    if (!al.empty() && !tx.empty()) aliases.push_back({al, tx});
                }
                sp += sclen;
            }
            pos = sp;

            if (!rawIdx.empty() && (opType == 4 || opType == 5 || opType == 6))
            {
                if (opType == 5 && rawIdx.size() >= 3) {
                    std::vector<uint32_t> tri;
                    for (size_t k = 0; k + 2 < rawIdx.size(); k++) {
                        uint32_t a=rawIdx[k], b=rawIdx[k+1], c=rawIdx[k+2]; if (a==b||b==c||a==c) continue;
                        if (k&1) { tri.push_back(b); tri.push_back(a); tri.push_back(c); } else { tri.push_back(a); tri.push_back(b); tri.push_back(c); }
                    }
                    rawIdx = std::move(tri);
                } else if (opType == 6 && rawIdx.size() >= 3) {
                    std::vector<uint32_t> tri;
                    for (size_t k = 1; k + 1 < rawIdx.size(); k++) { tri.push_back(rawIdx[0]); tri.push_back(rawIdx[k]); tri.push_back(rawIdx[k+1]); }
                    rawIdx = std::move(tri);
                }
                const std::vector<MeshVert>& srcV = useShared ? sharedVerts : localVerts;
                if (!srcV.empty())
                {
                    RawSubMesh sm;
                    sm.material = mat;
                    sm.texAliases = aliases;
                    std::vector<int> remap(srcV.size(), -1);
                    for (size_t k = 0; k + 2 < rawIdx.size(); k += 3)
                    {
                        if (sm.verts.size() + 3 > 65000)
                        {
                            out.subs.push_back(std::move(sm));
                            sm = RawSubMesh();
                            sm.material = mat;
                            sm.texAliases = aliases;
                            std::fill(remap.begin(), remap.end(), -1);
                        }
                        for (int t = 0; t < 3; t++)
                        {
                            uint32_t vi = rawIdx[k + t];
                            if (vi >= srcV.size()) vi = 0;
                            if (remap[vi] < 0)
                            {
                                remap[vi] = (int)sm.verts.size();
                                sm.verts.push_back(srcV[vi]);
                            sm.origVertIdx.push_back(vi);
                            }
                            sm.indices.push_back((uint16_t)remap[vi]);
                        }
                    }
                    if (!sm.indices.empty()) out.subs.push_back(std::move(sm));
                }
            }
        }
        else
        {
            if (clen < 6 || pos + clen > size) break;
            pos += clen;
        }
    }
    return !out.subs.empty();
}

struct M3
{
    mini::V3 c0, c1, c2;
    mini::V3 mul(mini::V3 v) const { return c0 * v.x + c1 * v.y + c2 * v.z; }
    bool invert(M3& out) const
    {
        mini::V3 r0 = mini::cross(c1, c2);
        float det = mini::dot(c0, r0);
        if (std::fabs(det) < 1e-8f) return false;
        float inv = 1.0f / det;
        mini::V3 r1 = mini::cross(c2, c0);
        mini::V3 r2 = mini::cross(c0, c1);
        out.c0 = {r0.x * inv, r1.x * inv, r2.x * inv};
        out.c1 = {r0.y * inv, r1.y * inv, r2.y * inv};
        out.c2 = {r0.z * inv, r1.z * inv, r2.z * inv};
        return true;
    }
};

inline M3 MulM3(const M3& A, const M3& B) { return {A.mul(B.c0), A.mul(B.c1), A.mul(B.c2)}; }

inline void MatFromM3Pos(const M3& o, const mini::V3& p, float m[16])
{
    m[0]  = o.c0.x; m[1]  = o.c0.y; m[2]  = o.c0.z; m[3]  = 0.0f;
    m[4]  = o.c1.x; m[5]  = o.c1.y; m[6]  = o.c1.z; m[7]  = 0.0f;
    m[8]  = o.c2.x; m[9]  = o.c2.y; m[10] = o.c2.z; m[11] = 0.0f;
    m[12] = p.x;    m[13] = p.y;    m[14] = p.z;    m[15] = 1.0f;
}

inline M3 EulerDegZYX(float rxDeg, float ryDeg, float rzDeg)
{
    const float rad = 3.14159265359f / 180.0f;
    float cx = std::cos(rxDeg * rad), sx = std::sin(rxDeg * rad);
    float cy = std::cos(ryDeg * rad), sy = std::sin(ryDeg * rad);
    float cz = std::cos(rzDeg * rad), sz = std::sin(rzDeg * rad);
    M3 Rx{{1, 0, 0}, {0, cx, sx}, {0, -sx, cx}};
    M3 Ry{{cy, 0, -sy}, {0, 1, 0}, {sy, 0, cy}};
    M3 Rz{{cz, sz, 0}, {-sz, cz, 0}, {0, 0, 1}};
    return MulM3(MulM3(Rz, Ry), Rx);
}

inline M3 EulerDegXYZ(float rxDeg, float ryDeg, float rzDeg)
{
    const float rad = 3.14159265359f / 180.0f;
    float cx = std::cos(rxDeg * rad), sx = std::sin(rxDeg * rad);
    float cy = std::cos(ryDeg * rad), sy = std::sin(ryDeg * rad);
    float cz = std::cos(rzDeg * rad), sz = std::sin(rzDeg * rad);
    M3 Rx{{1, 0, 0}, {0, cx, sx}, {0, -sx, cx}};
    M3 Ry{{cy, 0, -sy}, {0, 1, 0}, {sy, 0, cy}};
    M3 Rz{{cz, sz, 0}, {-sz, cz, 0}, {0, 0, 1}};
    return MulM3(MulM3(Rx, Ry), Rz);
}

struct SubMatInfo
{
    unsigned texId = 0, texIdOn = 0, dmgTexId = 0, specTexId = 0;
    float specStr = 0.0f, envStr = 0.0f, shininess = 36.0f;
    float cr = 1, cg = 1, cb = 1, ca = 1, scrollU = 0, scrollV = 0, alphaCut = 0.35f;
    bool hasEmissive = false, isRenderdash = false, alphaTest = false, transparent = false, doubleSided = false, vertexColor = false;
    int vcamIdx = -1, flareIdx = -1;
};

inline float EvalAnimValue(const mini::SimAnim& a, const mini::RigSim& sim)
{
    float v = 0.0f;
    switch (a.src)
    {
    case mini::SimAnim::STEERING_WHEEL: v = sim.steerState(); break;
    case mini::SimAnim::ACCEL:          v = -(sim.throttleInput() + 0.06f); break;
    case mini::SimAnim::BRAKES:         v = -sim.brakeInput(); break;
    case mini::SimAnim::CLUTCH:         v = -std::fabs(1.0f - sim.clutch()); break;
    case mini::SimAnim::PARKING:        v = sim.controls.handbrake ? -1.0f : 0.0f; break;
    case mini::SimAnim::SPEEDO:         v = -(sim.speedMs() / std::fmax(10.0f, sim.speedoMaxKph())) * 3.0f; break;
    case mini::SimAnim::TACHO:          v = -(sim.engineRpm() / std::fmax(100.0f, sim.engineMaxRpm())); break;
    case mini::SimAnim::GEAR_NEUTRAL:   v = (sim.gear() == 0) ? 1.0f : 0.0f; break;
    case mini::SimAnim::GEAR_REVERSE:   v = (sim.gear() < 0) ? 1.0f : 0.0f; break;
    case mini::SimAnim::GEAR_FORWARD:   v = (sim.gear() == a.param) ? 1.0f : 0.0f; break;
    case mini::SimAnim::IGNITION:       v = sim.engineContact() ? 1.0f : 0.0f; break;
    case mini::SimAnim::DIFFLOCK:       v = sim.anyDiffLocked() ? 1.0f : 0.0f; break;
    case mini::SimAnim::TORQUE:         v = -std::fmin(1.0f, std::fabs(sim.engineTorque()) / 2000.0f); break;
    case mini::SimAnim::TURBO:          v = -(sim.hasEngine() ? (sim.engineTurboRpm() / 10000.0f) * 3.34f / 67.0f : 0.0f); break;
    case mini::SimAnim::HEADING:        v = sim.chassisHeadingNorm(); break;
    case mini::SimAnim::ROLL:           v = (sim.chassisRollRad() * 57.29578f) / 180.0f; break;
    case mini::SimAnim::PITCH:          v = (sim.chassisPitchRad() * 57.29578f) / 90.0f; break;
    case mini::SimAnim::AIRSPEED:       v = -sim.airspeedKnots() / 100.0f; break;
    case mini::SimAnim::VVI: {
        float vvi = sim.nodes().empty() ? 0.0f : (sim.nodes()[0].vel.y * 196.85f);
        v = std::fmax(-1.0f, std::fmin(1.0f, -vvi / 6000.0f));
        break;
    }
    case mini::SimAnim::ALTIMETER_1K: {
        float alt = sim.nodes().empty() ? 0.0f : (sim.nodes()[0].pos.y * 1.1811f / 360.0f);
        v = -(alt - std::floor(alt));
        break;
    }
    case mini::SimAnim::ALTIMETER_10K: {
        float alt = sim.nodes().empty() ? 0.0f : (sim.nodes()[0].pos.y * 1.1811f / 3600.0f);
        v = -std::fmin(1.0f, alt - std::floor(alt));
        break;
    }
    case mini::SimAnim::ALTIMETER_100K: {
        float alt = sim.nodes().empty() ? 0.0f : (sim.nodes()[0].pos.y * 1.1811f / 36000.0f);
        v = -std::fmin(1.0f, alt);
        break;
    }
    case mini::SimAnim::AOA: {
        const auto& ws = sim.wingStates();
        float aoa = (ws.size() > 4 && sim.airspeedKnots() >= 10.0f) ? (ws[4].aoa / 25.0f) : 0.0f;
        v = std::fmax(-1.0f, std::fmin(1.0f, -aoa));
        break;
    }
    case mini::SimAnim::FLAP:           v = mini::kFlapAngles[std::max(0, std::min(5, sim.controls.flap_step))]; break;
    case mini::SimAnim::AIR_BRAKE:      v = -sim.controls.airbrake; break;
    case mini::SimAnim::AILERON:        v = sim.hydroAileron(); break;
    case mini::SimAnim::ELEVATOR:       v = sim.hydroElevator(); break;
    case mini::SimAnim::AIR_RUDDER:     v = sim.hydroRudder(); break;
    case mini::SimAnim::BOAT_RUDDER:    v = sim.controls.rudder; break;
    case mini::SimAnim::BOAT_THROTTLE:  v = sim.controls.reverse ? -sim.controls.throttle : sim.controls.throttle; break;
    case mini::SimAnim::AERO_THROTTLE:  v = -sim.controls.aero_throttle; break;
    case mini::SimAnim::AERO_RPM: {
        float pc = sim.aeroRpmPc(a.param);
        float ang = (pc < 60.0f) ? (-5.0f + pc * 1.9167f) : ((pc < 110.0f) ? (110.0f + (pc - 60.0f) * 4.075f) : 314.0f);
        v = -ang / 314.0f;
        break;
    }
    case mini::SimAnim::AERO_TORQUE: {
        const auto& aps = sim.aeroPropStates();
        if (a.param >= 0 && a.param < (int)aps.size() && aps[a.param].max_torque > 1.0f)
            v = (100.0f * aps[a.param].indicated_torque / aps[a.param].max_torque) / 120.0f;
        break;
    }
    case mini::SimAnim::AERO_PITCH: {
        const auto& aps = sim.aeroPropStates();
        if (a.param >= 0 && a.param < (int)aps.size()) v = aps[a.param].pitch / 120.0f;
        break;
    }
    case mini::SimAnim::AERO_STATUS:
        v = sim.aeroFailedAt(a.param) ? 1.0f : (sim.aeroIgnitionAt(a.param) ? 0.5f : 0.0f);
        break;
    case mini::SimAnim::PERMANENT:      v = 1.0f; break;
    case mini::SimAnim::SIGNALSTALK:    v = (sim.blinkMode() == 1) ? -1.0f : (sim.blinkMode() == 2 ? 1.0f : 0.0f); break;
    case mini::SimAnim::EVT_CONTACT:    v = (sim.hasEngine() ? sim.engineContact() : sim.aeroIgnition()) ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_STARTER:    v = sim.engineStarter() ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_LIGHTS:     v = sim.headlightMode() > 0 ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_BLINK_L:    v = (sim.blinkMode() == 1 || sim.blinkMode() == 3) ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_BLINK_R:    v = (sim.blinkMode() == 2 || sim.blinkMode() == 3) ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_BLINK_HZ:   v = (sim.blinkMode() == 3) ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_BEACONS:    v = sim.beacons() ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_PARKBRAKE:  v = sim.controls.handbrake ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_AIRBRAKE:   v = sim.controls.airbrake > 0.1f ? 1.0f : 0.0f; break;
    case mini::SimAnim::EVT_FLAPS:      v = (float)sim.controls.flap_step * 0.2f; break;
    case mini::SimAnim::EVT_REVERSER:   v = sim.controls.reverser ? 1.0f : 0.0f; break;
    case mini::SimAnim::SHIFT_BF:
    {
        int g = sim.gear();
        v = (g < 0) ? 1.0f : (g == 0 ? 0.5f : (float)(g % 2));
        break;
    }
    case mini::SimAnim::SHIFT_LR:
    {
        int g = sim.gear();
        v = (g == 0) ? -0.5f : (g < 0 ? 1.0f : (float)(-((g - 1) / 2)));
        break;
    }
    case mini::SimAnim::SEQ_SHIFT:
        v = -(float)(sim.gear() + 2) / 7.0f;
        break;
    default: break;
    }
    return v * a.ratio;
}

struct PropSub
{
    SubMatInfo mat;
    unsigned vbo = 0, ibo = 0;
    int idxCount = 0;
    std::vector<MeshVert> localVerts;
    std::vector<uint16_t> indices;
};

struct PropRuntime
{
    mini::SimProp def;
    std::vector<PropSub> subs;
    bool isWheel = false;
    std::vector<PropSub> wheelSubs;
    float animRx = 0.0f, animRy = 0.0f, animRz = 0.0f;
    float animOx = 0.0f, animOy = 0.0f, animOz = 0.0f;
    std::vector<float> animDir;
    bool visible = true;
    float modelMat[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    float wheelModelMat[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

    void build(const mini::SimProp& p, const RawMesh* rm, const std::vector<SubMatInfo>& smats,
               const RawMesh* wrm, const std::vector<SubMatInfo>& wmats)
    {
        def = p;
        animRx = p.rx; animRy = p.ry; animRz = p.rz;
        animOx = p.ox; animOy = p.oy; animOz = p.oz;
        animDir.assign(p.anims.size(), 1.0f);
        subs.clear(); wheelSubs.clear();
        auto fill = [](const RawMesh* m, const std::vector<SubMatInfo>& ms, std::vector<PropSub>& out) {
            if (!m) return;
            for (size_t si = 0; si < m->subs.size(); si++)
            {
                PropSub ps;
                if (si < ms.size()) ps.mat = ms[si];
                ps.localVerts = m->subs[si].verts;
                ps.indices = m->subs[si].indices;
                ps.idxCount = (int)ps.indices.size();
                out.push_back(std::move(ps));
            }
        };
        fill(rm, smats, subs);
        isWheel = (p.has_dashboard && wrm != nullptr);
        if (isWheel) fill(wrm, wmats, wheelSubs);
    }

    void update(const mini::RigSim& sim, float dt = 0.016f)
    {
        const auto& nodes = sim.nodes();
        if (nodes.empty()) return;
        float rx = animRx, ry = animRy, rz = animRz;
        float ox = animOx, oy = animOy, oz = animOz;

        for (size_t ai = 0; ai < def.anims.size(); ai++)
        {
            const mini::SimAnim& a = def.anims[ai];
            float val = EvalAnimValue(a, sim) * (ai < animDir.size() ? animDir[ai] : 1.0f);
            if (a.auto_animate)
            {
                float step = val * (dt * 2000.0f);
                float lo = (a.lower == 0.0f) ? ((a.mode & (mini::SimAnim::ROT_X|mini::SimAnim::ROT_Y|mini::SimAnim::ROT_Z)) ? -180.0f : -10.0f) : a.lower;
                float hi = (a.upper == 0.0f) ? ((a.mode & (mini::SimAnim::ROT_X|mini::SimAnim::ROT_Y|mini::SimAnim::ROT_Z)) ?  180.0f :  10.0f) : a.upper;
                auto adv = [&](float& base, float cur) {
                    float v = cur + step;
                    if (v > hi) { if (a.no_flip) { v = hi; if (a.bounce) animDir[ai] *= -1.0f; } else v = lo; }
                    if (v < lo) { if (a.no_flip) { v = lo; if (a.bounce) animDir[ai] *= -1.0f; } else v = hi; }
                    base = v;
                };
                if (a.mode & mini::SimAnim::ROT_X) { adv(animRx, animRx); rx = animRx; }
                if (a.mode & mini::SimAnim::ROT_Y) { adv(animRy, animRy); ry = animRy; }
                if (a.mode & mini::SimAnim::ROT_Z) { adv(animRz, animRz); rz = animRz; }
                if (a.mode & mini::SimAnim::OFF_X) { adv(animOx, animOx); ox = animOx; }
                if (a.mode & mini::SimAnim::OFF_Y) { adv(animOy, animOy); oy = animOy; }
                if (a.mode & mini::SimAnim::OFF_Z) { adv(animOz, animOz); oz = animOz; }
            }
            else
            {
                if (a.mode & mini::SimAnim::ROT_X) rx += val;
                if (a.mode & mini::SimAnim::ROT_Y) ry += val;
                if (a.mode & mini::SimAnim::ROT_Z) rz += val;
                if (a.mode & mini::SimAnim::OFF_X) ox += val;
                if (a.mode & mini::SimAnim::OFF_Y) oy += val;
                if (a.mode & mini::SimAnim::OFF_Z) oz += val;
            }
        }

        M3 rotM = EulerDegZYX(rx, ry, rz);
        mini::V3 pos{nodes[0].pos.x + ox, nodes[0].pos.y + oy, nodes[0].pos.z + oz};
        M3 orient = rotM;

        if (def.ref >= 0 && def.nx >= 0 && def.ny >= 0 &&
            def.ref < (int)nodes.size() && def.nx < (int)nodes.size() && def.ny < (int)nodes.size())
        {
            mini::V3 diffX = nodes[def.nx].pos - nodes[def.ref].pos;
            mini::V3 diffY = nodes[def.ny].pos - nodes[def.ref].pos;
            mini::V3 normal = mini::norm(mini::cross(diffY, diffX));
            pos = nodes[def.ref].pos + diffX * ox + diffY * oy + normal * oz;
            mini::V3 refX = mini::norm(diffX);
            mini::V3 refY = mini::cross(refX, normal);
            orient = MulM3(M3{refX, normal, refY}, rotM);
        }

        visible = true;
        if (def.is_aero_spin || def.is_aero_blade)
        {
            if (def.aero_engine_idx >= 0)
            {
                float rpmPc = sim.aeroRpmPc(def.aero_engine_idx);
                if (def.is_aero_spin) visible = (rpmPc > 18.0f);
                if (def.is_aero_blade) visible = (rpmPc <= 35.0f);
            }
            if (def.aero_scale > 0.01f && std::fabs(def.aero_scale - 1.0f) > 0.01f)
            {
                orient.c0 = orient.c0 * def.aero_scale;
                orient.c1 = orient.c1 * def.aero_scale;
                orient.c2 = orient.c2 * def.aero_scale;
            }
        }
        MatFromM3Pos(orient, pos, modelMat);

        if (isWheel)
        {
            mini::V3 woff = def.wheel_off_set ? mini::V3{def.wox, def.woy, def.woz} : mini::V3{-0.67f, 0.28f, 0.12f};
            mini::V3 wpos = pos + orient.mul(woff);
            float steerDeg = sim.steerState() * def.wheel_rot_deg;
            M3 brot = MulM3(EulerDegZYX(-59.0f, 0.0f, 0.0f), EulerDegZYX(0.0f, steerDeg, 0.0f));
            M3 worient = MulM3(orient, brot);
            MatFromM3Pos(worient, wpos, wheelModelMat);
        }
    }
};

struct FlexSubRuntime
{
    struct Locator
    {
        int ref = 0, nx = 0, ny = 0;
        bool rigid = false;
        mini::V3 lc{0, 0, 0};
        mini::V3 ln{0, 1, 0};
    };
    SubMatInfo mat;
    unsigned vbo = 0, ibo = 0;
    bool gpuInited = false;
    std::vector<Locator> locs;
    std::vector<uint16_t> indices;
    std::vector<float> dynVerts;
    std::vector<uint8_t> damaged;
};

struct FlexRuntime
{
    int camMode = -2;
    std::vector<FlexSubRuntime> subs;
    std::vector<int> usedNodes;
    std::vector<int> usedDmgNodes;
    std::vector<mini::V3> lastPos;
    std::vector<uint8_t> lastDmgFlag;
    size_t lastNodeCount = 0;
    size_t lastSubCount = 0;
    bool cacheValid = false;

    void build(const RawMesh& rm, const mini::SimFlexbody& def, const std::vector<mini::RigSim::N>& nodes,
               const std::vector<SubMatInfo>& subMats)
    {
        camMode = def.cam_mode;
        subs.clear();
        if (nodes.empty()) return;
        M3 rotM = EulerDegZYX(def.rx, def.ry, def.rz);
        mini::V3 pos{nodes[0].pos.x + def.ox, nodes[0].pos.y + def.oy, nodes[0].pos.z + def.oz};
        M3 orient = rotM;
        if (def.ref >= 0 && def.nx >= 0 && def.ny >= 0 &&
            def.ref < (int)nodes.size() && def.nx < (int)nodes.size() && def.ny < (int)nodes.size())
        {
            mini::V3 diffX = nodes[def.nx].pos - nodes[def.ref].pos;
            mini::V3 diffY = nodes[def.ny].pos - nodes[def.ref].pos;
            mini::V3 normal = mini::norm(mini::cross(diffY, diffX));
            pos = nodes[def.ref].pos + diffX * def.ox + diffY * def.oy + normal * def.oz;
            mini::V3 refX = mini::norm(diffX);
            mini::V3 refY = mini::cross(refX, normal);
            orient = MulM3(M3{refX, normal, refY}, rotM);
        }

        std::vector<int> forset = def.forset;
        if (forset.empty())
        {
            for (size_t i = 0; i < nodes.size(); i++)
                if (!nodes[i].tyre) forset.push_back((int)i);
            if (forset.empty()) for (size_t i = 0; i < nodes.size(); i++) forset.push_back((int)i);
        }

        for (size_t si = 0; si < rm.subs.size(); si++)
        {
            const RawSubMesh& src = rm.subs[si];
            FlexSubRuntime fs;
            if (si < subMats.size()) fs.mat = subMats[si];
            fs.indices = src.indices;
            fs.locs.resize(src.verts.size());
            fs.dynVerts.resize(src.verts.size() * 12);

            for (size_t vi = 0; vi < src.verts.size(); vi++)
            {
                const MeshVert& mv = src.verts[vi];
                mini::V3 wp = orient.mul({mv.x, mv.y, mv.z}) + pos;
                mini::V3 wn = mini::norm(orient.mul({mv.nx, mv.ny, mv.nz}));
                fs.dynVerts[vi * 12 + 6] = mv.u; fs.dynVerts[vi * 12 + 7] = mv.v;
                fs.dynVerts[vi * 12 + 8] = mv.r; fs.dynVerts[vi * 12 + 9] = mv.g;
                fs.dynVerts[vi * 12 + 10] = mv.b; fs.dynVerts[vi * 12 + 11] = mv.a;

                auto& loc = fs.locs[vi];
                bool usedForvert = false;
                if (!def.forverts.empty() && vi < src.origVertIdx.size())
                {
                    uint32_t ovi = src.origVertIdx[vi];
                    for (const auto& fv : def.forverts)
                    {
                        if (fv.vert_idx == (int)ovi && fv.ref >= 0 && fv.nx >= 0 && fv.ny >= 0 &&
                            fv.ref < (int)nodes.size() && fv.nx < (int)nodes.size() && fv.ny < (int)nodes.size())
                        {
                            loc.ref = fv.ref; loc.nx = fv.nx; loc.ny = fv.ny;
                            M3 mat{nodes[loc.nx].pos - nodes[loc.ref].pos,
                                   nodes[loc.ny].pos - nodes[loc.ref].pos,
                                   mini::norm(mini::cross(nodes[loc.nx].pos - nodes[loc.ref].pos, nodes[loc.ny].pos - nodes[loc.ref].pos))};
                            M3 inv;
                            if (mat.invert(inv)) { loc.rigid = false; loc.lc = inv.mul(wp - nodes[loc.ref].pos); loc.ln = inv.mul(wn); }
                            else { loc.rigid = true; loc.lc = wp - nodes[loc.ref].pos; loc.ln = wn; }
                            usedForvert = true;
                            break;
                        }
                    }
                }
                if (usedForvert) continue;
                int n0 = forset[0]; float d0 = 1e30f;
                for (int ni : forset)
                {
                    mini::V3 d = wp - nodes[ni].pos;
                    float d2 = mini::dot(d, d);
                    if (d2 < d0) { d0 = d2; n0 = ni; }
                }
                int n1 = n0; float d1 = 1e30f;
                for (int ni : forset)
                {
                    if (ni == n0) continue;
                    mini::V3 d = wp - nodes[ni].pos;
                    float d2 = mini::dot(d, d);
                    if (d2 < d1) { d1 = d2; n1 = ni; }
                }
                int n2 = -1; float d2m = 1e30f;
                mini::V3 vx = mini::norm(nodes[n1].pos - nodes[n0].pos);
                for (int ni : forset)
                {
                    if (ni == n0 || ni == n1) continue;
                    mini::V3 d = wp - nodes[ni].pos;
                    float d2 = mini::dot(d, d);
                    if (d2 < d2m)
                    {
                        mini::V3 vt = mini::norm(nodes[ni].pos - nodes[n0].pos);
                        if (std::fabs(mini::dot(vx, vt)) > 0.70710678f) continue;
                        d2m = d2; n2 = ni;
                    }
                }
                loc.ref = n0; loc.nx = n1; loc.ny = (n2 >= 0 ? n2 : n1);
                M3 mat{nodes[loc.nx].pos - nodes[loc.ref].pos,
                       nodes[loc.ny].pos - nodes[loc.ref].pos,
                       mini::norm(mini::cross(nodes[loc.nx].pos - nodes[loc.ref].pos, nodes[loc.ny].pos - nodes[loc.ref].pos))};
                M3 inv;
                if (n2 >= 0 && mat.invert(inv))
                {
                    loc.rigid = false;
                    loc.lc = inv.mul(wp - nodes[loc.ref].pos);
                    loc.ln = inv.mul(wn);
                }
                else
                {
                    loc.rigid = true;
                    loc.lc = wp - nodes[loc.ref].pos;
                    loc.ln = wn;
                }
            }
            subs.push_back(std::move(fs));
        }
    }

    void buildWheelTyre(const RawMesh& rm, const mini::SimWheel& sw, const std::vector<mini::RigSim::N>& nodes,
                        const std::vector<SubMatInfo>& subMats)
    {
        subs.clear();
        if (nodes.empty() || sw.rays <= 0 || sw.base + sw.rays * 2 > (int)nodes.size()) return;
        const auto& p0 = nodes[sw.axis1].pos;
        const auto& p1 = nodes[sw.axis2].pos;
        mini::V3 pos = (p0 + p1) * 0.5f;
        mini::V3 axis = mini::norm(p0 - p1);
        mini::V3 rAxis = sw.side_left ? (axis * -1.0f) : axis;
        mini::V3 ray0 = nodes[sw.base].pos - p0;
        mini::V3 onorm = mini::norm(mini::cross(rAxis, ray0));
        mini::V3 rRay = mini::cross(rAxis, onorm);
        M3 orient{rAxis, onorm, rRay};

        std::vector<int> forset;
        int startIdx = (sw.rim_base >= 0) ? sw.rim_base : sw.base;
        int endIdx = std::min((int)nodes.size(), sw.base + sw.rays * 2);
        for (int ni = startIdx; ni < endIdx; ni++) forset.push_back(ni);
        if (forset.empty()) return;

        for (size_t si = 0; si < rm.subs.size(); si++)
        {
            const RawSubMesh& src = rm.subs[si];
            FlexSubRuntime fs;
            if (si < subMats.size()) fs.mat = subMats[si];
            fs.indices = src.indices;
            fs.locs.resize(src.verts.size());
            fs.dynVerts.resize(src.verts.size() * 12);

            for (size_t vi = 0; vi < src.verts.size(); vi++)
            {
                const MeshVert& mv = src.verts[vi];
                mini::V3 wp = orient.mul({mv.x, mv.y, mv.z}) + pos;
                mini::V3 wn = mini::norm(orient.mul({mv.nx, mv.ny, mv.nz}));
                fs.dynVerts[vi * 12 + 6] = mv.u; fs.dynVerts[vi * 12 + 7] = mv.v;
                fs.dynVerts[vi * 12 + 8] = mv.r; fs.dynVerts[vi * 12 + 9] = mv.g;
                fs.dynVerts[vi * 12 + 10] = mv.b; fs.dynVerts[vi * 12 + 11] = mv.a;

                auto& loc = fs.locs[vi];
                int n0 = forset[0]; float d0 = 1e30f;
                for (int ni : forset)
                {
                    float d2 = mini::dot(wp - nodes[ni].pos, wp - nodes[ni].pos);
                    if (d2 < d0) { d0 = d2; n0 = ni; }
                }
                int n1 = n0; float d1 = 1e30f;
                for (int ni : forset)
                {
                    if (ni == n0) continue;
                    float d2 = mini::dot(wp - nodes[ni].pos, wp - nodes[ni].pos);
                    if (d2 < d1) { d1 = d2; n1 = ni; }
                }
                int n2 = -1; float d2m = 1e30f;
                mini::V3 vx = mini::norm(nodes[n1].pos - nodes[n0].pos);
                for (int ni : forset)
                {
                    if (ni == n0 || ni == n1) continue;
                    float d2 = mini::dot(wp - nodes[ni].pos, wp - nodes[ni].pos);
                    if (d2 < d2m)
                    {
                        mini::V3 vt = mini::norm(nodes[ni].pos - nodes[n0].pos);
                        if (std::fabs(mini::dot(vx, vt)) > 0.70710678f) continue;
                        d2m = d2; n2 = ni;
                    }
                }
                loc.ref = n0; loc.nx = n1; loc.ny = (n2 >= 0 ? n2 : n1);
                M3 mat{nodes[loc.nx].pos - nodes[loc.ref].pos,
                       nodes[loc.ny].pos - nodes[loc.ref].pos,
                       mini::norm(mini::cross(nodes[loc.nx].pos - nodes[loc.ref].pos, nodes[loc.ny].pos - nodes[loc.ref].pos))};
                M3 inv;
                if (n2 >= 0 && mat.invert(inv))
                {
                    loc.rigid = false;
                    loc.lc = inv.mul(wp - nodes[loc.ref].pos);
                    loc.ln = inv.mul(wn);
                }
                else
                {
                    loc.rigid = true;
                    loc.lc = wp - nodes[loc.ref].pos;
                    loc.ln = wn;
                }
            }
            subs.push_back(std::move(fs));
        }
    }

    void resetDamage()
    {
        cacheValid = false;
        for (FlexSubRuntime& fs : subs)
        {
            if (!fs.mat.dmgTexId) continue;
            std::fill(fs.damaged.begin(), fs.damaged.end(), 0);
            for (size_t i = 0; i < fs.locs.size(); i++) fs.dynVerts[i * 12 + 11] = 0.0f;
        }
    }

    bool update(const std::vector<mini::RigSim::N>& nodes, const std::vector<uint8_t>* nodeContacts = nullptr, bool force = false)
    {
        const auto* nd = nodes.data();
        const size_t nSz = nodes.size();
        if (nSz == 0) return false;
        const size_t ncSz = nodeContacts ? nodeContacts->size() : 0;
        const uint8_t* ncPtr = ncSz ? nodeContacts->data() : nullptr;

        if (!cacheValid || lastNodeCount != nSz || lastSubCount != subs.size())
        {
            usedNodes.clear();
            usedDmgNodes.clear();
            for (const FlexSubRuntime& fs : subs)
            {
                const bool hd = (fs.mat.dmgTexId != 0);
                for (const auto& l : fs.locs)
                {
                    if ((size_t)l.ref < nSz) usedNodes.push_back(l.ref);
                    if (!l.rigid) {
                        if ((size_t)l.nx < nSz) usedNodes.push_back(l.nx);
                        if ((size_t)l.ny < nSz) usedNodes.push_back(l.ny);
                    }
                    if (hd && (size_t)l.ref < nSz) usedDmgNodes.push_back(l.ref);
                }
            }
            std::sort(usedNodes.begin(), usedNodes.end());
            usedNodes.erase(std::unique(usedNodes.begin(), usedNodes.end()), usedNodes.end());
            std::sort(usedDmgNodes.begin(), usedDmgNodes.end());
            usedDmgNodes.erase(std::unique(usedDmgNodes.begin(), usedDmgNodes.end()), usedDmgNodes.end());
            lastPos.resize(usedNodes.size());
            lastDmgFlag.assign(usedDmgNodes.size(), 0);
            lastNodeCount = nSz;
            lastSubCount = subs.size();
            cacheValid = false;
        }

        bool needDmg = false;
        if (ncPtr && !usedDmgNodes.empty())
        {
            for (size_t i = 0; i < usedDmgNodes.size(); i++)
            {
                int ni = usedDmgNodes[i];
                if (!lastDmgFlag[i] && (size_t)ni < ncSz && ncPtr[ni]) { needDmg = true; break; }
            }
        }
        bool moved = force || !cacheValid || needDmg;
        if (!moved)
        {
            for (size_t i = 0; i < usedNodes.size(); i++)
            {
                const mini::V3& p = nd[usedNodes[i]].pos;
                const mini::V3& q = lastPos[i];
                float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
                if (dx * dx + dy * dy + dz * dz > 2.5e-7f) { moved = true; break; }
            }
        }
        if (!moved) return false;
        for (size_t i = 0; i < usedNodes.size(); i++) lastPos[i] = nd[usedNodes[i]].pos;
        if (ncPtr)
            for (size_t i = 0; i < usedDmgNodes.size(); i++)
                if ((size_t)usedDmgNodes[i] < ncSz && ncPtr[usedDmgNodes[i]]) lastDmgFlag[i] = 1;
        cacheValid = true;
        for (FlexSubRuntime& fs : subs)
        {
            const size_t cnt = fs.locs.size();
            const auto* lp = fs.locs.data();
            float* dp = fs.dynVerts.data();
            const bool hasDmg = (fs.mat.dmgTexId != 0);
            uint8_t* dmgP = nullptr;
            if (hasDmg) {
                if (fs.damaged.size() != cnt) fs.damaged.assign(cnt, 0);
                dmgP = fs.damaged.data();
            }
            int pRef = -1, pNx = -1, pNy = -1;
            float dx0 = 0, dx1 = 0, dx2 = 0, dy0 = 0, dy1 = 0, dy2 = 0, dz0 = 0, dz1 = 0, dz2 = 0;
            for (size_t i = 0; i < cnt; i++, dp += 12)
            {
                const auto& l = lp[i];
                const mini::V3& rp = nd[l.ref].pos;
                if (!l.rigid)
                {
                    if (l.ref != pRef || l.nx != pNx || l.ny != pNy) {
                        pRef = l.ref; pNx = l.nx; pNy = l.ny;
                        const mini::V3& xp = nd[l.nx].pos;
                        const mini::V3& yp = nd[l.ny].pos;
                        dx0 = xp.x - rp.x; dx1 = xp.y - rp.y; dx2 = xp.z - rp.z;
                        dy0 = yp.x - rp.x; dy1 = yp.y - rp.y; dy2 = yp.z - rp.z;
                        dz0 = dx1 * dy2 - dx2 * dy1; dz1 = dx2 * dy0 - dx0 * dy2; dz2 = dx0 * dy1 - dx1 * dy0;
                        float zl2 = dz0 * dz0 + dz1 * dz1 + dz2 * dz2;
                        float iz = (zl2 > 1e-12f) ? (1.0f / std::sqrt(zl2)) : 0.0f;
                        dz0 *= iz; dz1 *= iz; dz2 *= iz;
                    }
                    dp[0] = rp.x + dx0 * l.lc.x + dy0 * l.lc.y + dz0 * l.lc.z;
                    dp[1] = rp.y + dx1 * l.lc.x + dy1 * l.lc.y + dz1 * l.lc.z;
                    dp[2] = rp.z + dx2 * l.lc.x + dy2 * l.lc.y + dz2 * l.lc.z;
                    float n0 = dx0 * l.ln.x + dy0 * l.ln.y + dz0 * l.ln.z;
                    float n1 = dx1 * l.ln.x + dy1 * l.ln.y + dz1 * l.ln.z;
                    float n2 = dx2 * l.ln.x + dy2 * l.ln.y + dz2 * l.ln.z;
                    float nl2 = n0 * n0 + n1 * n1 + n2 * n2;
                    float inl = (nl2 > 1e-12f) ? (1.0f / std::sqrt(nl2)) : 0.0f;
                    dp[3] = n0 * inl; dp[4] = n1 * inl; dp[5] = n2 * inl;
                }
                else
                {
                    dp[0] = rp.x + l.lc.x; dp[1] = rp.y + l.lc.y; dp[2] = rp.z + l.lc.z;
                    dp[3] = l.ln.x; dp[4] = l.ln.y; dp[5] = l.ln.z;
                }
                if (hasDmg)
                {
                    if (ncPtr && (size_t)l.ref < ncSz && !dmgP[i] && ncPtr[l.ref]) dmgP[i] = 1;
                    dp[11] = dmgP[i] ? 1.0f : 0.0f;
                }
            }
        }
        return true;
    }
};

struct WheelMeshRuntime
{
    int wheelIdx = 0;
    bool reverseRim = false;
    struct RimSub
    {
        SubMatInfo mat;
        unsigned vbo = 0, ibo = 0;
        int idxCount = 0;
        std::vector<MeshVert> localVerts;
        std::vector<uint16_t> indices;
    };
    std::vector<RimSub> rimSubs;
    float rimModelMat[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

    SubMatInfo tireMat;
    unsigned tireVbo = 0, tireIbo = 0;
    bool tireGpuInited = false;
    bool hasProcTire = true;
    float rimRadius = 0.2f;
    std::vector<uint16_t> tireIndices;
    std::vector<float> tireVerts;

    void build(int wIdx, const mini::RigSim::W& w, bool revRim, float rimR,
               const RawMesh* rimMesh, const std::vector<SubMatInfo>& rimMats, const SubMatInfo& tMat, bool procTire = true)
    {
        wheelIdx = wIdx; reverseRim = revRim; rimRadius = rimR > 0.01f ? rimR : w.radius * 0.6f;
        tireMat = tMat;
        hasProcTire = procTire && (tireMat.ca > 0.01f);
        tireVbo = tireIbo = 0; tireGpuInited = false;
        rimSubs.clear();
        tireVerts.clear();
        tireIndices.clear();
        if (rimMesh)
        {
            for (size_t si = 0; si < rimMesh->subs.size(); si++)
            {
                RimSub rs;
                if (si < rimMats.size()) rs.mat = rimMats[si];
                rs.localVerts = rimMesh->subs[si].verts;
                rs.indices = rimMesh->subs[si].indices;
                rs.idxCount = (int)rs.indices.size();
                rimSubs.push_back(std::move(rs));
            }
        }

        if (!hasProcTire) return;
        int nr = w.rays;
        tireVerts.assign((size_t)(6 * (nr + 1)) * 8, 0.0f);
        static const float vs[6] = {0.00f, 0.23f, 0.27f, 0.73f, 0.77f, 1.00f};
        for (int i = 0; i <= nr; i++)
        {
            float u = (float)i / (float)nr;
            for (int r = 0; r < 6; r++)
            {
                float* d = &tireVerts[(size_t)(i * 6 + r) * 8];
                d[6] = u; d[7] = vs[r];
            }
        }
        tireIndices.resize((size_t)(3 * 10 * nr));
        for (int i = 0; i < nr; i++)
        {
            int k = i * 30;
            for (int r = 0; r < 5; r++)
            {
                int b = k + r * 6;
                tireIndices[b + 0] = (uint16_t)(i * 6 + r);     tireIndices[b + 1] = (uint16_t)(i * 6 + r + 1);     tireIndices[b + 2] = (uint16_t)((i + 1) * 6 + r);
                tireIndices[b + 3] = (uint16_t)(i * 6 + r + 1); tireIndices[b + 4] = (uint16_t)((i + 1) * 6 + r + 1); tireIndices[b + 5] = (uint16_t)((i + 1) * 6 + r);
            }
        }
    }

    void update(const mini::RigSim::W& w, const std::vector<mini::RigSim::N>& nodes)
    {
        if (w.rays <= 0 || w.a1 < 0 || w.a2 < 0 || w.a1 >= (int)nodes.size() || w.a2 >= (int)nodes.size() ||
            w.base < 0 || w.base + w.rays * 2 > (int)nodes.size()) return;
        const auto& p0 = nodes[w.a1].pos;
        const auto& p1 = nodes[w.a2].pos;
        mini::V3 center = (p0 + p1) * 0.5f;
        mini::V3 axis = mini::norm(p0 - p1);
        mini::V3 rAxis = reverseRim ? (axis * -1.0f) : axis;
        mini::V3 ray0 = nodes[w.base].pos - p0;
        mini::V3 onorm = mini::norm(mini::cross(rAxis, ray0));
        mini::V3 rRay = mini::cross(rAxis, onorm);
        M3 rimMat{rAxis, onorm, rRay};

        MatFromM3Pos(rimMat, center, rimModelMat);

        if (!hasProcTire) return;
        int nr = w.rays;
        for (int i = 0; i < nr; i++)
        {
            const auto& vo = nodes[w.base + i * 2].pos;
            const auto& vi = nodes[w.base + i * 2 + 1].pos;
            mini::V3 ro = vo - p0;
            ro = mini::norm(ro - axis * mini::dot(ro, axis));
            mini::V3 ri = vi - p1;
            ri = mini::norm(ri - axis * mini::dot(ri, axis));

            mini::V3 pts[6] = {
                p0 + ro * rimRadius,
                vo - (vo - p0) * 0.05f,
                vo - (vo - vi) * 0.10f,
                vi - (vi - vo) * 0.10f,
                vi - (vi - p1) * 0.05f,
                p1 + ri * rimRadius
            };
            mini::V3 nrms[6] = {axis, ro, ro, ri, ri, axis * -1.0f};
            for (int r = 0; r < 6; r++)
            {
                float* d = &tireVerts[(size_t)(i * 6 + r) * 8];
                d[0] = pts[r].x; d[1] = pts[r].y; d[2] = pts[r].z;
                d[3] = nrms[r].x; d[4] = nrms[r].y; d[5] = nrms[r].z;
            }
        }
        for (int r = 0; r < 6; r++)
        {
            float* dst = &tireVerts[(size_t)(nr * 6 + r) * 8];
            const float* src = &tireVerts[(size_t)r * 8];
            for (int k = 0; k < 6; k++) dst[k] = src[k];
        }
    }
};

struct WingMeshRuntime
{
    int wingIdx = 0;
    SubMatInfo mat;
    unsigned vbo = 0, ibo = 0;
    bool gpuInited = false;
    bool hasControl = false, isStabilator = false, stabilLeft = false;
    float chordRatio = 0.5f, lratio = 0.1f, rratio = 0.1f;
    float airfoilPos[90]{};
    std::vector<float> dynVerts;
    std::vector<uint16_t> indices;

    void build(int idx, const mini::RigSim::WingRuntime& wr, const SubMatInfo& m)
    {
        static const float kRef[90] = {
            0.00f,0.50f,0.00f, 1.00f,0.50f,0.00f,
            0.00f,0.70f,0.03f, 1.00f,0.70f,0.03f, 0.00f,0.30f,0.03f, 1.00f,0.30f,0.03f,
            0.00f,0.90f,0.10f, 1.00f,0.90f,0.10f, 0.00f,0.10f,0.10f, 1.00f,0.10f,0.10f,
            0.00f,1.00f,0.25f, 1.00f,1.00f,0.25f, 0.00f,0.00f,0.25f, 1.00f,0.00f,0.25f,
            0.00f,1.00f,0.50f, 1.00f,1.00f,0.50f, 0.00f,0.00f,0.50f, 1.00f,0.00f,0.50f,
            0.00f,0.75f,0.75f, 1.00f,0.75f,0.75f, 0.00f,0.25f,0.75f, 1.00f,0.25f,0.75f,
            0.00f,0.75f,0.75f, 1.00f,0.75f,0.75f, 0.00f,0.25f,0.75f, 1.00f,0.25f,0.75f,
            0.00f,0.50f,1.00f, 1.00f,0.50f,1.00f, 0.00f,0.50f,1.00f, 1.00f,0.50f,1.00f
        };
        wingIdx = idx; mat = m;
        for (int i = 0; i < 90; i++) airfoilPos[i] = kRef[i];
        char mt = wr.def.control;
        hasControl = (mt != 'n' && mt != 'S' && mt != 'T' && mt != 'U' && mt != 'V');
        isStabilator = (mt == 'S' || mt == 'T' || mt == 'U' || mt == 'V');
        stabilLeft = (mt == 'T' || mt == 'V');
        chordRatio = std::fmax(0.1f, std::fmin(0.95f, wr.def.chord_point));
        lratio = std::fmax(0.02f, wr.lratio);
        rratio = std::fmax(0.02f, wr.rratio);
        if (hasControl)
        {
            airfoilPos[56] = airfoilPos[56+3] = airfoilPos[56+6] = airfoilPos[56+9] = chordRatio;
            airfoilPos[55] = airfoilPos[55+3] = -chordRatio + 1.5f;
            airfoilPos[55+6] = airfoilPos[55+9] = chordRatio - 0.5f;
            for (int i = 0; i < 12; i++) airfoilPos[54 + 12 + i] = airfoilPos[54 + i];
        }

        const int nVerts = 54;
        dynVerts.assign((size_t)nVerts * 8, 0.0f);
        float texlfU = wr.def.tex_coords[0], texlfV = wr.def.tex_coords[1];
        float texrfU = wr.def.tex_coords[2], texrfV = wr.def.tex_coords[3];
        float texlbU = wr.def.tex_coords[4], texlbV = wr.def.tex_coords[5];
        float texrbU = wr.def.tex_coords[6], texrbV = wr.def.tex_coords[7];
        auto setUV = [&](int vi, float tL, bool isRight) {
            float u = isRight ? (texrfU + (texrbU - texrfU) * tL) : (texlfU + (texlbU - texlfU) * tL);
            float v = isRight ? (texrfV + (texrbV - texrfV) * tL) : (texlfV + (texlbV - texlfV) * tL);
            dynVerts[(size_t)vi * 8 + 6] = u;
            dynVerts[(size_t)vi * 8 + 7] = v;
        };
        setUV(0, 0.0f, false); setUV(1, 0.0f, true);
        setUV(2, 0.03f, false); setUV(3, 0.03f, true); setUV(4, 0.03f, false); setUV(5, 0.03f, true);
        setUV(6, 0.10f, false); setUV(7, 0.10f, true); setUV(8, 0.10f, false); setUV(9, 0.10f, true);
        setUV(10, 0.25f, false); setUV(11, 0.25f, true); setUV(12, 0.25f, false); setUV(13, 0.25f, true);
        setUV(14, 0.45f, false); setUV(15, 0.45f, true); setUV(16, 0.45f, false); setUV(17, 0.45f, true);
        float cr = airfoilPos[56];
        setUV(18, cr, false); setUV(19, cr, true); setUV(20, cr, false); setUV(21, cr, true);
        setUV(22, cr, false); setUV(23, cr, true); setUV(24, cr, false); setUV(25, cr, true);
        setUV(26, 1.0f, false); setUV(27, 1.0f, true); setUV(28, 1.0f, false); setUV(29, 1.0f, true);
        for (int i = 0; i < 24; i++) { dynVerts[(size_t)(i + 30) * 8 + 6] = dynVerts[(size_t)i * 8 + 6]; dynVerts[(size_t)(i + 30) * 8 + 7] = dynVerts[(size_t)i * 8 + 7]; }

        indices.clear();
        auto pushT = [&](uint16_t a, uint16_t b, uint16_t c) { indices.push_back(a); indices.push_back(b); indices.push_back(c); };
        pushT(0, 2, 1); pushT(2, 3, 1); pushT(0, 1, 4); pushT(4, 1, 5);
        for (int i = 0; i < 5; i++)
        {
            uint16_t v = (uint16_t)(i * 4 + 2);
            if (i != 4)
            {
                pushT(v, v + 4, v + 1); pushT(v + 4, v + 5, v + 1);
                pushT(v + 2, v + 3, v + 6); pushT(v + 6, v + 3, v + 7);
            }
            if (i == 4)
            {
                pushT(30 + 0, 30 + v + 2, 30 + v); pushT(30 + v + 4, 30 + v, 30 + v + 2);
                pushT(30 + 1, 30 + v + 1, 30 + v + 3); pushT(30 + v + 5, 30 + v + 3, 30 + v + 1);
            }
            else
            {
                pushT(30 + 0, 30 + v + 4, 30 + v); pushT(30 + 0, 30 + v + 2, 30 + v + 6);
                pushT(30 + 1, 30 + v + 1, 30 + v + 5); pushT(30 + 1, 30 + v + 7, 30 + v + 3);
            }
        }
        pushT(22, 26, 23); pushT(26, 27, 23);
        pushT(24, 25, 29); pushT(24, 29, 28);
    }

    void update(const mini::RigSim::WingRuntime& wr, const std::vector<mini::RigSim::N>& nodes)
    {
        const auto& w = wr.def;
        if (w.n[0] < 0) return;
        mini::V3 center = nodes[w.n[0]].pos;
        mini::V3 vx = nodes[w.n[1]].pos - center;
        mini::V3 vyl = nodes[w.n[2]].pos - center;
        mini::V3 vzl = nodes[w.n[4]].pos - center;
        mini::V3 vyr = nodes[w.n[3]].pos - nodes[w.n[1]].pos;
        mini::V3 vzr = nodes[w.n[5]].pos - nodes[w.n[1]].pos;
        mini::V3 fnorm = mini::norm(vx);

        if (hasControl)
        {
            float radius = 1.0f - chordRatio;
            float dRad = wr.deflection / 57.0f;
            airfoilPos[82] = 0.5f + radius * std::sin(dRad) / rratio;
            airfoilPos[79] = 0.5f + radius * std::sin(dRad) / lratio;
            airfoilPos[83] = chordRatio + radius * std::cos(dRad);
            airfoilPos[80] = airfoilPos[89] = airfoilPos[86] = airfoilPos[83];
            airfoilPos[88] = airfoilPos[82];
            airfoilPos[85] = airfoilPos[79];
        }

        mini::V3 lv[54]{};
        if (!wr.broken)
        {
            for (int i = 0; i < 30; i++)
            {
                lv[i] = (i & 1)
                    ? (vx * airfoilPos[i*3] + vyr * airfoilPos[i*3+1] + vzr * airfoilPos[i*3+2])
                    : (vx * airfoilPos[i*3] + vyl * airfoilPos[i*3+1] + vzl * airfoilPos[i*3+2]);
                if (i < 22) lv[i + 30] = lv[i];
            }
            lv[30 + 22] = lv[28]; lv[30 + 23] = lv[29];
        }
        else
        {
            for (int i = 0; i < 30; i++)
            {
                lv[i] = {airfoilPos[i*3] * 0.01f, airfoilPos[i*3+1] * 0.01f, airfoilPos[i*3+2] * 0.01f};
                if (i < 22) lv[i + 30] = lv[i];
            }
            lv[30 + 22] = lv[28]; lv[30 + 23] = lv[29];
        }

        if (isStabilator)
        {
            mini::V3 rcent, raxis;
            if (!stabilLeft)
            {
                rcent = ((nodes[w.n[2]].pos + nodes[w.n[4]].pos) * 0.5f + (nodes[w.n[2]].pos - nodes[w.n[6]].pos) * 0.25f) - center;
                raxis = mini::norm(mini::cross(nodes[w.n[2]].pos - nodes[w.n[0]].pos, nodes[w.n[2]].pos - nodes[w.n[6]].pos));
            }
            else
            {
                rcent = ((nodes[w.n[3]].pos + nodes[w.n[5]].pos) * 0.5f + (nodes[w.n[3]].pos - nodes[w.n[7]].pos) * 0.25f) - center;
                raxis = mini::norm(mini::cross(nodes[w.n[3]].pos - nodes[w.n[1]].pos, nodes[w.n[3]].pos - nodes[w.n[7]].pos));
            }
            float ang = wr.deflection * 3.14159265f / 180.0f;
            for (int i = 0; i < 54; i++) lv[i] = rcent + mini::rotAxisAngle(lv[i] - rcent, raxis, ang);
        }

        mini::V3 nrms[54]{};
        for (size_t k = 0; k + 2 < indices.size(); k += 3)
        {
            uint16_t i0 = indices[k], i1 = indices[k + 1], i2 = indices[k + 2];
            if (i0 >= 30 || i1 >= 30 || i2 >= 30) continue;
            mini::V3 fn = mini::norm(mini::cross(lv[i1] - lv[i0], lv[i2] - lv[i0]));
            nrms[i0] += fn; nrms[i1] += fn; nrms[i2] += fn;
        }
        for (int i = 0; i < 30; i++) nrms[i] = mini::norm(nrms[i]);
        for (int i = 0; i < 24; i++) nrms[i + 30] = (i & 1) ? fnorm : (fnorm * -1.0f);

        for (int i = 0; i < 54; i++)
        {
            mini::V3 wp = center + lv[i];
            float* d = &dynVerts[(size_t)i * 8];
            d[0] = wp.x; d[1] = wp.y; d[2] = wp.z;
            d[3] = nrms[i].x; d[4] = nrms[i].y; d[5] = nrms[i].z;
        }
    }
};

struct AirbrakeMeshRuntime
{
    int idx = 0;
    SubMatInfo mat;
    unsigned vbo = 0, ibo = 0;
    bool gpuInited = false;
    std::vector<float> dynVerts;
    std::vector<uint16_t> indices;

    void build(int i, const mini::SimAirbrake& def, const SubMatInfo& m)
    {
        idx = i; mat = m;
        dynVerts.assign(4 * 8, 0.0f);
        dynVerts[0*8+6] = def.tx1; dynVerts[0*8+7] = def.ty1;
        dynVerts[1*8+6] = def.tx2; dynVerts[1*8+7] = def.ty1;
        dynVerts[2*8+6] = def.tx2; dynVerts[2*8+7] = def.ty2;
        dynVerts[3*8+6] = def.tx1; dynVerts[3*8+7] = def.ty2;
        indices = {0,1,2, 0,2,3, 0,2,1, 0,3,2};
    }

    void update(const mini::RigSim::AirbrakeRuntime& ab, const std::vector<mini::RigSim::N>& nodes)
    {
        const auto& def = ab.def;
        if (def.ref < 0 || def.nx < 0 || def.ny < 0) return;
        mini::V3 dx = nodes[def.nx].pos - nodes[def.ref].pos;
        mini::V3 dy = nodes[def.ny].pos - nodes[def.ref].pos;
        mini::V3 nm = mini::norm(mini::cross(dy, dx));
        mini::V3 rx = mini::norm(dx);
        mini::V3 rz = mini::cross(rx, nm);
        mini::V3 pos = nodes[def.ref].pos + dx * def.ox + dy * def.oy + nm * def.oz;
        float ang = (-ab.ratio * def.max_ang) * 3.14159265f / 180.0f;
        M3 rot = {rx, mini::rotAxisAngle(nm, rx, ang), mini::rotAxisAngle(rz, rx, ang)};
        mini::V3 pts[4] = {
            pos,
            pos + rot.mul({def.width, 0, 0}),
            pos + rot.mul({def.width, 0, def.height}),
            pos + rot.mul({0, 0, def.height})
        };
        mini::V3 nrm = rot.c1;
        for (int k = 0; k < 4; k++)
        {
            float* d = &dynVerts[(size_t)k * 8];
            d[0] = pts[k].x; d[1] = pts[k].y; d[2] = pts[k].z;
            d[3] = nrm.x; d[4] = nrm.y; d[5] = nrm.z;
        }
    }
};

} // namespace ogremesh
