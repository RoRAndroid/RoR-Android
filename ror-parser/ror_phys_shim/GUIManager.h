#pragma once
#include "MyGUI.h"
#include <Ogre.h>
#include <string>
namespace RoR {
namespace GUI { class GameMainMenu {}; }
class RTTLayer {
public:
    void* getTexture() { return nullptr; }
    std::string getTextureName() const { return m_name; }
    void setTextureSize(int, int) {}
    void setTextureSize(MyGUI::IntSize) {}
    void setTextureName(std::string const& n) { m_name = n; }
    void createRttTexture() {}
    void createRttTexture(std::string const& n, int, int) { m_name = n; }
    std::string m_name = "stub_rtt";
};
class RttLayerManager {
public:
    RTTLayer* CreateOrReuseRttLayer() { return &m_layer; }
    RTTLayer* CreateOrReuseRttLayer(std::string const&, int, int, int=0, int=0, int=0) { return &m_layer; }
    RTTLayer* createLayer(std::string const&, int, int) { return &m_layer; }
    RTTLayer m_layer;
};
class GUIManager {
public:
    void PushNotification(std::string const&, std::string const&) {}
    void SetVisible_GameMainMenu(bool) {}
    void UnfocusGui() {}
    RttLayerManager& GetRttLayerManager() { return m_rtt; }
    RttLayerManager m_rtt;
};
}
