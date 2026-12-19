#pragma once
#include <Ogre.h>
#include <string>
namespace RoR {
class MeshObject {
public:
    MeshObject(std::string const&, std::string const&, std::string const&, Ogre::SceneNode*, bool = false) {}
    Ogre::Entity* getEntity() { return nullptr; }
    void setMaterialName(std::string const&) {}
    void setVisible(bool) {}
    void setCastShadows(bool) {}
    Ogre::SceneNode* getSceneNode() { return nullptr; }
    Ogre::SceneNode* GetSceneNode() { return nullptr; }
};
}
