#pragma once
#include "RoRnet.h"
#include "BitFlags.h"
namespace RoR {
struct NetRecvPacket { int command = 0; };
class Network {
public:
    void AddPacket(int, int, unsigned int, char*) {}
    void AddLocalStream(RoRnet::StreamRegister*, unsigned int) {}
    bool GetUserInfo(int, RoRnet::UserInfo&) { return false; }
    int GetUID() { return 0; }
};
}
