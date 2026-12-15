#include "game.h"
#include "rig_loader.h"
#include <GLES2/gl2.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "third_party/stb_easy_font.h"

namespace {

const char* kVS3D =
    "attribute vec3 aPos; attribute vec3 aCol; uniform mat4 uMVP; varying vec3 vCol;\n"
    "void main(){ gl_Position = uMVP * vec4(aPos,1.0); vCol = aCol; }\n";
const char* kFS3D =
    "precision mediump float; varying vec3 vCol;\n"
    "void main(){ gl_FragColor = vec4(vCol,1.0); }\n";
const char* kVSUI =
    "attribute vec2 aPos; attribute vec4 aCol; uniform vec2 uScr; varying vec4 vCol;\n"
    "void main(){ gl_Position = vec4(aPos.x/uScr.x*2.0-1.0, 1.0-aPos.y/uScr.y*2.0, 0.0, 1.0); vCol = aCol; }\n";
const char* kFSUI =
    "precision mediump float; varying vec4 vCol;\n"
    "void main(){ gl_FragColor = vCol; }\n";

unsigned compileShader(unsigned type, const char* src, std::string& err)
{
    unsigned s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    int ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[512]; int n = 0; glGetShaderInfoLog(s, sizeof(log) - 1, &n, log); log[n] = 0;
        err += std::string("shader: ") + log + "\n";
        glDeleteShader(s); return 0;
    }
    return s;
}

unsigned linkProgram(const char* vs, const char* fs, std::string& err)
{
    unsigned v = compileShader(GL_VERTEX_SHADER, vs, err), f = compileShader(GL_FRAGMENT_SHADER, fs, err);
    if (!v || !f) return 0;
    unsigned p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    int ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { err += "program link failed\n"; return 0; }
    return p;
}

// --- матрицы (column-major, как ждёт OpenGL) ---
void mul4(const float* a, const float* b, float* o)
{
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
        {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
            o[c * 4 + r] = s;
        }
}
void perspective(float fovy, float aspect, float n, float f, float* m)
{
    float t = 1.0f / std::tan(fovy * 0.5f);
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = t / aspect; m[5] = t; m[10] = (f + n) / (n - f); m[11] = -1; m[14] = 2 * f * n / (n - f);
}
void lookAt(const float* e, const float* c, float* m)
{
    float z[3] = {e[0] - c[0], e[1] - c[1], e[2] - c[2]};
    float zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]); for (float& v : z) v /= zl;
    float up[3] = {0, 1, 0};
    float x[3] = {up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0]};
    float xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]); for (float& v : x) v /= xl;
    float y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    m[0] = x[0]; m[1] = y[0]; m[2] = z[0]; m[3] = 0;
    m[4] = x[1]; m[5] = y[1]; m[6] = z[1]; m[7] = 0;
    m[8] = x[2]; m[9] = y[2]; m[10] = z[2]; m[11] = 0;
    m[12] = -(x[0] * e[0] + x[1] * e[1] + x[2] * e[2]);
    m[13] = -(y[0] * e[0] + y[1] * e[1] + y[2] * e[2]);
    m[14] = -(z[0] * e[0] + z[1] * e[1] + z[2] * e[2]);
    m[15] = 1;
}

double nowSec()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

float wrapPi(float a)
{
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

} // namespace

// ------------------------------------------------------------------ графика
void Game::gfxInit()
{
    gfxError_.clear();
    prog3d_ = linkProgram(kVS3D, kFS3D, gfxError_);
    progUI_ = linkProgram(kVSUI, kFSUI, gfxError_);
    if (!prog3d_ || !progUI_) { gfxReady_ = false; PlatformLog(gfxError_.c_str()); return; }
    loc3Pos_ = glGetAttribLocation(prog3d_, "aPos");
    loc3Col_ = glGetAttribLocation(prog3d_, "aCol");
    loc3Mvp_ = glGetUniformLocation(prog3d_, "uMVP");
    locUIPos_ = glGetAttribLocation(progUI_, "aPos");
    locUICol_ = glGetAttribLocation(progUI_, "aCol");
    locUIScr_ = glGetUniformLocation(progUI_, "uScr");
    gfxReady_ = true;
}

void Game::resize(int w, int h)
{
    W_ = std::max(w, 1); H_ = std::max(h, 1);
    sc_ = std::max(1.0f, std::min(W_, H_) / 400.0f);
}

void Game::rect(float x, float y, float w, float h, float r, float g, float b, float a)
{
    float v[6][6] = {
        {x, y, r, g, b, a}, {x + w, y, r, g, b, a}, {x + w, y + h, r, g, b, a},
        {x, y, r, g, b, a}, {x + w, y + h, r, g, b, a}, {x, y + h, r, g, b, a}};
    uiVerts_.insert(uiVerts_.end(), &v[0][0], &v[0][0] + 36);
}

float Game::textWidth(const std::string& s, float scale)
{
    return (float)stb_easy_font_width(const_cast<char*>(s.c_str())) * scale;
}

void Game::text(float x, float y, const std::string& s, float scale, float r, float g, float b, float a)
{
    static char buf[200000];
    unsigned char col[4] = {255, 255, 255, 255};
    // stb умеет только одну строку за вызов
    size_t start = 0; float yy = y;
    while (start <= s.size())
    {
        size_t nl = s.find('\n', start);
        std::string line = s.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (!line.empty())
        {
            int quads = stb_easy_font_print(0, 0, const_cast<char*>(line.c_str()), col, buf, sizeof(buf));
            struct SV { float x, y, z; unsigned char c[4]; };
            const SV* v = (const SV*)buf;
            for (int q = 0; q < quads; q++)
            {
                const SV* p = v + q * 4;
                const int idx[6] = {0, 1, 2, 0, 2, 3};
                for (int k = 0; k < 6; k++)
                {
                    float vv[6] = {x + p[idx[k]].x * scale, yy + p[idx[k]].y * scale, r, g, b, a};
                    uiVerts_.insert(uiVerts_.end(), vv, vv + 6);
                }
            }
        }
        yy += 12.0f * scale;
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
}

std::string Game::fit(const std::string& s, float maxw, float scale)
{
    if (textWidth(s, scale) <= maxw) return s;
    std::string t = s;
    while (t.size() > 3 && textWidth(t + "...", scale) > maxw) t.pop_back();
    return t + "...";
}

void Game::flushUI()
{
    if (uiVerts_.empty()) return;
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(progUI_);
    glUniform2f(locUIScr_, (float)W_, (float)H_);
    glEnableVertexAttribArray(locUIPos_);
    glEnableVertexAttribArray(locUICol_);
    glVertexAttribPointer(locUIPos_, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), uiVerts_.data());
    glVertexAttribPointer(locUICol_, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), uiVerts_.data() + 2);
    glDrawArrays(GL_TRIANGLES, 0, (int)(uiVerts_.size() / 6));
    glDisableVertexAttribArray(locUIPos_);
    glDisableVertexAttribArray(locUICol_);
    glDisable(GL_BLEND);
    uiVerts_.clear();
}

void Game::line3(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b)
{
    float v[12] = {x0, y0, z0, r, g, b, x1, y1, z1, r, g, b};
    lineVerts_.insert(lineVerts_.end(), v, v + 12);
}

void Game::tri3(const float* a, const float* b, const float* c, float r, float g, float bl)
{
    const float* v[3] = {a, b, c};
    for (const float* p : v) { float t[6] = {p[0], p[1], p[2], r, g, bl}; triVerts_.insert(triVerts_.end(), t, t + 6); }
}

void Game::flushTris()
{
    if (triVerts_.empty()) return;
    glUseProgram(prog3d_);
    glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
    glEnableVertexAttribArray(loc3Pos_);
    glEnableVertexAttribArray(loc3Col_);
    glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), triVerts_.data());
    glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), triVerts_.data() + 3);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, (int)(triVerts_.size() / 6));
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisableVertexAttribArray(loc3Pos_);
    glDisableVertexAttribArray(loc3Col_);
    triVerts_.clear();
}

// Препятствия: закрашенные грани с простым «освещением» по нормали и тёмные рёбра.
void Game::drawObstacles()
{
    for (const mini::Obstacle& o : sim_.obstacles)
    {
        const int SEG = (o.kind == mini::Obstacle::BOX) ? 4 : 16;
        float px[16], pz[16];
        if (o.kind == mini::Obstacle::BOX)
        {
            const float vx = -o.uz, vz = o.ux;
            const float su[4] = {1, 1, -1, -1}, sv[4] = {1, -1, -1, 1};
            for (int i = 0; i < 4; i++)
            {
                px[i] = o.cx + o.ux * o.hu * su[i] + vx * o.hv * sv[i];
                pz[i] = o.cz + o.uz * o.hu * su[i] + vz * o.hv * sv[i];
            }
        }
        else
            for (int i = 0; i < SEG; i++)
            {
                float a = 6.2831853f * (float)i / (float)SEG;
                px[i] = o.cx + std::cos(a) * o.radius; pz[i] = o.cz + std::sin(a) * o.radius;
            }
        const float H = o.height;
        for (int i = 0; i < SEG; i++)
        {
            int j = (i + 1) % SEG;
            float ex = px[j] - px[i], ez = pz[j] - pz[i];
            float nl = std::sqrt(ex * ex + ez * ez); if (nl < 1e-6f) continue;
            float nx = ez / nl, nz = -ex / nl;                         // нормаль грани
            float shade = 0.65f + 0.35f * std::fabs(nx * 0.6f + nz * 0.8f);
            float a[3] = {px[i], 0, pz[i]}, b[3] = {px[j], 0, pz[j]}, c[3] = {px[j], H, pz[j]}, d[3] = {px[i], H, pz[i]};
            tri3(a, b, c, o.r * shade, o.g * shade, o.b * shade);
            tri3(a, c, d, o.r * shade, o.g * shade, o.b * shade);
            line3(px[i], H, pz[i], px[j], H, pz[j], 0.1f, 0.1f, 0.1f);
            if (o.kind == mini::Obstacle::BOX) line3(px[i], 0.0f, pz[i], px[i], H, pz[i], 0.1f, 0.1f, 0.1f);
        }
        // крышка (веером из первой точки)
        for (int i = 1; i + 1 < SEG; i++)
        {
            float a[3] = {px[0], H, pz[0]}, b[3] = {px[i], H, pz[i]}, c[3] = {px[i + 1], H, pz[i + 1]};
            tri3(a, b, c, o.r, o.g, o.b);
        }
    }
    flushTris();
}

void Game::flushLines()
{
    if (lineVerts_.empty()) return;
    glUseProgram(prog3d_);
    glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
    glEnableVertexAttribArray(loc3Pos_);
    glEnableVertexAttribArray(loc3Col_);
    glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), lineVerts_.data());
    glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), lineVerts_.data() + 3);
    glDrawArrays(GL_LINES, 0, (int)(lineVerts_.size() / 6));
    glDisableVertexAttribArray(loc3Pos_);
    glDisableVertexAttribArray(loc3Col_);
    lineVerts_.clear();
}

// ------------------------------------------------------------------ моды
void Game::rescan()
{
    scan_ = ScanMods(dirs_);
    scroll_ = 0;
    char b[160];
    std::snprintf(b, sizeof(b), "Found %zu vehicle file(s) in %d archive(s)", scan_.entries.size(), scan_.zips);
    status_ = b;
    if (scan_.zips_without_cars) status_ += "  (" + std::to_string(scan_.zips_without_cars) + " archive(s) without vehicles)";
    if (!scan_.note.empty()) status_ += "\n" + scan_.note;
}

bool Game::loadEntry(size_t i)
{
    if (i >= scan_.entries.size()) return false;
    const ModEntry& e = scan_.entries[i];
    std::string data, err;
    if (!ReadModEntry(e, data, err)) { status_ = "Load failed: " + err; return false; }
    LoadedRig r = LoadRigFromMemory(e.inner.empty() ? e.source : e.inner, data);
    if (!r.ok) { status_ = "Cannot spawn " + e.label + "\n" + r.error + "\n" + r.log; return false; }
    model_ = r.model;
    rigName_ = model_.name.empty() ? e.label : model_.name;
    sim_ = mini::RigSim();
    sim_.init(model_);
    reverse_ = false; unstable_ = false; accum_ = 0; rtFactor_ = 1;
    float fx, fz; sim_.forward(fx, fz);
    chaseYaw_ = std::atan2(fz, fx); camYaw_ = 0; camPitch_ = 0.35f;
    camDist_ = 8.0f;
    state_ = DRIVE;
    char b[200];
    std::snprintf(b, sizeof(b), "%s: %zu nodes, %zu beams, %d wheels", rigName_.c_str(), model_.nodes.size(), model_.beams.size(), model_.wheels);
    status_ = b;
    if (!r.log.empty()) status_ += "\n" + r.log;
    PlatformLog(status_.c_str());
    return true;
}

// ------------------------------------------------------------------ ввод
void Game::layout()
{
    btns_.clear();
    float m = 14 * sc_;
    if (state_ == DRIVE)
    {
        float S = 92 * sc_;
        btns_.push_back({{m, H_ - m - S, S, S}, "<", B_LEFT});
        btns_.push_back({{m + S + m * 0.6f, H_ - m - S, S, S}, ">", B_RIGHT});
        btns_.push_back({{W_ - m - S * 1.5f, H_ - m - S * 1.7f, S * 1.5f, S * 1.7f}, "GAS", B_GAS});
        btns_.push_back({{W_ - m * 2 - S * 1.5f - S * 1.3f, H_ - m - S * 1.2f, S * 1.3f, S * 1.2f}, "BRAKE", B_BRAKE});
        btns_.push_back({{W_ - m * 2 - S * 1.5f - S * 1.3f, H_ - m * 2 - S * 1.2f - S * 0.7f, S * 1.3f, S * 0.7f}, reverse_ ? "R" : "D", B_REV});
        btns_.push_back({{W_ - m * 3 - S * 1.5f - S * 1.3f - S * 1.15f, H_ - m - S * 0.8f, S * 1.15f, S * 0.8f}, "HAND", B_HAND});
        btns_.push_back({{m, m, S * 1.1f, S * 0.55f}, "MENU", B_MENU});
        btns_.push_back({{m * 2 + S * 1.1f, m, S * 1.1f, S * 0.55f}, "RESET", B_RESET});
        btns_.push_back({{W_ - m - S * 0.55f, m, S * 0.55f, S * 0.55f}, "+", B_ZOOMIN});
        btns_.push_back({{W_ - m * 2 - S * 1.1f, m, S * 0.55f, S * 0.55f}, "-", B_ZOOMOUT});
    }
    else
    {
        float bh = 44 * sc_;
        btns_.push_back({{W_ - m - 130 * sc_, m, 130 * sc_, bh}, "RESCAN", B_RESCAN});
        if (!storageOk) btns_.push_back({{W_ - m * 2 - 130 * sc_ - 220 * sc_, m, 220 * sc_, bh}, "ALLOW STORAGE", B_PERM});
    }
}

void Game::buttonPressed(int id)
{
    switch (id)
    {
    case B_REV: reverse_ = !reverse_; break;
    case B_MENU: state_ = MENU; break;
    case B_RESET: sim_ = mini::RigSim(); sim_.init(model_); unstable_ = false; accum_ = 0; break;
    case B_ZOOMIN: camDist_ = std::max(3.0f, camDist_ * 0.8f); break;
    case B_ZOOMOUT: camDist_ = std::min(40.0f, camDist_ * 1.25f); break;
    case B_RESCAN: rescan(); break;
    case B_PERM: if (requestStorage) requestStorage(); break;
    default: break;
    }
}

void Game::touch(int id, int action, float x, float y)
{
    if (action == TOUCH_DOWN)
    {
        Touch t{x, y, x, y, 0, false, 0};
        for (const Btn& b : btns_)
            if (b.r.hit(x, y)) { t.owner = 1; t.btn = b.id; break; }
        if (t.owner == 0) t.owner = (state_ == MENU) ? 3 : 2;
        touches_[id] = t;
        if (t.owner == 1 && t.btn != B_GAS && t.btn != B_BRAKE && t.btn != B_HAND && t.btn != B_LEFT && t.btn != B_RIGHT)
            buttonPressed(t.btn);
        return;
    }
    auto it = touches_.find(id);
    if (it == touches_.end()) return;
    Touch& t = it->second;
    if (action == TOUCH_MOVE)
    {
        float dx = x - t.x, dy = y - t.y;
        if (std::fabs(x - t.sx) + std::fabs(y - t.sy) > 12 * sc_) t.moved = true;
        if (t.owner == 3) scroll_ -= dy;
        else if (t.owner == 2) { camYaw_ -= dx * 0.006f; camPitch_ = std::min(1.3f, std::max(0.03f, camPitch_ + dy * 0.006f)); }
        t.x = x; t.y = y;
    }
    else // UP
    {
        if (t.owner == 3 && !t.moved)
        {
            float listTop = 70 * sc_;
            float rowH = 52 * sc_;
            int row = (int)((y - listTop + scroll_) / rowH);
            if (y >= listTop && row >= 0 && (size_t)row < scan_.entries.size()) loadEntry((size_t)row);
        }
        touches_.erase(it);
    }
}

bool Game::back()
{
    if (state_ == DRIVE) { state_ = MENU; return true; }
    return false;
}

void Game::updateControls()
{
    bool gas = false, brake = false, left = false, right = false, hand = false;
    for (auto& kv : touches_)
    {
        const Touch& t = kv.second;
        for (const Btn& b : btns_)
        {
            if (!b.r.hit(t.x, t.y)) continue;
            if (b.id == B_GAS) gas = true;
            if (b.id == B_BRAKE) brake = true;
            if (b.id == B_HAND) hand = true;
            if (b.id == B_LEFT) left = true;
            if (b.id == B_RIGHT) right = true;
        }
    }
    ctl_.throttle = gas ? 1.0f : 0.0f;
    ctl_.brake = brake ? 1.0f : 0.0f;
    ctl_.steer = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);
    ctl_.reverse = reverse_;
    ctl_.handbrake = hand;
}

// ------------------------------------------------------------------ физика
void Game::stepPhysics(double dt)
{
    if (unstable_) return;
    accum_ += std::min(dt, 0.1);
    sim_.controls = ctl_;
    double t0 = nowSec();
    long steps = 0;
    while (accum_ >= mini::kPhysicsDt)
    {
        sim_.step(); accum_ -= mini::kPhysicsDt; steps++;
        if ((steps & 31) == 0 && nowSec() - t0 > 0.012) break;
    }
    if (accum_ > 0.05) accum_ = 0;   // не успеваем: идём в замедленном режиме
    if (dt > 1e-4) rtFactor_ = rtFactor_ * 0.9 + 0.1 * (steps * mini::kPhysicsDt / dt);
    mini::Stats s = sim_.stats();
    if (!s.finite) unstable_ = true;
}

// ------------------------------------------------------------------ отрисовка
void Game::drawButton(const Btn& b, bool pressed, bool active)
{
    float a = pressed ? 0.85f : 0.5f;
    float c = (active || pressed) ? 0.75f : 0.2f;
    rect(b.r.x, b.r.y, b.r.w, b.r.h, c * 0.5f, c * 0.6f + 0.1f, c, a);
    rect(b.r.x, b.r.y, b.r.w, 3 * sc_, 1, 1, 1, 0.35f);
    float ts = (std::strlen(b.label) == 1 ? 4.0f : 2.0f) * sc_;
    float tw = textWidth(b.label, ts);
    text(b.r.x + (b.r.w - tw) * 0.5f, b.r.y + (b.r.h - 8 * ts) * 0.5f, b.label, ts, 1, 1, 1);
}

void Game::drawMenu()
{
    float m = 14 * sc_;
    text(m, m + 4 * sc_, "RoR Android", 3.0f * sc_, 1, 1, 1);
    text(m, m + 34 * sc_, "drive Rigs of Rods vehicle mods", 1.3f * sc_, 0.7f, 0.8f, 1);

    float listTop = 70 * sc_, rowH = 52 * sc_;
    float footerH = 96 * sc_;
    float listBottom = H_ - footerH;
    float total = rowH * (float)scan_.entries.size();
    float maxScroll = std::max(0.0f, total - (listBottom - listTop));
    scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);

    if (scan_.entries.empty())
    {
        std::string s = "No mods found.\n\nPut .zip mods (or .truck / .car files) into:\n";
        for (const std::string& d : dirs_) s += "  " + d + "\n";
        s += "\nThen press RESCAN.";
        text(m, listTop + 10 * sc_, s, 1.6f * sc_, 0.9f, 0.9f, 0.9f);
    }
    for (size_t i = 0; i < scan_.entries.size(); i++)
    {
        float y = listTop + rowH * (float)i - scroll_;
        if (y + rowH < listTop || y > listBottom) continue;
        float y0 = std::max(y, listTop), y1 = std::min(y + rowH, listBottom);
        rect(m, y0, W_ - 2 * m, y1 - y0 - 3 * sc_, 0.18f, 0.24f, 0.34f, 0.9f);
        if (y >= listTop && y + rowH <= listBottom)
            text(m + 10 * sc_, y + (rowH - 16 * sc_) * 0.5f, fit(scan_.entries[i].label, W_ - 2 * m - 20 * sc_, 2.0f * sc_), 2.0f * sc_, 1, 1, 1);
    }
    // подвал со статусом
    rect(0, listBottom, (float)W_, footerH, 0.05f, 0.07f, 0.1f, 0.95f);
    std::string st = gfxError_.empty() ? status_ : "GRAPHICS ERROR:\n" + gfxError_;
    text(m, listBottom + 8 * sc_, st, 1.3f * sc_, 0.85f, 0.95f, 0.85f);
    if (!storageOk) text(m, listBottom + footerH - 18 * sc_, "Storage access not granted: only the app folder is scanned", 1.2f * sc_, 1, 0.8f, 0.3f);

    for (const Btn& b : btns_) drawButton(b, false, true);
}

void Game::drawScene(double dt)
{
    mini::Stats s = sim_.stats();
    tgtX_ = s.com_x; tgtY_ = s.com_y; tgtZ_ = s.com_z;
    speedKmh_ = std::sqrt(s.vel_x * s.vel_x + s.vel_z * s.vel_z) * 3.6f;

    float fx, fz; sim_.forward(fx, fz);
    float heading = std::atan2(fz, fx);
    chaseYaw_ += wrapPi(heading - chaseYaw_) * (float)std::min(1.0, dt * 3.0);
    float a = chaseYaw_ + camYaw_;
    float cp = std::cos(camPitch_), sp = std::sin(camPitch_);
    float eye[3] = {tgtX_ - std::cos(a) * camDist_ * cp, tgtY_ + 0.6f + sp * camDist_, tgtZ_ - std::sin(a) * camDist_ * cp};
    float eyeMin = 0.3f; if (eye[1] < eyeMin) eye[1] = eyeMin;
    float ctr[3] = {tgtX_, tgtY_ + 0.3f, tgtZ_};
    float P[16], V[16];
    perspective(1.05f, (float)W_ / (float)H_, 0.2f, 1500.0f, P);
    lookAt(eye, ctr, V);
    mul4(P, V, mvp_);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    // земля
    {
        float R = 1200.0f;
        float g[6][6] = {
            {-R, 0, -R, 0.30f, 0.46f, 0.28f}, {R, 0, -R, 0.30f, 0.46f, 0.28f}, {R, 0, R, 0.30f, 0.46f, 0.28f},
            {-R, 0, -R, 0.30f, 0.46f, 0.28f}, {R, 0, R, 0.30f, 0.46f, 0.28f}, {-R, 0, R, 0.30f, 0.46f, 0.28f}};
        glUseProgram(prog3d_);
        glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
        glEnableVertexAttribArray(loc3Pos_); glEnableVertexAttribArray(loc3Col_);
        glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), &g[0][0]);
        glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), &g[0][3]);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.0f, 2.0f);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisableVertexAttribArray(loc3Pos_); glDisableVertexAttribArray(loc3Col_);
    }
    // сетка вокруг машины
    {
        const float cell = 5.0f; const int N = 24;
        float cx = std::floor(tgtX_ / cell) * cell, cz = std::floor(tgtZ_ / cell) * cell;
        for (int i = -N; i <= N; i++)
        {
            float k = (std::fabs((cx / cell + i) / 5.0f - std::round((cx / cell + i) / 5.0f)) < 0.01f) ? 0.30f : 0.22f;
            float kz = (std::fabs((cz / cell + i) / 5.0f - std::round((cz / cell + i) / 5.0f)) < 0.01f) ? 0.30f : 0.22f;
            line3(cx + i * cell, 0.02f, cz - N * cell, cx + i * cell, 0.02f, cz + N * cell, k, k + 0.12f, k);
            line3(cx - N * cell, 0.02f, cz + i * cell, cx + N * cell, 0.02f, cz + i * cell, kz, kz + 0.12f, kz);
        }
    }
    // машина
    const auto& nodes = sim_.nodes();
    drawObstacles();
    for (const auto& b : sim_.beams())
    {
        if (b.broken) continue;
        const auto& p = nodes[b.n1].pos; const auto& q = nodes[b.n2].pos;
        float cr = 0.92f, cg = 0.92f, cb = 0.95f;
        bool tyre = nodes[b.n1].tyre || nodes[b.n2].tyre;
        if (tyre) { cr = 1.0f; cg = 0.62f; cb = 0.12f; }
        else if (b.hydro) { cr = 0.2f; cg = 0.9f; cb = 1.0f; }
        if (b.L > 1e-4f)
        {
            float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
            float len = std::sqrt(dx * dx + dy * dy + dz * dz);
            float st = (len - b.L) / b.L;
            float k = std::min(1.0f, std::fabs(st) * 25.0f);
            if (st > 0) { cr += (1.0f - cr) * k; cg *= (1 - k); cb *= (1 - k); }       // растяжение: красный
            else { cr *= (1 - k); cg *= (1 - k * 0.3f); cb += (1.0f - cb) * k; }        // сжатие: синий
        }
        line3(p.x, p.y, p.z, q.x, q.y, q.z, cr, cg, cb);
    }
    flushLines();
    glDisable(GL_DEPTH_TEST);
}

void Game::drawDrive(double dt)
{
    updateControls();
    stepPhysics(dt);
    drawScene(dt);

    float m = 14 * sc_;
    char b[128];
    std::snprintf(b, sizeof(b), "%.0f km/h", speedKmh_);
    float ts = 4.0f * sc_;
    text((W_ - textWidth(b, ts)) * 0.5f, m, b, ts, 1, 1, 1);
    // обороты и передача
    if (sim_.hasEngine())
    {
        int g = sim_.gear();
        std::string gs = g < 0 ? "R" : (g == 0 ? "N" : std::to_string(g));
        float bw = 220 * sc_, bh = 12 * sc_, bx = (W_ - bw) * 0.5f, by = m + 68 * sc_;
        float frac = std::min(1.0f, sim_.engineRpm() / std::max(1.0f, sim_.engineMaxRpm()));
        rect(bx, by, bw, bh, 0, 0, 0, 0.5f);
        rect(bx, by, bw * frac, bh, frac > 0.9f ? 1.0f : 0.3f, frac > 0.9f ? 0.3f : 0.85f, 0.3f, 0.9f);
        std::snprintf(b, sizeof(b), "%.0f rpm", sim_.engineRpm());
        text(bx, by + bh + 3 * sc_, b, 1.3f * sc_, 0.9f, 0.9f, 0.9f);
        text(bx + bw + 8 * sc_, by - 8 * sc_, gs, 4.0f * sc_, 1, 0.85f, 0.3f);
    }
    if (sim_.brokenBeams() > 0)
    {
        std::snprintf(b, sizeof(b), "damage: %d beams broken", sim_.brokenBeams());
        text(m, H_ * 0.5f, b, 1.5f * sc_, 1, 0.5f, 0.3f);
    }
    std::string nm = fit(rigName_, W_ * 0.5f, 1.5f * sc_);
    text((W_ - textWidth(nm, 1.5f * sc_)) * 0.5f, m + 42 * sc_, nm, 1.5f * sc_, 0.9f, 0.9f, 0.9f);
    if (rtFactor_ < 0.95)
    {
        std::snprintf(b, sizeof(b), "slow motion x%.2f (phone too slow for this mod)", rtFactor_);
        text((W_ - textWidth(b, 1.3f * sc_)) * 0.5f, m + 62 * sc_, b, 1.3f * sc_, 1, 0.8f, 0.3f);
    }
    if (unstable_) text((W_ - textWidth("SIMULATION BLEW UP - press RESET", 2.0f * sc_)) * 0.5f, H_ * 0.4f, "SIMULATION BLEW UP - press RESET", 2.0f * sc_, 1, 0.3f, 0.3f);

    for (const Btn& bt : btns_)
    {
        bool pressed = false;
        for (auto& kv : touches_) if (bt.r.hit(kv.second.x, kv.second.y)) pressed = true;
        drawButton(bt, pressed, (bt.id == B_REV && reverse_));
    }
}

void Game::frame(double dt)
{
    if (!gfxReady_)
    {
        glClearColor(0.3f, 0.0f, 0.0f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    glViewport(0, 0, W_, H_);
    layout();
    if (state_ == DRIVE) glClearColor(0.55f, 0.74f, 0.92f, 1);
    else glClearColor(0.08f, 0.10f, 0.14f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (state_ == DRIVE) drawDrive(dt); else drawMenu();
    flushUI();
}
