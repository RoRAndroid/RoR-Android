/*
    This file is part of RoR Android (Android port of Rigs of Rods).
    Copyright 2025-2026 RoR Android Contributors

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

// host_test.cpp — прогон приложения на компьютере: контекст GLES2 в памяти (Mesa),
// имитация касаний, сохранение кадров в PPM. Нужен только для проверки перед сборкой под Android.
#include "game.h"
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

void PlatformLog(const char* m) { std::fprintf(stderr, "[game] %s\n", m); }
bool PlatformHttpGet(const std::string&, std::string&, std::string& e) { e = "host stub"; return false; }
bool PlatformHttpDownload(const std::string&, const std::string&, std::string& e) { e = "host stub"; return false; }
void PlatformSyncTextBar(const TextBarSpec&) {}
void PlatformHttpProgress(long long& c, long long& t) { c = 0; t = 0; }
void PlatformOpenUrl(const std::string&) {}

static void shot(const char* name, int W, int H)
{
    std::vector<unsigned char> px(W * H * 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    FILE* f = std::fopen(name, "wb");
    std::fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = H - 1; y >= 0; y--)
        for (int x = 0; x < W; x++) std::fwrite(&px[(y * W + x) * 4], 1, 3, f);
    std::fclose(f);
}

int main(int argc, char** argv)
{
    const int W = 1280, H = 640;
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint maj, min; if (!eglInitialize(dpy, &maj, &min)) { std::fprintf(stderr, "egl init failed\n"); return 1; }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint ca[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
    EGLConfig cfg; EGLint n; eglChooseConfig(dpy, ca, &cfg, 1, &n);
    if (!n) { std::fprintf(stderr, "no config\n"); return 1; }
    EGLint pa[] = {EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
    EGLSurface surf = eglCreatePbufferSurface(dpy, cfg, pa);
    EGLint cx[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, cx);
    eglMakeCurrent(dpy, surf, surf, ctx);
    std::fprintf(stderr, "GL: %s\n", glGetString(GL_RENDERER));

    Game g;
    g.setModDirs({argc > 1 ? argv[1] : "/tmp/modtest/mods"});
    g.storageOk = false;
    g.resize(W, H);
    g.gfxInit();
    g.rescan();
    g.frame(1.0 / 60); shot("/tmp/shot_menu.ppm", W, H);
    std::fprintf(stderr, "entries: %zu | %s\n", g.entryCount(), g.lastStatus().c_str());
    // тап по первой строке списка (список начинается на y = 70*sc)
    float sc = std::max(1.0f, std::min(W, H) / 400.0f);
    g.touch(1, Game::TOUCH_DOWN, 100 * sc, 70 * sc + 20 * sc);
    g.touch(1, Game::TOUCH_UP, 100 * sc, 70 * sc + 20 * sc);
    std::fprintf(stderr, "in drive: %d | %s\n", g.inDrive(), g.lastStatus().c_str());
    if (!g.inDrive()) return 2;
    g.frame(1.0 / 60);   // раскладка кнопок
    // газ: правый нижний угол; машина едет прямо и врезается в бетонный отбойник
    g.touch(2, Game::TOUCH_DOWN, W - 60 * sc, H - 60 * sc);
    for (int i = 0; i < 60 * 10; i++)
    {
        g.frame(1.0 / 60);
        if (i == 60 * 3) shot("/tmp/shot_drive3s.ppm", W, H);
        if (i == 60 * 6) shot("/tmp/shot_drive6s.ppm", W, H);
        if (i == 60 * 9) shot("/tmp/shot_crash.ppm", W, H);
    }
    auto s = g.sim().stats();
    std::fprintf(stderr, "after: x=%.1f z=%.1f vx=%.1f vz=%.1f finite=%d\n", s.com_x, s.com_z, s.vel_x, s.vel_z, s.finite);
    return 0;
}

std::string PlatformUpdateCacheDir() { return "/tmp"; }
std::string PlatformInstallApk(const std::string&) { return "ERR:host"; }
