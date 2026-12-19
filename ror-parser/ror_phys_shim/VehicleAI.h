#pragma once
#include "RefCountingObject.h"
#include "ForwardDeclarations.h"
#include <OgreVector3.h>
namespace RoR {
class VehicleAI : public RefCountingObject<VehicleAI> {
public:
    VehicleAI(ActorPtr) {}
    void update(float, int) {}
    bool IsActive() const { return false; }
    void SetActive(bool) {}
    void addWaypoint(Ogre::String const&, Ogre::Vector3 const&) {}
};
}
