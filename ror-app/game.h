/*
    This file is part of RoR Android (Android port of Rigs of Rods).
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2013-2026 Petr Ohlidal & Rigs of Rods Contributors
    Copyright 2025-2026 RoR Android Contributors
    Modified / ported for Android (C++17 / OpenGL ES 2.0 / NDK), 2025-2026.

    RoR Android is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    RoR Android is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with RoR Android. If not, see <https://www.gnu.org/licenses/>.
*/

// game.h — мульти-спавн машин, карты RoR (.terrn2), редизайн HUD, настройки, анимации руля/педалей, FOV, Node Grabber.
#pragma once
#include "mods.h"
#include "mini_rig.h"
#include "tex_loader.h"
#include "ogre_mesh.h"
#include "character_anim.h"
#include "terrain.h"
#include "sound_engine.h"
#include "repo_client.h"
#include "vehicle_ai.h"
#include "net_client.h"
#include "ttf_font.h"
#include "i18n.h"
#include "updater.h"
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <condition_variable>

void PlatformLog(const char* msg);
struct TextBarSpec
{
    bool visible = false;
    int x = 0, y = 0, w = 0, h = 0;
    int reqId = 0;
    std::string hint, text;
    int textRev = 0;
    bool focusNow = false;
    bool isPassword = false;
    bool numeric = false;
    bool showButtons = false;
};
void PlatformSyncTextBar(const TextBarSpec& spec);

class Game
{
public:
    ~Game();
    enum Action { TOUCH_DOWN = 0, TOUCH_MOVE = 1, TOUCH_UP = 2 };
    enum KeyAction {
        KA_GAS = 0, KA_BRAKE, KA_LEFT, KA_RIGHT, KA_HANDBRAKE, KA_PARKBRAKE,
        KA_HORN, KA_STARTER, KA_IGNITION, KA_GEAR_MODE, KA_SHIFT_UP, KA_SHIFT_DN, KA_CLUTCH,
        KA_LIGHTS, KA_BLINK_L, KA_BLINK_R, KA_BLINK_HZ, KA_BEACON,
        KA_DIFF, KA_TCASE, KA_LINK, KA_CAM, KA_CAM_CTR, KA_NEXT_CAR, KA_WIRE, KA_RESET, KA_GRAB, KA_MAP, KA_REPAIR,
        KA_COUNT
    };

    void setModDirs(const std::vector<std::string>& dirs);
    void setWritableDirs(const std::string& modsDir, const std::string& terrainsDir) { writableModsDir_ = modsDir; writableTerrainsDir_ = terrainsDir; }
    void setAssetManager(AAssetManager* mgr);
    void setAudioPaused(bool p);
    void onPause();
    std::function<void()> requestStorage;
    bool storageOk = false;

    void gfxInit();
    void gfxLost();
    void resize(int w, int h);
    void rescan(bool force = false);
    void touch(int id, int action, float x, float y);
    bool back();
    void enqueueTextInput(int reqId, bool submit, const std::string& text);
    TextBarSpec textBarSpec() const;
    void keyEvent(int keyCode, bool down);
    void clearKeys() { std::memset(keys_, 0, sizeof(keys_)); }
    bool isCapturingKey() const { return captureBindIdx_ >= 0; }
    void cancelKeyCapture() { captureBindIdx_ = -1; }
    void frame(double dt);

    bool loadEntry(size_t index);
    bool inDrive() const { return state_ == DRIVE && !actors_.empty(); }
    bool isMapBusy() const { return mapLoading_.load() || mapUploading_; }
    int fpsLimit() const { return cfg_.fpsLimit; }
    mini::RigSim& sim()
    {
        if (actors_.empty()) return fallbackSim_;
        return actors_[std::min(activeActor_, (int)actors_.size() - 1)].sim;
    }
    const std::string& lastStatus() const { return status_; }
    size_t entryCount() const { return scan_.entries.size(); }

private:
    enum State { MENU, DRIVE };
    enum MenuTab { TAB_VEHICLES = 0, TAB_MAPS = 1, TAB_MULTI = 2, TAB_REPO = 3, TAB_SETTINGS = 4 };
    enum SpawnMode { SP_REPLACE = 0, SP_ADD = 1, SP_AI_LOOP = 2, SP_AI_CHASE = 3 };
    enum CamMode { CAM_CHASE = 0, CAM_CINE = 1, CAM_WHEEL = 2, CAM_TOP = 3, CAM_FREE = 4, CAM_COUNT = 5 };
    struct Rect { float x, y, w, h; bool hit(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; } };
    enum BtnStyle { ST_DEFAULT = 0, ST_GAS, ST_BRAKE, ST_HAND, ST_GEAR, ST_ACCENT, ST_DANGER };
    struct Btn { Rect r; std::string label; int id; int style = ST_DEFAULT; };
    struct Touch { float x, y, sx, sy; int owner; bool moved; int btn; };

    enum {
        B_GAS = 1, B_BRAKE, B_LEFT, B_RIGHT, B_GEAR, B_MENU, B_RESET, B_RESET_POS, B_SLOWMO_TOG, B_ZOOMIN, B_ZOOMOUT,
        B_RESCAN, B_PERM, B_HAND, B_CAM, B_WIRE,
        B_GRAB, B_GRAB_HOLD, B_GRAB_PIN, B_GRAB_CLR, B_GRAB_PWR,
        B_NEXT_CAR, B_ADD_CAR,
        B_TAB_VEH, B_TAB_MAPS, B_TAB_MULTI, B_TAB_REPO, B_TAB_SET,
        B_SPAWN_MODE, B_SPAWN_HERE, B_CLEAR_CARS, B_RESUME_DRV,
        B_REPO_REF, B_REPO_CAT, B_REPO_SORT, B_REPO_SRCH, B_REPO_CLR, B_REPO_BACK,
        B_MP_SUB_SRV, B_MP_SUB_DIR, B_MP_SUB_PROF, B_MP_REF, B_MP_JOIN, B_MP_DISC,
        B_MP_ED_HOST, B_MP_ED_PORT, B_MP_ED_PASS, B_MP_ED_USER, B_MP_ED_TOK, B_MP_COL,
        B_CHAT_TOG,
        B_AI_TOG, B_AI_MODE, B_WP_REC, B_WP_CLR,
        B_SET_SZ_M, B_SET_SZ_P, B_SET_OP_M, B_SET_OP_P,
        B_HORN, B_SET_FOV_M, B_SET_FOV_P, B_SET_FPS_M, B_SET_FPS_P, B_SET_TOD, B_SET_OBS, B_SET_DRAG, B_SET_THEME, B_SET_SOUND, B_SET_ENG_SPAWN, B_SET_KBD, B_SET_BINDS,
        B_BIND_BACK, B_BIND_DEF,
        B_CTRL_TOG, B_CMD_TOG, B_CMD_PREV, B_CMD_NEXT,
        B_ENG_IGN, B_ENG_START, B_CRUISE, B_GB_MODE, B_SHIFT_UP, B_SHIFT_DN, B_CLUTCH,
        B_LIGHTS, B_BLINK, B_BEACON,
        B_DIFF_TOG, B_TCASE_4WD, B_TCASE_LO, B_LINK_HOOK, B_LINK_TIE, B_LINK_ROPE,
        B_MAP_TOG, B_MAP_ZOOM, B_CAM_CTR,
        B_SET_INV_X, B_SET_INV_Y, B_SET_STEER, B_SET_SLOWMO, B_SET_CAM_MODE, B_SET_LANG, B_SET_MENUMUSIC, B_SET_DASH, B_SET_GFX, B_GFX_BACK, B_GFX_SCALE, B_GFX_DIST, B_GFX_SPLAT, B_GFX_LIGHTS, B_GFX_PART, B_GFX_MIRROR, B_GFX_MIRROR3, B_GFX_REFL, B_GFX_SHADOW, B_GFX_SKID, B_GFX_SKID_CLR, B_SET_BGMODE, B_SET_AUTOUPD, B_SET_UPD_NOW, B_UPD_ACTION, B_SET_RADIAL, B_RAD_ACT, B_RAD_CAR, B_SET_HUD_EDIT, B_ELEV_UP, B_ELEV_DN, B_RUD_L, B_RUD_R, B_FLAPS, B_AIRBRAKE, B_REVERSER, B_AERO_IGN,
        B_HUD_PRESET, B_HUD_SZ_M, B_HUD_SZ_P, B_HUD_HIDE, B_HUD_RESET, B_HUD_DONE,
        B_MENU_TIME_TOG, B_TIME_M1H, B_TIME_P1H, B_TIME_DAY, B_TIME_DUSK, B_TIME_NIGHT, B_TIME_SPD, B_GFX_PRESET,
        B_HUD_COMPACT, B_DEL_CAR, B_PARK_TOG, B_CHAR_TOG, B_CHAR_JUMP,
        B_SAVE_STATE, B_LOAD_STATE, B_OPEN_ORIG_GITHUB, B_TP_NEXT, B_MENU_BG_NEXT, B_OPEN_GITHUB,
        B_SET_AUTOGEAR, B_SET_DBGHUD, B_SET_DBGBEAMS, B_SET_DBGPROF, B_SET_CHAR, B_SET_BGBTN, B_SET_REPODIR, B_PICK_SAF, B_SET_RACE_PENALTY, B_SET_IMPACT_VOL, B_SET_ENGINE_VOL,
        B_COL_BACK, B_COL_THEME, B_COL_TEXT, B_COL_TEXT_HEX, B_COL_RESET, B_HUD_COLOR, B_HUD_HEX,
        B_SLOWMO_MENU, B_SM_BACK, B_SM_MODE, B_SM_SINGLE, B_SM_BIT_BASE = 2600, B_SM_BIT_END = 2610,
        B_REP_FWD, B_REP_BACK, B_REP_LEFT, B_REP_RIGHT, B_REP_UP, B_REP_DN, B_REP_ROT_L, B_REP_ROT_R, B_REP_SNAP, B_REP_SPD, B_REP_SOFT, B_REP_LIVE, B_REP_DONE,
        B_SET_STEER_PRESET, B_SET_STEER_SPD_M, B_SET_STEER_SPD_P,
        B_SET_STEER_RET_M, B_SET_STEER_RET_P, B_SET_STEER_SENS_M, B_SET_STEER_SENS_P,
        B_SET_BTN_STYLE, B_SET_BTN_ICON, B_SET_BTN_BOX, B_SET_BTN_LABELS,
        B_SET_SW_M, B_SET_SW_P, B_SET_SH_M, B_SET_SH_P, B_SET_SWH_RST,
        B_SET_SMOOTH_SCROLL, B_SET_SPLIT_SET, B_TIME_SPD_M, B_TIME_SPD_P, B_TIME_IN_MENU,
        B_SET_CAT_BASE = 1380,
        B_COL_ST_BASE = 1450,
        B_COL_HEX_BASE = 1460,
        B_REPO_DL_BASE = 1500,
        B_CMD_HOLD_BASE = 2000,
        B_BIND_ROW_BASE = 2200,
        B_TUNE_CLOSE = 2400, B_TUNE_SPAWN, B_TUNE_SEC, B_TUNE_SKIN, B_TUNE_TU,
        B_VEH_SKIN_BASE = 3000,
        B_VEH_TUNE_BASE = 4000,
        B_TUNE_ADDON_BASE = 5000,
    };

    enum HudSlot {
        HS_LEFT = 0, HS_RIGHT, HS_GAS, HS_BRAKE, HS_GEAR, HS_HAND, HS_HORN, HS_CLUTCH,
        HS_MENU, HS_RESET, HS_RESET_POS, HS_SLOWMO, HS_CAM, HS_CAM_CTR, HS_WIRE, HS_GRAB, HS_MAP, HS_CTRL, HS_CMD,
        HS_HUD_SPEEDO, HS_HUD_AERO_BAR, HS_HUD_AERO_PFD, HS_HUD_INFO, HS_HUD_CHAT,
        HS_PARK,
        HS_COUNT
    };
    struct HudSlotCfg { bool custom = false; bool hidden = false; float cx = 0.5f, cy = 0.5f, scale = 1.0f; int colorIdx = 0; uint32_t hexColor = 0; };
    struct AppSettings
    {
        float btnScale = 1.0f;
        float btnOpacity = 0.78f;
        float fov1stDeg = 66.0f;
        float fov3rdDeg = 60.0f;
        int fpsLimit = 60;
        int timeOfDay = 0;
        float timeOfDayHours = 12.0f, timeSpeed = 0.0f;
        bool timeInMenu = false;
        int gfxPreset = 2;
        bool timeHoursLoaded = false;
        bool camInvertX = false;
        bool camInvertY = false;
        int steerMode = 0; // 0=DIRECT, 1=ROR SPEED, 2=PHYSICS FFB
        int steerPreset = 0;    // 0=DEFAULT(as before), 1=SMOOTH, 2=SPORT, 3=DRIFT, 4=CUSTOM
        int steerSpeedPct = 0;  // 0=INSTANT(as before), else 40..200
        int steerReturnPct = 0; // 0=INSTANT(as before), else 50..200
        int steerSensPct = 100; // 50..150 (100=linear as before)
        int btnVisualStyle = 0; // 0=CLASSIC, 1=ROUNDED, 2=OUTLINE, 3=GLASS, 4=TECH
        int btnIconPack = 0;    // 0=TEXT, 1=ICONS, 2=ICON+TEXT, 3=RALLY, 4=CIRCLE
        int btnIconBoxMode = 1; // 0=BOXES, 1=AUTO(no box for VECTOR/RALLY), 2=NO BOX
        bool btnIconLabels = true;
        float btnScaleW = 1.0f; // 0.50..1.60
        float btnScaleH = 1.0f; // 0.50..1.60
        bool smoothScroll = true;
        bool splitSettings = true;
        bool autoSlowMo = true;
        bool slowMoCycle = false;
        int slowMoSingleIdx = 2; // 0.25x
        int slowMoMask = (1 << 1) | (1 << 2) | (1 << 3); // 0.5x, 0.25x, 0.1x
        int hudPreset = 0; // 0=DEFAULT, 1..3=CUSTOM PRESETS
        HudSlotCfg hudPresets[4][HS_COUNT];
        bool originalCam = true;
        bool enableCourse = false;
        bool rorDrag = false;
        bool vividTheme = false;
        int btnTheme = 0;
        int styleColors[7] = {0, 1, 2, 3, 4, 5, 6};
        uint32_t styleHex[7] = {0, 0, 0, 0, 0, 0, 0};
        int btnTextColor = 0;
        uint32_t textHex = 0;
        bool enableSound = true;
        bool menuMusic = true;
        int engineVolPct = 100;
        int impactVolPct = 100;
        bool langRu = false;
        int dashMode = 2; // 0=COMPACT, 1=ANALOG, 2=COMBO
        bool radialHud = false;
        bool autoUpdate = true;
        int renderScalePct = 100;
        int gfxDistMode = 2; // 0=180m, 1=350m, 2=550m, 3=900m
        bool gfxSplat = true, gfxLights = true, gfxParticles = true, gfxMirrors = true, gfxMirrors3rd = false, gfxReflections = true, gfxShadows = true;
        int gfxSkidLimitIdx = 4; // 0=OFF, 1=250, 2=600, 3=1200, 4=1800, 5=3000
        bool spawnEngineOn = true;
        bool enableKeyboard = true;
        bool classicAutoGear = false;
        int hudFpsMode = 1; // 0=OFF, 1=FPS, 2=FPS+SLOW, 3=FPS+SLOW+P/G
        bool showHudBeams = true, showHudProf = false;
        bool enableCharacter = true;
        bool showBgSwitchBtn = true;
        int menuBgMode = 0;
        bool repoUseModsDir = true;
        bool raceResetPenalty = true;
        std::string mpHost = "127.0.0.1";
        int mpPort = 12000;
        std::string mpUser = "AndroidPlayer";
        std::string mpPass;
        std::string mpToken;
        bool mpCollisions = true;
        int keyBinds[KA_COUNT];
        AppSettings() { resetBinds(); }
        void resetBinds()
        {
            static const int def[KA_COUNT] = {
                51, 47, 29, 32, 62, 44,
                36, 43, 37, 45, 52, 54, 59,
                42, 55, 56, 76, 41,
                38, 48, 40, 31, 53, 50, 30, 46, 35, 49, 67
            };
            for (int i = 0; i < KA_COUNT; i++) keyBinds[i] = def[i];
        }
    };

    struct Actor
    {
        ModEntry entry;
        std::string name;
        mini::RigModel model;
        mini::RigSim sim;
        std::map<std::string, tex::MaterialInfo> materials;
        std::map<std::string, tex::LoadedTex> texCache;
        std::vector<ogremesh::FlexRuntime> flexes;
        std::vector<ogremesh::PropRuntime> props;
        std::vector<ogremesh::WheelMeshRuntime> wheelMeshes;
        std::vector<bool> wheelHasMesh;
        std::vector<ogremesh::WingMeshRuntime> wingMeshes;
        std::vector<ogremesh::AirbrakeMeshRuntime> airbrakeMeshes;
        bool drawSubmesh = false;
        unsigned submeshTex = 0;
        bool usesRenderdash = false;
        unsigned renderdashFboTex = 0, rdTachoBgTex = 0, rdSpeedoBgTex = 0;
        std::vector<unsigned> vcamTex;
        float exhaustAccum = 0.0f, particleAccum = 0.0f;
        bool submeshAlphaTest = false;
        bool submeshTransp = false;
        unsigned submeshVbo = 0, submeshIbo = 0;
        bool submeshGpuInited = false;
        std::vector<float> submeshDynVerts;
        std::vector<uint16_t> submeshIndices;
        bool assetsDirty = false;
        std::vector<mini::RigSim::N> restNodes;
        struct WheelSkid { bool hasLast = false; uint8_t offFrames = 0; int lastBucket = -1; mini::V3 lastAv{0,0,0}, pL{0,0,0}, pR{0,0,0}; float u = 0.0f; };
        std::vector<WheelSkid> wheelSkids;
        int gearMode = 1;
        bool unstable = false;
        float spawnCamRad = 4.5f;
        int audioId = -1;
        int prevGear = 1;
        bool prevHandbrake = false;
        bool prevBrake = false;
        float starterTimer = 0.0f;
        float aeroThrottle = 0.0f, airbrakeState = 0.0f;
        rorai::VehicleAI ai;
        bool isRemote = false;
        int netSourceId = 0;
        uint32_t netStreamId = 0;
        SkinInfo skin;
        std::string netUsername;
        int netColor = 0;
        double lastNetSendSec = 0.0;
    };

    void loadSettings();
    void saveSettings() const;

    void layout();
    void drawMenu();
    void drawRepoTab(float listTop, float listBottom, float m);
    void drawMultiTab(float listTop, float listBottom, float m);
    void pollNetwork();
    void syncLocalNetStreams();
    bool spawnRemoteActor(const rornet::NetEvent& ev);
    void drawSettingsTab(float listTop, float listBottom, float m);
    void drawDrive(double dt);
    void drawButton(const Btn& b, bool pressed, bool active = false);
    void drawOutlineRect(float x, float y, float w, float h, float th, float r, float g, float b, float a);
    void rect(float x, float y, float w, float h, float r, float g, float b, float a);
    void text(float x, float y, const std::string& s, float scale, float r, float g, float b, float a = 1.0f);
    float textWidth(const std::string& s, float scale);
    std::string fit(const std::string& s, float maxw, float scale);
    void flushUI();
    void drawUiTex(unsigned texId, float x, float y, float w, float h, float r = 1, float g = 1, float b = 1, float a = 1, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1);
    void drawUiTexRot(unsigned texId, float cx, float cy, float w, float h, float angleDeg, float r = 1, float g = 1, float b = 1, float a = 1);
    void ensureDashAssets();
    void drawRorDashboard();
    void drawComboDashboard();
    void updateRenderdashFBO(Actor& a);
    void updateVideoCamerasFBO(Actor& a);
    void stepAndDrawParticles(double dt);
    struct SkyState;
    void drawTerrainLights(const SkyState& sky);
    void spawnPredefinedMapActors();
    void updateTerrainEventBoxes();
    const rorterr::TerrainLocalizer* nearestLocalizer(int type, float x, float z) const;
    void drawTuneOverlay();
    void drawRadialMenu();
    void triggerRadialItem(int menuId, int sector);
    unsigned getModThumb(const ModEntry& e);
    unsigned getRepoThumb(int itemId, const std::string& url);
    void applySteerPreset(int preset);
    void buttonPressed(int id);
    void updateControls();
    void performRepairReset(bool softOnly);
    void updateRepairMode(float dt);
    bool isRepairActive() const { return quickRepairActive_ || liveRepairActive_; }
    void updateAudio(double dt);

    void clearActorAssets(Actor& a, bool keepAudio = false);
    void loadActorAssets(Actor& a);
    unsigned loadTexByName(Actor& a, const std::string& texName, bool& outAlpha);
    ogremesh::SubMatInfo resolveMaterial(Actor& a, const std::string& matName,
                                         const std::vector<std::pair<std::string, std::string>>& texAliases = {});
    bool isFlareActive(const mini::RigSim& sim, int flareIdx) const;
    bool spawnVehicle(size_t index, bool addToScene, rorai::AIMode aiMode = rorai::AI_OFF, int skinIdx = -1,
                      const std::string& secCfg = "", const std::vector<int>& addonIdxs = {}, int tuneIdx = -1);
    std::string wpFilePath() const;
    void loadMapWaypoints();
    void saveMapWaypoints() const;
    bool selectMap(int mapIdx);
    void startMapLoadAsync(int mapIdx);
    void pollMapLoad();
    void rebuildPairCaches();

    struct SkyState {
        float lightDir[3], lightCol[3], ambCol[3], skyTop[3], skyHor[3], sunDir[3], sunCol[3], fogCol[3];
        float fogDist = 2500.0f, headBoost = 1.0f;
    };
    struct VisTerrSub { int instIdx = 0, subIdx = 0; unsigned texId = 0, vbo = 0; float dist2 = 0; bool alphaTest = false, doubleSided = false; };
    SkyState computeSkyState() const;
    void applyGfxPreset(int preset);
    void ensureSceneFbo(int w, int h);
    void drawSkyDome(const SkyState& sky, const float* P);
    void renderVehicleShadowFBO(const SkyState& sky, const Actor& a, int restoreFbo, int restoreW, int restoreH);
    void drawWaterSurface(const SkyState& sky, float wx, float wz, float wy);
    void drawColoredTexBatch(const float* verts12, int vertCount, const uint16_t* idx, int idxCount, unsigned texId, bool emissive);
    void drawTexturedBatch(const float* verts, const uint16_t* idx, int idxCount, unsigned texId,
                           float r, float g, float b, float a, bool alphaTest, int vertCount = -1, const float* modelMat = nullptr);
    void drawStaticSub(unsigned vbo, unsigned ibo, int idxCount, unsigned texId, const float* matMvp,
                       float r, float g, float b, float a, bool alphaTest, const float* modelMat = nullptr,
                       bool hasVertCol = false, bool useVertCol = false, float scrollU = 0.0f, float scrollV = 0.0f, bool bindProg = true, bool emissive = false, float alphaCut = 0.35f, unsigned dmgTexId = 0, bool alphaBlend = false);
    void drawFlares3D(const Actor& a);
    void uploadDynVBO(const void* data, size_t bytes);
    void uploadDynIBO(const void* data, size_t bytes);
    void drawTerrainSurface(const float* matMvp, const SkyState& sky, float headPow);
    void drawTerrain(const SkyState& sky, const float* skyProjP = nullptr);
    void renderSurveyMapFBO();
    void drawSurveyMap();
    int btnIdToHudSlot(int id) const;
    Rect applyHudSlot(int slot, Rect defRect) const;
    Rect defaultHudInfoRect(int slot) const;
    bool isHudSlotHidden(int slot) const;
    void resetHudPreset(int p);
    void getSurveyBounds(float& x0, float& z0, float& x1, float& z1) const;
    Rect surveyMapRect() const;
    void flushLines();
    void flushTris();
    void tri3(const float* a, const float* b, const float* c, float r, float g, float bl);
    void diamond3(float x, float y, float z, float rad, float r, float g, float b);
    void drawObstacles(const Actor& a);
    void drawWheels3D(const Actor& a);
    void drawSubmesh3D(Actor& a);
    void drawGrab3D(const Actor& a);
    void drawGrabCursorUI(const Actor& a);
    void line3(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b);
    void drawScene(double dt);
    void stepPhysics(double dt);
    void startPhysThread();
    void waitPhysics();
    void stopPhysThread();
    void schedulePhysicsAsync(double dt);
    void syncActorsAfterPhysics();
    void deleteActiveActor();
    bool saveGameState();
    bool loadGameState();
    void initRaceGates();
    void drawBobAndWorldMarkers(double dt);

    bool projectWorld(float wx, float wy, float wz, float& sx, float& sy, float& dist) const;
    int pickNode(const Actor& a, float px, float py, float maxRad, float& outSX, float& outSY, float& outDist) const;
    mini::V3 cursorToWorld(float sx, float sy, float dist) const;
    float grabPowerVal() const;

    State state_ = MENU;
    MenuTab menuTab_ = TAB_VEHICLES;
    int spawnMode_ = SP_REPLACE;
    repo::RepoClient repo_;
    upd::AppUpdater updater_;
    bool updStartupChecked_ = false;
    std::string writableModsDir_, writableTerrainsDir_;
    bool showBindsMenu_ = false;
    bool showGfxMenu_ = false;
    bool showColorMenu_ = false;
    bool showSlowMoMenu_ = false;
    bool spawnAtHere_ = true;
    bool gfxLostPreserve_ = false;
    struct GfxSavedActor { std::vector<float> npos, bL; std::vector<int> bBrk, bDis; int gearMode=1; bool engContact=false, engRun=false; float engRpm=0; int gear=0, gbMode=0, headMode=0; bool valid=false; };
    std::vector<GfxSavedActor> gfxLostSaved_;
    float repoListScroll_ = 0.0f;
    int hexEditTarget_ = -1;
    int captureBindIdx_ = -1;
    double lightAnimSec_ = 0.0;
    rornet::NetClient net_;
    int mpSubTab_ = 0;
    std::string mpPortStr_ = "12000";
    struct TextEvt { int reqId = 0; bool submit = false; std::string text; };
    std::mutex textInputMtx_;
    std::vector<TextEvt> pendingTextInputs_;
    int activeInputReq_ = 0;
    int inputFocusNonce_ = 0;
    int repoSearchRev_ = 0;
    Rect repoSearchRect_{0, 0, 0, 0};
    std::vector<std::string> chatLog_;
    float chatTimer_ = 0.0f;
    double netClockSec_ = 0.0;
    uint32_t charStreamId_ = 0; double lastCharSendSec_ = 0.0; uint32_t charAttachedSid_ = 0; float lastSentBobAnimTime_ = 0.0f; std::string lastSentBobAnim_;
    std::vector<rorai::Waypoint> waypoints_;
    bool recWaypoints_ = false;
    float lastWpX_ = 0.0f, lastWpZ_ = 0.0f;
    bool hasLastWp_ = false;
    int selectedMapIdx_ = -1; // -1 = Flat Arena, >=0 = index in scan_.terrains
    sound::SoundEngine sound_;
    rorterr::LoadedTerrain terrain_;
    int lastEventBoxIdx_ = -1;
    float terrEmitAccum_ = 0.0f;
    bool hasSpawnOv_ = false;
    float spawnOvX_ = 0.0f, spawnOvY_ = -1e9f, spawnOvZ_ = 0.0f, spawnOvYaw_ = 0.0f;
    bool terrainDirty_ = false;
    std::atomic<bool> mapLoading_{false};
    std::atomic<bool> mapLoadDone_{false};
    std::atomic<int> mapLoadPct_{0};
    std::thread mapThread_;
    int loadingMapIdx_ = -1;
    int pendingSpawnIdx_ = -1;
    bool pendingSpawnAdd_ = false;
    int pendingSpawnWait_ = 0;
    int pendingMapIdx_ = -999;
    bool pendingClearCars_ = false;
    std::unique_ptr<rorterr::PreparedTerrain> pendingMap_;
    bool pendingMapOk_ = false;
    std::string pendingMapErr_;
    rorterr::TerrainUploadState uploadState_;
    bool mapUploading_ = false;

    AppSettings cfg_;
    int W_ = 800, H_ = 480;
    float sc_ = 1.0f;
    std::vector<std::string> dirs_;
    ScanResult scan_;
    std::vector<int> selSkinPerEntry_;
    struct VehTuneCfg { int secIdx = -1, tuneIdx = -1; std::vector<int> addonIdxs; };
    std::vector<VehTuneCfg> vehTuneCfg_;
    int tuneVehIdx_ = -1;
    struct FxPart { float x, y, z, vx, vy, vz, life, maxLife, sz, r, g, b, a; };
    std::vector<FxPart> particles_;
    int vcamFrameCtr_ = 0;
    unsigned vcamFbo_ = 0, vcamRbo_ = 0, renderdashFbo_ = 0;
    int rdFrameCtr_ = 0;
    double profRdMs_ = 0, profVcMs_ = 0, profUpMs_ = 0, profShMs_ = 0, profTsMs_ = 0, profObMs_ = 0, profSrMs_ = 0, profCrMs_ = 0, profSyMs_ = 0, profUiMs_ = 0, profLastSceneEnd_ = 0;
    int radialOpen_ = 0, radialTouchId_ = -1, radialSel_ = -1;
    float radialCX_ = 0.0f, radialCY_ = 0.0f;
    std::string status_;
    std::string gfxError_;
    float scroll_ = 0;
    float scrollVel_ = 0.0f;
    float scrollMax_ = 0.0f;
    double lastTouchMoveSec_ = 0.0;
    bool scrollDragging_ = false;
    bool scrollSuppressTap_ = false;
    int settingsCat_ = 0;
    float settingsCatScroll_ = 0.0f;
    float settingsCatMaxScroll_ = 0.0f;
    float lastFrameDt_ = 0.016f;
    float btnSteerState_ = 0.0f;
    double lastSteerSec_ = 0.0;
    std::vector<Btn> btns_;
    std::map<int, Touch> touches_;
    bool keys_[256] = {false};
    bool handbrakeToggle_ = false;
    bool quickRepairActive_ = false, liveRepairActive_ = false, repairSoftMode_ = false, repairInitDone_ = false;
    float liveRepairTimer_ = 0.0f;
    int repairSpeedIdx_ = 1, rposTouchId_ = -1;
    float rposHoldSec_ = 0.0f; bool rposWasHeld_ = false;

    bool showMenuTimeBar_ = false, gfxReady_ = false, topHudCollapsed_ = false;
    bool onFoot_ = false, bobGrounded_ = true;
    float bobX_ = 0, bobY_ = 0, bobZ_ = 0, bobVy_ = 0, bobYaw_ = 0, bobPhase_ = 0;
    unsigned bobTex_ = 0, bobVbo_ = 0, bobIbo_ = 0;
    rorchar::CharacterModel bobModel_;
    float bobAnimTime_ = 0.0f;
    bool bobMoving_ = false, bobTurning_ = false, bobSwimming_ = false;
    int menuBgIdx_ = -1, raceNextIdx_ = 0, tpIdx_ = 0, activeRaceIdx_ = -1, raceLap_ = 0, prevRaceCpIdx_ = -1;
    double raceTimer_ = 0.0, raceLapTimer_ = 0.0;
    float editHudBarY_ = 132.0f;
    struct RaceRuntime { std::string name; int laps = 0; std::vector<rorterr::RaceCheckpoint> cps; double bestLap = 0.0, bestRace = 0.0; };
    std::vector<RaceRuntime> races_;
    unsigned prog3d_ = 0, progUI_ = 0, progTexUI_ = 0, progTex_ = 0, progTerr_ = 0, progSky_ = 0, progWater_ = 0;
    int loc3Pos_ = 0, loc3Col_ = 0, loc3Mvp_ = 0, loc3AmbCol_ = 0, loc3CamPos_ = 0, loc3FogCol_ = 0, loc3FogDist_ = 0;
    int loc3HeadPos_ = 0, loc3HeadDir_ = 0, loc3HeadRange_ = 0, loc3HeadPow_ = 0;
    int locUIPos_ = 0, locUICol_ = 0, locUIScr_ = 0;
    int locTUIPos_ = 0, locTUIUV_ = 0, locTUICol_ = 0, locTUIScr_ = 0, locTUITex_ = 0, locTUIFlipY_ = 0;
    float uiFlipY_ = 1.0f;
    unsigned sceneFbo_ = 0, sceneTex_ = 0, sceneRbo_ = 0; int sceneFboW_ = 0, sceneFboH_ = 0;
    unsigned progTexRefl_ = 0;
    int locRPos_=0, locRNorm_=0, locRUV_=0, locRVertCol_=-1, locRMvp_=0, locRModel_=0, locRSamp_=0;
    int locRCol_=0, locRAlpha_=0, locRAlphaBlend_=-1, locRUseVC_=-1, locRDmgSamp_=-1, locRHasDmg_=-1, locRUVScroll_=-1;
    int locRLightDir_=-1, locRLightCol_=-1, locRAmbCol_=-1, locREmissive_=0;
    int locRHeadPos_=0, locRHeadDir_=0, locRHeadRange_=0, locRHeadPow_=0, locRCamPos_=-1, locRFogCol_=-1, locRFogDist_=-1;
    int locRSpecSamp_=-1, locRHasSpec_=-1, locRSpecParams_=-1, locRSkyTop_=-1, locRSkyHor_=-1, locRSunDir_=-1;
    int locTexPos_ = 0, locTexNorm_ = 0, locTexUV_ = 0, locTexVertCol_ = -1, locTexMvp_ = 0, locTexModel_ = 0, locTexSamp_ = 0;
    int locTexCol_ = 0, locTexAlpha_ = 0, locTexAlphaBlend_ = -1, locTexUseVertCol_ = -1, locTexDmgSamp_ = -1, locTexHasDmg_ = -1, locTexUVScroll_ = -1, locTexLightDir_ = -1, locTexLightCol_ = -1, locTexAmbCol_ = -1, locTexEmissive_ = 0;
    int locTexHeadPos_ = 0, locTexHeadDir_ = 0, locTexHeadRange_ = 0, locTexHeadPow_ = 0, locTexCamPos_ = -1, locTexFogCol_ = -1, locTexFogDist_ = -1;
    int locTexSpecSamp_ = -1, locTexHasSpec_ = -1, locTexSpecParams_ = -1, locTexSkyTop_ = -1, locTexSkyHor_ = -1, locTexSunDir_ = -1, locTexReflEnable_ = -1;
    int locTerrPos_ = 0, locTerrNorm_ = 0, locTerrUV_ = 0, locTerrMvp_ = 0, locTerrWorld_ = 0;
    int locTerrSplat_ = 0, locTerrLayers_[5] = {0,0,0,0,0}, locTerrScales012_ = 0, locTerrScales34_ = 0;
    int locTerrHasSplat_ = 0, locTerrNumDet_ = 0, locTerrLightDir_ = -1, locTerrLightCol_ = -1, locTerrAmbCol_ = -1;
    int locTerrHeadPos_ = 0, locTerrHeadDir_ = 0, locTerrHeadRange_ = 0, locTerrHeadPow_ = 0, locTerrCamPos_ = -1, locTerrFogCol_ = -1, locTerrFogDist_ = -1;
    int locSkyPos_ = 0, locSkyMvp_ = 0, locSkyTop_ = 0, locSkyHor_ = 0, locSkySunDir_ = 0, locSkySunCol_ = 0, locSkyTime_ = -1;
    unsigned progShadowCast_ = 0, progShadowRecv_ = 0, shadowFbo_ = 0, shadowTex_ = 0, shadowRbo_ = 0;
    int shadowRes_ = 0;
    int locSCPos_ = 0, locSCMvp_ = 0, locSRPos_ = 0, locSRMvp_ = 0, locSRShMat_ = 0, locSRShTex_ = 0, locSRModel_ = 0, locSRTexel_ = -1;
    unsigned progTexAlpha_ = 0, progTexObj_ = 0;
    bool terrFrustumClip_ = false;
    struct TexALocs { int pos=-1,norm=-1,uv=-1,vc=-1,mvp=-1,mod=-1,samp=-1,dmgSamp=-1,hasDmg=-1,col=-1,em=-1,useVC=-1,uvs=-1,lDir=-1,lCol=-1,amb=-1,hPos=-1,hDir=-1,hRng=-1,hPow=-1,cam=-1,fogC=-1,fogD=-1,aCut=-1; } texALoc_, texObjLoc_;
    float shadowMat_[16]{}; bool hasActiveShadow_ = false;
    int locWatPos_ = 0, locWatMvp_ = 0, locWatCam_ = 0, locWatTime_ = 0, locWatSunDir_ = 0, locWatSkyCol_ = 0, locWatLightCol_ = 0, locWatFogCol_ = 0, locWatFogDist_ = 0;
    std::vector<VisTerrSub> visOpaque_, visTransp_;
    std::vector<uint8_t> visActors_; std::vector<float> actorDist2_;
    std::vector<const mini::RigSim*> aiAllSims_;
    std::vector<float> batchVerts_; std::vector<uint16_t> batchIdx_;
    unsigned whiteTex_ = 0, renderdashTex_ = 0, glowTex_ = 0, menuBgTex_ = 0, dynVbo_ = 0, dynIbo_ = 0;
    unsigned skidTex_[6] = {0, 0, 0, 0, 0, 0};
    struct SkidQuad { uint8_t bucket = 0; mini::V3 a0, a1, b0, b1; float u0 = 0, u1 = 1; float r = 1, g = 1, b = 1, a = 0.85f; };
    size_t maxSkidQuads() const;
    void enforceSkidLimit();
    std::vector<SkidQuad> skidQuads_;
    size_t skidHead_ = 0;
    uint8_t skidBucketMask_ = 0;
    void clearSkidmarks(bool keepGeometry = false);
    void updateSkidmarks();
    void drawSkidmarks();
    int menuBgW_ = 1280, menuBgH_ = 720;
    bool menuBgTried_ = false;
    std::vector<std::string> customWallpapers_;
    bool customWallpapersScanned_ = false;
    void scanCustomWallpapers();
    TtfFont font_;
    struct DashTexSet {
        bool tried = false;
        unsigned speedo = 0, tacho4k = 0, tacho8k = 0, needle = 0, needleCap = 0;
        unsigned rddBg = 0, rddOriginal = 0, rddTacho4k = 0, rddTacho7k = 0, rddSpeedo = 0, rddNeedle = 0;
        unsigned pbrakeOff = 0, pbrakeOn = 0, battOff = 0, battOn = 0, ignOff = 0, ignOn = 0;
        unsigned hlOff = 0, hlOn = 0, hbOff = 0, hbOn = 0, fogOff = 0, fogOn = 0;
        unsigned blLOff = 0, blLOn = 0, blROff = 0, blROn = 0;
        unsigned absOff = 0, absOn = 0, tcOff = 0, tcOn = 0, lockOff = 0, lockOn = 0;
        unsigned digTacho4k = 0, digTacho8k = 0, autoGears = 0, turboGauge = 0;
        unsigned sideOff = 0, sideOn = 0, cruiseOff = 0, cruiseOn = 0, clutchOff = 0, clutchOn = 0, lopressOff = 0, lopressOn = 0;
    } dash_;
    std::map<std::string, unsigned> localThumbs_;
    std::map<int, unsigned> repoThumbs_;
    int thumbLoadsThisFrame_ = 0;
    size_t dynVboCap_ = 0, dynIboCap_ = 0;
    std::vector<float> uiVerts_;
    std::vector<float> fontVerts_;
    std::vector<float> lineVerts_;
    std::vector<float> triVerts_;
    std::vector<int> transpIdx_;
    float mvp_[16] = {0};
    float camEye_[3] = {0, 2, 8}, camRight_[3] = {1, 0, 0}, camUp_[3] = {0, 1, 0}, camFwd_[3] = {0, 0, -1};
    float freeCamPos_[3] = {0, 4, 0}, freeCamSpd_ = 18.0f;

    std::vector<Actor> actors_;
    std::vector<mini::ActorPairCache> pairCaches_;
    int activeActor_ = 0;
    long physicsTicks_ = 0;
    mini::RigSim fallbackSim_;

    int camMode_ = CAM_CHASE;
    size_t cineIdx_ = 0;
    bool showWire_ = false;
    bool showMap_ = false;
    float mapZoom_ = 1.0f;
    float mapCenterX_ = 0.0f, mapCenterZ_ = 0.0f;
    float mapToastTimer_ = 0.0f;
    std::string mapToastMsg_;
    bool showCtrlPanel_ = false;
    bool editHudMode_ = false;
    bool editHudFromMenu_ = false;
    int editHudSel_ = HS_GAS;
    float editHudOffX_ = 0.0f, editHudOffY_ = 0.0f;
    bool showCmdPanel_ = false;
    int cmdPage_ = 0;

    bool grabMode_ = false;
    bool holdGrab_ = false;
    int grabTouchId_ = -1;
    int hoverNode_ = -1;
    int grabNode_ = -1;
    float hoverSX_ = 0, hoverSY_ = 0, hoverDist_ = 6.0f;
    float cursorX_ = 400.0f, cursorY_ = 240.0f;
    float grabDist_ = 6.0f;
    int grabPwrIdx_ = 0;

    double accum_ = 0;
    double rtFactor_ = 1.0;
    double fpsAccum_ = 0.0;
    int fpsFrames_ = 0;
    float curFps_ = 0.0f;
    double profPhysMs_ = 0.0, profSceneMs_ = 0.0;
    std::thread physThread_;
    std::mutex physMtx_;
    std::condition_variable physCv_;
    bool physThreadStarted_ = false, physHasJob_ = false, physBusy_ = false, physQuit_ = false;
    std::vector<std::thread> physWorkers_;
    std::mutex wpMtx_;
    std::condition_variable wpCv_, wpDoneCv_;
    std::atomic<size_t> wpNext_{0};
    int wpBatchSteps_ = 0, wpEpoch_ = 0, wpActive_ = 0;
    bool wpQuit_ = false, wpUseSync_ = false;
    std::atomic<int> wpSyncGen_{0}, wpSyncDone_{0}, wpSyncStop_{0};
    std::vector<size_t> wpList_;
    void ensurePhysWorkers(size_t need);
    void findFreeSpawnPos(int excludeIdx, float baseX, float baseZ, float baseY, float yawDeg, float actorRad, float& outX, float& outZ) const;
    void stopPhysWorkers();
    void runParallelOrigBatch(const std::vector<size_t>& idxs, int nSteps);
    void runParallelOrigSyncBatch(const std::vector<size_t>& idxs, int nSteps);
    bool physNeedsSync_ = false;
    double physJobDt_ = 0.0, physJobMs_ = 0.0;
    float chaseYaw_ = 0, camYaw_ = 0, camPitch_ = 0.35f, camDist_ = 9.5f;
    int slowMoIdx_ = -1; // -1=1x, 0..5=kSlowMoVals
    bool camSmoothInit_ = false;
    float camSmoothPos_[3] = {0, 0, 0}, camSmoothLook_[3] = {0, 0, 0};
    float rorCamPos_[3] = {0,0,0}, rorLookLast_[3] = {0,0,0}, rorLookSmooth_[3] = {0,0,0}, rorLookSmoothLast_[3] = {0,0,0};
    float rorCamDist_ = 11.0f;
    float tgtX_ = 0, tgtY_ = 0, tgtZ_ = 0;
    float speedKmh_ = 0;
};
