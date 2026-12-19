#pragma once
#include "SimData.h"
#include "SimBuffers.h"
#include "GfxData.h"
#include <Ogre.h>
#include <string>
#include <vector>
namespace RoR {
class GfxActor {
public:
    GfxActor() = default;
    GfxActor(ActorPtr, ActorSpawner*, std::string const&) { m_nodes.resize(8192); }
    void UpdateVideoCameras(float) {}
    void UpdateSimDataBuffer() {}
    void ScaleActor(Ogre::Vector3 const&, Ogre::Vector3 const&) {}
    void ScaleActor(Ogre::Vector3 const&, float) {}
    void ResetFlexbodies() {}
    void SortFlexbodies() {}
    void SetCastShadows(bool) {}
    void SetCabLightsActive(bool) {}
    void SetDebugView(DebugViewType) {}
    DebugViewType GetDebugView() const { return (DebugViewType)0; }
    void SetNodeHot(NodeNum_t, bool) {}
    void RemoveBeam(int) {}
    void SetVideoCamState(VideoCamState) {}
    void RegisterCabMaterial(Ogre::MaterialPtr, Ogre::MaterialPtr) {}
    void RegisterCabMesh(Ogre::Entity*, Ogre::SceneNode*, FlexObj*) {}
    std::string GetResourceGroup() const { return ""; }
    NodeSB* GetSimNodeBuffer() { return m_nodes.data(); }
    ActorSB& GetSimDataBuffer() { return m_data; }
    std::vector<NodeSB> m_nodes;
    ActorSB m_data;
    std::vector<Prop> m_props;
    std::vector<AirbrakeGfx> m_gfx_airbrakes;
    std::vector<Exhaust> m_exhausts;
    std::vector<FlexBody*> m_flexbodies;
    std::vector<CParticle> m_cparticles;
    std::vector<NodeGfx> m_gfx_nodes;
    std::vector<WheelGfx> m_wheels;
    std::vector<BeamGfx> m_gfx_beams;
    std::vector<VideoCamera> m_videocameras;
    std::vector<FlareMaterial> m_flare_materials;
    Ogre::SceneNode* m_gfx_beams_parent_scenenode = nullptr;
    Ogre::MaterialPtr m_help_mat;
    Ogre::TexturePtr m_help_tex;
    int m_driverseat_prop_index = -1;
};
}
