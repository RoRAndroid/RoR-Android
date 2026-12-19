#pragma once
#include <OgreCamera.h>
namespace Ogre { Camera* rorStubGetCamera(); }
namespace RoR {
class CameraManager {
public:
    enum CameraBehaviors {
        CAMERA_BEHAVIOR_INVALID = -1,
        CAMERA_BEHAVIOR_CHARACTER = 0,
        CAMERA_BEHAVIOR_STATIC,
        CAMERA_BEHAVIOR_VEHICLE_INTERIOR,
        CAMERA_BEHAVIOR_VEHICLE_EXTERNAL,
        CAMERA_BEHAVIOR_VEHICLE_CINECAM,
        CAMERA_BEHAVIOR_FREE,
        CAMERA_BEHAVIOR_FIXED,
        CAMERA_BEHAVIOR_ISOMETRIC
    };
    CameraBehaviors getCurrentBehavior() const { return CAMERA_BEHAVIOR_INVALID; }
    void switchToNextBehavior(bool = true) {}
    void switchBehavior(int) {}
    bool gameControlsLocked() const { return false; }
    CameraBehaviors GetCurrentBehavior() const { return CAMERA_BEHAVIOR_INVALID; }
    Ogre::Camera* GetCamera() { return Ogre::rorStubGetCamera(); }
};
}
