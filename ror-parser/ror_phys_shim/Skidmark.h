#pragma once
#include "ForwardDeclarations.h"
#include <Ogre.h>
namespace RoR {
class SkidmarkConfig {};
class Skidmark {
public:
    Skidmark(SkidmarkConfig*, wheel_t*, Ogre::SceneNode*, int, int = 0) {}
    void updatePoint() {}
    void update(Ogre::Vector3&, int&, Ogre::Real&, const char*) {}
    void reset() {}
};
}
