#include "FlexFactory.h"
#include "Actor.h"
#include "ActorSpawner.h"
#include <OgreException.h>

namespace RoR {

const char* FlexBodyFileIO::SIGNATURE = "ROBF";
FlexBodyFileIO::FlexBodyFileIO()
    : m_file(nullptr), m_fileformat_version(0), m_cache_entry_number(-1) {}

FlexFactory::FlexFactory(ActorSpawner* rig_spawner)
    : m_rig_spawner(rig_spawner)
    , m_is_flexbody_cache_enabled(false)
    , m_is_flexbody_cache_loaded(false)
    , m_flexbody_cache_next_index(0) {}

FlexBody* FlexFactory::CreateFlexBody(
    FlexbodyID_t, NodeNum_t, NodeNum_t, NodeNum_t,
    Ogre::Vector3, Ogre::Vector3,
    std::vector<unsigned int>&, std::vector<ForvertTempData>&,
    std::string const&, std::string const&)
{
    throw Ogre::Exception(0, "headless", "FlexFactory::CreateFlexBody");
}

FlexMeshWheel* FlexFactory::CreateFlexMeshWheel(
    unsigned int, int, int, int, int, float, bool,
    std::string const&, std::string const&, std::string const&, std::string const&)
{
    throw Ogre::Exception(0, "headless", "FlexFactory::CreateFlexMeshWheel");
}

void FlexFactory::CheckAndLoadFlexbodyCache() {}
void FlexFactory::SaveFlexbodiesToCache() {}

} // namespace RoR
