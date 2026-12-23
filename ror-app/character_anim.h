// Authentic Rigs of Rods animated character loader (character.mesh + character.skeleton)
// Binary OGRE MeshSerializer_v1.100 & SkeletonSerializer_v1.80 + CPU Linear Blend Skinning.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace rorchar {

struct Vec3 { float x = 0, y = 0, z = 0; };
struct Quat { float x = 0, y = 0, z = 0, w = 1; };

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }

inline Quat qNorm(Quat q) {
    float l = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
    if (l < 1e-6f) return {0, 0, 0, 1};
    float i = 1.0f / l;
    return {q.x*i, q.y*i, q.z*i, q.w*i};
}

inline Quat qMul(Quat a, Quat b) {
    return {
        a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
        a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
        a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w,
        a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z
    };
}

inline Quat qSlerp(Quat a, Quat b, float t) {
    float d = a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w;
    if (d < 0.0f) { b = {-b.x, -b.y, -b.z, -b.w}; d = -d; }
    if (d > 0.9995f) return qNorm({a.x + (b.x - a.x)*t, a.y + (b.y - a.y)*t, a.z + (b.z - a.z)*t, a.w + (b.w - a.w)*t});
    float th = std::acos(std::min(1.0f, d));
    float st = std::sin(th);
    if (st < 1e-5f) return a;
    float w0 = std::sin((1.0f - t) * th) / st;
    float w1 = std::sin(t * th) / st;
    return {a.x*w0 + b.x*w1, a.y*w0 + b.y*w1, a.z*w0 + b.z*w1, a.w*w0 + b.w*w1};
}

struct Mat4 {
    float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}; // column-major
    static Mat4 fromTRS(Vec3 t, Quat q, Vec3 s) {
        Mat4 r;
        float xx=q.x*q.x, yy=q.y*q.y, zz=q.z*q.z;
        float xy=q.x*q.y, xz=q.x*q.z, yz=q.y*q.z;
        float wx=q.w*q.x, wy=q.w*q.y, wz=q.w*q.z;
        r.m[0] = (1 - 2*(yy + zz)) * s.x; r.m[1] = (2*(xy + wz)) * s.x;     r.m[2] = (2*(xz - wy)) * s.x;     r.m[3] = 0;
        r.m[4] = (2*(xy - wz)) * s.y;     r.m[5] = (1 - 2*(xx + zz)) * s.y; r.m[6] = (2*(yz + wx)) * s.y;     r.m[7] = 0;
        r.m[8] = (2*(xz + wy)) * s.z;     r.m[9] = (2*(yz - wx)) * s.z;     r.m[10] = (1 - 2*(xx + yy)) * s.z; r.m[11] = 0;
        r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z; r.m[15] = 1;
        return r;
    }
    static Mat4 mul(const Mat4& a, const Mat4& b) {
        Mat4 r;
        for (int c = 0; c < 4; c++)
            for (int row = 0; row < 4; row++)
                r.m[c*4 + row] = a.m[row]*b.m[c*4] + a.m[4+row]*b.m[c*4+1] + a.m[8+row]*b.m[c*4+2] + a.m[12+row]*b.m[c*4+3];
        return r;
    }
    static Mat4 invRigid(const Mat4& a) {
        // Affine inverse for orthonormal/uniform TRS (handles bind pose accurately)
        Mat4 r;
        float a00=a.m[0], a01=a.m[4], a02=a.m[8];
        float a10=a.m[1], a11=a.m[5], a12=a.m[9];
        float a20=a.m[2], a21=a.m[6], a22=a.m[10];
        float det = a00*(a11*a22 - a12*a21) - a01*(a10*a22 - a12*a20) + a02*(a10*a21 - a11*a20);
        if (std::fabs(det) < 1e-8f) return r;
        float inv = 1.0f / det;
        r.m[0] =  (a11*a22 - a12*a21)*inv; r.m[4] = -(a01*a22 - a02*a21)*inv; r.m[8]  =  (a01*a12 - a02*a11)*inv;
        r.m[1] = -(a10*a22 - a12*a20)*inv; r.m[5] =  (a00*a22 - a02*a20)*inv; r.m[9]  = -(a00*a12 - a02*a10)*inv;
        r.m[2] =  (a10*a21 - a11*a20)*inv; r.m[6] = -(a00*a21 - a01*a20)*inv; r.m[10] =  (a00*a11 - a01*a10)*inv;
        float tx = a.m[12], ty = a.m[13], tz = a.m[14];
        r.m[12] = -(r.m[0]*tx + r.m[4]*ty + r.m[8]*tz);
        r.m[13] = -(r.m[1]*tx + r.m[5]*ty + r.m[9]*tz);
        r.m[14] = -(r.m[2]*tx + r.m[6]*ty + r.m[10]*tz);
        r.m[3] = r.m[7] = r.m[11] = 0; r.m[15] = 1;
        return r;
    }
    Vec3 mulPt(Vec3 p) const {
        return {m[0]*p.x + m[4]*p.y + m[8]*p.z + m[12],
                m[1]*p.x + m[5]*p.y + m[9]*p.z + m[13],
                m[2]*p.x + m[6]*p.y + m[10]*p.z + m[14]};
    }
    Vec3 mulDir(Vec3 d) const {
        return {m[0]*d.x + m[4]*d.y + m[8]*d.z,
                m[1]*d.x + m[5]*d.y + m[9]*d.z,
                m[2]*d.x + m[6]*d.y + m[10]*d.z};
    }
};

struct Bone {
    std::string name;
    int parent = -1;
    Vec3 bindPos;
    Quat bindRot{0, 0, 0, 1};
    Vec3 bindScale{1, 1, 1};
    Mat4 invBind;
};

struct Keyframe {
    float time = 0.0f;
    Quat rot{0, 0, 0, 1};
    Vec3 trans{0, 0, 0};
    Vec3 scale{1, 1, 1};
};

struct Track {
    int boneIdx = -1;
    std::vector<Keyframe> keys;
};

struct Anim {
    std::string name;
    float duration = 1.0f;
    std::vector<Track> tracks;
};

struct BoneWeight {
    uint16_t bone[4] = {0, 0, 0, 0};
    float w[4] = {0, 0, 0, 0};
    uint8_t count = 0;
};

struct CharacterModel {
    bool loaded = false;
    std::vector<float> basePos;  // 3 * N
    std::vector<float> baseNorm; // 3 * N
    std::vector<float> uv;       // 2 * N
    std::vector<uint16_t> indices;
    std::vector<BoneWeight> weights;
    std::vector<Bone> bones;
    std::vector<int> topoOrder;
    std::vector<Anim> anims;

    // Reusable skinning buffers (interleaved: px,py,pz, nx,ny,nz, u,v = 8 floats/vert)
    mutable std::vector<float> outVerts;
    mutable std::vector<Mat4> localM, globalM, skinM;
    mutable std::vector<Vec3> curPos, curScale;
    mutable std::vector<Quat> curRot;

    static uint16_t rU16(const uint8_t* d, size_t p) { uint16_t v; std::memcpy(&v, d + p, 2); return v; }
    static uint32_t rU32(const uint8_t* d, size_t p) { uint32_t v; std::memcpy(&v, d + p, 4); return v; }
    static float rF32(const uint8_t* d, size_t p) { float v; std::memcpy(&v, d + p, 4); return v; }
    static std::string rStr(const uint8_t* d, size_t sz, size_t& p) {
        size_t s = p;
        while (p < sz && d[p] != '\n') p++;
        std::string r((const char*)(d + s), p - s);
        if (p < sz && d[p] == '\n') p++;
        return r;
    }

    bool loadMesh(const uint8_t* d, size_t sz) {
        if (sz < 16) return false;
        size_t p = 2;
        std::string ver = rStr(d, sz, p);
        if (ver.find("MeshSerializer") == std::string::npos) return false;
        if (p + 6 > sz || rU16(d, p) != 0x3000) return false;
        p += 7; // chunk hdr + bool skeletallyAnimated

        basePos.clear(); baseNorm.clear(); uv.clear(); indices.clear(); weights.clear();
        struct RawBA { uint32_t vi; uint16_t bi; float w; };
        std::vector<RawBA> rawBA;
        uint32_t vcount = 0;

        while (p + 6 <= sz) {
            uint16_t cid = rU16(d, p);
            uint32_t clen = rU32(d, p + 2);
            if (clen < 6 || p + clen > sz) break;
            if (cid == 0x5000) { // shared geometry
                vcount = rU32(d, p + 6);
                basePos.assign(vcount * 3, 0.0f);
                baseNorm.assign(vcount * 3, 0.0f);
                uv.assign(vcount * 2, 0.0f);
                struct Elem { uint16_t src, type, sem, off, idx; };
                std::vector<Elem> elems;
                size_t p3 = p + 10;
                while (p3 + 6 <= p + clen) {
                    uint16_t gcid = rU16(d, p3);
                    uint32_t gclen = rU32(d, p3 + 2);
                    if (gclen < 6 || p3 + gclen > p + clen) break;
                    if (gcid == 0x5100) {
                        size_t p4 = p3 + 6;
                        while (p4 + 6 <= p3 + gclen) {
                            uint16_t ecid = rU16(d, p4);
                            uint32_t eclen = rU32(d, p4 + 2);
                            if (eclen < 6 || p4 + eclen > p3 + gclen) break;
                            if (ecid == 0x5110 && p4 + 16 <= p3 + gclen) {
                                elems.push_back({rU16(d, p4+6), rU16(d, p4+8), rU16(d, p4+10), rU16(d, p4+12), rU16(d, p4+14)});
                            }
                            p4 += eclen;
                        }
                    } else if (gcid == 0x5200 && p3 + 16 <= p + clen) {
                        uint16_t bind = rU16(d, p3 + 6);
                        uint16_t vsize = rU16(d, p3 + 8);
                        size_t dataOff = p3 + 16; // hdr(6) + bind(2) + vsize(2) + subhdr(6)
                        if (dataOff + (size_t)vcount * vsize <= p3 + gclen) {
                            for (const Elem& e : elems) {
                                if (e.src != bind) continue;
                                for (uint32_t vi = 0; vi < vcount; vi++) {
                                    size_t vo = dataOff + (size_t)vi * vsize + e.off;
                                    if (e.sem == 1 && e.type == 2 && vo + 12 <= sz) { // VES_POSITION FLOAT3
                                        basePos[vi*3+0] = rF32(d, vo);
                                        basePos[vi*3+1] = rF32(d, vo+4);
                                        basePos[vi*3+2] = rF32(d, vo+8);
                                    } else if (e.sem == 4 && e.type == 2 && vo + 12 <= sz) { // VES_NORMAL FLOAT3
                                        baseNorm[vi*3+0] = rF32(d, vo);
                                        baseNorm[vi*3+1] = rF32(d, vo+4);
                                        baseNorm[vi*3+2] = rF32(d, vo+8);
                                    } else if (e.sem == 7 && e.idx == 0 && vo + 8 <= sz) { // VES_TEXTURE_COORDINATES UV0
                                        uv[vi*2+0] = rF32(d, vo);
                                        uv[vi*2+1] = rF32(d, vo+4);
                                    }
                                }
                            }
                        }
                    }
                    p3 += gclen;
                }
            } else if (cid == 0x4000 && indices.empty()) { // first submesh indices
                size_t ps = p + 6;
                rStr(d, sz, ps); // material name
                if (ps + 6 <= p + clen) {
                    ps += 1; // useSharedVertices
                    uint32_t ic = rU32(d, ps); ps += 4;
                    uint8_t idx32 = d[ps++];
                    size_t stride = idx32 ? 4 : 2;
                    if (ps + (size_t)ic * stride <= p + clen) {
                        indices.resize(ic);
                        for (uint32_t i = 0; i < ic; i++)
                            indices[i] = idx32 ? (uint16_t)rU32(d, ps + i*4) : rU16(d, ps + i*2);
                    }
                }
            } else if (cid == 0x7000 && clen >= 16) { // M_MESH_BONE_ASSIGNMENT
                rawBA.push_back({rU32(d, p+6), rU16(d, p+10), rF32(d, p+12)});
            }
            p += clen;
        }
        if (vcount == 0 || indices.empty()) return false;

        weights.assign(vcount, BoneWeight{});
        for (const auto& ba : rawBA) {
            if (ba.vi >= vcount || ba.w <= 1e-4f) continue;
            BoneWeight& bw = weights[ba.vi];
            if (bw.count < 4) {
                bw.bone[bw.count] = ba.bi; bw.w[bw.count] = ba.w; bw.count++;
            } else {
                int minI = 0;
                for (int k = 1; k < 4; k++) if (bw.w[k] < bw.w[minI]) minI = k;
                if (ba.w > bw.w[minI]) { bw.bone[minI] = ba.bi; bw.w[minI] = ba.w; }
            }
        }
        for (BoneWeight& bw : weights) {
            float sum = 0.0f;
            for (int k = 0; k < bw.count; k++) sum += bw.w[k];
            if (sum > 1e-5f) for (int k = 0; k < bw.count; k++) bw.w[k] /= sum;
        }
        outVerts.resize((size_t)vcount * 8);
        return true;
    }

    bool loadSkeleton(const uint8_t* d, size_t sz) {
        if (sz < 16) return false;
        size_t p = 2;
        std::string ver = rStr(d, sz, p);
        if (ver.find("Serializer") == std::string::npos) return false;
        bones.clear(); anims.clear(); topoOrder.clear();

        while (p + 6 <= sz) {
            uint16_t cid = rU16(d, p);
            uint32_t clen = rU32(d, p + 2);
            if (clen < 6) break;
            if (cid == 0x1010) {
                p += clen;
            } else if (cid == 0x2000) {
                size_t ps = p + 6;
                std::string nm = rStr(d, sz, ps);
                if (ps + 30 > sz) break;
                uint16_t hdl = rU16(d, ps); ps += 2;
                Vec3 bp{rF32(d, ps), rF32(d, ps+4), rF32(d, ps+8)}; ps += 12;
                Quat br = qNorm({rF32(d, ps), rF32(d, ps+4), rF32(d, ps+8), rF32(d, ps+12)}); ps += 16;
                Vec3 bs{1, 1, 1};
                // Check optional scale vector (OGRE v1.80 serializer bug writes un-updated clen)
                if (ps + 14 <= sz && (rU16(d, ps+12) == 0x2000 || rU16(d, ps+12) == 0x3000 || rU16(d, ps+12) == 0x4000)) {
                    if (rU16(d, ps) != 0x2000 && rU16(d, ps) != 0x3000 && rU16(d, ps) != 0x4000) {
                        bs = {rF32(d, ps), rF32(d, ps+4), rF32(d, ps+8)}; ps += 12;
                    }
                }
                if (hdl >= bones.size()) bones.resize((size_t)hdl + 1);
                bones[hdl].name = nm;
                bones[hdl].bindPos = bp;
                bones[hdl].bindRot = br;
                bones[hdl].bindScale = bs;
                p = ps;
            } else if (cid == 0x3000) {
                if (p + 10 > sz) break;
                uint16_t ch = rU16(d, p + 6), pa = rU16(d, p + 8);
                if (ch < bones.size() && pa < bones.size()) bones[ch].parent = (int)pa;
                p += clen;
            } else if (cid == 0x4000) {
                if (p + clen > sz) break;
                size_t ps = p + 6;
                Anim an;
                an.name = rStr(d, sz, ps);
                an.duration = std::max(0.01f, rF32(d, ps)); ps += 4;
                while (ps + 6 <= p + clen) {
                    uint16_t scid = rU16(d, ps);
                    uint32_t sclen = rU32(d, ps + 2);
                    if (sclen < 6 || ps + sclen > p + clen) break;
                    if (scid == 0x4100 && ps + 8 <= p + clen) {
                        Track tr;
                        tr.boneIdx = (int)rU16(d, ps + 6);
                        size_t pk = ps + 8;
                        while (pk + 6 <= ps + sclen) {
                            uint16_t kid = rU16(d, pk);
                            uint32_t klen = rU32(d, pk + 2);
                            if (klen < 6 || pk + klen > ps + sclen) break;
                            if (kid == 0x4110 && klen >= 38) {
                                Keyframe kf;
                                kf.time = rF32(d, pk + 6);
                                kf.rot = qNorm({rF32(d, pk+10), rF32(d, pk+14), rF32(d, pk+18), rF32(d, pk+22)});
                                kf.trans = {rF32(d, pk+26), rF32(d, pk+30), rF32(d, pk+34)};
                                if (klen >= 50) kf.scale = {rF32(d, pk+38), rF32(d, pk+42), rF32(d, pk+46)};
                                tr.keys.push_back(kf);
                            }
                            pk += klen;
                        }
                        if (!tr.keys.empty() && tr.boneIdx >= 0 && tr.boneIdx < (int)bones.size())
                            an.tracks.push_back(std::move(tr));
                    }
                    ps += sclen;
                }
                anims.push_back(std::move(an));
                p += clen;
            } else {
                if (p + clen > sz) break;
                p += clen;
            }
        }
        if (bones.empty()) return false;

        // Topological sort (parents always before children)
        std::vector<uint8_t> vis(bones.size(), 0);
        auto dfs = [&](auto& self, int b) -> void {
            if (b < 0 || b >= (int)bones.size() || vis[b]) return;
            vis[b] = 1;
            if (bones[b].parent >= 0) self(self, bones[b].parent);
            topoOrder.push_back(b);
        };
        for (int i = 0; i < (int)bones.size(); i++) dfs(dfs, i);

        // Compute inverse bind matrices
        localM.resize(bones.size());
        globalM.resize(bones.size());
        skinM.resize(bones.size());
        curPos.resize(bones.size());
        curRot.resize(bones.size());
        curScale.resize(bones.size());
        for (int b : topoOrder) {
            localM[b] = Mat4::fromTRS(bones[b].bindPos, bones[b].bindRot, bones[b].bindScale);
            globalM[b] = (bones[b].parent >= 0) ? Mat4::mul(globalM[bones[b].parent], localM[b]) : localM[b];
            bones[b].invBind = Mat4::invRigid(globalM[b]);
        }
        loaded = !basePos.empty() && !indices.empty();
        return loaded;
    }

    int findAnim(const char* name) const {
        for (size_t i = 0; i < anims.size(); i++)
            if (anims[i].name == name) return (int)i;
        return -1;
    }

    // Computes skinned world-space verts [px,py,pz, nx,ny,nz, u,v, r,g,b,a] at 1:1 scale (for ODef playanimation)
    bool skinRaw(int animIdx, float timeSec, const float m[16], float cr, float cg, float cb, float ca, std::vector<float>& dst12) const {
        if (!loaded || bones.empty() || basePos.empty() || indices.empty()) return false;
        const size_t nb = bones.size();
        for (size_t i = 0; i < nb; i++) {
            curPos[i] = bones[i].bindPos;
            curRot[i] = bones[i].bindRot;
            curScale[i] = bones[i].bindScale;
        }
        if (animIdx >= 0 && animIdx < (int)anims.size() && anims[animIdx].duration > 1e-4f) {
            const Anim& an = anims[animIdx];
            float t = std::fmod(std::max(0.0f, timeSec), an.duration);
            for (const Track& tr : an.tracks) {
                const auto& ks = tr.keys;
                if (ks.empty()) continue;
                Vec3 trV{0, 0, 0}, scV{1, 1, 1};
                Quat rtQ{0, 0, 0, 1};
                if (ks.size() == 1 || t <= ks.front().time) {
                    trV = ks.front().trans; rtQ = ks.front().rot; scV = ks.front().scale;
                } else if (t >= ks.back().time) {
                    trV = ks.back().trans; rtQ = ks.back().rot; scV = ks.back().scale;
                } else {
                    size_t hi = 1;
                    while (hi < ks.size() && ks[hi].time < t) hi++;
                    const Keyframe& k0 = ks[hi - 1];
                    const Keyframe& k1 = ks[hi];
                    float dt = std::max(1e-5f, k1.time - k0.time);
                    float f = std::max(0.0f, std::min(1.0f, (t - k0.time) / dt));
                    trV = k0.trans + (k1.trans - k0.trans) * f;
                    scV = k0.scale + (k1.scale - k0.scale) * f;
                    rtQ = qSlerp(k0.rot, k1.rot, f);
                }
                int b = tr.boneIdx;
                if (b < 0 || (size_t)b >= nb) continue;
                curPos[b] = bones[b].bindPos + trV;
                curRot[b] = qNorm(qMul(bones[b].bindRot, rtQ));
                curScale[b] = {bones[b].bindScale.x * scV.x, bones[b].bindScale.y * scV.y, bones[b].bindScale.z * scV.z};
            }
        }
        for (int b : topoOrder) {
            localM[b] = Mat4::fromTRS(curPos[b], curRot[b], curScale[b]);
            globalM[b] = (bones[b].parent >= 0) ? Mat4::mul(globalM[bones[b].parent], localM[b]) : localM[b];
            skinM[b] = Mat4::mul(globalM[b], bones[b].invBind);
        }
        const size_t nv = basePos.size() / 3;
        dst12.resize(nv * 12);
        for (size_t i = 0; i < nv; i++) {
            Vec3 bp{basePos[i*3], basePos[i*3+1], basePos[i*3+2]};
            Vec3 bn{baseNorm[i*3], baseNorm[i*3+1], baseNorm[i*3+2]};
            const BoneWeight& bw = weights[i];
            Vec3 op{0, 0, 0}, on{0, 0, 0};
            if (bw.count == 0) { op = bp; on = bn; }
            else {
                for (int k = 0; k < bw.count; k++) {
                    if (bw.bone[k] >= nb) continue;
                    const Mat4& sm = skinM[bw.bone[k]];
                    Vec3 tp = sm.mulPt(bp), tn = sm.mulDir(bn);
                    float w = bw.w[k];
                    op.x += tp.x * w; op.y += tp.y * w; op.z += tp.z * w;
                    on.x += tn.x * w; on.y += tn.y * w; on.z += tn.z * w;
                }
            }
            float wx = m[0]*op.x + m[4]*op.y + m[8]*op.z  + m[12];
            float wy = m[1]*op.x + m[5]*op.y + m[9]*op.z  + m[13];
            float wz = m[2]*op.x + m[6]*op.y + m[10]*op.z + m[14];
            float nx = m[0]*on.x + m[4]*on.y + m[8]*on.z;
            float ny = m[1]*on.x + m[5]*on.y + m[9]*on.z;
            float nz = m[2]*on.x + m[6]*on.y + m[10]*on.z;
            float nl = std::sqrt(nx*nx + ny*ny + nz*nz);
            if (nl > 1e-5f) { float inv = 1.0f / nl; nx *= inv; ny *= inv; nz *= inv; }
            float* o = &dst12[i * 12];
            o[0] = wx; o[1] = wy; o[2] = wz;
            o[3] = nx; o[4] = ny; o[5] = nz;
            o[6] = uv[i*2]; o[7] = uv[i*2+1];
            o[8] = cr; o[9] = cg; o[10] = cb; o[11] = ca;
        }
        return true;
    }

    // Computes skinned interleaved verts [px,py,pz, nx,ny,nz, u,v] in character-local space (scaled 0.02f, feet at y=0)
    const float* skin(int animIdx, float timeSec) const {
        const size_t nb = bones.size();
        for (size_t i = 0; i < nb; i++) {
            curPos[i] = bones[i].bindPos;
            curRot[i] = bones[i].bindRot;
            curScale[i] = bones[i].bindScale;
        }
        if (animIdx >= 0 && animIdx < (int)anims.size()) {
            const Anim& an = anims[animIdx];
            float t = std::fmod(std::max(0.0f, timeSec), an.duration);
            for (const Track& tr : an.tracks) {
                const auto& ks = tr.keys;
                Vec3 trV{0, 0, 0}, scV{1, 1, 1};
                Quat rtQ{0, 0, 0, 1};
                if (ks.size() == 1 || t <= ks.front().time) {
                    trV = ks.front().trans; rtQ = ks.front().rot; scV = ks.front().scale;
                } else if (t >= ks.back().time) {
                    trV = ks.back().trans; rtQ = ks.back().rot; scV = ks.back().scale;
                } else {
                    size_t hi = 1;
                    while (hi < ks.size() && ks[hi].time < t) hi++;
                    const Keyframe& k0 = ks[hi - 1];
                    const Keyframe& k1 = ks[hi];
                    float dt = std::max(1e-5f, k1.time - k0.time);
                    float f = std::max(0.0f, std::min(1.0f, (t - k0.time) / dt));
                    trV = k0.trans + (k1.trans - k0.trans) * f;
                    scV = k0.scale + (k1.scale - k0.scale) * f;
                    rtQ = qSlerp(k0.rot, k1.rot, f);
                }
                int b = tr.boneIdx;
                curPos[b] = bones[b].bindPos + trV;
                curRot[b] = qNorm(qMul(bones[b].bindRot, rtQ));
                curScale[b] = {bones[b].bindScale.x * scV.x, bones[b].bindScale.y * scV.y, bones[b].bindScale.z * scV.z};
            }
        }
        for (int b : topoOrder) {
            localM[b] = Mat4::fromTRS(curPos[b], curRot[b], curScale[b]);
            globalM[b] = (bones[b].parent >= 0) ? Mat4::mul(globalM[bones[b].parent], localM[b]) : localM[b];
            skinM[b] = Mat4::mul(globalM[b], bones[b].invBind);
        }

        const size_t nv = basePos.size() / 3;
        const float kScale = 0.02f;
        for (size_t i = 0; i < nv; i++) {
            Vec3 bp{basePos[i*3], basePos[i*3+1], basePos[i*3+2]};
            Vec3 bn{baseNorm[i*3], baseNorm[i*3+1], baseNorm[i*3+2]};
            const BoneWeight& bw = weights[i];
            Vec3 op{0, 0, 0}, on{0, 0, 0};
            if (bw.count == 0) {
                op = bp; on = bn;
            } else {
                for (int k = 0; k < bw.count; k++) {
                    if (bw.bone[k] >= nb) continue;
                    const Mat4& sm = skinM[bw.bone[k]];
                    Vec3 tp = sm.mulPt(bp), tn = sm.mulDir(bn);
                    float w = bw.w[k];
                    op.x += tp.x * w; op.y += tp.y * w; op.z += tp.z * w;
                    on.x += tn.x * w; on.y += tn.y * w; on.z += tn.z * w;
                }
            }
            float nl = std::sqrt(on.x*on.x + on.y*on.y + on.z*on.z);
            if (nl > 1e-5f) { float inv = 1.0f / nl; on = on * inv; }
            float* o = &outVerts[i * 8];
            o[0] = op.x * kScale; o[1] = op.y * kScale; o[2] = op.z * kScale;
            o[3] = on.x; o[4] = on.y; o[5] = on.z;
            o[6] = uv[i*2]; o[7] = uv[i*2+1];
        }
        return outVerts.data();
    }
};

} // namespace rorchar
