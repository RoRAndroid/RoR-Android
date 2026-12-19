#pragma once
#include "Application.h"
#include "RefCountingObject.h"
#include "SimConstants.h"
#include "Wavefield.h"
#include <OgreVector3.h>
#include <OgreAxisAlignedBox.h>
#include <string>

namespace RoR {

class Collisions;
class TerrainObjectManager;

class Terrain : public RefCountingObject<Terrain>
{
public:
    static const int UNLIMITED_SIGHTRANGE = 4999;

    Terrain() = default;
    virtual ~Terrain() override = default;

    std::string   getTerrainName() const { return "android_terrain"; }
    std::string   getTerrainFileName() { return ""; }
    std::string   getTerrainFileResourceGroup() { return "General"; }
    std::string   getGUID() const { return ""; }
    int           getVersion() const { return 2; }
    bool          isFlat() { return false; }

    float         getHeightAt(float x, float z);
    Ogre::Vector3 GetNormalAt(float x, float y, float z);
    Ogre::Vector3 getMaxTerrainSize();
    Ogre::AxisAlignedBox getTerrainCollisionAAB() { return Ogre::AxisAlignedBox::BOX_NULL; }
    float         getWaterHeight() const { return m_water_height; }
    void          setGravity(float v) { m_cur_gravity = v; }
    float         getGravity() const { return m_cur_gravity; }

    Collisions*   GetCollisions() { return m_collisions; }
    Wavefield*    getWater() { return m_wavefield; }
    TerrainObjectManager* getObjectManager() { alignas(16) static unsigned char buf[16384]{}; return reinterpret_cast<TerrainObjectManager*>(buf); }

    Collisions*   m_collisions = nullptr;
    Wavefield*    m_wavefield = nullptr;
    float         m_water_height = 0.0f;
    float         m_cur_gravity = DEFAULT_GRAVITY;
};

} // namespace RoR
