#pragma once
#include <Ogre.h>
#include <thread>
namespace RoR {
class AppContext {
public:
    Ogre::SceneManager* GetSceneManager() { return nullptr; }
    Ogre::Camera* GetCamera() { return nullptr; }
    Ogre::Viewport* GetViewport() { return nullptr; }
    Ogre::RenderWindow* GetRenderWindow() { return nullptr; }
    Ogre::RenderWindow* CreateCustomRenderWindow(std::string const&, int, int) { return nullptr; }
    std::thread::id GetMainThreadID() const { return std::this_thread::get_id(); }
};
}
