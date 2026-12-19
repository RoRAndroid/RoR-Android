#pragma once
#include <OgreSceneManager.h>
#include <OgreParticleSystem.h>
#include <string>
#include "DustPool.h"
#include "GameContext.h"
#include "Language.h"
#include "Skidmark.h"
namespace Ogre { SceneManager* rorStubGetSceneManager(); }
namespace RoR {
class GfxActor;
class GfxScene {
public:
    Ogre::SceneManager* GetSceneManager() { return Ogre::rorStubGetSceneManager(); }
    DustPool* GetDustPool(std::string const&) { return &m_dust; }
    Ogre::ParticleSystem* CreateHeatHazeParticle(std::string const&, std::string const&) { return nullptr; }
    void AdjustParticleSystemTimeFactor(Ogre::ParticleSystem*, GfxActor*) {}
    SkidmarkConfig* GetSkidmarkConf() { return nullptr; }
    DustPool m_dust;
};
}
