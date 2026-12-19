#pragma once
#include "ForwardDeclarations.h"
namespace RoR {
class Replay {
public:
    Replay(Actor*, int) {}
    void onPhysicsStep() {}
    void setVisible(bool) {}
    bool isValid() const { return false; }
};
}
