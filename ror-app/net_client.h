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

// net_client.h — нативный клиент RoRnet_2.45 (POSIX TCP сокеты, совместим с ПК-серверами Rigs of Rods).
#pragma once

#include "mini_rig.h"
#include "repo_client.h"
#include <arpa/inet.h>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <netdb.h>
#include <string>
#include <sys/socket.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/select.h>
#include <vector>

namespace rornet {

static const char* kProtoVer = "RoRnet_2.45";
static const char* kMpApiUrl = "https://api.rigsofrods.org";
static constexpr size_t kMaxMsgLen = 8192;

enum MsgType
{
    MSG2_HELLO = 1025,
    MSG2_FULL, MSG2_WRONG_PW, MSG2_WRONG_VER, MSG2_BANNED, MSG2_WELCOME,
    MSG2_VERSION, MSG2_SERVER_SETTINGS, MSG2_USER_INFO, MSG2_MASTERINFO, MSG2_NETQUALITY,
    MSG2_GAME_CMD, MSG2_USER_JOIN, MSG2_USER_LEAVE, MSG2_UTF8_CHAT, MSG2_UTF8_PRIVCHAT,
    MSG2_STREAM_REGISTER, MSG2_STREAM_REGISTER_RESULT, MSG2_STREAM_UNREGISTER,
    MSG2_STREAM_DATA, MSG2_STREAM_DATA_DISCARDABLE, MSG2_NO_RANK,
    MSG2_WRONG_VER_LEGACY = 1003
};

#pragma pack(push, 1)
struct Header
{
    uint32_t command;
    int32_t  source;
    uint32_t streamid;
    uint32_t size;
};

struct StreamRegister
{
    int32_t type;
    int32_t status;
    int32_t origin_sourceid;
    int32_t origin_streamid;
    char    name[128];
    char    data[128];
};

struct ActorStreamRegister
{
    int32_t type;
    int32_t status;
    int32_t origin_sourceid;
    int32_t origin_streamid;
    char    name[128];
    int32_t bufferSize;
    int32_t time;
    char    skin[60];
    char    sectionconfig[60];
};

struct UserInfo
{
    uint32_t uniqueid;
    int32_t  authstatus;
    int32_t  slotnum;
    int32_t  colournum;
    char     username[40];
    char     usertoken[40];
    char     serverpassword[40];
    char     language[10];
    char     clientname[10];
    char     clientversion[25];
    char     clientGUID[40];
    char     sessiontype[10];
    char     sessionoptions[128];
};

struct VehicleState
{
    int32_t  time;
    float    engine_speed;
    float    engine_force;
    float    engine_clutch;
    int32_t  engine_gear;
    float    hydrodirstate;
    float    brake;
    float    wheelspeed;
    uint32_t flagmask;
    uint32_t lightmask;
};

struct ServerInfo
{
    char    protocolversion[20];
    char    terrain[128];
    char    servername[128];
    uint8_t has_password;
    char    info[4096];
};
struct NetCharMsgGeneric
{
    int32_t command;
};
struct NetCharMsgPos
{
    int32_t command;
    float   pos_x, pos_y, pos_z;
    float   rot_angle;
    float   anim_time;
    char    anim_name[10];
};
struct NetCharMsgAttach
{
    int32_t command;
    int32_t source_id;
    int32_t stream_id;
    int32_t position;
};
#pragma pack(pop)
static_assert(sizeof(NetCharMsgPos) == 34, "NetCharMsgPos layout");
static_assert(sizeof(NetCharMsgAttach) == 16, "NetCharMsgAttach layout");

static_assert(sizeof(StreamRegister) == sizeof(ActorStreamRegister), "StreamRegister layout");

inline uint16_t FloatToHalf(float f)
{
    uint32_t x; std::memcpy(&x, &f, 4);
    uint32_t s = (x >> 16) & 0x8000u;
    int32_t e = (int32_t)((x >> 23) & 0xFFu) - 127 + 15;
    uint32_t m = x & 0x7FFFFFu;
    if (e <= 0)
    {
        if (e < -10) return (uint16_t)s;
        m = (m | 0x800000u) >> (1 - e);
        return (uint16_t)(s | ((m + 0x1000u) >> 13));
    }
    if (e >= 31) return (uint16_t)(s | 0x7C00u);
    return (uint16_t)(s | ((uint32_t)e << 10) | ((m + 0x1000u) >> 13));
}

inline float HalfToFloat(uint16_t h)
{
    uint32_t s = ((uint32_t)(h & 0x8000u)) << 16;
    uint32_t e = (h >> 10) & 0x1Fu;
    uint32_t m = h & 0x3FFu;
    uint32_t out = 0;
    if (e == 0)
    {
        if (m == 0) out = s;
        else { e = 113; while ((m & 0x400u) == 0) { m <<= 1; e--; } m &= 0x3FFu; out = s | (e << 23) | (m << 13); }
    }
    else if (e == 31) out = s | 0x7F800000u | (m << 13);
    else out = s | ((e + 112u) << 23) | (m << 13);
    float f; std::memcpy(&f, &out, 4);
    return std::isfinite(f) ? f : 0.0f;
}

inline std::string Sha1Hex(const std::string& input)
{
    auto rol = [](uint32_t v, int b) { return (v << b) | (v >> (32 - b)); };
    uint32_t h0 = 0x67452301u, h1 = 0xEFCDAB89u, h2 = 0x98BADCFEu, h3 = 0x10325476u, h4 = 0xC3D2E1F0u;
    std::vector<uint8_t> msg(input.begin(), input.end());
    uint64_t bitLen = (uint64_t)msg.size() * 8ull;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56) msg.push_back(0);
    for (int i = 7; i >= 0; i--) msg.push_back((uint8_t)((bitLen >> (i * 8)) & 0xFFu));

    for (size_t off = 0; off < msg.size(); off += 64)
    {
        uint32_t w[80];
        for (int i = 0; i < 16; i++)
            w[i] = ((uint32_t)msg[off+i*4] << 24) | ((uint32_t)msg[off+i*4+1] << 16) | ((uint32_t)msg[off+i*4+2] << 8) | msg[off+i*4+3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
        uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; i++)
        {
            uint32_t f, k;
            if (i < 20)      { f = (b & c) | ((~b) & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d;            k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else             { f = b ^ c ^ d;            k = 0xCA62C1D6u; }
            uint32_t tmp = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = tmp;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }
    const char* hex = true ? "0123456789ABCDEF" : "0123456789abcdef";
    uint32_t hs[5] = {h0, h1, h2, h3, h4};
    std::string out; out.reserve(40);
    for (int i = 0; i < 5; i++)
        for (int sh = 28; sh >= 0; sh -= 4) out.push_back(hex[(hs[i] >> sh) & 0xFu]);
    return out;
}

struct ServerEntry
{
    std::string name, terrain, ip, version;
    int port = 12000, users = 0, maxUsers = 0;
    bool hasPassword = false, compatible = false;
};

struct NetEvent
{
    enum Kind { EV_NONE = 0, EV_CHAT, EV_STATUS, EV_STREAM_REG, EV_STREAM_UNREG, EV_USER_LEAVE, EV_DISCONNECTED };
    Kind kind = EV_NONE;
    int source = 0;
    uint32_t streamid = 0;
    std::string text, filename, username, sectionconfig;
    int colour = 0;
};

struct RemoteCharData
{
    int source = 0; uint32_t streamid = 0; std::string username; int colour = 0;
    float x = 0, y = 0, z = 0, yaw = 0, animTime = 0; std::string animMode;
    float prevX = 0, prevY = 0, prevZ = 0, prevYaw = 0;
    double prevSec = 0.0, curSec = 0.0;
    bool hasPos = false, hasPrev = false, attached = false;
};

struct RemoteStreamData
{
    bool updated = false;
    bool hasPos = false;
    int source = 0;
    int expectedRel = -1;
    int expectedWheels = 0;
    VehicleState st{}, prevSt{};
    int32_t prevTime = 0, curTime = 0;
    double prevRecvSec = 0.0, curRecvSec = 0.0;
    float refX = 0, refY = 0, refZ = 0;
    float prevRefX = 0, prevRefY = 0, prevRefZ = 0;
    std::vector<float> prevRel, curRel;
    std::vector<float> prevWheels, curWheels;
    bool hasPrev = false;
};

inline int CalcNetBufferSize(const mini::RigSim& sim, int animKeyCount)
{
    int fw = std::min((int)sim.nodeCount(), std::max(1, sim.netFirstWheelNode()));
    int nw = (int)sim.wheelCount();
    int akc = sim.netAnimKeyCount(animKeyCount);
    int ab = (akc / 8) + (akc % 8 != 0 ? 1 : 0);
    return 12 + (fw - 1) * 6 + nw * 4 + ab;
}

class NetClient
{
public:
    enum State { ST_OFFLINE = 0, ST_CONNECTING = 1, ST_CONNECTED = 2 };

    ~NetClient() { disconnect(); if (listThread_.joinable()) listThread_.join(); }

    void refreshServers()
    {
        if (listBusy_.load()) return;
        if (listThread_.joinable()) listThread_.join();
        listDone_.store(false); listBusy_.store(true);
        listStatus_ = "Loading server list...";
        listThread_ = std::thread([this]() {
            std::string body, err;
            auto srv = std::make_unique<std::vector<ServerEntry>>();
            bool ok = PlatformHttpGet(std::string(kMpApiUrl) + "/server-list?json=true", body, err);
            if (ok)
            {
                repo::JsonVal doc;
                if (repo::json::Parse(body, doc) && doc.type == repo::JsonVal::J_ARR)
                {
                    for (const auto& r : doc.arr)
                    {
                        ServerEntry s;
                        s.name = r.str("name"); s.terrain = r.str("terrain-name");
                        s.ip = r.str("ip"); s.port = (int)r.i64("port", 12000);
                        s.users = (int)r.i64("current-users"); s.maxUsers = (int)r.i64("max-clients");
                        s.version = r.str("version");
                        if (const auto* pw = r.get("has-password")) s.hasPassword = pw->bval;
                        s.compatible = (s.version == kProtoVer);
                        if (!s.ip.empty()) srv->push_back(std::move(s));
                    }
                    std::sort(srv->begin(), srv->end(), [](const ServerEntry& a, const ServerEntry& b) {
                        if (a.compatible != b.compatible) return a.compatible > b.compatible;
                        return a.users > b.users;
                    });
                }
                else { ok = false; err = "Invalid server list JSON"; }
            }
            {
                std::lock_guard<std::mutex> lk(listMtx_);
                pendingServers_ = std::move(srv); pendingListOk_ = ok; pendingListErr_ = err;
            }
            listDone_.store(true, std::memory_order_release);
        });
    }

    void pollServerList()
    {
        if (listBusy_.load() && listDone_.load(std::memory_order_acquire))
        {
            if (listThread_.joinable()) listThread_.join();
            listBusy_.store(false); listDone_.store(false);
            std::lock_guard<std::mutex> lk(listMtx_);
            if (pendingListOk_ && pendingServers_)
            {
                servers_ = std::move(*pendingServers_);
                char b[64]; std::snprintf(b, sizeof(b), "Found %zu servers (%s)", servers_.size(), kProtoVer);
                listStatus_ = b;
            }
            else listStatus_ = "Server list error: " + pendingListErr_;
            pendingServers_.reset();
        }
    }

    bool connectTo(const std::string& host, int port, const std::string& user, const std::string& pass, const std::string& token)
    {
        disconnect();
        host_ = host; port_ = port; user_ = user.empty() ? "AndroidPlayer" : user;
        pass_ = pass; token_ = token;
        uid_ = 0; nextStreamId_ = 10; shutdown_.store(false);
        state_.store(ST_CONNECTING);
        status_ = "Connecting to " + host + ":" + std::to_string(port) + "...";
        connThread_ = std::thread(&NetClient::connectProc, this);
        return true;
    }

    void disconnect()
    {
        shutdown_.store(true);
        sendCv_.notify_all();
        int fd = sock_.exchange(-1);
        if (fd >= 0) ::shutdown(fd, SHUT_RDWR);
        if (connThread_.joinable()) connThread_.join();
        if (sendThread_.joinable()) sendThread_.join();
        if (recvThread_.joinable()) recvThread_.join();
        if (fd >= 0) ::close(fd);
        state_.store(ST_OFFLINE);
        {
            std::lock_guard<std::mutex> lk(dataMtx_);
            users_.clear(); remoteStreams_.clear(); remoteChars_.clear(); sendQueue_.clear();
        }
    }

    uint32_t registerActorStream(const std::string& bqName, const std::string& sectionCfg,
                                 const std::string& skinName = "", int bufSize = 0)
    {
        if (state_.load() != ST_CONNECTED) return 0;
        uint32_t sid = nextStreamId_++;
        ActorStreamRegister reg{};
        reg.type = 0; reg.status = 0;
        reg.origin_sourceid = uid_; reg.origin_streamid = (int32_t)sid;
        reg.bufferSize = bufSize;
        reg.time = (int32_t)nowMs();
        std::snprintf(reg.name, sizeof(reg.name), "%s", bqName.c_str());
        std::snprintf(reg.skin, sizeof(reg.skin), "%s", skinName.c_str());
        std::snprintf(reg.sectionconfig, sizeof(reg.sectionconfig), "%s", sectionCfg.c_str());
        queuePacket(sid, MSG2_STREAM_REGISTER, sizeof(reg), &reg);
        return sid;
    }

    void unregisterStream(uint32_t sid)
    {
        if (state_.load() == ST_CONNECTED && sid != 0) queuePacket(sid, MSG2_STREAM_UNREGISTER, 0, nullptr);
    }

    void sendChat(const std::string& text)
    {
        if (state_.load() != ST_CONNECTED || text.empty()) return;
        queuePacket(nextStreamId_, MSG2_UTF8_CHAT, (int)std::min<size_t>(text.size(), 512), text.data());
    }

    void sendActorState(uint32_t sid, const mini::RigSim& sim, int animKeyCount)
    {
        if (state_.load() != ST_CONNECTED || sid == 0 || sim.nodeCount() == 0) return;
        const auto& nodes = sim.nodes();
        int firstWheel = std::min((int)nodes.size(), std::max(1, sim.netFirstWheelNode()));
        int nWheels = (int)sim.wheelCount();
        int akc = sim.netAnimKeyCount(animKeyCount);
        int animBytes = (akc / 8) + (akc % 8 != 0 ? 1 : 0);
        size_t payloadLen = sizeof(VehicleState) + 12 + (size_t)(firstWheel - 1) * 6 + (size_t)nWheels * 4 + (size_t)animBytes;
        if (sizeof(Header) + payloadLen >= kMaxMsgLen) return;

        std::vector<uint8_t> buf(payloadLen, 0);
        VehicleState* vs = (VehicleState*)buf.data();
        vs->time = (int32_t)nowMs();
        vs->engine_speed = sim.hasEngine() ? sim.engineRpm() : sim.netAeroRpm();
        vs->engine_force = sim.injectorRatio();
        vs->engine_clutch = sim.clutch();
        vs->engine_gear = sim.gear();
        vs->hydrodirstate = sim.steerState();
        vs->brake = sim.brakeInput();
        vs->wheelspeed = sim.wheelSpeed();
        vs->flagmask = 0;
        if (sim.controls.handbrake) vs->flagmask |= (1u << 3);
        if (sim.tcActive())         vs->flagmask |= (1u << 4);
        if (sim.albActive())        vs->flagmask |= (1u << 5);
        if (sim.engineContact())    vs->flagmask |= (1u << 6);
        if (sim.engineRunning())    vs->flagmask |= (1u << 7);
        int gm = sim.gearboxMode();
        vs->flagmask |= (gm == 0) ? (1u << 8) : (gm == 1 ? (1u << 9) : (1u << 10));
        vs->lightmask = sim.lightMask();

        uint8_t* ptr = buf.data() + sizeof(VehicleState);
        float ref[3] = {nodes[0].pos.x, nodes[0].pos.y, nodes[0].pos.z};
        std::memcpy(ptr, ref, 12); ptr += 12;

        uint16_t* hb = (uint16_t*)ptr;
        for (int i = 1; i < firstWheel; i++)
        {
            hb[(i - 1) * 3 + 0] = FloatToHalf(nodes[i].pos.x - nodes[0].pos.x);
            hb[(i - 1) * 3 + 1] = FloatToHalf(nodes[i].pos.y - nodes[0].pos.y);
            hb[(i - 1) * 3 + 2] = FloatToHalf(nodes[i].pos.z - nodes[0].pos.z);
        }
        ptr += (size_t)(firstWheel - 1) * 6;

        float* wf = (float*)ptr;
        for (int i = 0; i < nWheels; i++) wf[i] = sim.wheels()[i].net_rp;
        ptr += (size_t)nWheels * 4;
        const auto& abits = sim.netAnimBits();
        if (animBytes > 0 && !abits.empty()) {
            std::memcpy(ptr, abits.data(), std::min((size_t)animBytes, abits.size()));
        }

        queuePacket(sid, MSG2_STREAM_DATA_DISCARDABLE, (int)payloadLen, buf.data());
    }

    void popEvents(std::vector<NetEvent>& out)
    {
        std::lock_guard<std::mutex> lk(dataMtx_);
        out.swap(events_);
    }

    bool copyStreamData(uint64_t key, RemoteStreamData& out)
    {
        std::lock_guard<std::mutex> lk(dataMtx_);
        auto it = remoteStreams_.find(key);
        if (it == remoteStreams_.end() || !it->second.updated) return false;
        const RemoteStreamData& src = it->second;
        out = src;
        if (src.hasPrev && src.curRecvSec > src.prevRecvSec) {
            double dtPkt = std::max(0.04, std::min(0.25, src.curRecvSec - src.prevRecvSec));
            float a = (float)std::max(0.0, std::min(1.0, (nowSec() - src.curRecvSec) / dtPkt));
            auto lerp = [a](float p, float c) { return p + (c - p) * a; };
            out.refX = lerp(src.prevRefX, src.refX);
            out.refY = lerp(src.prevRefY, src.refY);
            out.refZ = lerp(src.prevRefZ, src.refZ);
            size_t nr = std::min(src.prevRel.size(), src.curRel.size());
            for (size_t i = 0; i < nr; i++) out.curRel[i] = lerp(src.prevRel[i], src.curRel[i]);
            size_t nw = std::min(src.prevWheels.size(), src.curWheels.size());
            for (size_t i = 0; i < nw; i++) out.curWheels[i] = lerp(src.prevWheels[i], src.curWheels[i]);
            out.st.hydrodirstate = lerp(src.prevSt.hydrodirstate, src.st.hydrodirstate);
            out.st.brake         = lerp(src.prevSt.brake, src.st.brake);
            out.st.engine_speed  = lerp(src.prevSt.engine_speed, src.st.engine_speed);
            out.st.wheelspeed    = lerp(src.prevSt.wheelspeed, src.st.wheelspeed);
        }
        return true;
    }

    std::vector<std::pair<uint64_t, RemoteStreamData>> streamsSnapshot()
    {
        std::lock_guard<std::mutex> lk(dataMtx_);
        std::vector<std::pair<uint64_t, RemoteStreamData>> out;
        out.reserve(remoteStreams_.size());
        for (const auto& kv : remoteStreams_)
            if (kv.second.hasPos) out.push_back(kv);
        return out;
    }

    std::vector<RemoteCharData> charsSnapshot()
    {
        std::lock_guard<std::mutex> lk(dataMtx_);
        std::vector<RemoteCharData> out;
        double now = nowSec();
        for (const auto& kv : remoteChars_) {
            const RemoteCharData& src = kv.second;
            if (!src.hasPos || src.attached) continue;
            RemoteCharData c = src;
            if (src.hasPrev && src.curSec > src.prevSec) {
                double dtPkt = std::max(0.04, std::min(0.25, src.curSec - src.prevSec));
                float a = (float)std::max(0.0, std::min(1.0, (now - src.curSec) / dtPkt));
                c.x = src.prevX + (src.x - src.prevX) * a;
                c.y = src.prevY + (src.y - src.prevY) * a;
                c.z = src.prevZ + (src.z - src.prevZ) * a;
                float dy = std::atan2(std::sin(src.yaw - src.prevYaw), std::cos(src.yaw - src.prevYaw));
                c.yaw = src.prevYaw + dy * a;
            }
            out.push_back(std::move(c));
        }
        return out;
    }

    uint32_t registerCharStream(const std::string&)
    {
        if (state_.load() != ST_CONNECTED) return 0;
        uint32_t sid = nextStreamId_++;
        StreamRegister reg{}; reg.type = 1; reg.status = 1;
        reg.origin_sourceid = uid_; reg.origin_streamid = (int32_t)sid;
        std::snprintf(reg.name, sizeof(reg.name), "default");
        reg.data[0] = 2;
        queuePacket(sid, MSG2_STREAM_REGISTER, sizeof(reg), &reg);
        return sid;
    }

    void sendCharState(uint32_t sid, float x, float y, float z, float rotAngle, const char* animMode, float animDelta)
    {
        if (state_.load() != ST_CONNECTED || sid == 0) return;
        NetCharMsgPos msg{};
        msg.command = 1;
        msg.pos_x = x; msg.pos_y = y; msg.pos_z = z;
        msg.rot_angle = rotAngle;
        msg.anim_time = animDelta;
        const char* an = animMode ? animMode : "Idle_sway";
        std::strncpy(msg.anim_name, an, sizeof(msg.anim_name) - 1);
        queuePacket(sid, MSG2_STREAM_DATA_DISCARDABLE, (int)sizeof(msg), &msg);
    }

    void sendCharAttach(uint32_t sid, int32_t srcId, int32_t streamId, int32_t pos = 0)
    {
        if (state_.load() != ST_CONNECTED || sid == 0 || streamId == 0) return;
        NetCharMsgAttach msg{2, srcId, streamId, pos};
        queuePacket(sid, MSG2_STREAM_DATA, (int)sizeof(msg), &msg);
    }

    void sendCharDetach(uint32_t sid)
    {
        if (state_.load() != ST_CONNECTED || sid == 0) return;
        NetCharMsgGeneric msg{3};
        queuePacket(sid, MSG2_STREAM_DATA, (int)sizeof(msg), &msg);
    }

    std::vector<UserInfo> usersSnapshot()
    {
        std::lock_guard<std::mutex> lk(dataMtx_);
        return users_;
    }

    static uint64_t StreamKey(int src, uint32_t sid) { return (((uint64_t)(uint32_t)src) << 32) | (uint64_t)sid; }

    State state() const { return state_.load(); }
    int uid() const { return uid_; }
    const std::string& serverName() const { return srvName_; }
    const std::string& serverTerrain() const { return srvTerrain_; }
    std::string status() const { std::lock_guard<std::mutex> lk(statusMtx_); return status_; }
    bool listBusy() const { return listBusy_.load(); }
    std::vector<ServerEntry> servers_;
    std::string listStatus_ = "Tap REFRESH to fetch online servers";

private:
    double nowSec() const
    {
        using namespace std::chrono;
        return duration<double>(steady_clock::now() - t0_).count();
    }
    uint32_t nowMs() const
    {
        using namespace std::chrono;
        return (uint32_t)duration_cast<milliseconds>(steady_clock::now() - t0_).count();
    }

    void setStatus(const std::string& s) { std::lock_guard<std::mutex> lk(statusMtx_); status_ = s; }

    void pushEvt(const NetEvent& e)
    {
        std::lock_guard<std::mutex> lk(dataMtx_);
        events_.push_back(e);
    }

    static bool sendAll(int fd, const void* data, size_t len)
    {
        const uint8_t* p = (const uint8_t*)data;
        size_t sent = 0;
        while (sent < len)
        {
            ssize_t n = ::send(fd, p + sent, len - sent, MSG_NOSIGNAL);
            if (n <= 0) return false;
            sent += (size_t)n;
        }
        return true;
    }

    bool recvAll(int fd, void* data, size_t len) const
    {
        uint8_t* p = (uint8_t*)data;
        size_t got = 0;
        while (got < len)
        {
            if (shutdown_.load()) return false;
            ssize_t n = ::recv(fd, p + got, len - got, 0);
            if (n == 0) return false;
            if (n < 0)
            {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
                return false;
            }
            got += (size_t)n;
        }
        return true;
    }

    bool sendSync(int fd, uint32_t cmd, uint32_t sid, uint32_t sz, const void* payload)
    {
        if (sizeof(Header) + sz > kMaxMsgLen) return false;
        uint8_t buf[kMaxMsgLen];
        Header h{cmd, uid_, sid, sz};
        std::memcpy(buf, &h, sizeof(h));
        if (sz > 0 && payload) std::memcpy(buf + sizeof(h), payload, sz);
        return sendAll(fd, buf, sizeof(h) + sz);
    }

    bool recvSync(int fd, Header& h, char* buf)
    {
        if (!recvAll(fd, &h, sizeof(h))) return false;
        if (h.size >= kMaxMsgLen) return false;
        if (h.size > 0 && !recvAll(fd, buf, h.size)) return false;
        buf[h.size] = 0;
        return true;
    }

    void queuePacket(uint32_t sid, uint32_t cmd, int len, const void* payload)
    {
        if (sizeof(Header) + (size_t)len >= kMaxMsgLen) return;
        std::vector<uint8_t> pkt(sizeof(Header) + (size_t)len);
        Header h{cmd, uid_, sid, (uint32_t)len};
        std::memcpy(pkt.data(), &h, sizeof(h));
        if (len > 0 && payload) std::memcpy(pkt.data() + sizeof(h), payload, (size_t)len);
        {
            std::lock_guard<std::mutex> lk(dataMtx_);
            if (cmd == MSG2_STREAM_DATA_DISCARDABLE)
            {
                if (sendQueue_.size() > 20) return;
                for (auto& q : sendQueue_)
                    if (q.size() >= sizeof(Header) && std::memcmp(q.data(), pkt.data(), sizeof(Header)) == 0)
                    { q = std::move(pkt); sendCv_.notify_one(); return; }
            }
            sendQueue_.push_back(std::move(pkt));
        }
        sendCv_.notify_one();
    }

    void connectProc()
    {
        auto fail = [&](const std::string& msg) {
            setStatus("MP Error: " + msg);
            int f = sock_.exchange(-1);
            if (f >= 0) ::close(f);
            state_.store(ST_OFFLINE);
            pushEvt({NetEvent::EV_DISCONNECTED, 0, 0, msg, "", "", "", 0});
        };

        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
        std::string pStr = std::to_string(port_);
        if (getaddrinfo(host_.c_str(), pStr.c_str(), &hints, &res) != 0 || !res) { fail("DNS lookup failed"); return; }

        int fd = -1;
        for (addrinfo* rp = res; rp && !shutdown_.load(); rp = rp->ai_next)
        {
            fd = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
            if (fd < 0) continue;
            int fl = fcntl(fd, F_GETFL, 0);
            fcntl(fd, F_SETFL, fl | O_NONBLOCK);
            int rc = ::connect(fd, rp->ai_addr, rp->ai_addrlen);
            if (rc < 0 && errno == EINPROGRESS)
            {
                bool ok = false;
                for (int t = 0; t < 20 && !shutdown_.load(); t++)
                {
                    fd_set wfds; FD_ZERO(&wfds); FD_SET(fd, &wfds);
                    timeval tv{0, 250000};
                    int sel = select(fd + 1, nullptr, &wfds, nullptr, &tv);
                    if (sel > 0)
                    {
                        int soerr = 0; socklen_t sl = sizeof(soerr);
                        getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl);
                        ok = (soerr == 0);
                        break;
                    }
                    if (sel < 0 && errno != EINTR) break;
                }
                if (!ok) { ::close(fd); fd = -1; continue; }
            }
            else if (rc != 0) { ::close(fd); fd = -1; continue; }
            fcntl(fd, F_SETFL, fl);
            timeval tv{2, 0};
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            break;
        }
        freeaddrinfo(res);
        if (fd < 0) { fail("Connection refused / timeout"); return; }
        sock_.store(fd);
        if (shutdown_.load()) { fail("Cancelled"); return; }

        if (!sendSync(fd, MSG2_HELLO, 0, (uint32_t)std::strlen(kProtoVer), kProtoVer)) { fail("Send HELLO failed"); return; }
        Header h{}; char buf[kMaxMsgLen];
        if (!recvSync(fd, h, buf)) { fail("Recv HELLO failed"); return; }
        if (h.command == MSG2_WRONG_VER || h.command == MSG2_WRONG_VER_LEGACY) { fail("Wrong protocol version (need RoRnet_2.45)"); return; }
        if (h.command != MSG2_HELLO || h.size < sizeof(ServerInfo)) { fail("Bad server hello"); return; }

        ServerInfo si{}; std::memcpy(&si, buf, sizeof(ServerInfo));
        if (std::strncmp(si.protocolversion, kProtoVer, std::strlen(kProtoVer)) != 0) { fail(std::string("Version mismatch: ") + si.protocolversion); return; }
        srvName_ = si.servername; srvTerrain_ = si.terrain;

        timeval tv1{1, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv1, sizeof(tv1));
        timeval tv0{5, 0};
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv0, sizeof(tv0));

        UserInfo ui{};
        std::snprintf(ui.username, sizeof(ui.username), "%s", user_.substr(0, 39).c_str());
        std::string pwH = Sha1Hex(pass_), tkH = Sha1Hex(token_);
        std::memcpy(ui.serverpassword, pwH.data(), 40);
        std::memcpy(ui.usertoken, tkH.data(), 40);
        std::snprintf(ui.clientname, sizeof(ui.clientname), "RoR");
        std::snprintf(ui.clientversion, sizeof(ui.clientversion), "2026.01");
        std::snprintf(ui.language, sizeof(ui.language), "en_US");
        std::snprintf(ui.sessiontype, sizeof(ui.sessiontype), "normal");

        if (!sendSync(fd, MSG2_USER_INFO, 0, sizeof(UserInfo), &ui)) { fail("Send USER_INFO failed"); return; }
        if (!recvSync(fd, h, buf)) { fail("Auth timeout"); return; }
        if (h.command == MSG2_FULL)     { fail("Server is full"); return; }
        if (h.command == MSG2_BANNED)   { fail("Banned on server"); return; }
        if (h.command == MSG2_WRONG_PW) { fail("Wrong password"); return; }
        if (h.command == MSG2_WRONG_VER){ fail("Wrong protocol version"); return; }
        if (h.command == MSG2_NO_RANK)  { fail("Server requires RoR user token"); return; }
        if (h.command != MSG2_WELCOME)  { fail("Rejected by server"); return; }

        uid_ = h.source;
        state_.store(ST_CONNECTED);
        setStatus("Connected: " + srvName_ + " (" + srvTerrain_ + ")");

        // Регистрируем поток чата
        uint32_t chatSid = nextStreamId_++;
        StreamRegister creg{}; creg.type = 3; creg.status = 1;
        creg.origin_sourceid = uid_; creg.origin_streamid = (int32_t)chatSid;
        std::snprintf(creg.name, sizeof(creg.name), "chat");
        queuePacket(chatSid, MSG2_STREAM_REGISTER, sizeof(creg), &creg);

        sendThread_ = std::thread(&NetClient::sendProc, this);
        recvThread_ = std::thread(&NetClient::recvProc, this);
    }

    void sendProc()
    {
        while (!shutdown_.load())
        {
            std::vector<uint8_t> pkt;
            {
                std::unique_lock<std::mutex> lk(dataMtx_);
                sendCv_.wait(lk, [&]() { return shutdown_.load() || !sendQueue_.empty(); });
                if (shutdown_.load()) break;
                pkt = std::move(sendQueue_.front());
                sendQueue_.pop_front();
            }
            int fd = sock_.load();
            if (fd < 0 || !sendAll(fd, pkt.data(), pkt.size())) break;
        }
    }

    void recvProc()
    {
        Header h{}; char buf[kMaxMsgLen];
        while (!shutdown_.load())
        {
            int fd = sock_.load();
            if (fd < 0 || !recvSync(fd, h, buf))
            {
                if (!shutdown_.load())
                {
                    state_.store(ST_OFFLINE);
                    setStatus("Disconnected from server");
                    pushEvt({NetEvent::EV_DISCONNECTED, 0, 0, "Connection lost", "", "", "", 0});
                }
                break;
            }
            if (h.command == MSG2_USER_INFO || h.command == MSG2_USER_JOIN)
            {
                if (h.size >= sizeof(UserInfo) && h.source != uid_)
                {
                    UserInfo u{}; std::memcpy(&u, buf, sizeof(UserInfo));
                    u.username[sizeof(u.username) - 1] = 0;
                    std::lock_guard<std::mutex> lk(dataMtx_);
                    bool ex = false;
                    for (auto& p : users_) if ((int)p.uniqueid == h.source) { p = u; ex = true; break; }
                    if (!ex) users_.push_back(u);
                    events_.push_back({NetEvent::EV_CHAT, h.source, 0, std::string(u.username) + " joined", "", "", u.username, u.colournum});
                }
            }
            else if (h.command == MSG2_USER_LEAVE)
            {
                std::lock_guard<std::mutex> lk(dataMtx_);
                std::string uname = "Player";
                for (size_t i = 0; i < users_.size(); i++)
                    if ((int)users_[i].uniqueid == h.source) { uname = users_[i].username; users_.erase(users_.begin() + i); break; }
                for (auto it = remoteChars_.begin(); it != remoteChars_.end(); ) { if (it->second.source == h.source) it = remoteChars_.erase(it); else ++it; }
                events_.push_back({NetEvent::EV_USER_LEAVE, h.source, 0, uname + " left", "", "", uname, 0});
            }
            else if (h.command == MSG2_UTF8_CHAT || h.command == MSG2_UTF8_PRIVCHAT)
            {
                const char* msgText = buf;
                if (h.command == MSG2_UTF8_PRIVCHAT && h.size > 4) msgText = buf + 4;
                std::string uname;
                std::lock_guard<std::mutex> lk(dataMtx_);
                for (const auto& u : users_) if ((int)u.uniqueid == h.source) { uname = u.username; break; }
                if (h.source == uid_) uname = user_;
                std::string txt = uname.empty() ? std::string(msgText) : (uname + ": " + std::string(msgText));
                events_.push_back({NetEvent::EV_CHAT, h.source, 0, txt, "", "", uname, 0});
            }
            else if (h.command == MSG2_STREAM_REGISTER_RESULT && h.size >= sizeof(StreamRegister))
            {
                ActorStreamRegister reg{}; std::memcpy(&reg, buf, sizeof(ActorStreamRegister));
                if (reg.status == -2)
                    pushEvt({NetEvent::EV_CHAT, h.source, 0, std::string("Stream mismatch from peer on: ") + reg.name, "", "", "", 0});
            }
            else if (h.command == MSG2_STREAM_REGISTER)
            {
                if (h.source != uid_ && h.size >= sizeof(StreamRegister))
                {
                    ActorStreamRegister reg{}; std::memcpy(&reg, buf, sizeof(ActorStreamRegister));
                    if (reg.type == 0)
                    {
                        reg.name[127] = 0; reg.sectionconfig[59] = 0;
                        int srcId = (reg.origin_sourceid != 0) ? reg.origin_sourceid : h.source;
                        uint32_t sId = (reg.origin_streamid != 0) ? (uint32_t)reg.origin_streamid : h.streamid;
                        std::string uname = "Player"; int col = 0;
                        std::lock_guard<std::mutex> lk(dataMtx_);
                        for (const auto& u : users_) if ((int)u.uniqueid == srcId || (int)u.uniqueid == h.source) { uname = u.username; col = u.colournum; break; }
                        events_.push_back({NetEvent::EV_STREAM_REG, srcId, sId, "", reg.name, uname, reg.sectionconfig, col});
                    }
                    else if (reg.type == 1)
                    {
                        int srcId = (reg.origin_sourceid != 0) ? reg.origin_sourceid : h.source;
                        uint32_t sId = (reg.origin_streamid != 0) ? (uint32_t)reg.origin_streamid : h.streamid;
                        std::lock_guard<std::mutex> lk(dataMtx_);
                        std::string uname = "Player"; int col = 0;
                        for (const auto& u : users_) if ((int)u.uniqueid == srcId || (int)u.uniqueid == h.source) { uname = u.username; col = u.colournum; break; }
                        RemoteCharData rc; rc.source = srcId; rc.streamid = sId; rc.username = uname; rc.colour = col;
                        remoteChars_[StreamKey(srcId, sId)] = rc;
                    }
                }
            }
            else if (h.command == MSG2_STREAM_UNREGISTER)
            {
                { std::lock_guard<std::mutex> lk(dataMtx_); remoteChars_.erase(StreamKey(h.source, h.streamid)); }
                pushEvt({NetEvent::EV_STREAM_UNREG, h.source, h.streamid, "", "", "", "", 0});
            }
            else if ((h.command == MSG2_STREAM_DATA || h.command == MSG2_STREAM_DATA_DISCARDABLE) && h.source != uid_)
            {
                {
                    uint64_t ckey = StreamKey(h.source, h.streamid);
                    std::lock_guard<std::mutex> lk(dataMtx_);
                    auto cit = remoteChars_.find(ckey);
                    if (cit != remoteChars_.end() && h.size >= sizeof(NetCharMsgGeneric)) {
                        NetCharMsgGeneric gm{}; std::memcpy(&gm, buf, sizeof(gm));
                        if (gm.command == 1 && h.size >= sizeof(NetCharMsgPos)) {
                            NetCharMsgPos ch{}; std::memcpy(&ch, buf, sizeof(ch));
                            if (std::isfinite(ch.pos_x) && std::isfinite(ch.pos_y) && std::isfinite(ch.pos_z) && std::isfinite(ch.rot_angle)) {
                                if (cit->second.hasPos) {
                                    cit->second.prevX = cit->second.x; cit->second.prevY = cit->second.y; cit->second.prevZ = cit->second.z;
                                    cit->second.prevYaw = cit->second.yaw; cit->second.prevSec = cit->second.curSec;
                                    cit->second.hasPrev = true;
                                }
                                cit->second.x = ch.pos_x; cit->second.y = ch.pos_y; cit->second.z = ch.pos_z;
                                cit->second.yaw = ch.rot_angle + 1.57079632679f;
                                cit->second.curSec = nowSec();
                                cit->second.hasPos = true;
                                cit->second.attached = false;
                                char am[11]; std::memcpy(am, ch.anim_name, 10); am[10] = 0;
                                std::string modeStr = am[0] ? std::string(am) : std::string("Idle_sway");
                                float dtAnim = std::isfinite(ch.anim_time) ? ch.anim_time : 0.0f;
                                if (cit->second.animMode != modeStr) {
                                    cit->second.animMode = modeStr;
                                    cit->second.animTime = dtAnim;
                                } else {
                                    cit->second.animTime += dtAnim;
                                }
                            }
                        } else if (gm.command == 2) {
                            cit->second.attached = true;
                        } else if (gm.command == 3) {
                            cit->second.attached = false;
                        }
                        continue;
                    }
                }
                if (h.size >= sizeof(VehicleState) + 12)
                {
                    uint64_t key = StreamKey(h.source, h.streamid);
                    std::lock_guard<std::mutex> lk(dataMtx_);
                    RemoteStreamData& rd = remoteStreams_[key];
                    if (rd.updated)
                    {
                        rd.prevSt = rd.st; rd.prevRecvSec = rd.curRecvSec;
                        rd.prevTime = rd.curTime; rd.prevRefX = rd.refX; rd.prevRefY = rd.refY; rd.prevRefZ = rd.refZ;
                        rd.prevRel.swap(rd.curRel); rd.prevWheels.swap(rd.curWheels);
                        rd.hasPrev = true;
                    }
                    std::memcpy(&rd.st, buf, sizeof(VehicleState));
                    rd.curTime = rd.st.time;
                    rd.curRecvSec = nowSec();
                    const uint8_t* ptr = (const uint8_t*)buf + sizeof(VehicleState);
                    float rf[3]; std::memcpy(rf, ptr, 12); ptr += 12;
                    rd.source = h.source;
                    rd.refX = rf[0]; rd.refY = rf[1]; rd.refZ = rf[2];
                    rd.hasPos = (std::isfinite(rd.refX) && std::isfinite(rd.refY) && std::isfinite(rd.refZ));

                    size_t rem = (size_t)h.size - sizeof(VehicleState) - 12;
                    if (rd.expectedRel >= 0)
                    {
                        size_t nNodes = (size_t)rd.expectedRel;
                        size_t nWh = (size_t)rd.expectedWheels;
                        if (nNodes * 6 <= rem)
                        {
                            rd.curRel.resize(nNodes * 3);
                            const uint16_t* hb = (const uint16_t*)ptr;
                            for (size_t i = 0; i < nNodes * 3; i++) rd.curRel[i] = HalfToFloat(hb[i]);
                            ptr += nNodes * 6;
                            rem -= nNodes * 6;
                            size_t gotWh = std::min(nWh, rem / 4);
                            rd.curWheels.resize(gotWh);
                            if (gotWh > 0) std::memcpy(rd.curWheels.data(), ptr, gotWh * 4);
                            rd.updated = true;
                        }
                    }
                }
            }
        }
    }

public:
    void setExpectedLayout(uint64_t key, int firstWheelNode, int numWheels)
    {
        std::lock_guard<std::mutex> lk(dataMtx_);
        RemoteStreamData& rd = remoteStreams_[key];
        rd.expectedRel = std::max(0, firstWheelNode - 1);
        rd.expectedWheels = std::max(0, numWheels);
        rd.curRel.assign((size_t)rd.expectedRel * 3, 0.0f);
        rd.curWheels.assign((size_t)rd.expectedWheels, 0.0f);
    }

    void sendRegisterResult(int originSrc, uint32_t originSid, int status, const std::string& name)
    {
        if (state_.load() != ST_CONNECTED) return;
        ActorStreamRegister reg{};
        reg.type = 0; reg.status = status;
        reg.origin_sourceid = originSrc; reg.origin_streamid = (int32_t)originSid;
        std::snprintf(reg.name, sizeof(reg.name), "%s", name.c_str());
        queuePacket(originSid, MSG2_STREAM_REGISTER_RESULT, sizeof(reg), &reg);
    }

private:
    std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();
    std::atomic<State> state_{ST_OFFLINE};
    std::atomic<bool> shutdown_{false};
    std::atomic<int> sock_{-1};
    std::string host_, user_, pass_, token_, srvName_, srvTerrain_;
    int port_ = 12000;
    int32_t uid_ = 0;
    uint32_t nextStreamId_ = 10;

    mutable std::mutex statusMtx_;
    std::string status_ = "Offline";

    std::mutex dataMtx_;
    std::condition_variable sendCv_;
    std::deque<std::vector<uint8_t>> sendQueue_;
    std::vector<UserInfo> users_;
    std::vector<NetEvent> events_;
    std::map<uint64_t, RemoteStreamData> remoteStreams_;
    std::map<uint64_t, RemoteCharData> remoteChars_;

    std::thread connThread_, sendThread_, recvThread_;

    std::atomic<bool> listBusy_{false}, listDone_{false};
    std::mutex listMtx_;
    std::thread listThread_;
    std::unique_ptr<std::vector<ServerEntry>> pendingServers_;
    bool pendingListOk_ = false; std::string pendingListErr_;
};

} // namespace rornet
