// game.h — вся логика приложения без привязки к платформе:
// список модов, загрузка машины, физика, камера, экранные кнопки и отрисовка GLES2.
// Платформенный код (EGL, касания, папки) живёт в android_main.cpp.
#pragma once
#include "mods.h"
#include "mini_rig.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

void PlatformLog(const char* msg);   // реализует платформенный код

class Game
{
public:
    enum Action { TOUCH_DOWN = 0, TOUCH_MOVE = 1, TOUCH_UP = 2 };

    // Папки, где ищем моды; первая — «основная» (показывается пользователю).
    void setModDirs(const std::vector<std::string>& dirs) { dirs_ = dirs; }
    // Вызывается кнопкой «ALLOW STORAGE»; storageOk сообщает платформа.
    std::function<void()> requestStorage;
    bool storageOk = false;

    void gfxInit();                      // после создания контекста GLES2
    void gfxLost() { gfxReady_ = false; }// контекст потерян
    void resize(int w, int h);
    void rescan();
    void touch(int id, int action, float x, float y);
    bool back();                         // true, если «назад» обработано внутри
    void frame(double dt);               // обновить физику и нарисовать кадр

    // Для тестов на компьютере
    bool loadEntry(size_t index);
    bool inDrive() const { return state_ == DRIVE; }
    mini::RigSim& sim() { return sim_; }
    const std::string& lastStatus() const { return status_; }
    size_t entryCount() const { return scan_.entries.size(); }

private:
    enum State { MENU, DRIVE };
    struct Rect { float x, y, w, h; bool hit(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; } };
    struct Btn { Rect r; const char* label; int id; };
    struct Touch { float x, y, sx, sy; int owner; bool moved; int btn; };
    enum { B_GAS = 1, B_BRAKE, B_LEFT, B_RIGHT, B_REV, B_MENU, B_RESET, B_ZOOMIN, B_ZOOMOUT, B_RESCAN, B_PERM, B_HAND };

    // --- интерфейс ---
    void layout();
    void drawMenu();
    void drawDrive(double dt);
    void drawButton(const Btn& b, bool pressed, bool active = false);
    void rect(float x, float y, float w, float h, float r, float g, float b, float a);
    void text(float x, float y, const std::string& s, float scale, float r, float g, float b, float a = 1.0f);
    float textWidth(const std::string& s, float scale);
    std::string fit(const std::string& s, float maxw, float scale);
    void flushUI();
    void buttonPressed(int id);
    void updateControls();

    // --- 3D ---
    void flushLines();
    void flushTris();
    void tri3(const float* a, const float* b, const float* c, float r, float g, float bl);
    void drawObstacles();
    void line3(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b);
    void drawScene(double dt);
    void stepPhysics(double dt);

    State state_ = MENU;
    int W_ = 800, H_ = 480;
    float sc_ = 1.0f;     // масштаб интерфейса
    std::vector<std::string> dirs_;
    ScanResult scan_;
    std::string status_;          // сообщение внизу меню
    std::string gfxError_;
    float scroll_ = 0;
    std::vector<Btn> btns_;
    std::map<int, Touch> touches_;

    // графика
    bool gfxReady_ = false;
    unsigned prog3d_ = 0, progUI_ = 0;
    int loc3Pos_ = 0, loc3Col_ = 0, loc3Mvp_ = 0, locUIPos_ = 0, locUICol_ = 0, locUIScr_ = 0;
    std::vector<float> uiVerts_;    // x,y,r,g,b,a
    std::vector<float> lineVerts_;  // x,y,z,r,g,b
    std::vector<float> triVerts_;   // x,y,z,r,g,b
    float mvp_[16];

    // игра
    std::string rigName_;
    mini::RigModel model_;
    mini::RigSim sim_;
    mini::Controls ctl_;
    bool reverse_ = false;
    bool hand_ = false;
    bool unstable_ = false;
    double accum_ = 0;
    double rtFactor_ = 1.0;
    float chaseYaw_ = 0, camYaw_ = 0, camPitch_ = 0.35f, camDist_ = 8.0f;
    float tgtX_ = 0, tgtY_ = 0, tgtZ_ = 0;
    float speedKmh_ = 0;
};
