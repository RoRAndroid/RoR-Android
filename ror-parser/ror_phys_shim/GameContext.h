#pragma once
#include "Application.h"
#include "ForwardDeclarations.h"
#include "ActorManager.h"
#include "Terrain.h"
#include <string>
namespace RoR {
struct Message {
    MsgType type = MSG_INVALID;
    void* payload = nullptr;
    std::string description;
    Message(MsgType t, void* p = nullptr, std::string d = "") : type(t), payload(p), description(std::move(d)) {}
};
class GameContext {
public:
    void PushMessage(Message) {}
    TerrainPtr GetTerrain();
    ActorManager* GetActorManager();
    ActorPtr GetPlayerActor();
};
}
