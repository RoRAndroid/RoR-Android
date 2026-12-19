#pragma once
#include <OgreVector3.h>
#include <OgreColourValue.h>
namespace RoR {
class DustPool {
public:
    void malloc(Ogre::Vector3, Ogre::Vector3, Ogre::ColourValue = Ogre::ColourValue::White) {}
    void allocSmoke(Ogre::Vector3, Ogre::Vector3) {}
    void allocSparks(Ogre::Vector3, Ogre::Vector3) {}
    void allocDrip(Ogre::Vector3, Ogre::Vector3, float) {}
    void allocVapour(Ogre::Vector3, Ogre::Vector3, float) {}
    void allocClump(Ogre::Vector3, Ogre::Vector3, Ogre::ColourValue) {}
    void allocSplash(Ogre::Vector3, Ogre::Vector3) {}
    void allocRipple(Ogre::Vector3, Ogre::Vector3) {}
    void setVisible(bool) {}
    void update() {}
};
}
