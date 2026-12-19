#include <OgreCamera.h>
#pragma once
namespace RoR {
class CameraManager {
public:
    enum CameraBehaviors
    {
        CAMERA_BEHAVIOR_CHARACTER=0,
        CAMERA_BEHAVIOR_STATIC,
        CAMERA_BEHAVIOR_VEHICLE,
        CAMERA_BEHAVIOR_VEHICLE_SPLINE,
        CAMERA_BEHAVIOR_VEHICLE_CINECAM,
        CAMERA_BEHAVIOR_END,
        CAMERA_BEHAVIOR_FREE,
        CAMERA_BEHAVIOR_FIXED,
        CAMERA_BEHAVIOR_ISOMETRIC,
        CAMERA_BEHAVIOR_INVALID = -1,
    };
    CameraBehaviors getCurrentBehavior() const { return CAMERA_BEHAVIOR_INVALID; }
    void switchToNextBehavior(bool = true) {}
    void switchBehavior(int) {}
    CameraBehaviors GetCurrentBehavior() const { return CAMERA_BEHAVIOR_INVALID; }
    Ogre::Camera* GetCamera() { return nullptr; }
    bool gameControlsLocked() const { return false; }
};
}
