#pragma once
#include <Ogre.h>
#include <string>
namespace RoR {
class OverlayWrapper {
public:
    void showDashboardOverlays(bool, ActorPtr = nullptr) {}
    void flashMessage(std::string const&, float = 1.f, int = 0) {}
    void update(float) {}
};
}
