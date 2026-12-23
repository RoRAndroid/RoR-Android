// Bridge between mini::RigSim / mini::TerrainField and the authentic Rigs of Rods physics engine.
#pragma once
#include <string>
#include <vector>

namespace mini {
struct TerrainField;
class RigSim;
}

namespace ror_orig {

struct OrigActorHandle;

void ClearTerrain();
void SyncTerrain(const mini::TerrainField* tf);
void SyncTerrainAt(const mini::TerrainField* tf, float cx, float cz);

OrigActorHandle* CreateActor(const std::string& name, const std::string& truckText,
                             const std::string& sectionConfig,
                             const mini::TerrainField* tf,
                             float spawnX, float spawnY, float spawnZ,
                             float yawDeg, bool startEngine);

void DestroyActor(OrigActorHandle* h);
bool StepActor(OrigActorHandle* h, mini::RigSim& sim);
void StepInterActorPhysics();
void StepWave(int steps = 1);
bool HasInterActorLinks();

void TranslateActor(OrigActorHandle* h, float dx, float dy, float dz);
void RotateActorYaw(OrigActorHandle* h, float rad, float cx, float cy, float cz);
void ZeroActorMotion(OrigActorHandle* h);
void ResetActorInPlace(OrigActorHandle* h, mini::RigSim& sim, bool startEngine = true);
void TeleportActorTo(OrigActorHandle* h, float wx, float wz, mini::RigSim& sim);
void SyncFromActor(OrigActorHandle* h, mini::RigSim& sim);
void ApplySaveState(OrigActorHandle* h,
                    const std::vector<float>& npos,
                    const std::vector<float>& bL,
                    const std::vector<int>& bBrk,
                    const std::vector<int>& bDis,
                    bool engContact, bool engRunning,
                    float engRpm, int engGear, int gearboxMode,
                    mini::RigSim& sim);
bool IsActive(const OrigActorHandle* h);

// Engine / gearbox / drivetrain / aero / link controls forwarded into authentic RoR::Actor
void ToggleContact(OrigActorHandle* h);
void QuickStartEngine(OrigActorHandle* h);
void SetStarter(OrigActorHandle* h, bool on);
void ShiftGear(OrigActorHandle* h, int delta);
void ToggleGearboxMode(OrigActorHandle* h);
void SetManualClutch(OrigActorHandle* h, float val);
void ToggleWheelDiff(OrigActorHandle* h);
void ToggleAxleDiff(OrigActorHandle* h);
void SetAeroIgnition(OrigActorHandle* h, bool on);
void ToggleCruiseControl(OrigActorHandle* h);
void ToggleTransferCaseMode(OrigActorHandle* h);
void ToggleTransferCaseRatio(OrigActorHandle* h);
std::string GetTransferCaseName(const OrigActorHandle* h);
bool ToggleHooks(OrigActorHandle* h, int group = -1);
bool ToggleTies(OrigActorHandle* h, int group = -1);
bool ToggleRopes(OrigActorHandle* h, int group = -1);

} // namespace ror_orig
