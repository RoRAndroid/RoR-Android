#define ROR_TEX_IMPLEMENTATION
#include "game.h"
#include "rig_loader.h"
#include <GLES2/gl2.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "third_party/stb_easy_font.h"

namespace {

const float kIdentMat4[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

const char* kVS3D =
    "attribute vec3 aPos; attribute vec3 aCol; uniform mat4 uMVP; varying vec3 vCol; varying vec3 vWorldPos;\n"
    "void main(){ vWorldPos = aPos; gl_Position = uMVP * vec4(aPos,1.0); vCol = aCol; }\n";
const char* kFS3D =
    "precision mediump float; uniform float uAmbient;\n"
    "uniform vec3 uHeadPos; uniform vec3 uHeadDir; uniform float uHeadRange; uniform float uHeadPow;\n"
    "varying vec3 vCol; varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  vec3 lit = vec3(uAmbient);\n"
    "  if (uHeadPow > 0.01) {\n"
    "    vec3 toF = vWorldPos - uHeadPos; float dist = length(toF);\n"
    "    if (dist > 0.1 && dist < uHeadRange) {\n"
    "      float spot = dot(toF / dist, uHeadDir);\n"
    "      float cone = clamp((spot - 0.78) / 0.18, 0.0, 1.0);\n"
    "      float att = 1.0 - dist / uHeadRange;\n"
    "      lit += vec3(1.0, 0.96, 0.85) * (uHeadPow * cone * att * att);\n"
    "    }\n"
    "  }\n"
    "  gl_FragColor = vec4(vCol * min(lit, vec3(1.5)), 1.0);\n"
    "}\n";

const char* kVSTex =
    "attribute vec3 aPos; attribute vec3 aNorm; attribute vec2 aUV;\n"
    "uniform mat4 uMVP; uniform mat4 uModel;\n"
    "varying vec2 vUV; varying float vShade; varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  vWorldPos = (uModel * vec4(aPos, 1.0)).xyz;\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "  vUV = aUV;\n"
    "  vec3 wn = (uModel * vec4(aNorm, 0.0)).xyz;\n"
    "  float nl = length(wn);\n"
    "  vec3 n = (nl > 1e-4) ? (wn / nl) : vec3(0.0, 1.0, 0.0);\n"
    "  float d = dot(n, vec3(0.42, 0.84, 0.34));\n"
    "  vShade = 0.45 + 0.55 * (0.65 * max(d, 0.0) + 0.35 * abs(d));\n"
    "}\n";

const char* kFSTex =
    "precision mediump float;\n"
    "uniform sampler2D uTex; uniform vec4 uColor; uniform float uAlphaTest;\n"
    "uniform float uAmbient; uniform float uEmissive;\n"
    "uniform vec3 uHeadPos; uniform vec3 uHeadDir; uniform float uHeadRange; uniform float uHeadPow;\n"
    "varying vec2 vUV; varying float vShade; varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  vec4 t = texture2D(uTex, vUV);\n"
    "  if (uEmissive > 0.5) { gl_FragColor = vec4(t.rgb * uColor.rgb, t.a * uColor.a); return; }\n"
    "  if (uAlphaTest > 0.5 && t.a < 0.35) discard;\n"
    "  float a = (uColor.a < 0.99) ? (t.a * uColor.a) : 1.0;\n"
    "  vec3 lit = vec3(uAmbient * vShade);\n"
    "  if (uHeadPow > 0.01) {\n"
    "    vec3 toF = vWorldPos - uHeadPos; float dist = length(toF);\n"
    "    if (dist > 0.1 && dist < uHeadRange) {\n"
    "      float spot = dot(toF / dist, uHeadDir);\n"
    "      float cone = clamp((spot - 0.78) / 0.18, 0.0, 1.0);\n"
    "      float att = 1.0 - dist / uHeadRange;\n"
    "      lit += vec3(1.0, 0.96, 0.85) * (uHeadPow * cone * att * att);\n"
    "    }\n"
    "  }\n"
    "  gl_FragColor = vec4(t.rgb * uColor.rgb * min(lit, vec3(1.6)), a);\n"
    "}\n";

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
void lookAt(const float* e, const float* c, const float* up_in, float* m)
{
    float z[3] = {e[0] - c[0], e[1] - c[1], e[2] - c[2]};
    float zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    if (zl > 1e-6f) for (float& v : z) v /= zl; else { z[0] = 0; z[1] = 0; z[2] = 1; }
    float up[3] = {up_in[0], up_in[1], up_in[2]};
    float x[3] = {up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0]};
    float xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (xl < 1e-6f)
    {
        float alt[3] = {0, 0, 1};
        x[0] = alt[1] * z[2] - alt[2] * z[1]; x[1] = alt[2] * z[0] - alt[0] * z[2]; x[2] = alt[0] * z[1] - alt[1] * z[0];
        xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    }
    if (xl > 1e-6f) for (float& v : x) v /= xl;
    float y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    m[0] = x[0]; m[1] = y[0]; m[2] = z[0]; m[3] = 0;
    m[4] = x[1]; m[5] = y[1]; m[6] = z[1]; m[7] = 0;
    m[8] = x[2]; m[9] = y[2]; m[10] = z[2]; m[11] = 0;
    m[12] = -(x[0] * e[0] + x[1] * e[1] + x[2] * e[2]);
    m[13] = -(y[0] * e[0] + y[1] * e[1] + y[2] * e[2]);
    m[14] = -(z[0] * e[0] + z[1] * e[1] + z[2] * e[2]);
    m[15] = 1;
}

float sunShade(const float* a, const float* b, const float* c)
{
    float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    float l = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (l < 1e-7f) return 0.7f;
    float d = (nx * 0.45f + ny * 0.82f + nz * 0.35f) / l;
    return 0.48f + 0.52f * std::fabs(d);
}

double nowSec()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

float wrapPi(float a)
{
    if (!std::isfinite(a)) return 0.0f;
    a = std::fmod(a + 3.14159265f, 6.2831853f);
    if (a < 0.0f) a += 6.2831853f;
    return a - 3.14159265f;
}

std::string SanitizeAscii(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s)
    {
        if (c == '\n' || c == '\t' || (c >= 32 && c <= 126)) out.push_back((char)c);
        else if (c >= 192) out.push_back('?');
    }
    return out;
}

const char* KeyActionName(int a)
{
    static const char* kNames[Game::KA_COUNT] = {
        "Gas / Throttle", "Brake / Reverse", "Steer Left", "Steer Right",
        "Handbrake (Hold)", "Park Brake Toggle", "Horn / Siren", "Starter (Hold)",
        "Ignition On/Off", "Gearbox Mode", "Shift Up / +", "Shift Down / -", "Clutch (Hold)",
        "Headlights", "Blink Left", "Blink Right", "Hazard Lights", "Beacons",
        "Diff Lock", "Transfer Case", "Hook/Tie Lock", "Switch Camera", "Center Camera",
        "Next Vehicle", "Wireframe", "Reset Vehicle", "Node Grabber", "Survey Map"
    };
    return (a >= 0 && a < Game::KA_COUNT) ? kNames[a] : "?";
}

std::string KeyCodeName(int kc)
{
    if (kc >= 29 && kc <= 54) return std::string(1, (char)('A' + (kc - 29)));
    if (kc >= 7 && kc <= 16) return std::string(1, (char)('0' + (kc - 7)));
    if (kc >= 131 && kc <= 142) return "F" + std::to_string(kc - 130);
    switch (kc)
    {
    case 19: return "UP"; case 20: return "DOWN"; case 21: return "LEFT"; case 22: return "RIGHT";
    case 55: return ","; case 56: return "."; case 59: return "LSHIFT"; case 60: return "RSHIFT";
    case 61: return "TAB"; case 62: return "SPACE"; case 66: return "ENTER"; case 67: return "DEL";
    case 69: return "-"; case 70: return "="; case 71: return "["; case 72: return "]";
    case 73: return "\\"; case 74: return ";"; case 75: return "'"; case 76: return "/";
    case 113: return "LCTRL"; case 114: return "RCTRL";
    default: return "KEY#" + std::to_string(kc);
    }
}

void MpColorRGB(int colIdx, float& r, float& g, float& b)
{
    static const float kPal[][3] = {
        {0.10f,0.88f,0.20f}, {0.15f,0.55f,0.95f}, {1.00f,0.55f,0.10f}, {1.00f,0.85f,0.15f},
        {0.80f,1.00f,0.15f}, {1.00f,0.25f,0.25f}, {0.72f,0.72f,0.75f}, {0.20f,0.75f,0.25f},
        {0.88f,0.45f,0.15f}, {0.88f,0.68f,0.15f}, {0.65f,0.85f,0.15f}, {0.88f,0.22f,0.22f},
        {0.85f,0.85f,0.88f}, {0.55f,1.00f,0.55f}, {0.55f,0.82f,1.00f}, {1.00f,0.78f,0.55f},
        {1.00f,0.92f,0.55f}, {0.70f,0.55f,1.00f}, {0.95f,0.25f,0.85f}, {1.00f,0.55f,0.55f}
    };
    const int n = (int)(sizeof(kPal) / sizeof(kPal[0]));
    int i = (colIdx >= 0 && colIdx < n) ? colIdx : (std::abs(colIdx) % n);
    r = kPal[i][0]; g = kPal[i][1]; b = kPal[i][2];
}

void uploadStaticMeshGPU(const std::vector<ogremesh::MeshVert>& lv, const std::vector<uint16_t>& idx,
                         unsigned& outVbo, unsigned& outIbo, int& outIdxCount)
{
    outVbo = 0; outIbo = 0; outIdxCount = 0;
    if (lv.empty() || idx.empty()) return;
    std::vector<float> buf(lv.size() * 8);
    for (size_t i = 0; i < lv.size(); i++)
    {
        float* d = &buf[i * 8];
        d[0] = lv[i].x; d[1] = lv[i].y; d[2] = lv[i].z;
        d[3] = lv[i].nx; d[4] = lv[i].ny; d[5] = lv[i].nz;
        d[6] = lv[i].u; d[7] = lv[i].v;
    }
    glGenBuffers(1, &outVbo);
    glBindBuffer(GL_ARRAY_BUFFER, outVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(buf.size() * sizeof(float)), buf.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glGenBuffers(1, &outIbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, outIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(uint16_t)), idx.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    outIdxCount = (int)idx.size();
}

void syncDynMeshGPU(const std::vector<float>& verts, const std::vector<uint16_t>& idx,
                    unsigned& vbo, unsigned& ibo, bool& inited)
{
    if (verts.empty() || idx.empty()) return;
    if (!inited || !vbo || !ibo)
    {
        if (!vbo) glGenBuffers(1, &vbo);
        if (!ibo) glGenBuffers(1, &ibo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(float)), verts.data(), GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(uint16_t)), idx.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        inited = true;
    }
    else
    {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(verts.size() * sizeof(float)), verts.data());
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
}

} // namespace

// ------------------------------------------------------------------ настройки
void Game::setModDirs(const std::vector<std::string>& dirs)
{
    dirs_ = dirs;
    loadSettings();
    sound_.setEnabled(cfg_.enableSound);
}

void Game::setAssetManager(AAssetManager* mgr)
{
    SetModAssetManager(mgr);
    sound_.init(mgr);
}

void Game::setAudioPaused(bool p)
{
    sound_.setPaused(p);
}

void Game::loadSettings()
{
    for (const std::string& d : dirs_)
    {
        std::ifstream f(d + "/ror_settings.cfg");
        if (!f) continue;
        std::string line;
        while (std::getline(f, line))
        {
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "btnScale") cfg_.btnScale = std::min(1.4f, std::max(0.6f, (float)std::atof(v.c_str())));
            else if (k == "btnOpacity") cfg_.btnOpacity = std::min(1.0f, std::max(0.2f, (float)std::atof(v.c_str())));
            else if (k == "fov1st") cfg_.fov1stDeg = std::min(95.0f, std::max(35.0f, (float)std::atof(v.c_str())));
            else if (k == "fov3rd") cfg_.fov3rdDeg = std::min(85.0f, std::max(40.0f, (float)std::atof(v.c_str())));
            else if (k == "fpsLimit") { int lim = std::atoi(v.c_str()); cfg_.fpsLimit = (lim <= 0) ? 0 : std::min(240, std::max(15, lim)); }
            else if (k == "timeOfDay") cfg_.timeOfDay = std::min(2, std::max(0, std::atoi(v.c_str())));
            else if (k == "camInvertX") cfg_.camInvertX = (std::atoi(v.c_str()) != 0);
            else if (k == "camInvertY") cfg_.camInvertY = (std::atoi(v.c_str()) != 0);
            else if (k == "steerMode") cfg_.steerMode = std::min(2, std::max(0, std::atoi(v.c_str())));
            else if (k == "autoSlowMo") cfg_.autoSlowMo = (std::atoi(v.c_str()) != 0);
            else if (k == "hudPreset") cfg_.hudPreset = std::min(3, std::max(0, std::atoi(v.c_str())));
            else if (k.rfind("hud_", 0) == 0)
            {
                int pi = -1, si = -1; float cx = 0.5f, cy = 0.5f, sc = 1.0f;
                if (std::sscanf(k.c_str() + 4, "%d_%d", &pi, &si) == 2 &&
                    pi >= 0 && pi < 4 && si >= 0 && si < HS_COUNT &&
                    std::sscanf(v.c_str(), "%f,%f,%f", &cx, &cy, &sc) == 3)
                {
                    cfg_.hudPresets[pi][si].custom = true;
                    cfg_.hudPresets[pi][si].cx = std::min(0.98f, std::max(0.02f, cx));
                    cfg_.hudPresets[pi][si].cy = std::min(0.98f, std::max(0.02f, cy));
                    cfg_.hudPresets[pi][si].scale = std::min(2.2f, std::max(0.45f, sc));
                }
            }
            else if (k == "course") cfg_.enableCourse = (std::atoi(v.c_str()) != 0);
            else if (k == "rorDrag") cfg_.rorDrag = (std::atoi(v.c_str()) != 0);
            else if (k == "vividTheme") cfg_.vividTheme = (std::atoi(v.c_str()) != 0);
            else if (k == "enableSound") cfg_.enableSound = (std::atoi(v.c_str()) != 0);
            else if (k == "spawnEngineOn") cfg_.spawnEngineOn = (std::atoi(v.c_str()) != 0);
            else if (k == "enableKeyboard") cfg_.enableKeyboard = (std::atoi(v.c_str()) != 0);
            else if (k == "mpHost") cfg_.mpHost = v;
            else if (k == "mpPort") { cfg_.mpPort = std::max(1, std::min(65535, std::atoi(v.c_str()))); mpPortStr_ = std::to_string(cfg_.mpPort); }
            else if (k == "mpUser") cfg_.mpUser = v;
            else if (k == "mpPass") cfg_.mpPass = v;
            else if (k == "mpToken") cfg_.mpToken = v;
            else if (k == "mpCollisions") cfg_.mpCollisions = (std::atoi(v.c_str()) != 0);
            else if (k.rfind("bind_", 0) == 0)
            {
                int idx = std::atoi(k.c_str() + 5), kc = std::atoi(v.c_str());
                if (idx >= 0 && idx < KA_COUNT && kc > 0 && kc < 256) cfg_.keyBinds[idx] = kc;
            }
        }
        return;
    }
}

void Game::saveSettings() const
{
    for (auto it = dirs_.rbegin(); it != dirs_.rend(); ++it)
    {
        std::ofstream f(*it + "/ror_settings.cfg");
        if (!f) continue;
        f << "btnScale=" << cfg_.btnScale << "\n"
          << "btnOpacity=" << cfg_.btnOpacity << "\n"
          << "fov1st=" << cfg_.fov1stDeg << "\n"
          << "fov3rd=" << cfg_.fov3rdDeg << "\n"
          << "fpsLimit=" << cfg_.fpsLimit << "\n"
          << "timeOfDay=" << cfg_.timeOfDay << "\n"
          << "camInvertX=" << (cfg_.camInvertX ? 1 : 0) << "\n"
          << "camInvertY=" << (cfg_.camInvertY ? 1 : 0) << "\n"
          << "steerMode=" << cfg_.steerMode << "\n"
          << "autoSlowMo=" << (cfg_.autoSlowMo ? 1 : 0) << "\n"
          << "hudPreset=" << cfg_.hudPreset << "\n"
          << "course=" << (cfg_.enableCourse ? 1 : 0) << "\n"
          << "rorDrag=" << (cfg_.rorDrag ? 1 : 0) << "\n"
          << "vividTheme=" << (cfg_.vividTheme ? 1 : 0) << "\n"
          << "enableSound=" << (cfg_.enableSound ? 1 : 0) << "\n"
          << "spawnEngineOn=" << (cfg_.spawnEngineOn ? 1 : 0) << "\n"
          << "enableKeyboard=" << (cfg_.enableKeyboard ? 1 : 0) << "\n"
          << "mpHost=" << cfg_.mpHost << "\n"
          << "mpPort=" << cfg_.mpPort << "\n"
          << "mpUser=" << cfg_.mpUser << "\n"
          << "mpPass=" << cfg_.mpPass << "\n"
          << "mpToken=" << cfg_.mpToken << "\n"
          << "mpCollisions=" << (cfg_.mpCollisions ? 1 : 0) << "\n";
        for (int i = 0; i < KA_COUNT; i++) f << "bind_" << i << "=" << cfg_.keyBinds[i] << "\n";
        for (int pi = 0; pi < 4; pi++)
            for (int si = 0; si < HS_COUNT; si++)
                if (cfg_.hudPresets[pi][si].custom)
                    f << "hud_" << pi << "_" << si << "=" << cfg_.hudPresets[pi][si].cx << "," << cfg_.hudPresets[pi][si].cy << "," << cfg_.hudPresets[pi][si].scale << "\n";
        if (f.good()) return;
    }
}

// ------------------------------------------------------------------ графика и текстуры
void Game::gfxInit()
{
    gfxError_.clear();
    prog3d_ = linkProgram(kVS3D, kFS3D, gfxError_);
    progUI_ = linkProgram(kVSUI, kFSUI, gfxError_);
    progTex_ = linkProgram(kVSTex, kFSTex, gfxError_);
    if (!prog3d_ || !progUI_ || !progTex_) { gfxReady_ = false; PlatformLog(gfxError_.c_str()); return; }

    loc3Pos_       = glGetAttribLocation(prog3d_, "aPos");
    loc3Col_       = glGetAttribLocation(prog3d_, "aCol");
    loc3Mvp_       = glGetUniformLocation(prog3d_, "uMVP");
    loc3Amb_       = glGetUniformLocation(prog3d_, "uAmbient");
    loc3HeadPos_   = glGetUniformLocation(prog3d_, "uHeadPos");
    loc3HeadDir_   = glGetUniformLocation(prog3d_, "uHeadDir");
    loc3HeadRange_ = glGetUniformLocation(prog3d_, "uHeadRange");
    loc3HeadPow_   = glGetUniformLocation(prog3d_, "uHeadPow");

    locUIPos_ = glGetAttribLocation(progUI_, "aPos");
    locUICol_ = glGetAttribLocation(progUI_, "aCol");
    locUIScr_ = glGetUniformLocation(progUI_, "uScr");

    locTexPos_       = glGetAttribLocation(progTex_, "aPos");
    locTexNorm_      = glGetAttribLocation(progTex_, "aNorm");
    locTexUV_        = glGetAttribLocation(progTex_, "aUV");
    locTexMvp_       = glGetUniformLocation(progTex_, "uMVP");
    locTexModel_     = glGetUniformLocation(progTex_, "uModel");
    locTexSamp_      = glGetUniformLocation(progTex_, "uTex");
    locTexCol_       = glGetUniformLocation(progTex_, "uColor");
    locTexAlpha_     = glGetUniformLocation(progTex_, "uAlphaTest");
    locTexAmb_       = glGetUniformLocation(progTex_, "uAmbient");
    locTexEmissive_  = glGetUniformLocation(progTex_, "uEmissive");
    locTexHeadPos_   = glGetUniformLocation(progTex_, "uHeadPos");
    locTexHeadDir_   = glGetUniformLocation(progTex_, "uHeadDir");
    locTexHeadRange_ = glGetUniformLocation(progTex_, "uHeadRange");
    locTexHeadPow_   = glGetUniformLocation(progTex_, "uHeadPow");

    std::vector<uint8_t> white = {255, 255, 255, 255};
    whiteTex_ = tex::UploadTextureGL(1, 1, white);
    std::vector<uint8_t> dash(128 * 128 * 4);
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
        size_t i = (size_t)(y * 128 + x) * 4;
        uint8_t r = 18, g = 22, b = 28;
        float d1 = std::hypot((float)x - 40.0f, (float)y - 44.0f);
        float d2 = std::hypot((float)x - 88.0f, (float)y - 44.0f);
        if ((d1 > 14.0f && d1 < 17.0f) || (d2 > 14.0f && d2 < 17.0f)) { r = 135; g = 180; b = 215; }
        if (d1 < 3.0f || d2 < 3.0f) { r = 210; g = 75; b = 55; }
        dash[i]=r; dash[i+1]=g; dash[i+2]=b; dash[i+3]=255;
    }
    renderdashTex_ = tex::UploadTextureGL(128, 128, dash);
    {
        const int GS = 64; std::vector<uint8_t> glow(GS * GS * 4);
        for (int y = 0; y < GS; y++) for (int x = 0; x < GS; x++) {
            float r = std::hypot(((float)x + 0.5f) / GS * 2.0f - 1.0f, ((float)y + 0.5f) / GS * 2.0f - 1.0f);
            float core = std::max(0.0f, 1.0f - r * 2.2f), halo = std::max(0.0f, 1.0f - r);
            float a = std::min(1.0f, core * core * 0.9f + halo * halo * halo * 0.65f);
            size_t i = (size_t)(y * GS + x) * 4;
            glow[i+0] = glow[i+1] = glow[i+2] = 255; glow[i+3] = (uint8_t)(a * 255.0f);
        }
        glowTex_ = tex::UploadTextureGL(GS, GS, glow);
    }
    glGenBuffers(1, &dynVbo_);
    glGenBuffers(1, &dynIbo_);
    dynVboCap_ = dynIboCap_ = 0;
    gfxReady_ = true;
    for (Actor& a : actors_) a.assetsDirty = true;
    if (selectedMapIdx_ >= 0) terrainDirty_ = true;
}

Game::~Game()
{
    if (mapThread_.joinable()) mapThread_.join();
}

void Game::gfxLost()
{
    gfxReady_ = false;
    whiteTex_ = 0; renderdashTex_ = 0; glowTex_ = 0; dynVbo_ = 0; dynIbo_ = 0; dynVboCap_ = 0; dynIboCap_ = 0;
    for (Actor& a : actors_)
    {
        a.submeshTex = 0; a.submeshVbo = 0; a.submeshIbo = 0; a.submeshGpuInited = false;
        for (auto& fl : a.flexes) for (auto& fs : fl.subs) { fs.vbo = 0; fs.ibo = 0; fs.gpuInited = false; }
        for (auto& pr : a.props) {
            for (auto& ps : pr.subs) { ps.vbo = 0; ps.ibo = 0; }
            for (auto& ws : pr.wheelSubs) { ws.vbo = 0; ws.ibo = 0; }
        }
        for (auto& wm : a.wheelMeshes) {
            for (auto& rs : wm.rimSubs) { rs.vbo = 0; rs.ibo = 0; }
            wm.tireVbo = 0; wm.tireIbo = 0; wm.tireGpuInited = false;
        }
        for (auto& kv : a.texCache) kv.second.glTex = 0;
        a.texCache.clear();
        a.assetsDirty = true;
    }
    terrain_.vbo = 0; terrain_.ibo = 0; terrain_.groundTex = 0; terrain_.surveyTex = 0;
    terrain_.texIds.clear(); terrain_.protos.clear(); terrain_.loaded = false;
    uploadState_.reset(); mapUploading_ = false;
    if (selectedMapIdx_ >= 0) terrainDirty_ = true;
}

void Game::resize(int w, int h)
{
    W_ = std::max(w, 1); H_ = std::max(h, 1);
    sc_ = std::max(1.0f, std::min(W_, H_) / 400.0f);
    cursorX_ = std::min(std::max(cursorX_, 0.0f), (float)W_);
    cursorY_ = std::min(std::max(cursorY_, 0.0f), (float)H_);
}

void Game::clearActorAssets(Actor& a)
{
    if (a.audioId >= 0) { sound_.unregisterActor(a.audioId); a.audioId = -1; }
    if (gfxReady_)
    {
        auto delBuf = [](unsigned& b) { if (b) { glDeleteBuffers(1, &b); b = 0; } };
        delBuf(a.submeshVbo); delBuf(a.submeshIbo); a.submeshGpuInited = false;
        for (auto& fl : a.flexes) for (auto& fs : fl.subs) { delBuf(fs.vbo); delBuf(fs.ibo); fs.gpuInited = false; }
        for (auto& pr : a.props) {
            for (auto& ps : pr.subs) { delBuf(ps.vbo); delBuf(ps.ibo); }
            for (auto& ws : pr.wheelSubs) { delBuf(ws.vbo); delBuf(ws.ibo); }
        }
        for (auto& wm : a.wheelMeshes) {
            for (auto& rs : wm.rimSubs) { delBuf(rs.vbo); delBuf(rs.ibo); }
            delBuf(wm.tireVbo); delBuf(wm.tireIbo); wm.tireGpuInited = false;
        }
        for (auto& kv : a.texCache)
            if (kv.second.glTex) glDeleteTextures(1, &kv.second.glTex);
    }
    a.materials.clear();
    a.texCache.clear();
    a.flexes.clear();
    a.props.clear();
    a.wheelMeshes.clear();
    a.wheelHasMesh.clear();
    a.submeshDynVerts.clear();
    a.submeshIndices.clear();
    a.submeshTex = 0;
    a.drawSubmesh = false;
}

unsigned Game::loadTexByName(Actor& a, const std::string& texName, bool& outAlpha)
{
    outAlpha = false;
    if (texName.empty() || !gfxReady_) return 0;
    std::string key = tex::LowerStr(texName);
    auto it = a.texCache.find(key);
    if (it != a.texCache.end()) { outAlpha = it->second.hasAlpha; return it->second.glTex; }

    tex::LoadedTex lt;
    std::string raw;
    bool ok = ReadModAsset(a.entry, texName, raw);
    if (!ok)
    {
        size_t dotPos = texName.find_last_of('.');
        std::string stem = (dotPos == std::string::npos) ? texName : texName.substr(0, dotPos);
        static const char* exts[] = {".dds", ".png", ".jpg", ".jpeg", ".tga"};
        for (const char* ex : exts)
            if (ReadModAsset(a.entry, stem + ex, raw)) { ok = true; break; }
    }
    if (ok)
    {
        std::vector<uint8_t> rgba;
        if (tex::DecodeImage(raw.data(), raw.size(), lt.w, lt.h, lt.hasAlpha, rgba))
        {
            while (lt.w > 512 || lt.h > 512) tex::Downsample2x(lt.w, lt.h, rgba);
            lt.glTex = tex::UploadTextureGL(lt.w, lt.h, rgba);
        }
    }
    a.texCache[key] = lt;
    outAlpha = lt.hasAlpha;
    return lt.glTex;
}

bool Game::isFlareActive(const mini::RigSim& sim, int flareIdx) const
{
    const auto& fls = sim.flares();
    if (flareIdx < 0 || flareIdx >= (int)fls.size()) return false;
    const auto& fl = fls[flareIdx];
    int hl = sim.headlightMode(), bl = sim.blinkMode();
    bool brk = (sim.brakeInput() > 0.05f || sim.controls.brake > 0.05f);
    bool rev = (sim.hasEngine() && sim.gear() < 0 && sim.engineRunning());
    bool on = false;
    switch (fl.type)
    {
    case mini::SimFlare::HEADLIGHT:     on = (hl >= 1); break;
    case mini::SimFlare::HIGH_BEAM:     on = (hl >= 2); break;
    case mini::SimFlare::FOG_LIGHT:     on = sim.foglights(); break;
    case mini::SimFlare::SIDELIGHT:     on = (hl >= 1); break;
    case mini::SimFlare::TAIL_LIGHT:    on = (hl >= 1); break;
    case mini::SimFlare::BRAKE_LIGHT:   on = brk; break;
    case mini::SimFlare::REVERSE_LIGHT: on = rev; break;
    case mini::SimFlare::BLINKER_LEFT:  on = (bl == 1 || bl == 3); break;
    case mini::SimFlare::BLINKER_RIGHT: on = (bl == 2 || bl == 3); break;
    case mini::SimFlare::USER:          on = (hl >= 1); break;
    case mini::SimFlare::DASHBOARD:     on = (hl >= 1); break;
    }
    if (!on) return false;
    if (fl.blink_delay > 0.01f && std::fmod(lightAnimSec_, (double)fl.blink_delay * 2.0) >= (double)fl.blink_delay) return false;
    return true;
}

ogremesh::SubMatInfo Game::resolveMaterial(Actor& a, const std::string& matName,
                                           const std::vector<std::pair<std::string, std::string>>& texAliases)
{
    ogremesh::SubMatInfo sm;
    if (matName.empty()) return sm;
    std::string key = tex::LowerStr(matName);
    if (key.find("renderdash") != std::string::npos) { sm.texId = renderdashTex_; return sm; }
    if (key == "invisible" || key.find("gavrilinvis") != std::string::npos || key.find("tracks/trans") != std::string::npos)
    { sm.transparent = true; sm.ca = 0.0f; return sm; }

    for (const auto& mf : a.model.material_flares)
        if (tex::LowerStr(mf.material_name) == key) { sm.flareIdx = mf.flare_idx; break; }

    std::string texFile, texFileOn;
    auto it = a.materials.find(key);
    if (it != a.materials.end())
    {
        texFile = it->second.diffuseTex;
        texFileOn = it->second.diffuseTexOn;
        sm.transparent = it->second.transparent;
        sm.alphaTest = it->second.alphaTest;
        sm.doubleSided = it->second.doubleSided;
        if (it->second.hasDiffuse) { sm.cr = it->second.dr; sm.cg = it->second.dg; sm.cb = it->second.db; sm.ca = it->second.da; }
        sm.hasEmissive = it->second.hasEmissive;
    }
    else
    {
        texFile = matName;
    }

    if (!texAliases.empty())
    {
        std::string lt = tex::LowerStr(texFile);
        for (const auto& al : texAliases)
        {
            if (texFile.empty() || tex::LowerStr(al.first) == lt ||
                tex::LowerStr(al.first).find("diff") != std::string::npos ||
                tex::LowerStr(al.first).find("base") != std::string::npos)
            { texFile = al.second; break; }
        }
    }

    bool texAlpha = false;
    sm.texId = loadTexByName(a, texFile, texAlpha);
    if (!texFileOn.empty())
    {
        bool ta2 = false;
        sm.texIdOn = loadTexByName(a, texFileOn, ta2);
    }
    if (sm.texId == 0 && !texFile.empty() && texFileOn.empty())
    {
        // Если anim_texture _0 не нашёлся, пробуем базовое имя без _0
        size_t p0 = texFile.rfind("_0.");
        if (p0 != std::string::npos)
            sm.texId = loadTexByName(a, texFile.substr(0, p0) + texFile.substr(p0 + 2), texAlpha);
    }
    if (!sm.transparent && !sm.alphaTest && texAlpha &&
        (key.find("glass") != std::string::npos || key.find("window") != std::string::npos || key.find("wind") != std::string::npos))
        sm.transparent = true;
    return sm;
}

void Game::loadActorAssets(Actor& a)
{
    clearActorAssets(a);
    if (!gfxReady_) { a.assetsDirty = true; return; }

    std::vector<std::string> scripts;
    ReadModMaterials(a.entry, scripts);
    for (const std::string& sc : scripts) tex::ParseOgreMaterialScript(sc, a.materials);

    for (const mini::ManagedMat& mm : a.model.managed_materials)
    {
        tex::MaterialInfo mi;
        mi.name = mm.name;
        mi.diffuseTex = mm.diffuse;
        mi.transparent = mm.transparent;
        mi.doubleSided = mm.double_sided;
        a.materials[tex::LowerStr(mm.name)] = mi;
    }

    std::map<std::string, ogremesh::RawMesh> meshCache;
    auto getMesh = [&](const std::string& mname) -> const ogremesh::RawMesh* {
        if (mname.empty()) return nullptr;
        std::string key = tex::LowerStr(mname);
        auto it = meshCache.find(key);
        if (it != meshCache.end()) return it->second.subs.empty() ? nullptr : &it->second;
        ogremesh::RawMesh rm;
        std::string raw;
        if (ReadModAsset(a.entry, mname, raw) && !raw.empty())
            ogremesh::ParseOgreMesh((const uint8_t*)raw.data(), raw.size(), rm);
        meshCache[key] = std::move(rm);
        return meshCache[key].subs.empty() ? nullptr : &meshCache[key];
    };

    const auto& nodes = a.sim.nodes();
    for (const mini::SimFlexbody& fb : a.model.flexbodies)
    {
        const ogremesh::RawMesh* rm = getMesh(fb.mesh_name);
        if (!rm) continue;
        std::vector<ogremesh::SubMatInfo> smats(rm->subs.size());
        for (size_t si = 0; si < rm->subs.size(); si++)
            smats[si] = resolveMaterial(a, rm->subs[si].material, rm->subs[si].texAliases);
        ogremesh::FlexRuntime fr;
        fr.build(*rm, fb, nodes, smats);
        a.flexes.push_back(std::move(fr));
    }

    for (const mini::SimProp& pr : a.model.props)
    {
        const ogremesh::RawMesh* rm = getMesh(pr.mesh_name);
        const ogremesh::RawMesh* wrm = pr.has_dashboard ? getMesh(pr.wheel_mesh) : nullptr;
        if (!rm && !wrm) continue;
        std::vector<ogremesh::SubMatInfo> smats, wmats;
        if (rm)
        {
            smats.resize(rm->subs.size());
            for (size_t si = 0; si < rm->subs.size(); si++)
                smats[si] = resolveMaterial(a, rm->subs[si].material, rm->subs[si].texAliases);
        }
        if (wrm)
        {
            wmats.resize(wrm->subs.size());
            for (size_t si = 0; si < wrm->subs.size(); si++)
                wmats[si] = resolveMaterial(a, wrm->subs[si].material, wrm->subs[si].texAliases);
        }
        ogremesh::PropRuntime prt;
        prt.build(pr, rm, smats, wrm, wmats);
        a.props.push_back(std::move(prt));
    }

    a.wheelMeshes.resize(a.sim.wheelCount());
    a.wheelHasMesh.assign(a.sim.wheelCount(), false);
    for (size_t wi = 0; wi < a.sim.wheelCount() && wi < a.model.wheel_list.size(); wi++)
    {
        const auto& sw = a.model.wheel_list[wi];
        const ogremesh::RawMesh* rm = getMesh(sw.mesh_name);
        if (!sw.is_flexwheel && !rm && sw.material_name.empty()) continue;
        std::vector<ogremesh::SubMatInfo> rimMats;
        if (rm)
        {
            rimMats.resize(rm->subs.size());
            for (size_t si = 0; si < rm->subs.size(); si++)
                rimMats[si] = resolveMaterial(a, rm->subs[si].material, rm->subs[si].texAliases);
        }
        unsigned tireTid = sw.is_flexwheel ? 0 : resolveMaterial(a, sw.material_name).texId;
        a.wheelMeshes[wi].build((int)wi, a.sim.wheels()[wi], sw.side_left, sw.rim_radius, rm, rimMats, tireTid, !sw.is_flexwheel);
        a.wheelHasMesh[wi] = true;

        if (sw.is_flexwheel && !sw.tyre_mesh_name.empty())
        {
            std::string lt = tex::LowerStr(sw.tyre_mesh_name);
            if (lt != "blank.mesh" && lt != "none" && lt != "-")
            {
                const ogremesh::RawMesh* trm = getMesh(sw.tyre_mesh_name);
                if (trm)
                {
                    std::vector<ogremesh::SubMatInfo> tmats(trm->subs.size());
                    for (size_t si = 0; si < trm->subs.size(); si++)
                        tmats[si] = resolveMaterial(a, trm->subs[si].material, trm->subs[si].texAliases);
                    ogremesh::FlexRuntime tfr;
                    tfr.buildWheelTyre(*trm, sw, nodes, tmats);
                    a.flexes.push_back(std::move(tfr));
                }
            }
        }
    }

    std::string lsub = tex::LowerStr(a.model.submesh_material);
    ogremesh::SubMatInfo subM = resolveMaterial(a, a.model.submesh_material);
    a.submeshTex = subM.texId;
    a.submeshAlphaTest = subM.alphaTest;
    bool isHiddenMat = lsub.empty() || lsub.find("tracks/semi") != std::string::npos ||
                       lsub.find("tracks/trans") != std::string::npos || lsub.find("invisible") != std::string::npos ||
                       lsub.find("gavrilinvis") != std::string::npos;
    a.drawSubmesh = !a.sim.submeshTris().empty() && (a.flexes.empty() || (!isHiddenMat && a.submeshTex != 0));

    if (!a.sim.submeshTris().empty())
    {
        size_t maxTris = std::min(a.sim.submeshTris().size(), (size_t)21000);
        a.submeshDynVerts.resize(maxTris * 3 * 8, 0.0f);
        a.submeshIndices.resize(maxTris * 3);
        for (size_t ti = 0; ti < maxTris; ti++)
        {
            const auto& t = a.sim.submeshTris()[ti];
            size_t b = ti * 3;
            a.submeshDynVerts[(b + 0) * 8 + 6] = t.u0; a.submeshDynVerts[(b + 0) * 8 + 7] = t.v0;
            a.submeshDynVerts[(b + 1) * 8 + 6] = t.u1; a.submeshDynVerts[(b + 1) * 8 + 7] = t.v1;
            a.submeshDynVerts[(b + 2) * 8 + 6] = t.u2; a.submeshDynVerts[(b + 2) * 8 + 7] = t.v2;
            a.submeshIndices[b + 0] = (uint16_t)(b + 0);
            a.submeshIndices[b + 1] = (uint16_t)(b + 1);
            a.submeshIndices[b + 2] = (uint16_t)(b + 2);
        }
    }
    for (auto& pr : a.props)
    {
        for (auto& ps : pr.subs) uploadStaticMeshGPU(ps.localVerts, ps.indices, ps.vbo, ps.ibo, ps.idxCount);
        for (auto& ws : pr.wheelSubs) uploadStaticMeshGPU(ws.localVerts, ws.indices, ws.vbo, ws.ibo, ws.idxCount);
    }
    for (size_t wi = 0; wi < a.wheelMeshes.size(); wi++)
    {
        if (!a.wheelHasMesh[wi]) continue;
        auto& wm = a.wheelMeshes[wi];
        for (auto& rs : wm.rimSubs) uploadStaticMeshGPU(rs.localVerts, rs.indices, rs.vbo, rs.ibo, rs.idxCount);
        if (wm.hasProcTire && !wm.tireVerts.empty() && !wm.tireIndices.empty())
            syncDynMeshGPU(wm.tireVerts, wm.tireIndices, wm.tireVbo, wm.tireIbo, wm.tireGpuInited);
    }
    for (auto& fl : a.flexes)
        for (auto& fs : fl.subs)
            syncDynMeshGPU(fs.dynVerts, fs.indices, fs.vbo, fs.ibo, fs.gpuInited);
    if (a.drawSubmesh)
        syncDynMeshGPU(a.submeshDynVerts, a.submeshIndices, a.submeshVbo, a.submeshIbo, a.submeshGpuInited);
    a.assetsDirty = false;
}

void Game::uploadDynVBO(const void* data, size_t bytes)
{
    glBindBuffer(GL_ARRAY_BUFFER, dynVbo_);
    if (bytes > dynVboCap_)
    {
        dynVboCap_ = std::max(bytes, dynVboCap_ * 2);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)dynVboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, data);
}

void Game::uploadDynIBO(const void* data, size_t bytes)
{
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, dynIbo_);
    if (bytes > dynIboCap_)
    {
        dynIboCap_ = std::max(bytes, dynIboCap_ * 2);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)dynIboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, data);
}

void Game::drawStaticSub(unsigned vbo, unsigned ibo, int idxCount, unsigned texId, const float* matMvp,
                         float r, float g, float b, float a, bool alphaTest, const float* modelMat)
{
    if (!vbo || !ibo || idxCount <= 0) return;
    glUseProgram(progTex_);
    glUniformMatrix4fv(locTexMvp_, 1, GL_FALSE, matMvp);
    glUniformMatrix4fv(locTexModel_, 1, GL_FALSE, modelMat ? modelMat : kIdentMat4);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texId ? texId : whiteTex_);
    glUniform1i(locTexSamp_, 0);
    glUniform4f(locTexCol_, r, g, b, a);
    glUniform1f(locTexAlpha_, alphaTest ? 1.0f : 0.0f);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    const int stride = 8 * sizeof(float);
    glEnableVertexAttribArray(locTexPos_);
    glEnableVertexAttribArray(locTexNorm_);
    glEnableVertexAttribArray(locTexUV_);
    glVertexAttribPointer(locTexPos_,  3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
    glVertexAttribPointer(locTexNorm_, 3, GL_FLOAT, GL_FALSE, stride, (const void*)(3 * sizeof(float)));
    glVertexAttribPointer(locTexUV_,   2, GL_FLOAT, GL_FALSE, stride, (const void*)(6 * sizeof(float)));
    glDrawElements(GL_TRIANGLES, idxCount, GL_UNSIGNED_SHORT, (const void*)0);
    glDisableVertexAttribArray(locTexPos_);
    glDisableVertexAttribArray(locTexNorm_);
    glDisableVertexAttribArray(locTexUV_);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void Game::drawTexturedBatch(const float* verts, const uint16_t* idx, int idxCount, unsigned texId,
                             float r, float g, float b, float a, bool alphaTest, int vertCount, const float* modelMat)
{
    if (!verts || !idx || idxCount <= 0 || !dynVbo_ || !dynIbo_) return;
    int vCount = vertCount;
    if (vCount <= 0) { uint16_t mx = 0; for (int i = 0; i < idxCount; i++) if (idx[i] > mx) mx = idx[i]; vCount = (int)mx + 1; }
    if (vCount <= 0) return;
    glUseProgram(progTex_);
    glUniformMatrix4fv(locTexMvp_, 1, GL_FALSE, mvp_);
    glUniformMatrix4fv(locTexModel_, 1, GL_FALSE, modelMat ? modelMat : kIdentMat4);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texId ? texId : whiteTex_);
    glUniform1i(locTexSamp_, 0);
    glUniform4f(locTexCol_, r, g, b, a);
    glUniform1f(locTexAlpha_, alphaTest ? 1.0f : 0.0f);

    uploadDynVBO(verts, (size_t)vCount * 8 * sizeof(float));
    uploadDynIBO(idx, (size_t)idxCount * sizeof(uint16_t));

    const int stride = 8 * sizeof(float);
    glEnableVertexAttribArray(locTexPos_);
    glEnableVertexAttribArray(locTexNorm_);
    glEnableVertexAttribArray(locTexUV_);
    glVertexAttribPointer(locTexPos_,  3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
    glVertexAttribPointer(locTexNorm_, 3, GL_FLOAT, GL_FALSE, stride, (const void*)(3 * sizeof(float)));
    glVertexAttribPointer(locTexUV_,   2, GL_FLOAT, GL_FALSE, stride, (const void*)(6 * sizeof(float)));
    glDrawElements(GL_TRIANGLES, idxCount, GL_UNSIGNED_SHORT, (const void*)0);
    glDisableVertexAttribArray(locTexPos_);
    glDisableVertexAttribArray(locTexNorm_);
    glDisableVertexAttribArray(locTexUV_);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void Game::drawTerrain()
{
    if (!terrain_.loaded || !terrain_.vbo || !terrain_.ibo || terrain_.idxCount <= 0) return;
    glUseProgram(progTex_);
    glUniformMatrix4fv(locTexMvp_, 1, GL_FALSE, mvp_);
    glUniformMatrix4fv(locTexModel_, 1, GL_FALSE, kIdentMat4);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, terrain_.groundTex ? terrain_.groundTex : whiteTex_);
    glUniform1i(locTexSamp_, 0);
    glUniform4f(locTexCol_, 1.0f, 1.0f, 1.0f, 1.0f);
    glUniform1f(locTexAlpha_, 0.0f);

    glBindBuffer(GL_ARRAY_BUFFER, terrain_.vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, terrain_.ibo);
    const int stride = 8 * sizeof(float);
    glEnableVertexAttribArray(locTexPos_);
    glEnableVertexAttribArray(locTexNorm_);
    glEnableVertexAttribArray(locTexUV_);
    glVertexAttribPointer(locTexPos_,  3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
    glVertexAttribPointer(locTexNorm_, 3, GL_FLOAT, GL_FALSE, stride, (const void*)(3 * sizeof(float)));
    glVertexAttribPointer(locTexUV_,   2, GL_FLOAT, GL_FALSE, stride, (const void*)(6 * sizeof(float)));
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    glDrawElements(GL_TRIANGLES, terrain_.idxCount, GL_UNSIGNED_SHORT, (const void*)0);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisableVertexAttribArray(locTexPos_);
    glDisableVertexAttribArray(locTexNorm_);
    glDisableVertexAttribArray(locTexUV_);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    // 3D-объекты карты (.tobj / .odef) с отсечением по конусу камеры (FOV) и дальностью по размеру
    if (!terrain_.objects.empty())
    {
        const float aspect = (float)W_ / (float)std::max(H_, 1);
        const float fovRad = (camMode_ == CAM_CINE ? cfg_.fov1stDeg : cfg_.fov3rdDeg) * 3.14159265f / 180.0f;
        const float tanV = std::tan(fovRad * 0.5f), tanH = tanV * aspect;
        const float secV = std::sqrt(1.0f + tanV * tanV), secH = std::sqrt(1.0f + tanH * tanH);
        const int stride = 8 * sizeof(float);

        glUseProgram(progTex_);
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(locTexSamp_, 0);
        glEnableVertexAttribArray(locTexPos_);
        glEnableVertexAttribArray(locTexNorm_);
        glEnableVertexAttribArray(locTexUV_);

        transpIdx_.clear();
        unsigned lastTex = 0xFFFFFFFFu;
        for (int oi = 0; oi < (int)terrain_.objects.size(); oi++)
        {
            const auto& inst = terrain_.objects[oi];
            if (inst.protoIdx < 0 || inst.protoIdx >= (int)terrain_.protos.size()) continue;
            float dx = inst.cx - camEye_[0], dy = inst.cy - camEye_[1], dz = inst.cz - camEye_[2];
            float d2 = dx * dx + dy * dy + dz * dz;
            float lim = std::min(550.0f, 120.0f + inst.boundR * 12.0f) + inst.boundR;
            if (d2 > lim * lim) continue;

            float dotF = dx * camFwd_[0] + dy * camFwd_[1] + dz * camFwd_[2];
            if (dotF < -(inst.boundR + 20.0f) || dotF > lim) continue;
            float dotR = dx * camRight_[0] + dy * camRight_[1] + dz * camRight_[2];
            if (std::fabs(dotR) > std::max(0.0f, dotF) * tanH + inst.boundR * secH + 10.0f) continue;
            float dotU = dx * camUp_[0] + dy * camUp_[1] + dz * camUp_[2];
            if (std::fabs(dotU) > std::max(0.0f, dotF) * tanV + inst.boundR * secV + 10.0f) continue;

            float objMvp[16]; mul4(mvp_, inst.modelMat, objMvp);
            glUniformMatrix4fv(locTexMvp_, 1, GL_FALSE, objMvp);
            glUniformMatrix4fv(locTexModel_, 1, GL_FALSE, inst.modelMat);
            bool hasTransp = false;
            for (const auto& sub : terrain_.protos[inst.protoIdx].subs)
            {
                if (!sub.vbo || !sub.ibo || sub.idxCount <= 0) continue;
                if (sub.transparent) { hasTransp = true; continue; }
                unsigned tid = sub.texId ? sub.texId : whiteTex_;
                if (tid != lastTex) { glBindTexture(GL_TEXTURE_2D, tid); lastTex = tid; }
                glUniform4f(locTexCol_, sub.cr, sub.cg, sub.cb, sub.ca);
                glUniform1f(locTexAlpha_, sub.alphaTest ? 1.0f : 0.0f);
                glBindBuffer(GL_ARRAY_BUFFER, sub.vbo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sub.ibo);
                glVertexAttribPointer(locTexPos_,  3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
                glVertexAttribPointer(locTexNorm_, 3, GL_FLOAT, GL_FALSE, stride, (const void*)(3 * sizeof(float)));
                glVertexAttribPointer(locTexUV_,   2, GL_FLOAT, GL_FALSE, stride, (const void*)(6 * sizeof(float)));
                glDrawElements(GL_TRIANGLES, sub.idxCount, GL_UNSIGNED_SHORT, (const void*)0);
            }
            if (hasTransp) transpIdx_.push_back(oi);
        }

        if (!transpIdx_.empty())
        {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            for (int oi : transpIdx_)
            {
                const auto& inst = terrain_.objects[oi];
                float objMvp[16]; mul4(mvp_, inst.modelMat, objMvp);
                glUniformMatrix4fv(locTexMvp_, 1, GL_FALSE, objMvp);
                glUniformMatrix4fv(locTexModel_, 1, GL_FALSE, inst.modelMat);
                for (const auto& sub : terrain_.protos[inst.protoIdx].subs)
                {
                    if (!sub.vbo || !sub.ibo || sub.idxCount <= 0 || !sub.transparent) continue;
                    unsigned tid = sub.texId ? sub.texId : whiteTex_;
                    if (tid != lastTex) { glBindTexture(GL_TEXTURE_2D, tid); lastTex = tid; }
                    glUniform4f(locTexCol_, sub.cr, sub.cg, sub.cb, std::min(sub.ca, 0.985f));
                    glUniform1f(locTexAlpha_, 0.0f);
                    glBindBuffer(GL_ARRAY_BUFFER, sub.vbo);
                    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sub.ibo);
                    glVertexAttribPointer(locTexPos_,  3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
                    glVertexAttribPointer(locTexNorm_, 3, GL_FLOAT, GL_FALSE, stride, (const void*)(3 * sizeof(float)));
                    glVertexAttribPointer(locTexUV_,   2, GL_FLOAT, GL_FALSE, stride, (const void*)(6 * sizeof(float)));
                    glDrawElements(GL_TRIANGLES, sub.idxCount, GL_UNSIGNED_SHORT, (const void*)0);
                }
            }
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }

        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        glDisableVertexAttribArray(locTexPos_);
        glDisableVertexAttribArray(locTexNorm_);
        glDisableVertexAttribArray(locTexUV_);
    }

    if (terrain_.field.hasWater)
    {
        float wx = terrain_.field.worldX, wz = terrain_.field.worldZ, wy = terrain_.field.waterY;
        float wv[4 * 8] = {
            -400.0f, wy, -400.0f,    0, 1, 0,  0, 0,
            wx + 400, wy, -400.0f,   0, 1, 0,  1, 0,
            wx + 400, wy, wz + 400,  0, 1, 0,  1, 1,
            -400.0f, wy, wz + 400,   0, 1, 0,  0, 1
        };
        uint16_t wi[6] = {0, 3, 1, 1, 3, 2};
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        drawTexturedBatch(wv, wi, 6, whiteTex_, 0.12f, 0.38f, 0.68f, 0.58f, false, 4);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
}

void Game::rect(float x, float y, float w, float h, float r, float g, float b, float a)
{
    float v[6][6] = {
        {x, y, r, g, b, a}, {x + w, y, r, g, b, a}, {x + w, y + h, r, g, b, a},
        {x, y, r, g, b, a}, {x + w, y + h, r, g, b, a}, {x, y + h, r, g, b, a}};
    uiVerts_.insert(uiVerts_.end(), &v[0][0], &v[0][0] + 36);
}

void Game::drawOutlineRect(float x, float y, float w, float h, float th, float r, float g, float b, float a)
{
    rect(x, y, w, th, r, g, b, a);
    rect(x, y + h - th, w, th, r, g, b, a);
    rect(x, y + th, th, std::max(0.0f, h - 2 * th), r, g, b, a);
    rect(x + w - th, y + th, th, std::max(0.0f, h - 2 * th), r, g, b, a);
}

float Game::textWidth(const std::string& raw, float scale)
{
    std::string s = SanitizeAscii(raw);
    return (float)stb_easy_font_width(const_cast<char*>(s.c_str())) * scale;
}

void Game::text(float x, float y, const std::string& raw, float scale, float r, float g, float b, float a)
{
    std::string s = SanitizeAscii(raw);
    static char buf[200000];
    unsigned char col[4] = {255, 255, 255, 255};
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
    if (dynVbo_)
    {
        uploadDynVBO(uiVerts_.data(), uiVerts_.size() * sizeof(float));
        glEnableVertexAttribArray(locUIPos_);
        glEnableVertexAttribArray(locUICol_);
        glVertexAttribPointer(locUIPos_, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)0);
        glVertexAttribPointer(locUICol_, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)(2 * sizeof(float)));
        glDrawArrays(GL_TRIANGLES, 0, (int)(uiVerts_.size() / 6));
        glDisableVertexAttribArray(locUIPos_);
        glDisableVertexAttribArray(locUICol_);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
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

void Game::diamond3(float x, float y, float z, float rad, float r, float g, float b)
{
    float top[3] = {x, y + rad, z}, bot[3] = {x, y - rad, z};
    float p[4][3] = {{x + rad, y, z}, {x, y, z + rad}, {x - rad, y, z}, {x, y, z - rad}};
    for (int i = 0; i < 4; i++)
    {
        int j = (i + 1) & 3;
        line3(top[0], top[1], top[2], p[i][0], p[i][1], p[i][2], r, g, b);
        line3(bot[0], bot[1], bot[2], p[i][0], p[i][1], p[i][2], r, g, b);
        line3(p[i][0], p[i][1], p[i][2], p[j][0], p[j][1], p[j][2], r, g, b);
    }
}

void Game::flushTris()
{
    if (triVerts_.empty()) return;
    glUseProgram(prog3d_);
    glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
    if (dynVbo_)
    {
        uploadDynVBO(triVerts_.data(), triVerts_.size() * sizeof(float));
        glEnableVertexAttribArray(loc3Pos_);
        glEnableVertexAttribArray(loc3Col_);
        glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)0);
        glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)(3 * sizeof(float)));
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.0f, 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, (int)(triVerts_.size() / 6));
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisableVertexAttribArray(loc3Pos_);
        glDisableVertexAttribArray(loc3Col_);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    triVerts_.clear();
}

bool Game::projectWorld(float wx, float wy, float wz, float& sx, float& sy, float& dist) const
{
    float cx = mvp_[0] * wx + mvp_[4] * wy + mvp_[8] * wz + mvp_[12];
    float cy = mvp_[1] * wx + mvp_[5] * wy + mvp_[9] * wz + mvp_[13];
    float cw = mvp_[3] * wx + mvp_[7] * wy + mvp_[11] * wz + mvp_[15];
    if (cw <= 0.2f) return false;
    sx = (cx / cw + 1.0f) * 0.5f * (float)W_;
    sy = (1.0f - cy / cw) * 0.5f * (float)H_;
    float dx = wx - camEye_[0], dy = wy - camEye_[1], dz = wz - camEye_[2];
    dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    return true;
}

int Game::pickNode(const Actor& a, float px, float py, float maxRad, float& outSX, float& outSY, float& outDist) const
{
    int best = -1;
    float bestScore = maxRad * maxRad + 1e6f;
    const float maxR2 = maxRad * maxRad;
    const auto& nodes = a.sim.nodes();
    for (size_t i = 0; i < nodes.size(); i++)
    {
        float sx, sy, dist;
        if (!projectWorld(nodes[i].pos.x, nodes[i].pos.y, nodes[i].pos.z, sx, sy, dist)) continue;
        float dx = sx - px, dy = sy - py;
        float d2 = dx * dx + dy * dy;
        if (d2 > maxR2) continue;
        float score = d2 + dist * 3.0f;
        if (score < bestScore)
        {
            bestScore = score;
            best = (int)i;
            outSX = sx; outSY = sy; outDist = dist;
        }
    }
    return best;
}

mini::V3 Game::cursorToWorld(float sx, float sy, float dist) const
{
    float ndcx = (sx / (float)W_) * 2.0f - 1.0f;
    float ndcy = 1.0f - (sy / (float)H_) * 2.0f;
    float fovRad = (camMode_ == CAM_CINE ? cfg_.fov1stDeg : cfg_.fov3rdDeg) * 3.14159265f / 180.0f;
    float tanHalf = std::tan(fovRad * 0.5f);
    float aspect = (float)W_ / (float)H_;
    mini::V3 F{camFwd_[0], camFwd_[1], camFwd_[2]};
    mini::V3 R{camRight_[0], camRight_[1], camRight_[2]};
    mini::V3 U{camUp_[0], camUp_[1], camUp_[2]};
    mini::V3 dir = mini::norm(F + R * (ndcx * tanHalf * aspect) + U * (ndcy * tanHalf));
    mini::V3 eye{camEye_[0], camEye_[1], camEye_[2]};
    mini::V3 res = eye + dir * dist;
    if (!terrain_.loaded && res.y < -0.5f) res.y = -0.5f;
    return res;
}

float Game::grabPowerVal() const
{
    static const float pwrs[3] = {1.0f, 3.0f, 10.0f};
    return pwrs[grabPwrIdx_ % 3];
}

void Game::drawObstacles(const Actor& act)
{
    for (const mini::Obstacle& o : act.sim.obstacles)
    {
        if (o.kind == mini::Obstacle::RAMP)
        {
            const float vx = -o.uz, vz = o.ux;
            float p0[3] = {o.cx + o.ux * o.hu + vx * o.hv, o.height, o.cz + o.uz * o.hu + vz * o.hv};
            float p1[3] = {o.cx + o.ux * o.hu - vx * o.hv, o.height, o.cz + o.uz * o.hu - vz * o.hv};
            float b0[3] = {o.cx + o.ux * o.hu + vx * o.hv, 0.0f,     o.cz + o.uz * o.hu + vz * o.hv};
            float b1[3] = {o.cx + o.ux * o.hu - vx * o.hv, 0.0f,     o.cz + o.uz * o.hu - vz * o.hv};
            float p2[3] = {o.cx - o.ux * o.hu - vx * o.hv, 0.0f,     o.cz - o.uz * o.hu - vz * o.hv};
            float p3[3] = {o.cx - o.ux * o.hu + vx * o.hv, 0.0f,     o.cz - o.uz * o.hu + vz * o.hv};
            float sTop = sunShade(p3, p0, p1);
            tri3(p3, p0, p1, o.r * sTop, o.g * sTop, o.b * sTop);
            tri3(p3, p1, p2, o.r * sTop, o.g * sTop, o.b * sTop);
            float sBack = sunShade(b0, b1, p1);
            tri3(b0, b1, p1, o.r * sBack, o.g * sBack, o.b * sBack);
            tri3(b0, p1, p0, o.r * sBack, o.g * sBack, o.b * sBack);
            float sL = sunShade(p3, b0, p0);
            tri3(p3, b0, p0, o.r * sL, o.g * sL, o.b * sL);
            float sR = sunShade(p2, p1, b1);
            tri3(p2, p1, b1, o.r * sR, o.g * sR, o.b * sR);
            line3(p3[0], p3[1], p3[2], p0[0], p0[1], p0[2], 0.12f, 0.12f, 0.12f);
            line3(p2[0], p2[1], p2[2], p1[0], p1[1], p1[2], 0.12f, 0.12f, 0.12f);
            line3(p0[0], p0[1], p0[2], p1[0], p1[1], p1[2], 0.12f, 0.12f, 0.12f);
            line3(p3[0], p3[1], p3[2], p2[0], p2[1], p2[2], 0.12f, 0.12f, 0.12f);
            continue;
        }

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
        const float y0 = o.cy;
        const float y1 = o.cy + o.height;
        for (int i = 0; i < SEG; i++)
        {
            int j = (i + 1) % SEG;
            float ex = px[j] - px[i], ez = pz[j] - pz[i];
            float nl = std::sqrt(ex * ex + ez * ez); if (nl < 1e-6f) continue;
            float nx = ez / nl, nz = -ex / nl;
            float shade = 0.65f + 0.35f * std::fabs(nx * 0.6f + nz * 0.8f);
            float a[3] = {px[i], y0, pz[i]}, b[3] = {px[j], y0, pz[j]}, c[3] = {px[j], y1, pz[j]}, d[3] = {px[i], y1, pz[i]};
            tri3(a, b, c, o.r * shade, o.g * shade, o.b * shade);
            tri3(a, c, d, o.r * shade, o.g * shade, o.b * shade);
            line3(px[i], y1, pz[i], px[j], y1, pz[j], 0.1f, 0.1f, 0.1f);
            if (o.kind == mini::Obstacle::BOX)
            {
                line3(px[i], y0, pz[i], px[i], y1, pz[i], 0.1f, 0.1f, 0.1f);
                if (o.dynamic) line3(px[i], y0, pz[i], px[j], y0, pz[j], 0.1f, 0.1f, 0.1f);
            }
        }
        for (int i = 1; i + 1 < SEG; i++)
        {
            float a[3] = {px[0], y1, pz[0]}, b[3] = {px[i], y1, pz[i]}, c[3] = {px[i + 1], y1, pz[i + 1]};
            tri3(a, b, c, o.r, o.g, o.b);
        }
    }
}

void Game::drawWheels3D(const Actor& a)
{
    const auto& nodes = a.sim.nodes();
    for (size_t wi = 0; wi < a.sim.wheels().size(); wi++)
    {
        if (wi < a.wheelHasMesh.size() && a.wheelHasMesh[wi]) continue;
        const auto& w = a.sim.wheels()[wi];
        if (w.rays <= 0 || w.base + w.rays * 2 > (int)nodes.size()) continue;
        const auto& c1 = nodes[w.a1].pos;
        const auto& c2 = nodes[w.a2].pos;
        float fc1[3] = {c1.x, c1.y, c1.z};
        float fc2[3] = {c2.x, c2.y, c2.z};

        for (int i = 0; i < w.rays; i++)
        {
            int next = (i + 1) % w.rays;
            const auto& p_o0 = nodes[w.base + i * 2].pos;
            const auto& p_i0 = nodes[w.base + i * 2 + 1].pos;
            const auto& p_o1 = nodes[w.base + next * 2].pos;
            const auto& p_i1 = nodes[w.base + next * 2 + 1].pos;

            float o0[3] = {p_o0.x, p_o0.y, p_o0.z};
            float i0[3] = {p_i0.x, p_i0.y, p_i0.z};
            float o1[3] = {p_o1.x, p_o1.y, p_o1.z};
            float i1[3] = {p_i1.x, p_i1.y, p_i1.z};

            float ro0[3], ro1[3], ri0[3], ri1[3];
            for (int k = 0; k < 3; k++)
            {
                ro0[k] = fc1[k] + (o0[k] - fc1[k]) * 0.58f;
                ro1[k] = fc1[k] + (o1[k] - fc1[k]) * 0.58f;
                ri0[k] = fc2[k] + (i0[k] - fc2[k]) * 0.58f;
                ri1[k] = fc2[k] + (i1[k] - fc2[k]) * 0.58f;
            }

            float shT = sunShade(o0, i0, i1) * ((i & 1) ? 0.92f : 1.0f);
            tri3(o0, i0, i1, 0.16f * shT, 0.16f * shT, 0.18f * shT);
            tri3(o0, i1, o1, 0.16f * shT, 0.16f * shT, 0.18f * shT);

            float shSO = sunShade(ro0, o0, o1);
            tri3(ro0, o0, o1, 0.19f * shSO, 0.19f * shSO, 0.21f * shSO);
            tri3(ro0, o1, ro1, 0.19f * shSO, 0.19f * shSO, 0.21f * shSO);

            float shSI = sunShade(ri0, i1, i0);
            tri3(ri0, i1, i0, 0.19f * shSI, 0.19f * shSI, 0.21f * shSI);
            tri3(ri0, ri1, i1, 0.19f * shSI, 0.19f * shSI, 0.21f * shSI);

            float spoke = (i & 1) ? 1.0f : 0.78f;
            float shRO = sunShade(fc1, ro0, ro1) * spoke;
            tri3(fc1, ro0, ro1, 0.68f * shRO, 0.71f * shRO, 0.76f * shRO);
            float shRI = sunShade(fc2, ri1, ri0) * spoke;
            tri3(fc2, ri1, ri0, 0.62f * shRI, 0.65f * shRI, 0.70f * shRI);
        }
    }
}

void Game::drawSubmesh3D(Actor& a)
{
    if (!a.drawSubmesh || a.submeshIndices.empty()) return;
    const auto& nodes = a.sim.nodes();
    const auto& tris = a.sim.submeshTris();
    size_t maxTris = a.submeshIndices.size() / 3;
    for (size_t ti = 0; ti < maxTris; ti++)
    {
        const auto& t = tris[ti];
        const mini::V3& p0 = nodes[t.n0].pos;
        const mini::V3& p1 = nodes[t.n1].pos;
        const mini::V3& p2 = nodes[t.n2].pos;
        mini::V3 n = mini::norm(mini::cross(p1 - p0, p2 - p0));
        size_t b = ti * 3;
        float* d0 = &a.submeshDynVerts[(b + 0) * 8];
        float* d1 = &a.submeshDynVerts[(b + 1) * 8];
        float* d2 = &a.submeshDynVerts[(b + 2) * 8];
        d0[0] = p0.x; d0[1] = p0.y; d0[2] = p0.z; d0[3] = n.x; d0[4] = n.y; d0[5] = n.z;
        d1[0] = p1.x; d1[1] = p1.y; d1[2] = p1.z; d1[3] = n.x; d1[4] = n.y; d1[5] = n.z;
        d2[0] = p2.x; d2[1] = p2.y; d2[2] = p2.z; d2[3] = n.x; d2[4] = n.y; d2[5] = n.z;
    }
    syncDynMeshGPU(a.submeshDynVerts, a.submeshIndices, a.submeshVbo, a.submeshIbo, a.submeshGpuInited);
    if (a.submeshTex)
        drawStaticSub(a.submeshVbo, a.submeshIbo, (int)a.submeshIndices.size(), a.submeshTex, mvp_, 1, 1, 1, 1, a.submeshAlphaTest);
    else
        drawStaticSub(a.submeshVbo, a.submeshIbo, (int)a.submeshIndices.size(), whiteTex_, mvp_, 0.34f, 0.50f, 0.74f, 1.0f, false);
}

void Game::drawGrab3D(const Actor& a)
{
    const auto& nodes = a.sim.nodes();
    for (const auto& p : a.sim.pinned_grabs)
    {
        if (p.node < 0 || p.node >= (int)nodes.size()) continue;
        const auto& np = nodes[p.node].pos;
        diamond3(np.x, np.y, np.z, 0.14f, 1.0f, 0.85f, 0.1f);
        diamond3(p.target.x, p.target.y, p.target.z, 0.18f, 1.0f, 0.3f, 0.9f);
        line3(np.x, np.y, np.z, p.target.x, p.target.y, p.target.z, 1.0f, 0.65f, 0.1f);
    }
    if (!grabMode_) return;

    if (grabNode_ >= 0 && grabNode_ < (int)nodes.size())
    {
        const auto& np = nodes[grabNode_].pos;
        const auto& tg = a.sim.active_grab.target;
        float tension = std::min(1.0f, a.sim.activeGrabForce() / std::max(1000.0f, a.sim.totalMass() * 20.0f));
        float lr = std::min(1.0f, tension * 2.0f);
        float lg = std::min(1.0f, (1.0f - tension) * 2.0f);
        diamond3(np.x, np.y, np.z, 0.16f, 1.0f, 0.55f, 0.1f);
        diamond3(tg.x, tg.y, tg.z, 0.22f, 0.2f, 1.0f, 0.35f);
        line3(np.x, np.y, np.z, tg.x, tg.y, tg.z, lr, lg, 0.15f);
    }
    else if (hoverNode_ >= 0 && hoverNode_ < (int)nodes.size())
    {
        const auto& np = nodes[hoverNode_].pos;
        diamond3(np.x, np.y, np.z, 0.15f, 0.2f, 1.0f, 0.6f);
    }
}

void Game::drawGrabCursorUI(const Actor& a)
{
    if (!grabMode_) return;
    float cx = cursorX_, cy = cursorY_;
    float r = 0.95f, g = 0.95f, b = 0.95f;
    if (grabNode_ >= 0) { r = 1.0f; g = 0.45f; b = 0.15f; }
    else if (hoverNode_ >= 0) { r = 0.2f; g = 1.0f; b = 0.45f; }

    float arm = 16 * sc_, gap = 5 * sc_, th = 2.5f * sc_;
    rect(cx - arm, cy - th * 0.5f, arm - gap, th, r, g, b, 0.95f);
    rect(cx + gap, cy - th * 0.5f, arm - gap, th, r, g, b, 0.95f);
    rect(cx - th * 0.5f, cy - arm, th, arm - gap, r, g, b, 0.95f);
    rect(cx - th * 0.5f, cy + gap, th, arm - gap, r, g, b, 0.95f);
    rect(cx - th * 0.5f, cy - th * 0.5f, th, th, 1.0f, 1.0f, 0.2f, 1.0f);

    char info[96] = {0};
    if (grabNode_ >= 0)
    {
        std::snprintf(info, sizeof(info), "PULL #%d: %.1f kN (d=%.1fm)",
                      grabNode_, a.sim.activeGrabForce() * 0.001f, grabDist_);
    }
    else if (hoverNode_ >= 0 && hoverNode_ < (int)a.sim.nodeCount())
    {
        float sx, sy, d;
        if (projectWorld(a.sim.nodes()[hoverNode_].pos.x, a.sim.nodes()[hoverNode_].pos.y, a.sim.nodes()[hoverNode_].pos.z, sx, sy, d))
            rect(sx - 4 * sc_, sy - 4 * sc_, 8 * sc_, 8 * sc_, 0.2f, 1.0f, 0.45f, 0.7f);
        const auto& nd = a.sim.nodes()[hoverNode_];
        if (!nd.name.empty())
            std::snprintf(info, sizeof(info), "node %s (%.0f kg)", nd.name.c_str(), nd.mass);
        else
            std::snprintf(info, sizeof(info), "node #%d (%.0f kg)", hoverNode_, nd.mass);
    }
    else
    {
        std::snprintf(info, sizeof(info), "drag to aim cursor");
    }

    float ts = 1.4f * sc_;
    float tw = textWidth(info, ts);
    float tx = std::min(std::max(cx + 20 * sc_, 8.0f), (float)W_ - tw - 12.0f);
    float ty = std::min(std::max(cy - 22 * sc_, 8.0f), (float)H_ - 24 * sc_);
    rect(tx - 4 * sc_, ty - 3 * sc_, tw + 8 * sc_, 16 * sc_, 0.04f, 0.06f, 0.1f, 0.78f);
    text(tx, ty, info, ts, r, g, b, 1.0f);
}

void Game::flushLines()
{
    if (lineVerts_.empty()) return;
    glUseProgram(prog3d_);
    glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
    if (dynVbo_)
    {
        uploadDynVBO(lineVerts_.data(), lineVerts_.size() * sizeof(float));
        glEnableVertexAttribArray(loc3Pos_);
        glEnableVertexAttribArray(loc3Col_);
        glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)0);
        glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)(3 * sizeof(float)));
        glDrawArrays(GL_LINES, 0, (int)(lineVerts_.size() / 6));
        glDisableVertexAttribArray(loc3Pos_);
        glDisableVertexAttribArray(loc3Col_);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    lineVerts_.clear();
}

// ------------------------------------------------------------------ моды, карты, мульти-спавн
void Game::rescan()
{
    if (mapLoading_.load() || mapUploading_) return;
    scan_ = ScanMods(dirs_);
    scroll_ = 0;
    char b[192];
    std::snprintf(b, sizeof(b), "Found %zu vehicle(s), %zu map(s) in %d archive(s)",
                  scan_.entries.size(), scan_.terrains.size(), scan_.zips);
    status_ = b;
    if (!scan_.note.empty()) status_ += "\n" + scan_.note;
}

void Game::rebuildPairCaches()
{
    size_t n = actors_.size();
    size_t pairs = n > 1 ? (n * (n - 1)) / 2 : 0;
    pairCaches_.assign(pairs, mini::ActorPairCache{});
}

void Game::startMapLoadAsync(int mapIdx)
{
    if (mapIdx < 0) { selectMap(-1); return; }
    if (mapLoading_.load() || mapUploading_) return;
    if (mapIdx >= (int)scan_.terrains.size()) return;
    if (mapThread_.joinable()) mapThread_.join();

    // Сначала полностью освобождаем старую карту (RAM + VRAM), чтобы 2 карты не жили в памяти вместе
    for (Actor& a : actors_) { a.sim.terrain = nullptr; a.unstable = false; }
    terrain_.destroyGL();
    terrain_ = rorterr::LoadedTerrain();
    selectedMapIdx_ = -1;
    uploadState_.reset();
    loadingMapIdx_ = mapIdx;
    terrainDirty_ = false;
    pendingMap_ = std::make_unique<rorterr::PreparedTerrain>();
    pendingMapOk_ = false;
    pendingMapErr_.clear();
    mapLoadPct_.store(1);
    mapLoadDone_.store(false);
    mapLoading_.store(true);
    status_ = "Loading map: " + scan_.terrains[mapIdx].label + " ...";

    ModEntry entryCopy = scan_.terrains[mapIdx];
    rorterr::PreparedTerrain* prepPtr = pendingMap_.get();
    mapThread_ = std::thread([this, entryCopy, prepPtr]() {
        pendingMapOk_ = rorterr::PrepareTerrn2Map(entryCopy, *prepPtr, pendingMapErr_, &mapLoadPct_);
        mapLoadDone_.store(true, std::memory_order_release);
    });
}

void Game::pollMapLoad()
{
    if (mapLoading_.load())
    {
        if (!mapLoadDone_.load(std::memory_order_acquire)) return;
        if (mapThread_.joinable()) mapThread_.join();
        mapLoading_.store(false);
        mapLoadDone_.store(false);

        if (!pendingMapOk_ || !pendingMap_)
        {
            status_ = "Map load failed: " + pendingMapErr_;
            pendingMap_.reset();
            return;
        }
        uploadState_.reset();
        uploadState_.prep = std::move(pendingMap_);
        mapUploading_ = true;
        mapLoadPct_.store(85);
    }

    if (!mapUploading_) return;
    bool done = rorterr::StepTerrn2UploadGL(uploadState_, terrain_, 4, 12);
    if (!done && uploadState_.prep)
    {
        size_t tot = std::max<size_t>(1, uploadState_.prep->texList.size() + uploadState_.prep->protos.size());
        size_t cur = uploadState_.texCursor + uploadState_.protoCursor;
        mapLoadPct_.store(85 + (int)((cur * 14) / tot));
        return;
    }

    mapUploading_ = false;
    selectedMapIdx_ = loadingMapIdx_;
    terrainDirty_ = false;
    char mb[220];
    std::snprintf(mb, sizeof(mb), "Map: %s (%zu objs, %d mats, %d/%d tex, gTex=%d, %zu col)",
                  terrain_.name.c_str(), terrain_.objects.size(), terrain_.dbgMatsLoaded,
                  terrain_.dbgTexOk, terrain_.dbgTexOk + terrain_.dbgTexFail,
                  terrain_.hasCustomTex ? 1 : 0, terrain_.field.colTris.size());
    status_ = mb;

    const mini::TerrainField* tf = terrain_.loaded ? &terrain_.field : nullptr;
    float baseX = terrain_.loaded ? terrain_.startX : 0.0f;
    float baseZ = terrain_.loaded ? terrain_.startZ : 0.0f;
    for (size_t i = 0; i < actors_.size(); i++)
    {
        actors_[i].sim.course = cfg_.enableCourse;
        actors_[i].sim.drag_mode = cfg_.rorDrag ? mini::RigSim::DRAG_ROR : mini::RigSim::DRAG_AREA;
        actors_[i].sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
        actors_[i].sim.init(actors_[i].model, tf, baseX + (float)i * 3.8f, baseZ, cfg_.spawnEngineOn);
        actors_[i].unstable = false;
    }
    loadMapWaypoints();
}

bool Game::selectMap(int mapIdx)
{
    if (mapLoading_.load() || mapUploading_) return false;
    if (mapIdx < 0)
    {
        for (Actor& a : actors_) { a.sim.terrain = nullptr; a.unstable = false; }
        terrain_.destroyGL();
        terrain_ = rorterr::LoadedTerrain();
        selectedMapIdx_ = -1;
        terrainDirty_ = false;
        status_ = "Map: Flat Test Arena";
    }
    else
    {
        startMapLoadAsync(mapIdx);
        return true;
    }

    const mini::TerrainField* tf = nullptr;
    for (size_t i = 0; i < actors_.size(); i++)
    {
        actors_[i].sim.course = cfg_.enableCourse;
        actors_[i].sim.drag_mode = cfg_.rorDrag ? mini::RigSim::DRAG_ROR : mini::RigSim::DRAG_AREA;
        actors_[i].sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
        actors_[i].sim.init(actors_[i].model, tf, (float)i * 3.8f, 0.0f, cfg_.spawnEngineOn);
        actors_[i].unstable = false;
    }
    loadMapWaypoints();
    return true;
}

std::string Game::wpFilePath() const
{
    std::string dir = (storageOk || dirs_.size() < 3) ? (dirs_.empty() ? "." : dirs_[0]) : dirs_[2];
    std::string mname = terrain_.loaded ? terrain_.name : "flat_arena";
    std::string safe;
    for (char c : mname)
        safe.push_back((std::isalnum((unsigned char)c) || c == '_' || c == '-') ? c : '_');
    return dir + "/waypoints_" + safe + ".txt";
}

void Game::loadMapWaypoints()
{
    waypoints_.clear();
    hasLastWp_ = false;
    recWaypoints_ = false;
    rorai::LoadWaypoints(wpFilePath(), waypoints_);
}

void Game::saveMapWaypoints() const
{
    if (!waypoints_.empty()) rorai::SaveWaypoints(wpFilePath(), waypoints_);
}

bool Game::spawnVehicle(size_t index, bool addToScene, rorai::AIMode aiMode)
{
    if (index >= scan_.entries.size()) return false;
    const ModEntry& e = scan_.entries[index];
    std::string data, err;
    if (!ReadModEntry(e, data, err)) { status_ = "Load failed: " + err; return false; }
    LoadedRig r = LoadRigFromMemory(e.inner.empty() ? e.source : e.inner, data);
    if (!r.ok) { status_ = "Cannot spawn " + e.label + "\n" + r.error + "\n" + r.log; return false; }

    if (!addToScene)
    {
        for (Actor& a : actors_) { if (!a.isRemote && a.netStreamId) net_.unregisterStream(a.netStreamId); clearActorAssets(a); }
        actors_.clear();
    }

    float spawnX = terrain_.loaded ? terrain_.startX : 0.0f;
    float spawnZ = terrain_.loaded ? terrain_.startZ : 0.0f;
    if (addToScene && !actors_.empty())
    {
        const Actor& ref = actors_[std::max(0, std::min(activeActor_, (int)actors_.size() - 1))];
        mini::Stats st = ref.sim.stats();
        float fx, fz; ref.sim.forward(fx, fz);
        float rx = -fz, rz = fx;
        float distSide = 3.8f * (float)actors_.size();
        spawnX = st.com_x + rx * distSide;
        spawnZ = st.com_z + rz * distSide;
    }

    Actor a;
    a.entry = e;
    a.model = std::move(r.model);
    a.name = a.model.name.empty() ? e.label : a.model.name;
    a.sim.course = cfg_.enableCourse;
    a.sim.drag_mode = cfg_.rorDrag ? mini::RigSim::DRAG_ROR : mini::RigSim::DRAG_AREA;
    a.sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
    a.sim.init(a.model, terrain_.loaded ? &terrain_.field : nullptr, spawnX, spawnZ, cfg_.spawnEngineOn);
    loadActorAssets(a);
    a.audioId = sound_.registerActor(a.entry, a.model);
    a.prevGear = a.sim.gear();
    a.starterTimer = cfg_.spawnEngineOn ? 0.55f : 0.0f;
    if (aiMode != rorai::AI_OFF)
    {
        if (aiMode == rorai::AI_LOOP && waypoints_.empty())
        {
            float fx = -1, fz = 0; a.sim.forward(fx, fz);
            waypoints_ = rorai::MakeDefaultLoop(spawnX, spawnZ, fx, fz);
        }
        a.ai.reset(aiMode, 45.0f);
        if (!a.sim.engineRunning()) a.sim.quickStartEngine();
    }
    showCtrlPanel_ = false; showCmdPanel_ = false; cmdPage_ = 0;
    std::memset(keys_, 0, sizeof(keys_)); handbrakeToggle_ = false;

    if (net_.state() == rornet::NetClient::ST_CONNECTED)
    {
        size_t sl = e.source.find_last_of("/\\");
        std::string bname = (sl == std::string::npos) ? e.source : e.source.substr(sl + 1);
        std::string bq = e.inner.empty() ? bname : (bname + ":" + e.inner);
        a.netStreamId = net_.registerActorStream(bq, a.model.section_config);
    }

    int prevActive = activeActor_;
    actors_.push_back(std::move(a));
    if (aiMode == rorai::AI_OFF || !addToScene || actors_.size() == 1)
        activeActor_ = (int)actors_.size() - 1;
    else
        activeActor_ = std::max(0, std::min(prevActive, (int)actors_.size() - 1));
    rebuildPairCaches();

    const Actor& cur = actors_[activeActor_];
    showWire_ = cur.flexes.empty() && !cur.drawSubmesh;
    showMap_ = false; mapZoom_ = 1.0f;
    accum_ = 0; rtFactor_ = 1.0;
    camMode_ = CAM_CHASE; cineIdx_ = 0;
    grabMode_ = false; holdGrab_ = false; grabTouchId_ = -1; grabNode_ = -1; hoverNode_ = -1;
    cursorX_ = W_ * 0.5f; cursorY_ = H_ * 0.45f;
    float fx, fz; cur.sim.forward(fx, fz);
    chaseYaw_ = std::atan2(fz, fx); camYaw_ = 0; camPitch_ = 0.35f;
    camDist_ = 8.0f;
    state_ = DRIVE;

    char b[220];
    std::snprintf(b, sizeof(b), "%s (#%zu): %zu nodes, %zu beams, %zu flex, %zu props",
                  cur.name.c_str(), actors_.size(), cur.model.nodes.size(), cur.model.beams.size(),
                  cur.flexes.size(), cur.props.size());
    status_ = b;
    PlatformLog(status_.c_str());
    return true;
}

bool Game::loadEntry(size_t i)
{
    return spawnVehicle(i, false);
}

// ------------------------------------------------------------------ редизайн кнопок и меню
int Game::btnIdToHudSlot(int id) const
{
    switch (id)
    {
    case B_LEFT:     return HS_LEFT;
    case B_RIGHT:    return HS_RIGHT;
    case B_GAS:      return HS_GAS;
    case B_BRAKE:    return HS_BRAKE;
    case B_GEAR: case B_SHIFT_DN: case B_SHIFT_UP: return HS_GEAR;
    case B_HAND:     return HS_HAND;
    case B_HORN:     return HS_HORN;
    case B_CLUTCH:   return HS_CLUTCH;
    case B_MENU:     return HS_MENU;
    case B_RESET:    return HS_RESET;
    case B_CAM:      return HS_CAM;
    case B_CAM_CTR:  return HS_CAM_CTR;
    case B_WIRE:     return HS_WIRE;
    case B_GRAB:     return HS_GRAB;
    case B_MAP_TOG:  return HS_MAP;
    case B_CTRL_TOG: return HS_CTRL;
    case B_CMD_TOG:  return HS_CMD;
    default: return -1;
    }
}

Game::Rect Game::applyHudSlot(int slot, Rect r) const
{
    if (slot < 0 || slot >= HS_COUNT) return r;
    const int p = std::min(3, std::max(0, cfg_.hudPreset));
    const auto& hc = cfg_.hudPresets[p][slot];
    if (!hc.custom) return r;
    float nw = r.w * hc.scale, nh = r.h * hc.scale;
    return {hc.cx * (float)W_ - nw * 0.5f, hc.cy * (float)H_ - nh * 0.5f, nw, nh};
}

void Game::resetHudPreset(int p)
{
    if (p < 0 || p >= 4) return;
    for (int i = 0; i < HS_COUNT; i++) cfg_.hudPresets[p][i] = HudSlotCfg{};
}

void Game::layout()
{
    btns_.clear();
    float m = 12 * sc_;
    if (state_ == DRIVE && showMap_)
    {
        Rect mr = surveyMapRect();
        float bw = 112 * sc_, bh = 36 * sc_, px = mr.x + mr.w + 10 * sc_;
        if (px + bw > W_ - m) px = W_ - m - bw;
        btns_.push_back({{px, mr.y, bw, bh}, "CLOSE", B_MAP_TOG, ST_DANGER});
        char zLbl[24];
        std::snprintf(zLbl, sizeof(zLbl), "ZOOM: %.0fx", mapZoom_);
        btns_.push_back({{px, mr.y + bh + 8 * sc_, bw, bh}, mapZoom_ <= 1.05f ? "ZOOM: ALL" : zLbl, B_MAP_ZOOM, ST_ACCENT});
        btns_.push_back({{px, mr.y + (bh + 8 * sc_) * 2, bw, bh}, "RESET CAR", B_RESET, ST_HAND});
    }
    else if (state_ == DRIVE || editHudMode_)
    {
        float bs = cfg_.btnScale;
        float S = std::min(90.0f * sc_ * bs, std::min(W_ * 0.14f, H_ * 0.25f));
        float pad = 10 * sc_;

        btns_.push_back({applyHudSlot(HS_LEFT,  {m, H_ - m - S, S, S}), "<", B_LEFT, ST_DEFAULT});
        btns_.push_back({applyHudSlot(HS_RIGHT, {m + S + pad * 0.8f, H_ - m - S, S, S}), ">", B_RIGHT, ST_DEFAULT});

        float gw = S * 1.45f, gh = S * 1.65f;
        float bw = S * 1.25f, bh = S * 1.15f;
        float hw = S * 1.05f, hh = S * 0.78f;
        const Actor* act = actors_.empty() ? nullptr : &actors_[activeActor_];
        int gbMode = act ? act->sim.gearboxMode() : 0;
        btns_.push_back({applyHudSlot(HS_GAS,   {W_ - m - gw, H_ - m - gh, gw, gh}), "GAS", B_GAS, ST_GAS});
        btns_.push_back({applyHudSlot(HS_BRAKE, {W_ - m - gw - pad - bw, H_ - m - bh, bw, bh}), "BRAKE", B_BRAKE, ST_BRAKE});
        float gearY = H_ - m - bh - pad * 0.8f - S * 0.68f;
        Rect gearR = applyHudSlot(HS_GEAR, {W_ - m - gw - pad - bw, gearY, bw, S * 0.68f});
        if (gbMode == 0 || editHudMode_)
        {
            const char* gLabel = (act && act->gearMode > 0) ? "D" : ((act && act->gearMode == 0) ? "N" : "R");
            btns_.push_back({gearR, gLabel, B_GEAR, ST_GEAR});
        }
        else
        {
            float shW = (gearR.w - pad * 0.5f) * 0.5f;
            btns_.push_back({{gearR.x, gearR.y, shW, gearR.h}, "G-", B_SHIFT_DN, ST_GEAR});
            btns_.push_back({{gearR.x + shW + pad * 0.5f, gearR.y, shW, gearR.h}, "G+", B_SHIFT_UP, ST_GEAR});
        }
        btns_.push_back({applyHudSlot(HS_HAND, {W_ - m - gw - pad * 2 - bw - hw, H_ - m - hh, hw, hh}), "HAND", B_HAND, ST_HAND});
        btns_.push_back({applyHudSlot(HS_HORN, {W_ - m - gw - pad * 2 - bw - hw, H_ - m - hh * 1.88f - pad * 0.6f, hw, hh * 0.78f}), "HORN", B_HORN, ST_DEFAULT});
        if (gbMode == 2 || editHudMode_)
            btns_.push_back({applyHudSlot(HS_CLUTCH, {W_ - m - gw - pad * 3 - bw - hw * 2, H_ - m - hh, hw, hh}), "CLUTCH", B_CLUTCH, ST_ACCENT});

        // Компактные верхние пилюли
        float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, bs));
        float topW = std::max(58.0f * sc_, 76.0f * sc_ * std::min(1.1f, bs));
        btns_.push_back({applyHudSlot(HS_MENU,  {m, m, topW, topH}), "MENU", B_MENU, ST_DEFAULT});
        btns_.push_back({applyHudSlot(HS_RESET, {m + topW + pad * 0.6f, m, topW, topH}), "RESET", B_RESET, ST_DANGER});

        char camLabel[24];
        if (camMode_ == CAM_CHASE) std::snprintf(camLabel, sizeof(camLabel), "CHASE");
        else if (camMode_ == CAM_CINE)
        {
            size_t cc = act ? act->sim.cinecamCount() : 0;
            if (cc == 0) std::snprintf(camLabel, sizeof(camLabel), "HOOD");
            else if (cineIdx_ == 0) std::snprintf(camLabel, sizeof(camLabel), "1ST CAM");
            else std::snprintf(camLabel, sizeof(camLabel), "CINE %zu", cineIdx_ + 1);
        }
        else if (camMode_ == CAM_WHEEL) std::snprintf(camLabel, sizeof(camLabel), "WHEEL");
        else std::snprintf(camLabel, sizeof(camLabel), "TOP");

        float row2y = m + topH + pad * 0.55f;
        btns_.push_back({applyHudSlot(HS_CAM,     {m, row2y, topW, topH}), camLabel, B_CAM, ST_ACCENT});
        btns_.push_back({applyHudSlot(HS_CAM_CTR, {m + topW + pad * 0.6f, row2y, topW * 0.68f, topH}), "CTR", B_CAM_CTR, ST_ACCENT});
        btns_.push_back({applyHudSlot(HS_WIRE,    {m + topW * 1.68f + pad * 1.2f, row2y, topW, topH}), "WIRE", B_WIRE, ST_DEFAULT});

        float row3y = row2y + topH + pad * 0.55f;
        float r3x = m;
        if (!editHudMode_ && actors_.size() > 1)
        {
            char carLbl[24];
            std::snprintf(carLbl, sizeof(carLbl), "CAR %d/%zu", activeActor_ + 1, actors_.size());
            btns_.push_back({{r3x, row3y, topW, topH}, carLbl, B_NEXT_CAR, ST_ACCENT});
            r3x += topW + pad * 0.6f;
        }
        if (!editHudMode_)
        {
            btns_.push_back({{r3x, row3y, topW * 0.78f, topH}, "+CAR", B_ADD_CAR, ST_ACCENT});
            r3x += topW * 0.78f + pad * 0.6f;
        }
        btns_.push_back({applyHudSlot(HS_CTRL, {r3x, row3y, topW * 0.78f, topH}), "CTRL", B_CTRL_TOG, ST_GEAR});
        r3x += topW * 0.78f + pad * 0.6f;
        btns_.push_back({applyHudSlot(HS_MAP,  {r3x, row3y, topW * 0.72f, topH}), "MAP", B_MAP_TOG, ST_ACCENT});
        r3x += topW * 0.72f + pad * 0.6f;
        if (editHudMode_ || (act && !act->sim.commandPairs().empty()))
        {
            btns_.push_back({applyHudSlot(HS_CMD, {r3x, row3y, topW * 0.78f, topH}), "CMD", B_CMD_TOG, ST_HAND});
            r3x += topW * 0.78f + pad * 0.6f;
        }
        if (!editHudMode_ && net_.state() == rornet::NetClient::ST_CONNECTED)
        {
            btns_.push_back({{r3x, row3y, topW * 0.85f, topH}, "CHAT", B_CHAT_TOG, ST_ACCENT});
        }

        if (editHudMode_)
        {
            float th = 30 * sc_, tw = 86 * sc_, gap = 5 * sc_;
            float totW = tw * 5 + gap * 4;
            float tx = (W_ - totW) * 0.5f, ty = m;
            static const char* pNames[4] = {"PRESET: DEF", "PRESET: P1", "PRESET: P2", "PRESET: P3"};
            btns_.push_back({{tx, ty, tw * 1.15f, th}, pNames[cfg_.hudPreset % 4], B_HUD_PRESET, ST_ACCENT});
            tx += tw * 1.15f + gap;
            btns_.push_back({{tx, ty, tw * 0.85f, th}, "SIZE -", B_HUD_SZ_M, ST_DEFAULT});
            tx += tw * 0.85f + gap;
            btns_.push_back({{tx, ty, tw * 0.85f, th}, "SIZE +", B_HUD_SZ_P, ST_DEFAULT});
            tx += tw * 0.85f + gap;
            btns_.push_back({{tx, ty, tw * 0.9f, th}, "RESET", B_HUD_RESET, ST_DANGER});
            tx += tw * 0.9f + gap;
            btns_.push_back({{tx, ty, tw * 1.0f, th}, "SAVE", B_HUD_DONE, ST_GAS});
        }
        else if (showCtrlPanel_ && act)
        {
            float py = row3y + topH + pad * 0.65f;
            float pw = topW * 1.48f, ph = topH * 0.90f, px = m;
            auto addCtrl = [&](const std::string& lbl, int bid, int stl) {
                if (py + ph > H_ - m - S - 10 * sc_) { py = row3y + topH + pad * 0.65f; px += pw + pad * 0.5f; }
                btns_.push_back({{px, py, pw, ph}, lbl, bid, stl});
                py += ph + pad * 0.45f;
            };
            if (act->sim.hasEngine())
            {
                addCtrl(act->sim.engineContact() ? "IGN: ON" : "IGN: OFF", B_ENG_IGN, act->sim.engineContact() ? ST_GAS : ST_DANGER);
                if (act->sim.engineContact() && !act->sim.engineRunning()) addCtrl("START", B_ENG_START, ST_HAND);
                addCtrl(gbMode == 0 ? "GB: AUTO" : (gbMode == 1 ? "GB: SEMI" : "GB: MAN"), B_GB_MODE, ST_ACCENT);
            }
            {
                int hl = act->sim.headlightMode(), bl = act->sim.blinkMode();
                addCtrl(hl == 0 ? "LIGHTS: OFF" : (hl == 1 ? "LIGHTS: LOW" : "LIGHTS: HI"), B_LIGHTS, hl > 0 ? ST_HAND : ST_DEFAULT);
                addCtrl(bl == 0 ? "BLINK: OFF" : (bl == 1 ? "BLINK: L" : (bl == 2 ? "BLINK: R" : "HAZARD")), B_BLINK, bl > 0 ? ST_HAND : ST_DEFAULT);
                addCtrl(act->sim.beacons() ? "BEACON: ON" : "BEACON: OFF", B_BEACON, act->sim.beacons() ? ST_HAND : ST_DEFAULT);
            }
            if (act->sim.hasWheelDiffs() || act->sim.hasAxleDiffs())
                addCtrl(std::string("DIFF: ") + act->sim.wheelDiffName(), B_DIFF_TOG, act->sim.anyDiffLocked() ? ST_HAND : ST_DEFAULT);
            if (act->sim.hasTransferCase())
            {
                addCtrl(act->sim.transferCaseName(), B_TCASE_4WD, ST_ACCENT);
                addCtrl("HI / LO", B_TCASE_LO, ST_DEFAULT);
            }
            if (act->sim.hasHooks()) addCtrl("HOOK LOCK", B_LINK_HOOK, act->sim.anyLinkLocked() ? ST_GAS : ST_HAND);
            if (act->sim.hasTies())  addCtrl("TIE LOCK",  B_LINK_TIE,  act->sim.anyLinkLocked() ? ST_GAS : ST_HAND);
            if (act->sim.hasRopes()) addCtrl("ROPE LOCK", B_LINK_ROPE, act->sim.anyLinkLocked() ? ST_GAS : ST_HAND);
            const char* aiLbl = act->ai.mode == rorai::AI_LOOP ? "AI: LOOP" : (act->ai.mode == rorai::AI_CHASE ? "AI: CHASE" : "AI: OFF");
            addCtrl(aiLbl, B_AI_TOG, act->ai.mode != rorai::AI_OFF ? ST_GAS : ST_DEFAULT);
            addCtrl(recWaypoints_ ? "REC WP: ON" : "REC WP", B_WP_REC, recWaypoints_ ? ST_DANGER : ST_ACCENT);
            if (!waypoints_.empty()) addCtrl("CLR WP", B_WP_CLR, ST_DANGER);
            addCtrl("EDIT HUD", B_SET_HUD_EDIT, ST_ACCENT);
        }

        if (!editHudMode_ && showCmdPanel_ && act && !act->sim.commandPairs().empty())
        {
            const auto& pairs = act->sim.commandPairs();
            const int perPage = 4;
            int totalPages = ((int)pairs.size() + perPage - 1) / perPage;
            if (cmdPage_ >= totalPages) cmdPage_ = std::max(0, totalPages - 1);
            int start = cmdPage_ * perPage, end = std::min((int)pairs.size(), start + perPage);

            float cw = std::min(W_ * 0.40f, 225.0f * sc_), ch = topH * 0.88f, bsq = ch * 1.15f;
            float cx = W_ - m - cw, cy = row3y + (grabMode_ ? (topH * 1.85f) : 0.0f);
            for (int pi = start; pi < end; pi++)
            {
                const auto& cp = pairs[pi];
                float bx = cx + cw - bsq * 2 - pad * 0.4f;
                btns_.push_back({{bx, cy, bsq, ch}, "-", B_CMD_HOLD_BASE + cp.key1, ST_ACCENT});
                btns_.push_back({{bx + bsq + pad * 0.4f, cy, bsq, ch}, "+", B_CMD_HOLD_BASE + cp.key2, ST_ACCENT});
                cy += ch + pad * 0.45f;
            }
            if (totalPages > 1)
            {
                float pw2 = (cw - pad * 0.5f) * 0.5f;
                btns_.push_back({{cx, cy, pw2, ch * 0.85f}, "< PREV", B_CMD_PREV, ST_DEFAULT});
                btns_.push_back({{cx + pw2 + pad * 0.5f, cy, pw2, ch * 0.85f}, "NEXT >", B_CMD_NEXT, ST_DEFAULT});
            }
        }

        // Верхний правый блок
        float sq = topH;
        if (!editHudMode_)
        {
            btns_.push_back({{W_ - m - sq, m, sq, sq}, "+", B_ZOOMIN, ST_DEFAULT});
            btns_.push_back({{W_ - m - sq * 2 - pad * 0.5f, m, sq, sq}, "-", B_ZOOMOUT, ST_DEFAULT});
        }
        btns_.push_back({applyHudSlot(HS_GRAB, {W_ - m - topW, row2y, topW, topH}), "GRAB", B_GRAB, ST_HAND});

        if (grabMode_)
        {
            btns_.push_back({{W_ - m - topW * 2 - pad * 0.6f, row2y, topW, topH}, "PIN", B_GRAB_PIN, ST_ACCENT});
            static const char* pwrNames[] = {"PWR x1", "PWR x3", "PWR x10"};
            btns_.push_back({{W_ - m - topW, row3y, topW, topH}, pwrNames[grabPwrIdx_ % 3], B_GRAB_PWR, ST_HAND});
            float holdY = row3y + topH + pad * 0.55f;
            btns_.push_back({{m, holdY, topW * 1.4f, topH * 1.25f}, "HOLD", B_GRAB_HOLD, ST_HAND});
        }
        if (act && !act->sim.pinned_grabs.empty())
        {
            float clrX = grabMode_ ? (W_ - m - topW * 2 - pad * 0.6f) : (W_ - m - topW);
            btns_.push_back({{clrX, row3y, topW, topH}, "UNPIN", B_GRAB_CLR, ST_DANGER});
        }
    }
    else
    {
        float bh = 38 * sc_;
        float tabW = 74 * sc_;
        float tabY = 48 * sc_;
        btns_.push_back({{m, tabY, tabW, bh}, "VEHICLES", B_TAB_VEH, ST_ACCENT});
        btns_.push_back({{m + (tabW + 5 * sc_), tabY, tabW, bh}, "MAPS", B_TAB_MAPS, ST_ACCENT});
        btns_.push_back({{m + (tabW + 5 * sc_) * 2, tabY, tabW, bh}, "MULTI", B_TAB_MULTI, net_.state() == rornet::NetClient::ST_CONNECTED ? ST_GAS : ST_ACCENT});
        btns_.push_back({{m + (tabW + 5 * sc_) * 3, tabY, tabW, bh}, "REPO", B_TAB_REPO, ST_ACCENT});
        btns_.push_back({{m + (tabW + 5 * sc_) * 4, tabY, tabW, bh}, "SETTINGS", B_TAB_SET, ST_ACCENT});

        btns_.push_back({{W_ - m - 110 * sc_, m, 110 * sc_, bh}, "RESCAN", B_RESCAN, ST_DEFAULT});
        if (!storageOk) btns_.push_back({{W_ - m * 2 - 110 * sc_ - 185 * sc_, m, 185 * sc_, bh}, "ALLOW STORAGE", B_PERM, ST_HAND});
        if (!actors_.empty())
            btns_.push_back({{W_ - m - 120 * sc_, tabY, 120 * sc_, bh}, "RESUME", B_RESUME_DRV, ST_GAS});

        if (menuTab_ == TAB_VEHICLES)
        {
            float rowY = tabY + bh + 10 * sc_;
            const char* smLbl = spawnMode_ == SP_REPLACE ? "MODE: REPLACE"
                              : (spawnMode_ == SP_ADD ? "MODE: + ADD CAR"
                              : (spawnMode_ == SP_AI_LOOP ? "MODE: + AI LOOP" : "MODE: + AI CHASE"));
            btns_.push_back({{m, rowY, 200 * sc_, 34 * sc_}, smLbl, B_SPAWN_MODE, ST_ACCENT});
            if (!actors_.empty())
                btns_.push_back({{m + 210 * sc_, rowY, 130 * sc_, 34 * sc_}, "CLEAR CARS", B_CLEAR_CARS, ST_DANGER});
        }
        else if (menuTab_ == TAB_REPO)
        {
            float rowY = tabY + bh + 10 * sc_;
            if (repo_.inDetail())
            {
                btns_.push_back({{m, rowY, 96 * sc_, 34 * sc_}, "< BACK", B_REPO_BACK, ST_DEFAULT});
                float listTop = 136 * sc_, fy = listTop + 110 * sc_;
                for (size_t fi = 0; fi < repo_.files_.size() && fi < 6; fi++)
                {
                    if (fy + 38 * sc_ > H_ - 72 * sc_) break;
                    const auto& rf = repo_.files_[fi];
                    btns_.push_back({{W_ - m - 128 * sc_, fy, 120 * sc_, 32 * sc_},
                                     repo_.downloading() ? "BUSY" : (rf.installed ? "REINSTALL" : "INSTALL"),
                                     B_REPO_DL_BASE + (int)fi, rf.installed ? ST_ACCENT : ST_GAS});
                    fy += 42 * sc_;
                }
            }
            else
            {
                float x0 = m;
                float catW = 148 * sc_, srtW = 112 * sc_, refW = 92 * sc_;
                btns_.push_back({{x0, rowY, catW, 34 * sc_}, fit(repo_.categoryLabel(), catW - 10 * sc_, 1.3f * sc_), B_REPO_CAT, ST_ACCENT});
                x0 += catW + 6 * sc_;
                btns_.push_back({{x0, rowY, srtW, 34 * sc_}, repo_.sortLabel(), B_REPO_SORT, ST_DEFAULT});
                x0 += srtW + 6 * sc_;
                float srchW = std::max(100 * sc_, W_ - m - refW - 6 * sc_ - x0 - (repo_.search_.empty() ? 0.0f : 38 * sc_));
                repoSearchRect_ = {x0, rowY, srchW, 34 * sc_};
                x0 += srchW + 6 * sc_;
                if (!repo_.search_.empty())
                {
                    btns_.push_back({{x0, rowY, 32 * sc_, 34 * sc_}, "X", B_REPO_CLR, ST_DANGER});
                    x0 += 38 * sc_;
                }
                btns_.push_back({{W_ - m - refW, rowY, refW, 34 * sc_}, "REFRESH", B_REPO_REF, ST_GEAR});

            }
        }
        else if (menuTab_ == TAB_MULTI)
        {
            float rowY = tabY + bh + 10 * sc_, sbW = 92 * sc_;
            btns_.push_back({{m, rowY, sbW, 34 * sc_}, "SERVERS", B_MP_SUB_SRV, mpSubTab_ == 0 ? ST_GEAR : ST_DEFAULT});
            btns_.push_back({{m + sbW + 6 * sc_, rowY, sbW, 34 * sc_}, "DIRECT", B_MP_SUB_DIR, mpSubTab_ == 1 ? ST_GEAR : ST_DEFAULT});
            btns_.push_back({{m + (sbW + 6 * sc_) * 2, rowY, sbW, 34 * sc_}, "PROFILE", B_MP_SUB_PROF, mpSubTab_ == 2 ? ST_GEAR : ST_DEFAULT});
            if (net_.state() != rornet::NetClient::ST_OFFLINE)
                btns_.push_back({{W_ - m - 122 * sc_, rowY, 122 * sc_, 34 * sc_}, "DISCONNECT", B_MP_DISC, ST_DANGER});
            else if (mpSubTab_ == 0)
                btns_.push_back({{W_ - m - 102 * sc_, rowY, 102 * sc_, 34 * sc_}, "REFRESH", B_MP_REF, ST_ACCENT});

            float listTop = 136 * sc_;
            if (mpSubTab_ == 1)
            {
                float rw = 160 * sc_, rh = 30 * sc_, rx = W_ - m - rw - 10 * sc_;
                btns_.push_back({{rx, listTop + 2 * sc_, rw, rh}, "EDIT HOST", B_MP_ED_HOST, ST_ACCENT});
                btns_.push_back({{rx, listTop + 40 * sc_, rw, rh}, "EDIT PORT", B_MP_ED_PORT, ST_ACCENT});
                btns_.push_back({{rx, listTop + 78 * sc_, rw, rh}, "EDIT PASS", B_MP_ED_PASS, ST_ACCENT});
                if (net_.state() == rornet::NetClient::ST_OFFLINE)
                    btns_.push_back({{m, listTop + 120 * sc_, 165 * sc_, 36 * sc_}, "JOIN SERVER", B_MP_JOIN, ST_GAS});
            }
            else if (mpSubTab_ == 2)
            {
                float rw = 160 * sc_, rh = 30 * sc_, rx = W_ - m - rw - 10 * sc_;
                btns_.push_back({{rx, listTop + 2 * sc_, rw, rh}, "EDIT NICK", B_MP_ED_USER, ST_ACCENT});
                btns_.push_back({{rx, listTop + 40 * sc_, rw, rh}, "EDIT TOKEN", B_MP_ED_TOK, ST_ACCENT});
                btns_.push_back({{rx, listTop + 78 * sc_, rw, rh}, cfg_.mpCollisions ? "ON" : "OFF", B_MP_COL, ST_ACCENT});
            }
        }
        else if (menuTab_ == TAB_SETTINGS)
        {
            float listTop = tabY + bh + 12 * sc_, listBottom = H_ - 72 * sc_, rowH = 34 * sc_;
            if (showBindsMenu_)
            {
                btns_.push_back({{m, listTop, 96 * sc_, 32 * sc_}, "< BACK", B_BIND_BACK, ST_DEFAULT});
                btns_.push_back({{W_ - m - 140 * sc_, listTop, 140 * sc_, 32 * sc_}, "DEFAULTS", B_BIND_DEF, ST_DANGER});
                float bTop = listTop + 38 * sc_;
                float maxScroll = std::max(0.0f, (float)KA_COUNT * rowH - std::max(1.0f, listBottom - bTop));
                scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
                float kw = 110 * sc_, kh = 26 * sc_;
                for (int i = 0; i < KA_COUNT; i++)
                {
                    float y = bTop + (float)i * rowH - scroll_;
                    if (y < bTop - 1.0f || y + (rowH - 4 * sc_) > listBottom + 1.0f) continue;
                    bool cap = (captureBindIdx_ == i);
                    btns_.push_back({{W_ - m - kw - 12 * sc_, y + 2.0f * sc_, kw, kh},
                                     cap ? "PRESS KEY..." : KeyCodeName(cfg_.keyBinds[i]), B_BIND_ROW_BASE + i, cap ? ST_HAND : ST_ACCENT});
                }
            }
            else
            {
                float maxScroll = std::max(0.0f, (17 * rowH + 64 * sc_) - (listBottom - listTop));
                scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
                float bw = 44 * sc_, bh2 = 25 * sc_, rx = W_ - m - bw * 2 - 12 * sc_;
                auto addPair = [&](int idx, int idM, int idP) {
                    float y = listTop + (float)idx * rowH - scroll_;
                    if (y < listTop - 1.0f || y + (rowH - 4 * sc_) > listBottom + 1.0f) return;
                    btns_.push_back({{rx, y + 2.5f * sc_, bw, bh2}, "-", idM, ST_DEFAULT});
                    btns_.push_back({{rx + bw + 8 * sc_, y + 2.5f * sc_, bw, bh2}, "+", idP, ST_DEFAULT});
                };
                auto addToggle = [&](int idx, int id, const char* lbl) {
                    float y = listTop + (float)idx * rowH - scroll_;
                    if (y < listTop - 1.0f || y + (rowH - 4 * sc_) > listBottom + 1.0f) return;
                    btns_.push_back({{rx, y + 2.5f * sc_, bw * 2 + 8 * sc_, bh2}, lbl, id, ST_ACCENT});
                };
                addPair(0, B_SET_SZ_M, B_SET_SZ_P);
                addPair(1, B_SET_OP_M, B_SET_OP_P);
                addPair(2, B_SET_FOV_M, B_SET_FOV_P);
                addPair(3, B_SET_FPS_M, B_SET_FPS_P);
                addToggle(4, B_SET_TOD, cfg_.timeOfDay == 0 ? "DAY" : (cfg_.timeOfDay == 1 ? "DUSK" : "NIGHT"));
                addToggle(5, B_SET_INV_X, cfg_.camInvertX ? "INVERTED" : "NORMAL");
                addToggle(6, B_SET_INV_Y, cfg_.camInvertY ? "INVERTED" : "NORMAL");
                addToggle(7, B_SET_STEER, cfg_.steerMode == 0 ? "DIRECT" : (cfg_.steerMode == 1 ? "ROR SPD" : "PHYS FFB"));
                addToggle(8, B_SET_SLOWMO, cfg_.autoSlowMo ? "ON" : "OFF");
                addToggle(9, B_SET_OBS, cfg_.enableCourse ? "ON" : "OFF");
                addToggle(10, B_SET_DRAG, cfg_.rorDrag ? "ROR" : "AREA");
                addToggle(11, B_SET_THEME, cfg_.vividTheme ? "VIVID" : "CALM");
                addToggle(12, B_SET_SOUND, cfg_.enableSound ? "ON" : "MUTED");
                addToggle(13, B_SET_ENG_SPAWN, cfg_.spawnEngineOn ? "ON" : "OFF");
                addToggle(14, B_SET_KBD, cfg_.enableKeyboard ? "ON" : "OFF");
                addToggle(15, B_SET_BINDS, "VIEW / EDIT");
                addToggle(16, B_SET_HUD_EDIT, "CUSTOMIZE");
            }
        }
    }
}

void Game::buttonPressed(int id)
{
    switch (id)
    {
    case B_GEAR:
        if (!actors_.empty())
        {
            int& gm = actors_[activeActor_].gearMode;
            gm = (gm == 1) ? 0 : (gm == 0 ? -1 : 1);
        }
        break;
    case B_CAM:
        if (camMode_ == CAM_CINE && !actors_.empty() && cineIdx_ + 1 < actors_[activeActor_].sim.cinecamCount())
        {
            cineIdx_++;
        }
        else
        {
            camMode_ = (camMode_ + 1) % CAM_COUNT;
            cineIdx_ = 0;
        }
        camYaw_ = 0.0f;
        camPitch_ = (camMode_ == CAM_CHASE) ? 0.35f : (camMode_ == CAM_CINE ? -0.05f : 0.0f);
        break;
    case B_WIRE:
        showWire_ = !showWire_;
        break;
    case B_MAP_TOG:
        showMap_ = !showMap_;
        if (showMap_ && !actors_.empty())
        {
            mini::Stats st = actors_[activeActor_].sim.stats();
            mapCenterX_ = st.com_x; mapCenterZ_ = st.com_z;
        }
        break;
    case B_MAP_ZOOM:
        if (mapZoom_ < 1.5f) mapZoom_ = 2.0f;
        else if (mapZoom_ < 3.5f) mapZoom_ = 4.0f;
        else mapZoom_ = 1.0f;
        if (!actors_.empty())
        {
            mini::Stats st = actors_[activeActor_].sim.stats();
            mapCenterX_ = st.com_x; mapCenterZ_ = st.com_z;
        }
        break;
    case B_NEXT_CAR:
        if (actors_.size() > 1)
        {
            grabNode_ = -1; holdGrab_ = false; grabTouchId_ = -1;
            actors_[activeActor_].sim.active_grab.node = -1;
            activeActor_ = (activeActor_ + 1) % (int)actors_.size();
            cineIdx_ = 0;
            float fx, fz; actors_[activeActor_].sim.forward(fx, fz);
            chaseYaw_ = std::atan2(fz, fx);
        }
        break;
    case B_ADD_CAR:
        grabNode_ = -1; holdGrab_ = false; grabTouchId_ = -1;
        if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        spawnMode_ = SP_ADD;
        menuTab_ = TAB_VEHICLES;
        scroll_ = 0;
        state_ = MENU;
        break;
    case B_GRAB:
        grabMode_ = !grabMode_;
        if (grabMode_)
        {
            cursorX_ = W_ * 0.5f; cursorY_ = H_ * 0.45f;
            grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
        }
        else
        {
            grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
            if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        }
        break;
    case B_GRAB_PIN:
        if (!actors_.empty())
        {
            Actor& act = actors_[activeActor_];
            if (grabNode_ >= 0)
            {
                mini::GrabPin pin{grabNode_, cursorToWorld(cursorX_, cursorY_, grabDist_), grabPowerVal()};
                act.sim.pinned_grabs.push_back(pin);
                grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
                act.sim.active_grab.node = -1;
            }
            else if (hoverNode_ >= 0 && hoverNode_ < (int)act.sim.nodeCount())
            {
                mini::GrabPin pin{hoverNode_, act.sim.nodes()[hoverNode_].pos, grabPowerVal()};
                act.sim.pinned_grabs.push_back(pin);
            }
        }
        break;
    case B_GRAB_CLR:
        if (!actors_.empty()) actors_[activeActor_].sim.pinned_grabs.clear();
        break;
    case B_GRAB_PWR:
        grabPwrIdx_ = (grabPwrIdx_ + 1) % 3;
        break;
    case B_MENU: activeInputReq_ = 0;
        scroll_ = 0; grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
        if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        state_ = MENU;
        break;
    case B_RESUME_DRV:
        if (!actors_.empty() && !mapLoading_.load() && !mapUploading_) state_ = DRIVE;
        break;
    case B_RESET:
        if (!actors_.empty())
        {
            std::vector<mini::RigSim*> sims;
            for (auto& a : actors_) sims.push_back(&a.sim);
            mini::ClearLinksToActor(sims, activeActor_);
            Actor& act = actors_[activeActor_];
            float sx = terrain_.loaded ? terrain_.startX : (float)activeActor_ * 3.8f;
            float sz = terrain_.loaded ? terrain_.startZ : 0.0f;
            act.sim.course = cfg_.enableCourse;
            act.sim.drag_mode = cfg_.rorDrag ? mini::RigSim::DRAG_ROR : mini::RigSim::DRAG_AREA;
            act.sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
            act.sim.init(act.model, terrain_.loaded ? &terrain_.field : nullptr, sx, sz, cfg_.spawnEngineOn);
            act.unstable = false; accum_ = 0;
            act.prevGear = act.sim.gear();
            act.starterTimer = cfg_.spawnEngineOn ? 0.55f : 0.0f;
            grabNode_ = -1; hoverNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
        }
        break;
    case B_ZOOMIN:
        if (grabMode_ && grabNode_ >= 0) grabDist_ = std::max(1.5f, grabDist_ - 1.2f);
        else if (camMode_ == CAM_CINE) { cfg_.fov1stDeg = std::max(35.0f, cfg_.fov1stDeg - 5.0f); saveSettings(); }
        else camDist_ = std::max(3.0f, camDist_ * 0.8f);
        break;
    case B_ZOOMOUT:
        if (grabMode_ && grabNode_ >= 0) grabDist_ = std::min(60.0f, grabDist_ + 1.2f);
        else if (camMode_ == CAM_CINE) { cfg_.fov1stDeg = std::min(95.0f, cfg_.fov1stDeg + 5.0f); saveSettings(); }
        else camDist_ = std::min(40.0f, camDist_ * 1.25f);
        break;
    case B_RESCAN: rescan(); break;
    case B_PERM: if (requestStorage) requestStorage(); break;

    case B_TAB_VEH:   activeInputReq_ = 0; menuTab_ = TAB_VEHICLES; showBindsMenu_ = false; captureBindIdx_ = -1; scroll_ = 0; break;
    case B_TAB_MAPS:  activeInputReq_ = 0; menuTab_ = TAB_MAPS; showBindsMenu_ = false; captureBindIdx_ = -1; scroll_ = 0; break;
    case B_TAB_MULTI: activeInputReq_ = 0; 
        menuTab_ = TAB_MULTI; showBindsMenu_ = false; captureBindIdx_ = -1; scroll_ = 0;
        if (net_.servers_.empty() && !net_.listBusy()) net_.refreshServers();
        break;
    case B_TAB_REPO:
        menuTab_ = TAB_REPO; showBindsMenu_ = false; captureBindIdx_ = -1; scroll_ = 0;
        if (!repo_.loaded() && !repo_.busy()) repo_.refreshList();
        break;
    case B_TAB_SET:   activeInputReq_ = 0; menuTab_ = TAB_SETTINGS; captureBindIdx_ = -1; scroll_ = 0; break;
    case B_MP_SUB_SRV: mpSubTab_ = 0; scroll_ = 0; break;
    case B_MP_SUB_DIR: mpSubTab_ = 1; scroll_ = 0; break;
    case B_MP_SUB_PROF: mpSubTab_ = 2; scroll_ = 0; break;
    case B_MP_REF: net_.refreshServers(); scroll_ = 0; break;
    case B_MP_JOIN:
        activeInputReq_ = 0; saveSettings();
        net_.connectTo(cfg_.mpHost, cfg_.mpPort, cfg_.mpUser, cfg_.mpPass, cfg_.mpToken);
        break;
    case B_MP_DISC:
        net_.disconnect();
        for (int i = (int)actors_.size() - 1; i >= 0; i--)
        {
            if (actors_[i].isRemote) { clearActorAssets(actors_[i]); actors_.erase(actors_.begin() + i); }
            else actors_[i].netStreamId = 0;
        }
        activeActor_ = std::max(0, std::min(activeActor_, (int)actors_.size() - 1));
        rebuildPairCaches();
        break;
    case B_MP_ED_HOST: activeInputReq_ = 1; inputFocusNonce_++; break;
    case B_MP_ED_PORT: activeInputReq_ = 2; inputFocusNonce_++; break;
    case B_MP_ED_PASS: activeInputReq_ = 3; inputFocusNonce_++; break;
    case B_MP_ED_USER: activeInputReq_ = 4; inputFocusNonce_++; break;
    case B_MP_ED_TOK:  activeInputReq_ = 5; inputFocusNonce_++; break;
    case B_MP_COL: cfg_.mpCollisions = !cfg_.mpCollisions; saveSettings(); break;
    case B_CHAT_TOG: chatTimer_ = 8.0f; activeInputReq_ = 7; inputFocusNonce_++; break;
    case B_SPAWN_MODE: spawnMode_ = (spawnMode_ + 1) % 4; break;
    case B_REPO_REF: repo_.closeDetail(); repo_.refreshList(); scroll_ = 0; break;
    case B_REPO_CAT: repo_.cycleCategory(); scroll_ = 0; break;
    case B_REPO_SORT: repo_.cycleSort(); scroll_ = 0; break;
    case B_REPO_CLR: repo_.search_.clear(); repo_.applyFilterAndSort(); scroll_ = 0; repoSearchRev_++; break;
    case B_REPO_BACK: repo_.closeDetail(); scroll_ = 0; break;
    case B_AI_TOG:
        if (!actors_.empty())
        {
            Actor& act = actors_[activeActor_];
            if (act.ai.mode == rorai::AI_OFF)
            {
                if (waypoints_.empty())
                {
                    float fx = -1, fz = 0; act.sim.forward(fx, fz);
                    mini::Stats st = act.sim.stats();
                    waypoints_ = rorai::MakeDefaultLoop(st.com_x, st.com_z, fx, fz);
                }
                act.ai.reset(rorai::AI_LOOP, 45.0f);
            }
            else if (act.ai.mode == rorai::AI_LOOP) act.ai.reset(rorai::AI_CHASE, 55.0f);
            else act.ai.reset(rorai::AI_OFF, 45.0f);
        }
        break;
    case B_WP_REC:
        recWaypoints_ = !recWaypoints_;
        if (recWaypoints_) { hasLastWp_ = false; }
        else saveMapWaypoints();
        break;
    case B_WP_CLR:
        waypoints_.clear();
        hasLastWp_ = false;
        break;
    case B_CLEAR_CARS:
        if (!mapLoading_.load() && !mapUploading_) pendingClearCars_ = true;
        break;
    case B_SET_SZ_M: cfg_.btnScale = std::max(0.6f, cfg_.btnScale - 0.1f); saveSettings(); break;
    case B_SET_SZ_P: cfg_.btnScale = std::min(1.4f, cfg_.btnScale + 0.1f); saveSettings(); break;
    case B_SET_OP_M: cfg_.btnOpacity = std::max(0.2f, cfg_.btnOpacity - 0.1f); saveSettings(); break;
    case B_SET_OP_P: cfg_.btnOpacity = std::min(1.0f, cfg_.btnOpacity + 0.1f); saveSettings(); break;
    case B_SET_FOV_M: cfg_.fov1stDeg = std::max(35.0f, cfg_.fov1stDeg - 5.0f); saveSettings(); break;
    case B_SET_FOV_P: cfg_.fov1stDeg = std::min(95.0f, cfg_.fov1stDeg + 5.0f); saveSettings(); break;
    case B_SET_FPS_M:
        if (cfg_.fpsLimit == 0) cfg_.fpsLimit = 120;
        else if (cfg_.fpsLimit > 90) cfg_.fpsLimit = 90;
        else if (cfg_.fpsLimit > 60) cfg_.fpsLimit = 60;
        else cfg_.fpsLimit = 30;
        saveSettings();
        break;
    case B_SET_FPS_P:
        if (cfg_.fpsLimit == 0) cfg_.fpsLimit = 0;
        else if (cfg_.fpsLimit < 60) cfg_.fpsLimit = 60;
        else if (cfg_.fpsLimit < 90) cfg_.fpsLimit = 90;
        else if (cfg_.fpsLimit < 120) cfg_.fpsLimit = 120;
        else cfg_.fpsLimit = 0;
        saveSettings();
        break;
    case B_SET_OBS: cfg_.enableCourse = !cfg_.enableCourse; saveSettings(); break;
    case B_SET_DRAG: cfg_.rorDrag = !cfg_.rorDrag; saveSettings(); break;
    case B_SET_THEME: cfg_.vividTheme = !cfg_.vividTheme; saveSettings(); break;
    case B_SET_SOUND: cfg_.enableSound = !cfg_.enableSound; sound_.setEnabled(cfg_.enableSound); saveSettings(); break;
    case B_SET_TOD: cfg_.timeOfDay = (cfg_.timeOfDay + 1) % 3; saveSettings(); break;
    case B_CAM_CTR:
        camYaw_ = 0.0f;
        camPitch_ = (camMode_ == CAM_CHASE) ? 0.35f : (camMode_ == CAM_CINE ? -0.05f : 0.0f);
        if (!actors_.empty()) { float fx = 1, fz = 0; actors_[activeActor_].sim.forward(fx, fz); chaseYaw_ = std::atan2(fz, fx); }
        break;
    case B_SET_INV_X: cfg_.camInvertX = !cfg_.camInvertX; saveSettings(); break;
    case B_SET_INV_Y: cfg_.camInvertY = !cfg_.camInvertY; saveSettings(); break;
    case B_SET_STEER:
        cfg_.steerMode = (cfg_.steerMode + 1) % 3;
        for (Actor& a : actors_) a.sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
        saveSettings();
        break;
    case B_SET_SLOWMO: cfg_.autoSlowMo = !cfg_.autoSlowMo; saveSettings(); break;
    case B_SET_HUD_EDIT:
        editHudFromMenu_ = (state_ == MENU);
        editHudMode_ = true;
        showCtrlPanel_ = false;
        showCmdPanel_ = false;
        editHudSel_ = HS_GAS;
        if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
        break;
    case B_HUD_PRESET:
        cfg_.hudPreset = (cfg_.hudPreset + 1) % 4;
        saveSettings();
        break;
    case B_HUD_SZ_M:
    case B_HUD_SZ_P:
        if (editHudSel_ >= 0 && editHudSel_ < HS_COUNT)
        {
            if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
            int p = cfg_.hudPreset;
            auto& hc = cfg_.hudPresets[p][editHudSel_];
            if (!hc.custom)
            {
                for (const Btn& bt : btns_)
                {
                    if (btnIdToHudSlot(bt.id) == editHudSel_)
                    {
                        hc.cx = (bt.r.x + bt.r.w * 0.5f) / (float)W_;
                        hc.cy = (bt.r.y + bt.r.h * 0.5f) / (float)H_;
                        hc.scale = 1.0f; hc.custom = true; break;
                    }
                }
            }
            if (hc.custom)
                hc.scale = std::min(2.2f, std::max(0.45f, hc.scale + (id == B_HUD_SZ_P ? 0.1f : -0.1f)));
        }
        break;
    case B_HUD_RESET:
        resetHudPreset(cfg_.hudPreset);
        saveSettings();
        break;
    case B_HUD_DONE:
        editHudMode_ = false;
        saveSettings();
        if (editHudFromMenu_) state_ = MENU;
        break;
    case B_SET_ENG_SPAWN: cfg_.spawnEngineOn = !cfg_.spawnEngineOn; saveSettings(); break;
    case B_SET_KBD: cfg_.enableKeyboard = !cfg_.enableKeyboard; std::memset(keys_, 0, sizeof(keys_)); saveSettings(); break;
    case B_SET_BINDS: showBindsMenu_ = true; captureBindIdx_ = -1; scroll_ = 0; break;
    case B_BIND_BACK: showBindsMenu_ = false; captureBindIdx_ = -1; scroll_ = 0; break;
    case B_BIND_DEF: cfg_.resetBinds(); captureBindIdx_ = -1; saveSettings(); break;
    case B_LIGHTS: if (!actors_.empty()) actors_[activeActor_].sim.toggleHeadlights(); break;
    case B_BLINK:  if (!actors_.empty()) actors_[activeActor_].sim.cycleBlink(); break;
    case B_BEACON: if (!actors_.empty()) actors_[activeActor_].sim.toggleBeacons(); break;
    case B_CTRL_TOG: showCtrlPanel_ = !showCtrlPanel_; break;
    case B_CMD_TOG: showCmdPanel_ = !showCmdPanel_; cmdPage_ = 0; break;
    case B_CMD_PREV: if (cmdPage_ > 0) cmdPage_--; break;
    case B_CMD_NEXT: cmdPage_++; break;
    case B_ENG_IGN: if (!actors_.empty()) actors_[activeActor_].sim.toggleContact(); break;
    case B_GB_MODE:
        if (!actors_.empty())
        {
            actors_[activeActor_].sim.toggleGearboxMode();
            int g = actors_[activeActor_].sim.gear();
            actors_[activeActor_].gearMode = (g < 0 ? -1 : (g == 0 ? 0 : 1));
        }
        break;
    case B_SHIFT_UP: if (!actors_.empty()) actors_[activeActor_].sim.shift(1); break;
    case B_SHIFT_DN: if (!actors_.empty()) actors_[activeActor_].sim.shift(-1); break;
    case B_DIFF_TOG:
        if (!actors_.empty()) { actors_[activeActor_].sim.toggleWheelDiffMode(); actors_[activeActor_].sim.toggleAxleDiffMode(); }
        break;
    case B_TCASE_4WD: if (!actors_.empty()) actors_[activeActor_].sim.toggleTransferCaseMode(); break;
    case B_TCASE_LO:  if (!actors_.empty()) actors_[activeActor_].sim.toggleTransferCaseRatio(); break;
    case B_LINK_HOOK:
        if (!actors_.empty()) { std::vector<mini::RigSim*> s; for (auto& a : actors_) s.push_back(&a.sim); mini::ToggleHooks(s, activeActor_); }
        break;
    case B_LINK_TIE:
        if (!actors_.empty()) { std::vector<mini::RigSim*> s; for (auto& a : actors_) s.push_back(&a.sim); mini::ToggleTies(s, activeActor_); }
        break;
    case B_LINK_ROPE:
        if (!actors_.empty()) { std::vector<mini::RigSim*> s; for (auto& a : actors_) s.push_back(&a.sim); mini::ToggleRopes(s, activeActor_); }
        break;
    default:
        if (id >= B_REPO_DL_BASE && id < B_REPO_DL_BASE + 20)
        {
            int fi = id - B_REPO_DL_BASE;
            bool isMap = repo_.isSelectedTerrain();
            std::string dstDir;
            if (storageOk || dirs_.size() < 3)
                dstDir = (isMap && dirs_.size() >= 2) ? dirs_[1] : (dirs_.empty() ? "/sdcard/RoR-Android/mods" : dirs_[0]);
            else
                dstDir = (isMap && dirs_.size() >= 4) ? dirs_[3] : dirs_[2];
            repo_.startDownload(fi, dstDir);
        }
        else if (id >= B_BIND_ROW_BASE && id < B_BIND_ROW_BASE + KA_COUNT)
        {
            int bi = id - B_BIND_ROW_BASE;
            captureBindIdx_ = (captureBindIdx_ == bi) ? -1 : bi;
        }
        break;
    }
}



void Game::enqueueTextInput(int reqId, bool submit, const std::string& text)
{
    std::lock_guard<std::mutex> lk(textInputMtx_);
    pendingTextInputs_.push_back({reqId, submit, text});
}

TextBarSpec Game::textBarSpec() const
{
    TextBarSpec sp;
    if (editHudMode_ || mapLoading_.load() || mapUploading_) return sp;

    if (activeInputReq_ >= 1 && activeInputReq_ <= 7 && activeInputReq_ != 6)
    {
        float m = 12 * sc_;
        sp.visible = true;
        sp.x = (int)m;
        sp.y = (int)m;
        sp.w = std::max(220, (int)(W_ - 2 * m));
        sp.h = std::max(44, (int)(40 * sc_));
        sp.reqId = activeInputReq_;
        sp.textRev = inputFocusNonce_;
        sp.focusNow = (inputFocusNonce_ != 0);
        sp.showButtons = true;
        if (activeInputReq_ == 1)      { sp.hint = "Server Host / IP"; sp.text = cfg_.mpHost; }
        else if (activeInputReq_ == 2) { sp.hint = "Server Port"; sp.text = mpPortStr_; sp.numeric = true; }
        else if (activeInputReq_ == 3) { sp.hint = "Server Password"; sp.text = cfg_.mpPass; sp.isPassword = true; }
        else if (activeInputReq_ == 4) { sp.hint = "Player Nickname"; sp.text = cfg_.mpUser; }
        else if (activeInputReq_ == 5) { sp.hint = "RoR User Token"; sp.text = cfg_.mpToken; sp.isPassword = true; }
        else if (activeInputReq_ == 7) { sp.hint = "Type chat message..."; sp.text = ""; }
        return sp;
    }

    if (state_ == MENU && menuTab_ == TAB_REPO && !repo_.inDetail() && repoSearchRect_.w > 40.0f)
    {
        sp.visible = true;
        sp.x = (int)repoSearchRect_.x;
        sp.y = (int)repoSearchRect_.y;
        sp.w = (int)repoSearchRect_.w;
        sp.h = std::max(38, (int)repoSearchRect_.h);
        sp.reqId = 6;
        sp.hint = "Search mods (type here)...";
        sp.text = repo_.search_;
        sp.textRev = repoSearchRev_;
        sp.focusNow = false;
        sp.showButtons = false;
        return sp;
    }
    return sp;
}

void Game::keyEvent(int kc, bool down)
{
    if (captureBindIdx_ >= 0 && captureBindIdx_ < KA_COUNT)
    {
        if (down && kc > 0 && kc < 256) { cfg_.keyBinds[captureBindIdx_] = kc; captureBindIdx_ = -1; saveSettings(); }
        return;
    }
    if (!cfg_.enableKeyboard) return;
    if (kc >= 0 && kc < 256) keys_[kc] = down;
    if (!down || !inDrive() || actors_.empty()) return;
    auto isFree = [&](int code) { for (int i = 0; i < KA_COUNT; i++) if (cfg_.keyBinds[i] == code) return false; return true; };
    const int* kb = cfg_.keyBinds;
    if (kc == kb[KA_IGNITION]) buttonPressed(B_ENG_IGN);
    else if (kc == kb[KA_PARKBRAKE]) handbrakeToggle_ = !handbrakeToggle_;
    else if (kc == kb[KA_GEAR_MODE]) buttonPressed(B_GB_MODE);
    else if (kc == kb[KA_SHIFT_DN]) { if (actors_[activeActor_].sim.gearboxMode() == 0) actors_[activeActor_].gearMode = std::max(-1, actors_[activeActor_].gearMode - 1); else buttonPressed(B_SHIFT_DN); }
    else if (kc == kb[KA_SHIFT_UP] || (kc == 33 && isFree(33))) { if (actors_[activeActor_].sim.gearboxMode() == 0) actors_[activeActor_].gearMode = std::min(1, actors_[activeActor_].gearMode + 1); else buttonPressed(B_SHIFT_UP); }
    else if (kc == kb[KA_LIGHTS]) buttonPressed(B_LIGHTS);
    else if (kc == kb[KA_BLINK_L]) actors_[activeActor_].sim.toggleBlink(1);
    else if (kc == kb[KA_BLINK_R]) actors_[activeActor_].sim.toggleBlink(2);
    else if (kc == kb[KA_BLINK_HZ]) actors_[activeActor_].sim.toggleBlink(3);
    else if (kc == kb[KA_BEACON]) buttonPressed(B_BEACON);
    else if (kc == kb[KA_CAM]) buttonPressed(B_CAM);
    else if (kc == kb[KA_CAM_CTR]) buttonPressed(B_CAM_CTR);
    else if (kc == kb[KA_NEXT_CAR] || (kc == 61 && isFree(61))) buttonPressed(B_NEXT_CAR);
    else if (kc == kb[KA_WIRE]) buttonPressed(B_WIRE);
    else if (kc == kb[KA_RESET]) buttonPressed(B_RESET);
    else if (kc == kb[KA_GRAB]) buttonPressed(B_GRAB);
    else if (kc == kb[KA_MAP]) buttonPressed(B_MAP_TOG);
    else if (kc == kb[KA_DIFF]) buttonPressed(B_DIFF_TOG);
    else if (kc == kb[KA_TCASE]) buttonPressed(B_TCASE_4WD);
    else if (kc == kb[KA_LINK]) { buttonPressed(B_LINK_HOOK); buttonPressed(B_LINK_TIE); buttonPressed(B_LINK_ROPE); }
    else if (kc == 70 && isFree(70)) buttonPressed(B_ZOOMIN);
    else if (kc == 69 && isFree(69)) buttonPressed(B_ZOOMOUT);
}

void Game::touch(int id, int action, float x, float y)
{
    if (action == TOUCH_DOWN)
    {
        Touch t{x, y, x, y, 0, false, 0};
        if (editHudMode_)
        {
            for (const Btn& b : btns_)
            {
                if (!b.r.hit(x, y)) continue;
                if (b.id == B_HUD_PRESET || b.id == B_HUD_SZ_M || b.id == B_HUD_SZ_P ||
                    b.id == B_HUD_RESET || b.id == B_HUD_DONE)
                { t.owner = 1; t.btn = b.id; break; }
                int sl = btnIdToHudSlot(b.id);
                if (sl >= 0)
                {
                    t.owner = 7; t.btn = b.id;
                    editHudSel_ = sl;
                    editHudOffX_ = (b.r.x + b.r.w * 0.5f) - x;
                    editHudOffY_ = (b.r.y + b.r.h * 0.5f) - y;
                    if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
                    auto& hc = cfg_.hudPresets[cfg_.hudPreset][sl];
                    if (!hc.custom)
                    {
                        hc.cx = (b.r.x + b.r.w * 0.5f) / (float)W_;
                        hc.cy = (b.r.y + b.r.h * 0.5f) / (float)H_;
                        hc.scale = 1.0f;
                        hc.custom = true;
                    }
                    break;
                }
            }
            touches_[id] = t;
            if (t.owner == 1) buttonPressed(t.btn);
            return;
        }
        for (const Btn& b : btns_)
            if (b.r.hit(x, y)) { t.owner = 1; t.btn = b.id; break; }
        if (t.owner == 0)
        {
            if (state_ == MENU) t.owner = 3;
            else if (state_ == DRIVE && showMap_)
            {
                if (surveyMapRect().hit(x, y)) t.owner = 6;
            }
            else if (grabMode_ && !actors_.empty())
            {
                float sx, sy, dist;
                int hitN = pickNode(actors_[activeActor_], x, y, 36.0f * sc_, sx, sy, dist);
                if (hitN >= 0 && !holdGrab_)
                {
                    t.owner = 4;
                    cursorX_ = x; cursorY_ = y;
                    grabNode_ = hitN;
                    grabDist_ = dist;
                    grabTouchId_ = id;
                }
                else t.owner = 5;
            }
            else t.owner = 2;
        }
        touches_[id] = t;
        if (t.owner == 1)
        {
            if (t.btn == B_GRAB_HOLD)
            {
                holdGrab_ = true;
                if (grabNode_ < 0 && hoverNode_ >= 0)
                {
                    grabNode_ = hoverNode_;
                    grabDist_ = hoverDist_;
                    cursorX_ = hoverSX_;
                    cursorY_ = hoverSY_;
                }
            }
            else if (t.btn != B_GAS && t.btn != B_BRAKE && t.btn != B_HAND && t.btn != B_LEFT && t.btn != B_RIGHT &&
                     t.btn != B_HORN && t.btn != B_ENG_START && t.btn != B_CLUTCH && !(t.btn >= B_CMD_HOLD_BASE && t.btn <= B_CMD_HOLD_BASE + 96))
                buttonPressed(t.btn);
        }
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
        else if (t.owner == 7 && editHudMode_ && editHudSel_ >= 0 && editHudSel_ < HS_COUNT)
        {
            auto& hc = cfg_.hudPresets[std::min(3, std::max(1, cfg_.hudPreset))][editHudSel_];
            float ncx = std::min((float)W_ - 16.0f, std::max(16.0f, x + editHudOffX_));
            float ncy = std::min((float)H_ - 16.0f, std::max(16.0f, y + editHudOffY_));
            hc.cx = ncx / (float)W_;
            hc.cy = ncy / (float)H_;
            hc.custom = true;
        }
        else if (t.owner == 2)
        {
            float sx = cfg_.camInvertX ? -1.0f : 1.0f;
            float sy = cfg_.camInvertY ? -1.0f : 1.0f;
            camYaw_ -= dx * 0.006f * sx;
            if (camMode_ == CAM_CINE)
                camPitch_ = std::min(0.9f, std::max(-0.9f, camPitch_ - dy * 0.006f * sy));
            else
                camPitch_ = std::min(1.3f, std::max(-0.5f, camPitch_ + dy * 0.006f * sy));
        }
        else if (t.owner == 4)
        {
            cursorX_ = std::min(std::max(x, 0.0f), (float)W_);
            cursorY_ = std::min(std::max(y, 0.0f), (float)H_);
        }
        else if (t.owner == 5)
        {
            cursorX_ = std::min(std::max(cursorX_ + dx, 0.0f), (float)W_);
            cursorY_ = std::min(std::max(cursorY_ + dy, 0.0f), (float)H_);
        }
        else if (t.owner == 6 && mapZoom_ > 1.05f)
        {
            Rect mr = surveyMapRect();
            float x0, z0, x1, z1;
            getSurveyBounds(x0, z0, x1, z1);
            mapCenterX_ -= (dx / std::max(1.0f, mr.w)) * (x1 - x0);
            mapCenterZ_ -= (dy / std::max(1.0f, mr.h)) * (z1 - z0);
        }
        t.x = x; t.y = y;
    }
    else
    {
        if (t.owner == 3 && !t.moved)
        {
            if (menuTab_ == TAB_VEHICLES)
            {
                float listTop = 136 * sc_;
                float rowH = 52 * sc_;
                int row = (int)((y - listTop + scroll_) / rowH);
                if (y >= listTop && row >= 0 && (size_t)row < scan_.entries.size() && pendingSpawnIdx_ < 0 && !mapLoading_.load() && !mapUploading_)
                {
                    pendingSpawnIdx_ = row;
                    pendingSpawnAdd_ = (spawnMode_ != SP_REPLACE);
                    pendingSpawnWait_ = 1;
                    status_ = "Spawning " + scan_.entries[row].label + " ...";
                }
            }
            else if (menuTab_ == TAB_MAPS)
            {
                float listTop = 98 * sc_;
                float rowH = 52 * sc_;
                int row = (int)((y - listTop + scroll_) / rowH);
                if (y >= listTop && row >= 0 && row <= (int)scan_.terrains.size() && !mapLoading_.load() && !mapUploading_ && pendingMapIdx_ == -999)
                {
                    pendingMapIdx_ = row - 1;
                    status_ = (row == 0) ? "Switching to Flat Test Arena..." : ("Preparing map: " + scan_.terrains[row - 1].label + " ...");
                }
            }
            else if (menuTab_ == TAB_REPO && !repo_.inDetail() && !repo_.busy())
            {
                float listTop = 136 * sc_, rowH = 58 * sc_;
                float listBottom = H_ - 72 * sc_;
                int row = (int)((y - listTop + scroll_) / rowH);
                if (y >= listTop && y <= listBottom && row >= 0 && row < (int)repo_.filtered_.size())
                { scroll_ = 0; repo_.openResource(repo_.filtered_[row], dirs_); }
            }
            else if (menuTab_ == TAB_MULTI && mpSubTab_ == 0 && !net_.listBusy() && net_.state() == rornet::NetClient::ST_OFFLINE)
            {
                float listTop = 136 * sc_, rowH = 54 * sc_, listBottom = H_ - 72 * sc_;
                int row = (int)((y - listTop + scroll_) / rowH);
                if (y >= listTop && y <= listBottom && row >= 0 && row < (int)net_.servers_.size())
                {
                    const auto& sv = net_.servers_[row];
                    cfg_.mpHost = sv.ip; cfg_.mpPort = sv.port; mpPortStr_ = std::to_string(sv.port);
                    saveSettings();
                    if (sv.compatible && !sv.hasPassword)
                        net_.connectTo(cfg_.mpHost, cfg_.mpPort, cfg_.mpUser, cfg_.mpPass, cfg_.mpToken);
                    else { mpSubTab_ = 1; scroll_ = 0; }
                }
            }
        }
        if (t.owner == 6 && !t.moved && state_ == DRIVE && showMap_ && !actors_.empty())
        {
            Rect mr = surveyMapRect();
            if (mr.hit(x, y))
            {
                float x0, z0, x1, z1;
                getSurveyBounds(x0, z0, x1, z1);
                float wx = x0 + ((x - mr.x) / std::max(1.0f, mr.w)) * (x1 - x0);
                float wz = z0 + ((y - mr.y) / std::max(1.0f, mr.h)) * (z1 - z0);
                Actor& act = actors_[activeActor_];
                act.sim.teleportTo(wx, wz);
                act.unstable = false;
                mini::Stats st = act.sim.stats();
                tgtX_ = st.com_x; tgtY_ = st.com_y; tgtZ_ = st.com_z;
                showMap_ = false;
                char tb[64];
                std::snprintf(tb, sizeof(tb), "Teleported to (%.0f, %.0f)", wx, wz);
                mapToastMsg_ = tb;
                mapToastTimer_ = 2.5f;
            }
        }
        if (id == grabTouchId_) grabTouchId_ = -1;
        bool wasHold = (t.owner == 1 && t.btn == B_GRAB_HOLD);
        touches_.erase(it);
        if (wasHold)
        {
            bool stillHolding = false;
            for (const auto& kv : touches_) if (kv.second.owner == 1 && kv.second.btn == B_GRAB_HOLD) stillHolding = true;
            holdGrab_ = stillHolding;
        }
        if (grabTouchId_ < 0 && !holdGrab_)
        {
            grabNode_ = -1;
            if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        }
    }
}

bool Game::back()
{
    if (editHudMode_) { buttonPressed(B_HUD_DONE); return true; }
    if (state_ == DRIVE)
    {
        if (activeInputReq_ > 0) { activeInputReq_ = 0; return true; }
        if (showMap_) { showMap_ = false; return true; }
        grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
        if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        state_ = MENU;
        return true;
    }
    if (state_ == MENU && menuTab_ == TAB_SETTINGS && showBindsMenu_)
    {
        if (captureBindIdx_ >= 0) { captureBindIdx_ = -1; return true; }
        showBindsMenu_ = false; scroll_ = 0; return true;
    }
    if (state_ == MENU && activeInputReq_ > 0) { activeInputReq_ = 0; return true; }
    if (state_ == MENU && menuTab_ != TAB_VEHICLES) { menuTab_ = TAB_VEHICLES; return true; }
    return false;
}

void Game::updateControls()
{
    if (actors_.empty()) return;
    mini::Controls ctl; bool gas = false, brake = false, left = false, right = false, hand = false;
    bool starterHeld = false, clutchHeld = false;
    actors_[activeActor_].sim.clearCommandInputs();
    for (auto& kv : touches_)
    {
        const Touch& t = kv.second;
        for (const Btn& b : btns_)
        {
            if (!b.r.hit(t.x, t.y)) continue;
            if (b.id == B_GAS) gas = true;
            else if (b.id == B_BRAKE) brake = true;
            else if (b.id == B_HAND) hand = true;
            else if (b.id == B_LEFT) left = true;
            else if (b.id == B_RIGHT) right = true;
            else if (b.id == B_ENG_START) starterHeld = true;
            else if (b.id == B_CLUTCH) clutchHeld = true;
            else if (b.id >= B_CMD_HOLD_BASE && b.id <= B_CMD_HOLD_BASE + 96)
                actors_[activeActor_].sim.setCommandInput(b.id - B_CMD_HOLD_BASE, 1.0f);
        }
    }
    if (cfg_.enableKeyboard)
    {
        auto isFree = [&](int code) { for (int i = 0; i < KA_COUNT; i++) if (cfg_.keyBinds[i] == code) return false; return true; };
        const int* kb = cfg_.keyBinds;
        if (keys_[kb[KA_GAS]]   || (keys_[19] && isFree(19))) gas = true;
        if (keys_[kb[KA_BRAKE]] || (keys_[20] && isFree(20))) brake = true;
        if (keys_[kb[KA_LEFT]]  || (keys_[21] && isFree(21))) left = true;
        if (keys_[kb[KA_RIGHT]] || (keys_[22] && isFree(22))) right = true;
        if (keys_[kb[KA_HANDBRAKE]] || handbrakeToggle_) hand = true;
        if (keys_[kb[KA_STARTER]] || (keys_[66] && isFree(66))) starterHeld = true;
        if (keys_[kb[KA_CLUTCH]]  || (keys_[60] && isFree(60))) clutchHeld = true;
        for (int fk = 0; fk < 12; fk++)
            if (keys_[131 + fk]) actors_[activeActor_].sim.setCommandInput(fk + 1, 1.0f);
    }
    ctl.throttle = gas ? 1.0f : 0.0f;
    ctl.brake = brake ? 1.0f : 0.0f;
    ctl.steer = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);
    ctl.reverse = (actors_[activeActor_].gearMode < 0);
    ctl.neutral = (actors_[activeActor_].gearMode == 0);
    ctl.handbrake = hand;

    std::vector<const mini::RigSim*> allSims;
    allSims.reserve(actors_.size());
    for (const Actor& a : actors_) allSims.push_back(&a.sim);
    const mini::RigSim* playerSim = &actors_[activeActor_].sim;

    for (size_t i = 0; i < actors_.size(); i++)
    {
        if (actors_[i].isRemote) continue;
        if ((int)i == activeActor_ && actors_[i].ai.mode == rorai::AI_OFF)
        {
            actors_[i].sim.controls = ctl;
            actors_[i].sim.setStarter(starterHeld);
            actors_[i].sim.setManualClutch(clutchHeld ? 1.0f : 0.0f);
        }
        else if (actors_[i].ai.mode != rorai::AI_OFF)
        {
            actors_[i].sim.clearCommandInputs();
            actors_[i].sim.setStarter(false);
            actors_[i].ai.update(actors_[i].sim, waypoints_, allSims, playerSim, 1.0f / 60.0f);
        }
        else
        {
            actors_[i].sim.clearCommandInputs();
            actors_[i].sim.setStarter(false);
            actors_[i].sim.controls.throttle = 0;
            actors_[i].sim.controls.brake = 0.25f;
            actors_[i].sim.controls.steer = 0;
            actors_[i].sim.controls.reverse = (actors_[i].gearMode < 0);
            actors_[i].sim.controls.neutral = (actors_[i].gearMode == 0);
        }
    }

    if (recWaypoints_)
    {
        mini::Stats st = actors_[activeActor_].sim.stats();
        if (st.finite && (!hasLastWp_ || std::hypot(st.com_x - lastWpX_, st.com_z - lastWpZ_) >= 10.0f))
        {
            waypoints_.push_back({st.com_x, st.com_y, st.com_z, -1.0f});
            lastWpX_ = st.com_x; lastWpZ_ = st.com_z; hasLastWp_ = true;
        }
    }

    if (grabMode_ && grabNode_ >= 0)
    {
        actors_[activeActor_].sim.active_grab.node = grabNode_;
        actors_[activeActor_].sim.active_grab.target = cursorToWorld(cursorX_, cursorY_, grabDist_);
        actors_[activeActor_].sim.active_grab.power = grabPowerVal();
    }
    else
    {
        actors_[activeActor_].sim.active_grab.node = -1;
    }
}

void Game::stepPhysics(double dt)
{
    if (actors_.empty()) return;
    accum_ += std::min(dt, 0.1);
    double t0 = nowSec();
    long steps = 0;
    while (accum_ >= mini::kPhysicsDt)
    {
        physicsTicks_++;
        bool rebuildPairs = (physicsTicks_ % 16) == 0;
        size_t pi = 0;
        for (size_t i = 0; i < actors_.size(); i++)
            for (size_t j = i + 1; j < actors_.size(); j++, pi++)
            {
                if (!cfg_.mpCollisions && (actors_[i].isRemote || actors_[j].isRemote)) continue;
                if (pi < pairCaches_.size() && !actors_[i].unstable && !actors_[j].unstable)
                    mini::CollideVehicles(actors_[i].sim, actors_[j].sim, pairCaches_[pi], rebuildPairs);
            }

        std::vector<mini::RigSim*> sims;
        sims.reserve(actors_.size());
        for (Actor& a : actors_) if (!a.isRemote) sims.push_back(&a.sim);
        mini::StepActorLinks(sims, mini::kPhysicsDt);

        for (Actor& a : actors_)
            if (!a.unstable && !a.isRemote) a.sim.step();

        accum_ -= mini::kPhysicsDt;
        steps++;
        if ((steps & 7) == 0 && nowSec() - t0 > (cfg_.autoSlowMo ? 0.014 : 0.100)) break;
    }
    if (accum_ > (cfg_.autoSlowMo ? 0.05 : 0.15)) accum_ = 0;
    if (dt > 1e-4) rtFactor_ = rtFactor_ * 0.9 + 0.1 * (steps * mini::kPhysicsDt / dt);
    for (Actor& a : actors_)
    {
        mini::Stats s = a.sim.stats();
        if (!s.finite) a.unstable = true;
    }
}

void Game::drawButton(const Btn& b, bool pressed, bool active)
{
    float baseA = (state_ == DRIVE) ? cfg_.btnOpacity : 0.88f;
    float fillA = pressed ? std::min(0.95f, baseA + 0.22f) : (active ? std::min(0.92f, baseA + 0.12f) : baseA * 0.80f);

    float br = 0.15f, bg = 0.19f, bb = 0.24f;
    float ar = 0.46f, ag = 0.55f, ab = 0.68f;
    if (cfg_.vividTheme || state_ == MENU) switch (b.style)
    {
    case ST_GAS:    br = 0.10f; bg = 0.34f; bb = 0.22f; ar = 0.24f; ag = 0.88f; ab = 0.52f; break;
    case ST_BRAKE:  br = 0.38f; bg = 0.12f; bb = 0.16f; ar = 0.94f; ag = 0.30f; ab = 0.36f; break;
    case ST_HAND:   br = 0.38f; bg = 0.24f; bb = 0.08f; ar = 0.96f; ag = 0.62f; ab = 0.18f; break;
    case ST_GEAR:   br = 0.16f; bg = 0.26f; bb = 0.34f; ar = 0.38f; ag = 0.82f; ab = 0.96f; break;
    case ST_ACCENT: br = 0.12f; bg = 0.24f; bb = 0.34f; ar = 0.28f; ag = 0.74f; ab = 0.96f; break;
    case ST_DANGER: br = 0.32f; bg = 0.14f; bb = 0.16f; ar = 0.88f; ag = 0.34f; ab = 0.34f; break;
    default: break;
    }
    if (pressed || active) { br = br * 0.55f + ar * 0.45f; bg = bg * 0.55f + ag * 0.45f; bb = bb * 0.55f + ab * 0.45f; }

    rect(b.r.x + 2 * sc_, b.r.y + 3 * sc_, b.r.w, b.r.h, 0.02f, 0.03f, 0.05f, fillA * 0.65f);
    rect(b.r.x, b.r.y, b.r.w, b.r.h, br, bg, bb, fillA);
    rect(b.r.x, b.r.y, b.r.w, 3.0f * sc_, ar, ag, ab, std::min(1.0f, fillA + 0.18f));
    drawOutlineRect(b.r.x, b.r.y, b.r.w, b.r.h, 1.5f * sc_, ar, ag, ab, std::min(1.0f, fillA + 0.12f));

    float ts = (b.label.size() == 1 ? 3.5f : 1.75f) * sc_;
    if (state_ == DRIVE) ts *= std::min(1.25f, std::max(0.70f, cfg_.btnScale));
    float tw = textWidth(b.label, ts);
    if (tw > b.r.w - 6 * sc_ && tw > 1.0f) ts *= (b.r.w - 6 * sc_) / tw;
    tw = textWidth(b.label, ts);
    text(b.r.x + (b.r.w - tw) * 0.5f, b.r.y + (b.r.h - 8 * ts) * 0.5f, b.label, ts, 0.97f, 0.98f, 1.0f, std::min(1.0f, fillA + 0.25f));
}

void Game::drawSettingsTab(float listTop, float listBottom, float m)
{
    float rowH = 34 * sc_;
    if (showBindsMenu_)
    {
        text(m + 104 * sc_, listTop + 8 * sc_, captureBindIdx_ >= 0 ? "Press any key to assign (Back=Cancel)" : "Key Bindings (F1-F12 = Commands)", 1.45f * sc_, 0.95f, 0.96f, 0.72f);
        float bTop = listTop + 38 * sc_, viewH = std::max(1.0f, listBottom - bTop);
        float contentH = (float)KA_COUNT * rowH, maxScroll = std::max(0.0f, contentH - viewH);
        scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
        for (int i = 0; i < KA_COUNT; i++)
        {
            float y = bTop + (float)i * rowH - scroll_, boxH = rowH - 4 * sc_;
            if (y < bTop - 1.0f || y + boxH > listBottom + 1.0f) continue;
            bool cap = (captureBindIdx_ == i);
            rect(m, y, W_ - 2 * m, boxH, cap ? 0.25f : 0.12f, cap ? 0.20f : 0.16f, cap ? 0.10f : 0.23f, 0.94f);
            drawOutlineRect(m, y, W_ - 2 * m, boxH, 1.2f * sc_, cap ? 0.95f : 0.24f, cap ? 0.65f : 0.34f, cap ? 0.2f : 0.48f, 0.8f);
            text(m + 12 * sc_, y + 8 * sc_, KeyActionName(i), 1.45f * sc_, 0.92f, 0.95f, 1.0f);
        }
        if (maxScroll > 1.0f)
        {
            float trackH = viewH - 8 * sc_, thumbH = std::max(24 * sc_, trackH * (viewH / contentH));
            float thumbY = bTop + 4 * sc_ + (trackH - thumbH) * (scroll_ / maxScroll);
            rect(W_ - m + 3 * sc_, bTop + 4 * sc_, 3 * sc_, trackH, 0.15f, 0.20f, 0.28f, 0.6f);
            rect(W_ - m + 3 * sc_, thumbY, 3 * sc_, thumbH, 0.35f, 0.80f, 0.96f, 0.9f);
        }
        return;
    }

    float contentH = 17 * rowH + 64 * sc_, viewH = std::max(1.0f, listBottom - listTop);
    float maxScroll = std::max(0.0f, contentH - viewH);
    scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);

    auto row = [&](int idx, const char* title, const char* val) {
        float y = listTop + (float)idx * rowH - scroll_, boxH = rowH - 4 * sc_;
        if (y < listTop - 1.0f || y + boxH > listBottom + 1.0f) return;
        rect(m, y, W_ - 2 * m, boxH, 0.12f, 0.16f, 0.23f, 0.92f);
        drawOutlineRect(m, y, W_ - 2 * m, boxH, 1.2f * sc_, 0.24f, 0.34f, 0.48f, 0.7f);
        text(m + 12 * sc_, y + 8 * sc_, title, 1.45f * sc_, 0.92f, 0.95f, 1.0f);
        text(W_ - m - 235 * sc_, y + 8 * sc_, val, 1.45f * sc_, 0.35f, 0.88f, 0.96f);
    };

    char v1[32], v2[32], v3[32], v4[32];
    std::snprintf(v1, sizeof(v1), "%.0f%%", cfg_.btnScale * 100.0f);
    std::snprintf(v2, sizeof(v2), "%.0f%%", cfg_.btnOpacity * 100.0f);
    std::snprintf(v3, sizeof(v3), "%.0f deg", cfg_.fov1stDeg);
    if (cfg_.fpsLimit > 0) std::snprintf(v4, sizeof(v4), "%d fps", cfg_.fpsLimit);
    else std::snprintf(v4, sizeof(v4), "Unlimited");
    row(0, "Button Size", v1);
    row(1, "Button Opacity", v2);
    row(2, "1st-Person FOV", v3);
    row(3, "FPS Limit", v4);
    row(4, "Time of Day", cfg_.timeOfDay == 0 ? "Daylight" : (cfg_.timeOfDay == 1 ? "Sunset / Dusk" : "Night (Headlights)"));
    row(5, "Camera Invert X", cfg_.camInvertX ? "Inverted" : "Normal");
    row(6, "Camera Invert Y", cfg_.camInvertY ? "Inverted" : "Normal");
    row(7, "Steering Mode", cfg_.steerMode == 0 ? "Direct Smooth" : (cfg_.steerMode == 1 ? "RoR Speed-Coupled" : "Physics FFB"));
    row(8, "Auto Slow-Motion", cfg_.autoSlowMo ? "On (Protect FPS)" : "Off (Full 1x Real-Time)");
    row(9, "Arena Crates & Ramp", cfg_.enableCourse ? "Enabled" : "Disabled");
    row(10, "Air Drag Model", cfg_.rorDrag ? "RoR Classic" : "Area Realistic");
    row(11, "Button Colors", cfg_.vividTheme ? "Vivid" : "Calm Classic");
    row(12, "Engine & Car Audio", cfg_.enableSound ? "Enabled" : "Muted");
    row(13, "Engine On Spawn", cfg_.spawnEngineOn ? "Running (Quick)" : "Off (Cold Start)");
    row(14, "Keyboard Controls", cfg_.enableKeyboard ? "Enabled" : "Disabled");
    row(15, "Key Bindings", "Customize / View");
    static const char* pLbls[4] = {"Preset: Default", "Preset: 1", "Preset: 2", "Preset: 3"};
    row(16, "Touch Control Layout", pLbls[cfg_.hudPreset % 4]);

    float py = listTop + 17 * rowH + 6 * sc_ - scroll_;
    if (py >= listTop && py + 50 * sc_ <= listBottom)
    {
        text(m, py, "Button Preview:", 1.4f * sc_, 0.75f, 0.85f, 0.95f);
        float pw = 90 * sc_ * cfg_.btnScale;
        float ph = 42 * sc_ * std::min(1.2f, cfg_.btnScale);
        Btn prev{{m + 145 * sc_, py - 4 * sc_, pw, ph}, "GAS", 0, ST_GAS};
        float oldOp = cfg_.btnOpacity;
        State oldSt = state_;
        state_ = DRIVE;
        drawButton(prev, false, false);
        state_ = oldSt;
        cfg_.btnOpacity = oldOp;
    }

    if (maxScroll > 1.0f)
    {
        float trackH = viewH - 8 * sc_;
        float thumbH = std::max(24 * sc_, trackH * (viewH / contentH));
        float thumbY = listTop + 4 * sc_ + (trackH - thumbH) * (scroll_ / maxScroll);
        rect(W_ - m + 3 * sc_, listTop + 4 * sc_, 3 * sc_, trackH, 0.15f, 0.20f, 0.28f, 0.6f);
        rect(W_ - m + 3 * sc_, thumbY, 3 * sc_, thumbH, 0.35f, 0.80f, 0.96f, 0.9f);
    }
}

void Game::drawMenu()
{
    float m = 12 * sc_;
    // Красивая шапка
    rect(0, 0, (float)W_, 94 * sc_, 0.05f, 0.08f, 0.13f, 0.98f);
    rect(0, 92 * sc_, (float)W_, 2.5f * sc_, 0.22f, 0.72f, 0.92f, 0.85f);

    text(m, m + 2 * sc_, "RoR Android", 2.8f * sc_, 1, 1, 1);
    std::string sub = terrain_.loaded ? ("Map: " + terrain_.name) : "Map: Flat Test Arena";
    text(m + 195 * sc_, m + 10 * sc_, fit(sub, W_ - m - 410 * sc_, 1.4f * sc_), 1.4f * sc_, 0.42f, 0.88f, 0.96f);

    float footerH = 72 * sc_;
    float listBottom = H_ - footerH;

    if (menuTab_ == TAB_VEHICLES)
    {
        float listTop = 136 * sc_, rowH = 52 * sc_;
        float total = rowH * (float)scan_.entries.size();
        float maxScroll = std::max(0.0f, total - (listBottom - listTop));
        scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
        if (scan_.entries.empty())
        {
            std::string s = "No vehicle mods found.\nPut .zip mods into /sdcard/RoR-Android/mods and press RESCAN.";
            text(m, listTop + 12 * sc_, s, 1.5f * sc_, 0.85f, 0.9f, 0.95f);
        }
        for (size_t i = 0; i < scan_.entries.size(); i++)
        {
            float y = listTop + rowH * (float)i - scroll_;
            if (y + rowH < listTop || y > listBottom) continue;
            float y0 = std::max(y, listTop), y1 = std::min(y + rowH, listBottom);
            float h = y1 - y0 - 4 * sc_;
            if (h > 2)
            {
                rect(m, y0, W_ - 2 * m, h, 0.13f, 0.18f, 0.26f, 0.92f);
                rect(m, y0, 4 * sc_, h, 0.24f, 0.74f, 0.96f, 0.9f);
            }
            if (y + rowH * 0.5f >= listTop && y + rowH * 0.5f <= listBottom)
                text(m + 14 * sc_, y + (rowH - 16 * sc_) * 0.5f,
                     fit(scan_.entries[i].label, W_ - 2 * m - 28 * sc_, 1.9f * sc_), 1.9f * sc_, 1, 1, 1);
        }
    }
    else if (menuTab_ == TAB_MAPS)
    {
        float listTop = 98 * sc_, rowH = 52 * sc_;
        int count = 1 + (int)scan_.terrains.size();
        float total = rowH * (float)count;
        float maxScroll = std::max(0.0f, total - (listBottom - listTop));
        scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
        for (int i = 0; i < count; i++)
        {
            float y = listTop + rowH * (float)i - scroll_;
            if (y + rowH < listTop || y > listBottom) continue;
            bool active = (i - 1 == selectedMapIdx_);
            float y0 = std::max(y, listTop), y1 = std::min(y + rowH, listBottom);
            float h = y1 - y0 - 4 * sc_;
            if (h > 2)
            {
                rect(m, y0, W_ - 2 * m, h, active ? 0.14f : 0.13f, active ? 0.28f : 0.18f, active ? 0.24f : 0.26f, 0.94f);
                if (active) rect(m, y0, 5 * sc_, h, 0.25f, 0.92f, 0.55f, 1.0f);
            }
            if (y + rowH * 0.5f >= listTop && y + rowH * 0.5f <= listBottom)
            {
                std::string lbl = (i == 0) ? "Default: Flat Test Arena (Dynamic Crates + Ramp)" : scan_.terrains[i - 1].label;
                text(m + 14 * sc_, y + (rowH - 16 * sc_) * 0.5f, fit(lbl, W_ - 2 * m - 90 * sc_, 1.85f * sc_), 1.85f * sc_, 1, 1, 1);
                if (active) text(W_ - m - 75 * sc_, y + (rowH - 14 * sc_) * 0.5f, "ACTIVE", 1.5f * sc_, 0.3f, 0.95f, 0.55f);
            }
        }
        if (scan_.terrains.empty())
            text(m, listTop + rowH + 12 * sc_, "Tip: put RoR map .zip files (.terrn2) into /sdcard/RoR-Android/terrains (or mods) and press RESCAN.",
                 1.4f * sc_, 0.72f, 0.80f, 0.90f);
    }
    else if (menuTab_ == TAB_MULTI)
    {
        drawMultiTab(136 * sc_, listBottom, m);
    }
    else if (menuTab_ == TAB_REPO)
    {
        drawRepoTab(136 * sc_, listBottom, m);
    }
    else
    {
        drawSettingsTab(98 * sc_, listBottom, m);
    }

    rect(0, listBottom, (float)W_, footerH, 0.05f, 0.07f, 0.11f, 0.97f);
    rect(0, listBottom, (float)W_, 1.5f * sc_, 0.25f, 0.35f, 0.48f, 0.8f);
    std::string st = gfxError_.empty() ? (menuTab_ == TAB_REPO ? repo_.status_ : (menuTab_ == TAB_MULTI ? (mpSubTab_ == 0 && net_.state() == rornet::NetClient::ST_OFFLINE ? net_.listStatus_ : net_.status()) : status_)) : ("GRAPHICS ERROR:\n" + gfxError_);
    if ((mapLoading_.load() || mapUploading_) && gfxError_.empty())
    {
        char lb[160];
        std::snprintf(lb, sizeof(lb), "%s %d%% (please wait)", mapUploading_ ? "Uploading map..." : "Loading map...", mapLoadPct_.load());
        st = lb;
    }
    else if (menuTab_ == TAB_REPO && repo_.downloading() && gfxError_.empty())
    {
        long long curB = 0, totB = 0;
        PlatformHttpProgress(curB, totB);
        char db[160];
        if (totB > 0)
            std::snprintf(db, sizeof(db), "%s (%.1f / %.1f MB, %lld%%)", repo_.status_.c_str(), curB / 1048576.0, totB / 1048576.0, (curB * 100) / totB);
        else
            std::snprintf(db, sizeof(db), "%s (%.1f MB)", repo_.status_.c_str(), curB / 1048576.0);
        st = db;
    }
    text(m, listBottom + 8 * sc_, st, 1.25f * sc_, 0.82f, 0.94f, 0.86f);
    if (!storageOk) text(m, listBottom + footerH - 17 * sc_, "Storage access not granted: tap ALLOW STORAGE", 1.15f * sc_, 1, 0.8f, 0.3f);

    for (const Btn& b : btns_)
    {
        bool act = (b.id == B_TAB_VEH && menuTab_ == TAB_VEHICLES) ||
                   (b.id == B_TAB_MAPS && menuTab_ == TAB_MAPS) ||
                   (b.id == B_TAB_MULTI && menuTab_ == TAB_MULTI) ||
                   (b.id == B_TAB_REPO && menuTab_ == TAB_REPO) ||
                   (b.id == B_TAB_SET && menuTab_ == TAB_SETTINGS) ||
                   (b.id == B_SPAWN_MODE && spawnMode_ != SP_REPLACE);
        drawButton(b, false, act);
    }
}

void Game::drawRepoTab(float listTop, float listBottom, float m)
{
    if (repo_.inDetail())
    {
        const auto& it = repo_.items_[repo_.selectedItemIdx_];
        rect(m, listTop, W_ - 2 * m, 98 * sc_, 0.11f, 0.15f, 0.22f, 0.94f);
        drawOutlineRect(m, listTop, W_ - 2 * m, 98 * sc_, 1.2f * sc_, 0.24f, 0.72f, 0.94f, 0.7f);
        text(m + 12 * sc_, listTop + 8 * sc_, fit(it.title + " " + it.version, W_ - 2 * m - 24 * sc_, 1.8f * sc_), 1.8f * sc_, 1.0f, 0.95f, 0.55f);
        text(m + 12 * sc_, listTop + 34 * sc_, fit("By " + it.authors + " | DL: " + std::to_string(it.downloads), W_ - 2 * m - 24 * sc_, 1.3f * sc_), 1.3f * sc_, 0.45f, 0.88f, 0.96f);
        text(m + 12 * sc_, listTop + 56 * sc_, fit(it.tagLine, W_ - 2 * m - 24 * sc_, 1.3f * sc_), 1.3f * sc_, 0.88f, 0.92f, 0.96f);

        float fy = listTop + 110 * sc_;
        if (repo_.files_.empty())
            text(m + 12 * sc_, fy, repo_.busy() ? "Loading files..." : "No files found.", 1.5f * sc_, 0.8f, 0.85f, 0.92f);
        for (size_t fi = 0; fi < repo_.files_.size() && fi < 6; fi++)
        {
            if (fy + 38 * sc_ > listBottom) break;
            const auto& rf = repo_.files_[fi];
            rect(m, fy, W_ - 2 * m, 34 * sc_, 0.13f, 0.18f, 0.26f, 0.92f);
            char fb[96];
            std::snprintf(fb, sizeof(fb), "%s (%.2f MB)%s", rf.filename.c_str(), rf.size / 1048576.0, rf.installed ? " [INSTALLED]" : "");
            text(m + 12 * sc_, fy + 8 * sc_, fit(fb, W_ - 2 * m - 155 * sc_, 1.4f * sc_), 1.4f * sc_, 1, 1, 1);
            fy += 42 * sc_;
        }
        return;
    }

    float viewBottom = listBottom;
    float rowH = 58 * sc_;
    float total = rowH * (float)repo_.filtered_.size();
    float maxScroll = std::max(0.0f, total - std::max(1.0f, viewBottom - listTop));
    scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);

    if (repo_.filtered_.empty())
    {
        text(m + 8 * sc_, listTop + 14 * sc_, repo_.busy() ? "Fetching repository catalog..." : repo_.status_, 1.5f * sc_, 0.85f, 0.9f, 0.95f);
    }
    for (size_t vi = 0; vi < repo_.filtered_.size(); vi++)
    {
        float y = listTop + rowH * (float)vi - scroll_;
        if (y + rowH < listTop || y > viewBottom) continue;
        float y0 = std::max(y, listTop), y1 = std::min(y + rowH, viewBottom);
        float h = y1 - y0 - 4 * sc_;
        if (h > 2)
        {
            rect(m, y0, W_ - 2 * m, h, 0.13f, 0.18f, 0.26f, 0.92f);
            rect(m, y0, 4 * sc_, h, 0.28f, 0.85f, 0.56f, 0.9f);
        }
        if (y >= listTop - 2 * sc_ && y + rowH <= viewBottom + 6 * sc_)
        {
            const auto& it = repo_.items_[repo_.filtered_[vi]];
            text(m + 12 * sc_, y + 8 * sc_, fit(it.title + " " + it.version, W_ - 2 * m - 110 * sc_, 1.6f * sc_), 1.6f * sc_, 1, 1, 1);
            char mb[96];
            std::snprintf(mb, sizeof(mb), "By %s | %d dl | %.1f*", it.authors.empty() ? "?" : it.authors.c_str(), it.downloads, it.ratingAvg);
            text(m + 12 * sc_, y + 32 * sc_, fit(mb, W_ - 2 * m - 24 * sc_, 1.25f * sc_), 1.25f * sc_, 0.62f, 0.86f, 0.95f);
        }
    }
}


void Game::drawMultiTab(float listTop, float listBottom, float m)
{
    if (mpSubTab_ == 0)
    {
        float rowH = 54 * sc_;
        float maxScroll = std::max(0.0f, rowH * (float)net_.servers_.size() - std::max(1.0f, listBottom - listTop));
        scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
        if (net_.servers_.empty())
            text(m + 8 * sc_, listTop + 14 * sc_, net_.listBusy() ? "Fetching PC servers..." : net_.listStatus_, 1.5f * sc_, 0.85f, 0.9f, 0.95f);
        for (size_t i = 0; i < net_.servers_.size(); i++)
        {
            float y = listTop + rowH * (float)i - scroll_;
            if (y + rowH < listTop || y > listBottom) continue;
            float y0 = std::max(y, listTop), y1 = std::min(y + rowH, listBottom), h = y1 - y0 - 4 * sc_;
            const auto& sv = net_.servers_[i];
            if (h > 2)
            {
                rect(m, y0, W_ - 2 * m, h, 0.13f, 0.18f, 0.26f, 0.92f);
                rect(m, y0, 4 * sc_, h, sv.compatible ? 0.24f : 0.92f, sv.compatible ? 0.88f : 0.28f, 0.36f, 0.9f);
            }
            if (y >= listTop - 2 * sc_ && y + rowH <= listBottom + 6 * sc_)
            {
                std::string t1 = sv.name + (sv.hasPassword ? " [PW]" : "");
                text(m + 12 * sc_, y + 7 * sc_, fit(t1, W_ - 2 * m - 140 * sc_, 1.6f * sc_), 1.6f * sc_, 1, 1, 1);
                char ub[48]; std::snprintf(ub, sizeof(ub), "%d/%d", sv.users, sv.maxUsers);
                text(W_ - m - textWidth(ub, 1.45f * sc_) - 10 * sc_, y + 8 * sc_, ub, 1.45f * sc_, 0.45f, 0.92f, 0.60f);
                std::string t2 = "Map: " + sv.terrain + " | " + sv.ip + ":" + std::to_string(sv.port) + " | " + sv.version;
                text(m + 12 * sc_, y + 30 * sc_, fit(t2, W_ - 2 * m - 24 * sc_, 1.25f * sc_), 1.25f * sc_, 0.65f, 0.85f, 0.95f);
            }
        }
    }
    else if (mpSubTab_ == 1)
    {
        auto fbox = [&](float y, const char* lbl, const std::string& val) {
            rect(m, y, W_ - 2 * m - 175 * sc_, 32 * sc_, 0.12f, 0.16f, 0.23f, 0.92f);
            text(m + 10 * sc_, y + 8 * sc_, fit(std::string(lbl) + val, W_ - 2 * m - 195 * sc_, 1.45f * sc_), 1.45f * sc_, 0.94f, 0.97f, 1.0f);
        };
        fbox(listTop, "Host: ", cfg_.mpHost);
        fbox(listTop + 38 * sc_, "Port: ", mpPortStr_);
        fbox(listTop + 76 * sc_, "Password: ", cfg_.mpPass.empty() ? "(none)" : std::string(cfg_.mpPass.size(), '*'));
        if (net_.state() == rornet::NetClient::ST_CONNECTED)
        {
            auto us = net_.usersSnapshot();
            float py = listTop + 120 * sc_;
            text(m, py, "Online Players (" + std::to_string(us.size() + 1) + "):", 1.45f * sc_, 0.45f, 0.92f, 0.62f);
            py += 22 * sc_;
            for (size_t i = 0; i < us.size() && py + 18 * sc_ < listBottom; i++)
            { text(m + 8 * sc_, py, us[i].username, 1.35f * sc_, 0.9f, 0.94f, 1.0f); py += 18 * sc_; }
        }
    }
    else
    {
        auto fbox = [&](float y, const char* lbl, const std::string& val) {
            rect(m, y, W_ - 2 * m - 175 * sc_, 32 * sc_, 0.12f, 0.16f, 0.23f, 0.92f);
            text(m + 10 * sc_, y + 8 * sc_, fit(std::string(lbl) + val, W_ - 2 * m - 195 * sc_, 1.45f * sc_), 1.45f * sc_, 0.94f, 0.97f, 1.0f);
        };
        fbox(listTop, "Nickname: ", cfg_.mpUser);
        fbox(listTop + 38 * sc_, "User Token: ", cfg_.mpToken.empty() ? "(optional)" : "********");
        rect(m, listTop + 76 * sc_, W_ - 2 * m - 175 * sc_, 32 * sc_, 0.12f, 0.16f, 0.23f, 0.92f);
        text(m + 10 * sc_, listTop + 84 * sc_, "MP Vehicle Collisions", 1.45f * sc_, 0.94f, 0.97f, 1.0f);
    }
}

bool Game::spawnRemoteActor(const rornet::NetEvent& ev)
{
    std::string fn = ev.filename;
    size_t col = fn.find(':');
    if (col != std::string::npos) fn = fn.substr(col + 1);
    std::string lfn = repo::Lower(fn);
    size_t sl = lfn.find_last_of("/\\");
    if (sl != std::string::npos) lfn = lfn.substr(sl + 1);

    int foundIdx = -1;
    for (int i = 0; i < (int)scan_.entries.size(); i++)
    {
        const auto& e = scan_.entries[i];
        std::string cand = repo::Lower(e.inner.empty() ? e.source : e.inner);
        size_t s2 = cand.find_last_of("/\\");
        if (s2 != std::string::npos) cand = cand.substr(s2 + 1);
        if (cand == lfn) { foundIdx = i; break; }
    }
    if (foundIdx < 0)
    {
        net_.sendRegisterResult(ev.source, ev.streamid, -1, ev.filename);
        chatLog_.push_back("Missing mod from " + ev.username + ": " + fn);
        if (chatLog_.size() > 8) chatLog_.erase(chatLog_.begin());
        chatTimer_ = 8.0f;
        return false;
    }

    const ModEntry& e = scan_.entries[foundIdx];
    std::string data, err;
    if (!ReadModEntry(e, data, err)) return false;
    LoadedRig r = LoadRigFromMemory(e.inner.empty() ? e.source : e.inner, data, ev.sectionconfig);
    if (!r.ok) return false;

    Actor a;
    a.entry = e; a.model = std::move(r.model);
    a.name = a.model.name.empty() ? e.label : a.model.name;
    a.sim.course = false;
    a.sim.init(a.model, terrain_.loaded ? &terrain_.field : nullptr, 0, 0, true);
    loadActorAssets(a);
    a.audioId = sound_.registerActor(a.entry, a.model);
    a.isRemote = true; a.netSourceId = ev.source; a.netStreamId = ev.streamid;
    a.netUsername = ev.username; a.netColor = ev.colour;

    uint64_t key = rornet::NetClient::StreamKey(ev.source, ev.streamid);
    net_.setExpectedLayout(key, a.sim.netFirstWheelNode(), (int)a.sim.wheelCount());
    net_.sendRegisterResult(ev.source, ev.streamid, 1, ev.filename);

    actors_.push_back(std::move(a));
    rebuildPairCaches();
    return true;
}

void Game::syncLocalNetStreams()
{
    if (net_.state() != rornet::NetClient::ST_CONNECTED) return;
    for (Actor& a : actors_)
    {
        if (a.isRemote) continue;
        if (a.netStreamId == 0)
        {
            size_t sl = a.entry.source.find_last_of("/\\");
            std::string bname = (sl == std::string::npos) ? a.entry.source : a.entry.source.substr(sl + 1);
            std::string inn = a.entry.inner;
            size_t isl = inn.find_last_of("/\\");
            if (isl != std::string::npos) inn = inn.substr(isl + 1);
            std::string bq = inn.empty() ? bname : (bname + ":" + inn);
            a.netStreamId = net_.registerActorStream(bq, a.model.section_config);
        }
        if (a.netStreamId != 0 && (netClockSec_ - a.lastNetSendSec) >= 0.08)
        {
            a.lastNetSendSec = netClockSec_;
            net_.sendActorState(a.netStreamId, a.sim, a.model.net_anim_key_count);
        }
    }
}

void Game::pollNetwork()
{
    net_.pollServerList();
    std::vector<rornet::NetEvent> evs;
    net_.popEvents(evs);
    for (const auto& ev : evs)
    {
        if (ev.kind == rornet::NetEvent::EV_CHAT)
        {
            chatLog_.push_back(ev.text);
            if (chatLog_.size() > 8) chatLog_.erase(chatLog_.begin());
            chatTimer_ = 8.0f;
        }
        else if (ev.kind == rornet::NetEvent::EV_STREAM_REG) spawnRemoteActor(ev);
        else if (ev.kind == rornet::NetEvent::EV_STREAM_UNREG || ev.kind == rornet::NetEvent::EV_USER_LEAVE)
        {
            for (int i = (int)actors_.size() - 1; i >= 0; i--)
            {
                bool match = (ev.kind == rornet::NetEvent::EV_USER_LEAVE)
                    ? (actors_[i].isRemote && actors_[i].netSourceId == ev.source)
                    : (actors_[i].isRemote && actors_[i].netSourceId == ev.source && actors_[i].netStreamId == ev.streamid);
                if (match) { clearActorAssets(actors_[i]); actors_.erase(actors_.begin() + i); }
            }
            activeActor_ = std::max(0, std::min(activeActor_, (int)actors_.size() - 1));
            rebuildPairCaches();
            if (!ev.text.empty()) { chatLog_.push_back(ev.text); if (chatLog_.size() > 8) chatLog_.erase(chatLog_.begin()); chatTimer_ = 6.0f; }
        }
        else if (ev.kind == rornet::NetEvent::EV_DISCONNECTED)
        {
            for (int i = (int)actors_.size() - 1; i >= 0; i--)
            {
                if (actors_[i].isRemote) { clearActorAssets(actors_[i]); actors_.erase(actors_.begin() + i); }
                else actors_[i].netStreamId = 0;
            }
            activeActor_ = std::max(0, std::min(activeActor_, (int)actors_.size() - 1));
            rebuildPairCaches();
            chatLog_.push_back("MP: " + ev.text);
            if (chatLog_.size() > 8) chatLog_.erase(chatLog_.begin());
            chatTimer_ = 8.0f;
        }
    }

    if (net_.state() == rornet::NetClient::ST_CONNECTED)
    {
        syncLocalNetStreams();
        auto mpUsers = net_.usersSnapshot();
        for (Actor& a : actors_)
        {
            if (!a.isRemote) continue;
            if (a.netUsername.empty() || a.netUsername == "Player")
            {
                for (const auto& u : mpUsers)
                    if ((int)u.uniqueid == a.netSourceId) { a.netUsername = u.username; a.netColor = u.colournum; break; }
            }
            uint64_t key = rornet::NetClient::StreamKey(a.netSourceId, a.netStreamId);
            rornet::RemoteStreamData rd;
            if (!net_.copyStreamData(key, rd)) continue;
            auto& nds = a.sim.nodesMut();
            int fw = std::min((int)nds.size(), a.sim.netFirstWheelNode());
            if (fw > 0)
            {
                nds[0].pos = {rd.refX, rd.refY, rd.refZ};
                for (int i = 1; i < fw && (size_t)(i - 1) * 3 + 2 < rd.curRel.size(); i++)
                    nds[i].pos = {rd.refX + rd.curRel[(i - 1) * 3 + 0], rd.refY + rd.curRel[(i - 1) * 3 + 1], rd.refZ + rd.curRel[(i - 1) * 3 + 2]};
            }
            a.sim.reconstructNetWheels(rd.curWheels);
            a.sim.applyNetworkState(rd.st.engine_speed, rd.st.engine_force, rd.st.engine_clutch,
                                    rd.st.engine_gear, rd.st.hydrodirstate, rd.st.brake,
                                    rd.st.wheelspeed, rd.st.flagmask, rd.st.lightmask);
        }
    }
}

void Game::drawScene(double dt)
{
    if (actors_.empty()) return;
    if (terrainDirty_ && selectedMapIdx_ >= 0 && !mapLoading_.load()) startMapLoadAsync(selectedMapIdx_);
    for (Actor& a : actors_) if (a.assetsDirty) loadActorAssets(a);

    Actor& cur = actors_[activeActor_];
    mini::Stats s = cur.sim.stats();
    bool curOk = s.finite && std::isfinite(s.com_x) && std::isfinite(s.com_y) && std::isfinite(s.com_z);
    if (curOk)
    {
        tgtX_ = s.com_x; tgtY_ = s.com_y; tgtZ_ = s.com_z;
        speedKmh_ = std::sqrt(s.vel_x * s.vel_x + s.vel_z * s.vel_z) * 3.6f;
    }
    float ox = tgtX_, oy = tgtY_, oz = tgtZ_, fx = 1, fy = 0, fz = 0, ux = 0, uy = 1, uz = 0, rx = 0, ry = 0, rz = 1;
    if (curOk) cur.sim.chassisFrame(ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz);

    float heading = std::atan2(fz, fx);
    chaseYaw_ += wrapPi(heading - chaseYaw_) * (float)std::min(1.0, dt * 3.0);

    float eye[3] = {0, 2, 0}, ctr[3] = {tgtX_, tgtY_ + 0.3f, tgtZ_}, upVec[3] = {0, 1, 0};
    float nearClip = (camMode_ == CAM_CINE) ? 0.15f : 0.45f;
    float fovRad = cfg_.fov3rdDeg * 3.14159265f / 180.0f;

    if (camMode_ == CAM_CHASE)
    {
        float a = chaseYaw_ + camYaw_;
        float pitch = std::max(0.03f, camPitch_);
        float cp = std::cos(pitch), sp = std::sin(pitch);
        eye[0] = tgtX_ - std::cos(a) * camDist_ * cp;
        eye[1] = tgtY_ + 0.6f + sp * camDist_;
        eye[2] = tgtZ_ - std::sin(a) * camDist_ * cp;
        if (terrain_.loaded)
        {
            float gy = 0; mini::V3 gn;
            terrain_.field.sample(eye[0], eye[2], gy, gn);
            if (eye[1] < gy + 0.5f) eye[1] = gy + 0.5f;
        }
        else if (eye[1] < 0.3f) eye[1] = 0.3f;
    }
    else if (camMode_ == CAM_CINE)
    {
        nearClip = 0.05f;
        fovRad = cfg_.fov1stDeg * 3.14159265f / 180.0f;
        if (cur.sim.hasCinecam())
            cur.sim.cinecamPosAt(cineIdx_, eye[0], eye[1], eye[2]);
        else
        {
            eye[0] = ox + fx * 0.65f + ux * 0.85f;
            eye[1] = oy + fy * 0.65f + uy * 0.85f;
            eye[2] = oz + fz * 0.65f + uz * 0.85f;
        }
        float cy = std::cos(camYaw_), sy = std::sin(camYaw_);
        float cp = std::cos(camPitch_), sp = std::sin(camPitch_);
        float hx = (fx * cy + rx * sy) * cp + ux * sp;
        float hy = (fy * cy + ry * sy) * cp + uy * sp;
        float hz = (fz * cy + rz * sy) * cp + uz * sp;
        ctr[0] = eye[0] + hx * 10.0f;
        ctr[1] = eye[1] + hy * 10.0f;
        ctr[2] = eye[2] + hz * 10.0f;
        upVec[0] = ux; upVec[1] = uy; upVec[2] = uz;
    }
    else if (camMode_ == CAM_WHEEL && !cur.sim.wheels().empty())
    {
        const auto& w = cur.sim.wheels()[0];
        const auto& nodes = cur.sim.nodes();
        float wx = (nodes[w.a1].pos.x + nodes[w.a2].pos.x) * 0.5f;
        float wy = (nodes[w.a1].pos.y + nodes[w.a2].pos.y) * 0.5f;
        float wz = (nodes[w.a1].pos.z + nodes[w.a2].pos.z) * 0.5f;
        float side = ((wx - ox) * rx + (wz - oz) * rz) >= 0.0f ? 1.0f : -1.0f;
        eye[0] = wx + rx * side * 1.45f - fx * 2.1f;
        eye[1] = wy + 0.45f;
        eye[2] = wz + rz * side * 1.45f - fz * 2.1f;
        ctr[0] = wx + fx * 0.9f; ctr[1] = wy; ctr[2] = wz + fz * 0.9f;
    }
    else
    {
        float a = chaseYaw_ + camYaw_;
        eye[0] = tgtX_ - std::cos(a) * camDist_ * 0.55f;
        eye[1] = tgtY_ + camDist_ * 1.65f;
        eye[2] = tgtZ_ - std::sin(a) * camDist_ * 0.55f;
    }

    float P[16], V[16];
    perspective(fovRad, (float)W_ / (float)H_, nearClip, 2500.0f, P);
    lookAt(eye, ctr, upVec, V);
    mul4(P, V, mvp_);
    camEye_[0] = eye[0]; camEye_[1] = eye[1]; camEye_[2] = eye[2];
    camRight_[0] = V[0]; camRight_[1] = V[4]; camRight_[2] = V[8];
    camUp_[0]    = V[1]; camUp_[1]    = V[5]; camUp_[2]    = V[9];
    camFwd_[0]   = -V[2]; camFwd_[1]  = -V[6]; camFwd_[2]  = -V[10];

    if (grabMode_ && grabNode_ < 0)
        hoverNode_ = pickNode(cur, cursorX_, cursorY_, 55.0f * sc_, hoverSX_, hoverSY_, hoverDist_);
    else if (!grabMode_)
        hoverNode_ = -1;

    float amb = (cfg_.timeOfDay == 0) ? 1.0f : (cfg_.timeOfDay == 1 ? 0.52f : 0.20f);
    float hPos[3] = {0, 0, 0}, hDir[3] = {0, 0, -1}, hRange = 80.0f, hPow = 0.0f;
    cur.sim.computeHeadlightBeam(hPos, hDir, hRange, hPow);
    if (hPow > 0.01f && cfg_.timeOfDay == 0) hPow *= 0.35f;

    glUseProgram(progTex_);
    glUniform1f(locTexAmb_, amb);
    glUniform1f(locTexEmissive_, 0.0f);
    glUniform3fv(locTexHeadPos_, 1, hPos);
    glUniform3fv(locTexHeadDir_, 1, hDir);
    glUniform1f(locTexHeadRange_, hRange);
    glUniform1f(locTexHeadPow_, hPow);

    glUseProgram(prog3d_);
    glUniform1f(loc3Amb_, amb);
    glUniform3fv(loc3HeadPos_, 1, hPos);
    glUniform3fv(loc3HeadDir_, 1, hDir);
    glUniform1f(loc3HeadRange_, hRange);
    glUniform1f(loc3HeadPow_, hPow);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    if (terrain_.loaded)
    {
        drawTerrain();
    }
    else
    {
        float R = 1200.0f;
        float g[6][6] = {
            {-R, 0, -R, 0.30f, 0.46f, 0.28f}, {R, 0, -R, 0.30f, 0.46f, 0.28f}, {R, 0, R, 0.30f, 0.46f, 0.28f},
            {-R, 0, -R, 0.30f, 0.46f, 0.28f}, {R, 0, R, 0.30f, 0.46f, 0.28f}, {-R, 0, R, 0.30f, 0.46f, 0.28f}};
        glUseProgram(prog3d_);
        glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
        if (dynVbo_)
        {
            uploadDynVBO(&g[0][0], sizeof(g));
            glEnableVertexAttribArray(loc3Pos_); glEnableVertexAttribArray(loc3Col_);
            glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)0);
            glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)(3 * sizeof(float)));
            glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.0f, 2.0f);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            glDisable(GL_POLYGON_OFFSET_FILL);
            glDisableVertexAttribArray(loc3Pos_); glDisableVertexAttribArray(loc3Col_);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        }

        const float cell = 5.0f; const int N = 24;
        float cx = std::floor(tgtX_ / cell) * cell, cz = std::floor(tgtZ_ / cell) * cell;
        for (int i = -N; i <= N; i++)
        {
            float k = (std::fabs((cx / cell + i) / 5.0f - std::round((cx / cell + i) / 5.0f)) < 0.01f) ? 0.30f : 0.22f;
            float kz = (std::fabs((cz / cell + i) / 5.0f - std::round((cz / cell + i) / 5.0f)) < 0.01f) ? 0.30f : 0.22f;
            line3(cx + i * cell, 0.02f, cz - N * cell, cx + i * cell, 0.02f, cz + N * cell, k, k + 0.12f, k);
            line3(cx - N * cell, 0.02f, cz + i * cell, cx + N * cell, 0.02f, cz + i * cell, kz, kz + 0.12f, kz);
        }
        if (!actors_.empty()) drawObstacles(actors_[0]);
    }

    for (Actor& a : actors_) if (!a.unstable) drawWheels3D(a);
    flushTris();

    // Обновляем и рисуем все непрозрачные текстурированные детали у всех машин
    for (Actor& a : actors_)
    {
        if (a.unstable) continue;
        const auto& nodes = a.sim.nodes();
        for (auto& fl : a.flexes)
        {
            fl.update(nodes);
            for (auto& fs : fl.subs) syncDynMeshGPU(fs.dynVerts, fs.indices, fs.vbo, fs.ibo, fs.gpuInited);
        }
        for (auto& pr : a.props) pr.update(a.sim, (float)dt);
        for (size_t wi = 0; wi < a.wheelMeshes.size() && wi < a.sim.wheels().size(); wi++)
        {
            if (!a.wheelHasMesh[wi]) continue;
            auto& wm = a.wheelMeshes[wi];
            wm.update(a.sim.wheels()[wi], nodes);
            if (wm.hasProcTire && !wm.tireIndices.empty())
                syncDynMeshGPU(wm.tireVerts, wm.tireIndices, wm.tireVbo, wm.tireIbo, wm.tireGpuInited);
        }

        auto drawMatSub = [&](unsigned vbo, unsigned ibo, int idxCnt, const ogremesh::SubMatInfo& m, const float* matMvp, const float* modM, float alphaOv) {
            if (m.ca <= 0.01f) return;
            bool flOn = (m.flareIdx >= 0) && isFlareActive(a.sim, m.flareIdx);
            unsigned tid = (flOn && m.texIdOn) ? m.texIdOn : m.texId;
            bool em = flOn || (m.flareIdx < 0 && m.hasEmissive);
            glUseProgram(progTex_);
            glUniform1f(locTexEmissive_, em ? 1.0f : 0.0f);
            drawStaticSub(vbo, ibo, idxCnt, tid, matMvp, m.cr, m.cg, m.cb, alphaOv < 1.0f ? std::min(m.ca, alphaOv) : m.ca, m.alphaTest, modM);
            if (em) glUniform1f(locTexEmissive_, 0.0f);
        };

        drawSubmesh3D(a);
        for (size_t wi = 0; wi < a.wheelMeshes.size(); wi++)
        {
            if (!a.wheelHasMesh[wi]) continue;
            const auto& wm = a.wheelMeshes[wi];
            float rimMvp[16];
            mul4(mvp_, wm.rimModelMat, rimMvp);
            for (const auto& rs : wm.rimSubs)
                if (!rs.mat.transparent) drawMatSub(rs.vbo, rs.ibo, rs.idxCount, rs.mat, rimMvp, wm.rimModelMat, 1.0f);
            if (wm.hasProcTire && !wm.tireIndices.empty())
                drawStaticSub(wm.tireVbo, wm.tireIbo, (int)wm.tireIndices.size(), wm.tireTexId, mvp_, 1, 1, 1, 1, false);
        }
        for (const auto& fl : a.flexes)
            for (const auto& fs : fl.subs)
                if (!fs.mat.transparent)
                    drawMatSub(fs.vbo, fs.ibo, (int)fs.indices.size(), fs.mat, mvp_, nullptr, 1.0f);
        for (const auto& pr : a.props)
        {
            float pMvp[16]; mul4(mvp_, pr.modelMat, pMvp);
            for (const auto& ps : pr.subs)
                if (!ps.mat.transparent)
                    drawMatSub(ps.vbo, ps.ibo, ps.idxCount, ps.mat, pMvp, pr.modelMat, 1.0f);
            if (pr.isWheel)
            {
                float wMvp[16]; mul4(mvp_, pr.wheelModelMat, wMvp);
                for (const auto& ws : pr.wheelSubs)
                    if (!ws.mat.transparent)
                        drawMatSub(ws.vbo, ws.ibo, ws.idxCount, ws.mat, wMvp, pr.wheelModelMat, 1.0f);
            }
        }
    }

    // Прозрачные стёкла, линзы и фары у всех машин
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (const Actor& a : actors_)
    {
        if (a.unstable) continue;
        auto drawMatSubT = [&](unsigned vbo, unsigned ibo, int idxCnt, const ogremesh::SubMatInfo& m, const float* matMvp, const float* modM) {
            if (m.ca <= 0.01f) return;
            bool flOn = (m.flareIdx >= 0) && isFlareActive(a.sim, m.flareIdx);
            unsigned tid = (flOn && m.texIdOn) ? m.texIdOn : m.texId;
            bool em = flOn || (m.flareIdx < 0 && m.hasEmissive);
            glUseProgram(progTex_);
            glUniform1f(locTexEmissive_, em ? 1.0f : 0.0f);
            drawStaticSub(vbo, ibo, idxCnt, tid, matMvp, m.cr, m.cg, m.cb, std::min(m.ca, 0.94f), m.alphaTest, modM);
            if (em) glUniform1f(locTexEmissive_, 0.0f);
        };
        for (const auto& wm : a.wheelMeshes)
        {
            float rimMvp[16]; mul4(mvp_, wm.rimModelMat, rimMvp);
            for (const auto& rs : wm.rimSubs)
                if (rs.mat.transparent) drawMatSubT(rs.vbo, rs.ibo, rs.idxCount, rs.mat, rimMvp, wm.rimModelMat);
        }
        for (const auto& fl : a.flexes)
            for (const auto& fs : fl.subs)
                if (fs.mat.transparent)
                    drawMatSubT(fs.vbo, fs.ibo, (int)fs.indices.size(), fs.mat, mvp_, nullptr);
        for (const auto& pr : a.props)
        {
            float pMvp[16]; mul4(mvp_, pr.modelMat, pMvp);
            for (const auto& ps : pr.subs)
                if (ps.mat.transparent)
                    drawMatSubT(ps.vbo, ps.ibo, ps.idxCount, ps.mat, pMvp, pr.modelMat);
            if (pr.isWheel)
            {
                float wMvp[16]; mul4(mvp_, pr.wheelModelMat, wMvp);
                for (const auto& ws : pr.wheelSubs)
                    if (ws.mat.transparent)
                        drawMatSubT(ws.vbo, ws.ibo, ws.idxCount, ws.mat, wMvp, pr.wheelModelMat);
            }
        }
    }
    for (const Actor& a : actors_) if (!a.unstable) drawFlares3D(a);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    if (showWire_ || grabMode_)
    {
        for (const Actor& a : actors_)
        {
            const auto& nodes = a.sim.nodes();
            for (const auto& b : a.sim.beams())
            {
                if (b.broken || b.disabled) continue;
                bool tyre = nodes[b.n1].tyre || nodes[b.n2].tyre;
                if (!showWire_ && tyre) continue;
                const auto& p = nodes[b.n1].pos; const auto& q = nodes[b.n2].pos;
                float cr = 0.92f, cg = 0.92f, cb = 0.95f;
                if (tyre) { cr = 1.0f; cg = 0.62f; cb = 0.12f; }
                else if (b.hydro) { cr = 0.2f; cg = 0.9f; cb = 1.0f; }
                if (b.L > 1e-4f)
                {
                    float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
                    float len = std::sqrt(dx * dx + dy * dy + dz * dz);
                    float st = (len - b.L) / b.L;
                    float k = std::min(1.0f, std::fabs(st) * 25.0f);
                    if (st > 0) { cr += (1.0f - cr) * k; cg *= (1 - k); cb *= (1 - k); }
                    else { cr *= (1 - k); cg *= (1 - k * 0.3f); cb += (1.0f - cb) * k; }
                }
                line3(p.x, p.y, p.z, q.x, q.y, q.z, cr, cg, cb);
            }
        }
    }
    for (size_t ai = 0; ai < actors_.size(); ai++)
    {
        const auto& nA = actors_[ai].sim.nodes();
        for (const auto& h : actors_[ai].sim.hooks())
        {
            if (h.state != 0 && h.target_actor >= 0 && h.target_actor < (int)actors_.size())
            {
                const auto& nB = actors_[h.target_actor].sim.nodes();
                if (h.def.node >= 0 && h.def.node < (int)nA.size() && h.target_node >= 0 && h.target_node < (int)nB.size())
                    line3(nA[h.def.node].pos.x, nA[h.def.node].pos.y, nA[h.def.node].pos.z,
                          nB[h.target_node].pos.x, nB[h.target_node].pos.y, nB[h.target_node].pos.z, 1.0f, 0.85f, 0.1f);
            }
        }
        for (const auto& t : actors_[ai].sim.ties())
        {
            if (t.tied && t.target_actor >= 0 && t.target_actor < (int)actors_.size())
            {
                const auto& rps = actors_[t.target_actor].sim.ropables();
                const auto& nB = actors_[t.target_actor].sim.nodes();
                if (t.def.root_node >= 0 && t.def.root_node < (int)nA.size() && t.target_ropable >= 0 && t.target_ropable < (int)rps.size())
                {
                    int tn = rps[t.target_ropable].node;
                    if (tn >= 0 && tn < (int)nB.size())
                        line3(nA[t.def.root_node].pos.x, nA[t.def.root_node].pos.y, nA[t.def.root_node].pos.z,
                              nB[tn].pos.x, nB[tn].pos.y, nB[tn].pos.z, 0.25f, 0.95f, 0.45f);
                }
            }
        }
    }
    if (!waypoints_.empty() && (recWaypoints_ || showWire_))
    {
        for (size_t wi = 0; wi < waypoints_.size(); wi++)
        {
            const auto& wp = waypoints_[wi];
            float wy = wp.y;
            if (terrain_.loaded) { mini::V3 gn; terrain_.field.sample(wp.x, wp.z, wy, gn); wy += 0.6f; }
            else wy = 0.6f;
            diamond3(wp.x, wy, wp.z, 0.45f, 0.2f, 0.95f, 0.45f);
            if (wi + 1 < waypoints_.size())
            {
                const auto& wn = waypoints_[wi + 1];
                float wny = wn.y;
                if (terrain_.loaded) { mini::V3 gn; terrain_.field.sample(wn.x, wn.z, wny, gn); wny += 0.6f; }
                else wny = 0.6f;
                line3(wp.x, wy, wp.z, wn.x, wny, wn.z, 0.2f, 0.85f, 0.95f);
            }
        }
    }
    drawGrab3D(cur);
    glUseProgram(prog3d_);
    glUniform1f(loc3Amb_, 1.0f);
    glUniform1f(loc3HeadPow_, 0.0f);
    flushLines();
    glDisable(GL_DEPTH_TEST);
}

void Game::drawFlares3D(const Actor& a)
{
    if (!glowTex_) return;
    const auto& nodes = a.sim.nodes();
    if (nodes.empty()) return;
    int hl = a.sim.headlightMode(), bl = a.sim.blinkMode();
    bool brk = (a.sim.brakeInput() > 0.05f || a.sim.controls.brake > 0.05f);
    bool rev = (a.sim.hasEngine() && a.sim.gear() < 0 && a.sim.engineRunning());
    bool fog = a.sim.foglights(), bcn = a.sim.beacons();

    struct Glow { float x, y, z, sz, r, g, b, alpha; };
    std::vector<Glow> glows;
    for (const auto& fl : a.sim.flares())
    {
        if (fl.ref < 0 || fl.nx < 0 || fl.ny < 0 ||
            fl.ref >= (int)nodes.size() || fl.nx >= (int)nodes.size() || fl.ny >= (int)nodes.size()) continue;
        bool on = false;
        switch (fl.type)
        {
        case mini::SimFlare::HEADLIGHT:     on = (hl >= 1); break;
        case mini::SimFlare::HIGH_BEAM:     on = (hl >= 2); break;
        case mini::SimFlare::FOG_LIGHT:     on = fog; break;
        case mini::SimFlare::SIDELIGHT:     on = (hl >= 1); break;
        case mini::SimFlare::TAIL_LIGHT:    on = (hl >= 1); break;
        case mini::SimFlare::BRAKE_LIGHT:   on = brk; break;
        case mini::SimFlare::REVERSE_LIGHT: on = rev; break;
        case mini::SimFlare::BLINKER_LEFT:  on = (bl == 1 || bl == 3); break;
        case mini::SimFlare::BLINKER_RIGHT: on = (bl == 2 || bl == 3); break;
        case mini::SimFlare::USER:          on = (hl >= 1); break;
        case mini::SimFlare::DASHBOARD:     on = (hl >= 1); break;
        }
        if (!on) continue;
        if (fl.blink_delay > 0.01f && std::fmod(lightAnimSec_, (double)fl.blink_delay * 2.0) >= (double)fl.blink_delay) continue;
        mini::V3 dx = nodes[fl.nx].pos - nodes[fl.ref].pos, dy = nodes[fl.ny].pos - nodes[fl.ref].pos;
        mini::V3 nm = mini::norm(mini::cross(dy, dx));
        float ozEff = (std::fabs(fl.oz - 1.0f) < 1e-4f) ? 0.03f : std::fmax(-0.25f, std::fmin(0.25f, fl.oz));
        mini::V3 wp = nodes[fl.ref].pos + dx * fl.ox + dy * fl.oy + nm * ozEff;
        glows.push_back({wp.x, wp.y, wp.z, std::max(0.18f, fl.size * 0.68f), fl.cr, fl.cg, fl.cb, 0.92f});
    }
    if (bcn)
    {
        for (const auto& pr : a.props)
        {
            if (pr.def.beacon_type == 0) continue;
            float px = pr.modelMat[12], py = pr.modelMat[13] + 0.14f, pz = pr.modelMat[14];
            if (pr.def.beacon_type == 'p')
            {
                bool leftOn = std::fmod(lightAnimSec_, 0.36) < 0.18;
                float rx = pr.modelMat[0], rz = pr.modelMat[2];
                glows.push_back({px - rx * 0.35f, py, pz - rz * 0.35f, 0.80f, 0.15f, 0.45f, 1.0f, leftOn ? 0.95f : 0.15f});
                glows.push_back({px + rx * 0.35f, py, pz + rz * 0.35f, 0.80f, 1.0f, 0.10f, 0.10f, leftOn ? 0.15f : 0.95f});
            }
            else
            {
                float pulse = 0.55f + 0.45f * (float)std::sin(lightAnimSec_ * 12.0);
                glows.push_back({px, py, pz, 0.72f, pr.def.br, pr.def.bg, pr.def.bb, pulse});
            }
        }
    }
    if (glows.empty()) return;
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glUseProgram(progTex_);
    glUniform1f(locTexEmissive_, 1.0f);
    for (const Glow& g : glows)
    {
        float hs = g.sz * 0.5f;
        float rx = camRight_[0]*hs, ry = camRight_[1]*hs, rz = camRight_[2]*hs;
        float ux = camUp_[0]*hs, uy = camUp_[1]*hs, uz = camUp_[2]*hs;
        float v[32] = {
            g.x-rx-ux, g.y-ry-uy, g.z-rz-uz, 0,1,0, 0,0,  g.x+rx-ux, g.y+ry-uy, g.z+rz-uz, 0,1,0, 1,0,
            g.x+rx+ux, g.y+ry+uy, g.z+rz+uz, 0,1,0, 1,1,  g.x-rx+ux, g.y-ry+uy, g.z-rz+uz, 0,1,0, 0,1
        };
        uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
        drawTexturedBatch(v, idx, 6, glowTex_, g.r, g.g, g.b, g.alpha, false, 4);
    }
    glUniform1f(locTexEmissive_, 0.0f);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void Game::updateAudio(double dt)
{
    bool active = (state_ == DRIVE && cfg_.enableSound && !actors_.empty());
    sound_.setDriveActive(active);
    if (!active) return;

    bool hornHeld = (cfg_.enableKeyboard && keys_[cfg_.keyBinds[KA_HORN]]);
    for (const auto& kv : touches_)
        for (const Btn& b : btns_)
            if (b.id == B_HORN && b.r.hit(kv.second.x, kv.second.y)) hornHeld = true;

    for (size_t i = 0; i < actors_.size(); i++)
    {
        Actor& a = actors_[i];
        if (a.audioId < 0) continue;

        mini::Stats st = a.sim.stats();
        float dx = st.com_x - camEye_[0], dy = st.com_y - camEye_[1], dz = st.com_z - camEye_[2];
        float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        float pan = (dist > 0.5f) ? ((dx * camRight_[0] + dy * camRight_[1] + dz * camRight_[2]) / dist) : 0.0f;

        sound::SoundEngine::FrameAudioCmd c;
        c.dist = (i == (size_t)activeActor_) ? 0.0f : dist;
        c.pan = pan;
        if (a.starterTimer > 0.0f) a.starterTimer -= (float)dt;
        c.starter = (a.starterTimer > 0.0f) || a.sim.engineStarter();
        c.engine = a.sim.engineRunning();
        c.ignition = a.sim.engineContact();
        c.hasEng = a.sim.hasEngine();
        if (c.hasEng)
        {
            c.rpm = a.sim.engineRpm();
            c.inj = a.sim.injectorRatio();
            c.torque = std::fabs(a.sim.engineTorque());
            c.turbo = c.rpm * (0.4f + 0.6f * c.inj) * 15.0f;
            int g = a.sim.gear();
            if (g != a.prevGear) { c.shiftOnce = true; a.prevGear = g; }
            if (a.sim.consumeShiftSound()) c.shiftOnce = true;
            c.gearSlideOnce = a.sim.consumeGearSlideSound();
            c.airPurgeOnce = a.sim.consumeAirPurgeSound();
            c.rev = (g < 0 && c.engine);
        }
        float pw = a.sim.commandPumpWork();
        if (pw > 0.0f) c.pumpVal = std::max(1.0f, 660.0f * (1.0f - pw * 0.01f));
        c.airKts = std::hypot(st.vel_x, st.vel_z) * 1.94384f;
        c.wheelKmh = std::fabs(a.sim.wheelSpeed()) * 3.6f;

        bool hb = a.sim.controls.handbrake;
        if (hb != a.prevHandbrake) { c.hasParkEvt = true; c.park = hb; a.prevHandbrake = hb; }
        bool brkIn = (a.sim.controls.brake > 0.1f);
        if (brkIn != a.prevBrake) { c.hasBrakeEvt = true; c.brake = brkIn; a.prevBrake = brkIn; }

        c.alb = a.sim.albActive();
        c.tc = a.sim.tcActive();
        c.horn = a.isRemote ? a.sim.netRemoteHorn() : (i == (size_t)activeActor_ && hornHeld);
        c.turnSignal = (a.sim.blinkMode() != 0);
        float sc = a.sim.tyreSlipAvg() - 4.2f;
        if (sc > 0.0f) c.screechVal = sc / 4.2f;
        a.sim.consumeDamageAudio(c.creakVal, c.breakVal);

        sound_.applyActorFrame(a.audioId, c);
    }
}

void Game::drawDrive(double dt)
{
    if (actors_.empty()) { state_ = MENU; sound_.setDriveActive(false); return; }
    updateControls();
    stepPhysics(dt);
    drawScene(dt);
    updateAudio(dt);

    const Actor& cur = actors_[activeActor_];
    float m = 12 * sc_;
    char b[128];
    std::snprintf(b, sizeof(b), "%.0f km/h", speedKmh_);
    float ts = 3.8f * sc_;
    text((W_ - textWidth(b, ts)) * 0.5f, m, b, ts, 1, 1, 1);

    if (cur.sim.hasEngine())
    {
        int g = cur.sim.gear();
        std::string gs = g < 0 ? "R" : (g == 0 ? "N" : std::to_string(g));
        float bw = 210 * sc_, bh = 11 * sc_, bx = (W_ - bw) * 0.5f, by = m + 64 * sc_;
        float frac = std::min(1.0f, cur.sim.engineRpm() / std::max(1.0f, cur.sim.engineMaxRpm()));
        rect(bx, by, bw, bh, 0.05f, 0.07f, 0.1f, 0.72f);
        rect(bx, by, bw * frac, bh, frac > 0.9f ? 0.96f : 0.24f, frac > 0.9f ? 0.28f : 0.86f, frac > 0.9f ? 0.28f : 0.48f, 0.95f);
        drawOutlineRect(bx, by, bw, bh, 1.2f * sc_, 0.35f, 0.45f, 0.58f, 0.7f);
        std::snprintf(b, sizeof(b), "%.0f rpm", cur.sim.engineRpm());
        text(bx, by + bh + 3 * sc_, b, 1.25f * sc_, 0.9f, 0.94f, 0.98f);
        if (!cur.sim.engineContact())
            text(bx + 90 * sc_, by + bh + 3 * sc_, "IGN OFF", 1.25f * sc_, 1.0f, 0.35f, 0.35f);
        else if (!cur.sim.engineRunning())
            text(bx + 90 * sc_, by + bh + 3 * sc_, cur.sim.engineStarter() ? "CRANK..." : "STALL", 1.25f * sc_, 1.0f, 0.72f, 0.25f);
        else if (cur.sim.gearboxMode() != 0)
            text(bx + 90 * sc_, by + bh + 3 * sc_, cur.sim.gearboxMode() == 1 ? "SEMI" : "MAN", 1.25f * sc_, 0.38f, 0.88f, 0.96f);
        text(bx + bw + 8 * sc_, by - 8 * sc_, gs, 3.8f * sc_, 1, 0.85f, 0.3f);
    }
    {
        float rxOff = W_ - m - 98 * sc_;
        if (camMode_ == CAM_CINE)
        {
            std::snprintf(b, sizeof(b), "FOV %.0f", cfg_.fov1stDeg);
            float fw = textWidth(b, 1.3f * sc_);
            rxOff -= fw + 10 * sc_;
            text(rxOff + 10 * sc_, m + 9 * sc_, b, 1.3f * sc_, 0.65f, 0.88f, 0.96f);
        }
        if (curFps_ > 0.5f)
        {
            if (cfg_.fpsLimit > 0) std::snprintf(b, sizeof(b), "%.0f/%d FPS", curFps_, cfg_.fpsLimit);
            else std::snprintf(b, sizeof(b), "%.0f FPS", curFps_);
            text(rxOff - textWidth(b, 1.25f * sc_), m + 9 * sc_, b, 1.25f * sc_, 0.72f, 0.86f, 0.95f);
        }
    }
    if (cur.sim.brokenBeams() > 0)
    {
        std::snprintf(b, sizeof(b), "damage: %d beams broken", cur.sim.brokenBeams());
        text(m, H_ * 0.52f, b, 1.4f * sc_, 1.0f, 0.48f, 0.30f);
    }
    std::string nm = fit(cur.name, W_ * 0.46f, 1.45f * sc_);
    text((W_ - textWidth(nm, 1.45f * sc_)) * 0.5f, m + 38 * sc_, nm, 1.45f * sc_, 0.85f, 0.92f, 0.98f);

    if (rtFactor_ < 0.95)
    {
        std::snprintf(b, sizeof(b), "slow motion x%.2f", rtFactor_);
        text((W_ - textWidth(b, 1.25f * sc_)) * 0.5f, m + 88 * sc_, b, 1.25f * sc_, 1, 0.8f, 0.3f);
    }
    if (cur.unstable) text((W_ - textWidth("SIMULATION BLEW UP - press RESET", 2.0f * sc_)) * 0.5f, H_ * 0.4f, "SIMULATION BLEW UP - press RESET", 2.0f * sc_, 1, 0.3f, 0.3f);

    if (!showMap_)
    {
        for (size_t i = 0; i < actors_.size(); i++)
        {
            const Actor& a = actors_[i];
            if (!a.isRemote) continue;
            mini::Stats st = a.sim.stats();
            float dx = st.com_x - camEye_[0], dy = st.com_y - camEye_[1], dz = st.com_z - camEye_[2];
            float dist0 = std::sqrt(dx * dx + dy * dy + dz * dz);
            float yOff = st.max_y + 0.65f + dist0 * 0.014f;
            float sx = 0, sy = 0, dist = 0;
            if (projectWorld(st.com_x, yOff, st.com_z, sx, sy, dist) && dist < 3500.0f)
            {
                float cr, cg, cb;
                MpColorRGB(a.netColor, cr, cg, cb);
                std::string lbl = a.netUsername.empty() ? "Player" : a.netUsername;
                float nts = 1.45f * sc_, nw = textWidth(lbl, nts);
                rect(sx - nw * 0.5f - 5 * sc_, sy - 3 * sc_, nw + 10 * sc_, 18 * sc_, 0.04f, 0.06f, 0.10f, 0.78f);
                drawOutlineRect(sx - nw * 0.5f - 5 * sc_, sy - 3 * sc_, nw + 10 * sc_, 18 * sc_, 1.0f * sc_, cr, cg, cb, 0.85f);
                text(sx - nw * 0.5f, sy, lbl, nts, cr, cg, cb);
            }
        }
    }
    if (net_.state() == rornet::NetClient::ST_CONNECTED && !chatLog_.empty() && chatTimer_ > 0.0f)
    {
        chatTimer_ -= (float)dt;
        float cy = m + 115 * sc_, cw = std::min(W_ * 0.45f, 360.0f * sc_);
        rect(m, cy, cw, (float)chatLog_.size() * 16 * sc_ + 6 * sc_, 0.04f, 0.06f, 0.10f, 0.70f);
        for (size_t ci = 0; ci < chatLog_.size(); ci++)
            text(m + 6 * sc_, cy + 4 * sc_ + (float)ci * 16 * sc_, fit(chatLog_[ci], cw - 12 * sc_, 1.25f * sc_), 1.25f * sc_, 0.92f, 0.96f, 1.0f);
    }
    drawGrabCursorUI(cur);

    if (showCmdPanel_ && !cur.sim.commandPairs().empty())
    {
        const auto& pairs = cur.sim.commandPairs();
        const int perPage = 4;
        int totalPages = ((int)pairs.size() + perPage - 1) / perPage;
        int pIdx = std::min(cmdPage_, std::max(0, totalPages - 1));
        int start = pIdx * perPage, end = std::min((int)pairs.size(), start + perPage);

        float bs = cfg_.btnScale, pad = 10 * sc_;
        float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, bs));
        float row3y = m + (topH + pad * 0.55f) * 2.0f;
        float cw = std::min(W_ * 0.40f, 225.0f * sc_), ch = topH * 0.88f, bsq = ch * 1.15f;
        float cx = W_ - m - cw, cy = row3y + (grabMode_ ? (topH * 1.85f) : 0.0f);
        float panelH = (float)(end - start) * (ch + pad * 0.45f) + (totalPages > 1 ? ch * 0.95f : 0.0f) + 6 * sc_;
        rect(cx - 6 * sc_, cy - 4 * sc_, cw + 12 * sc_, panelH, 0.05f, 0.08f, 0.13f, 0.80f);
        drawOutlineRect(cx - 6 * sc_, cy - 4 * sc_, cw + 12 * sc_, panelH, 1.2f * sc_, 0.3f, 0.7f, 0.95f, 0.7f);
        for (int pi = start; pi < end; pi++)
        {
            const auto& cp = pairs[pi];
            char lbl[48];
            if (!cp.description.empty()) std::snprintf(lbl, sizeof(lbl), "%s", cp.description.c_str());
            else std::snprintf(lbl, sizeof(lbl), "CMD %d/%d", cp.key1, cp.key2);
            text(cx, cy + (ch - 12 * sc_) * 0.5f, fit(lbl, cw - bsq * 2 - pad * 0.8f, 1.35f * sc_), 1.35f * sc_, 0.92f, 0.95f, 1.0f);
            cy += ch + pad * 0.45f;
        }
    }

    if (mapToastTimer_ > 0.0f)
    {
        mapToastTimer_ -= (float)dt;
        float tw = textWidth(mapToastMsg_, 1.5f * sc_);
        rect((W_ - tw) * 0.5f - 10 * sc_, H_ * 0.16f - 4 * sc_, tw + 20 * sc_, 22 * sc_, 0.05f, 0.15f, 0.10f, 0.85f);
        text((W_ - tw) * 0.5f, H_ * 0.16f, mapToastMsg_, 1.5f * sc_, 0.35f, 0.96f, 0.55f);
    }
    if (showMap_) drawSurveyMap();
    for (const Btn& bt : btns_)
    {
        bool pressed = false;
        for (auto& kv : touches_) if (bt.r.hit(kv.second.x, kv.second.y)) pressed = true;
        bool active = (bt.id == B_GEAR && cur.gearMode != 1) ||
                      (bt.id == B_CAM && camMode_ != CAM_CHASE) ||
                      (bt.id == B_WIRE && showWire_) ||
                      (bt.id == B_CTRL_TOG && showCtrlPanel_) ||
                      (bt.id == B_CMD_TOG && showCmdPanel_) ||
                      (bt.id == B_GRAB && grabMode_) ||
                      (bt.id == B_GRAB_HOLD && holdGrab_) ||
                      (bt.id == B_GRAB_PWR && grabPwrIdx_ > 0);
        drawButton(bt, pressed, active);
    }
}


Game::Rect Game::surveyMapRect() const
{
    float s = std::max(180.0f * sc_, std::min((float)W_ - 250.0f * sc_, (float)H_ - 64.0f * sc_));
    return {(W_ - s) * 0.5f, (H_ - s) * 0.5f + 12.0f * sc_, s, s};
}

void Game::getSurveyBounds(float& x0, float& z0, float& x1, float& z1) const
{
    if (terrain_.loaded)
    {
        float wx = std::max(10.0f, terrain_.field.worldX);
        float wz = std::max(10.0f, terrain_.field.worldZ);
        if (mapZoom_ <= 1.05f)
        {
            x0 = 0.0f; z0 = 0.0f; x1 = wx; z1 = wz;
            return;
        }
        float sx = wx / mapZoom_, sz = wz / mapZoom_;
        float cx = std::max(sx * 0.5f, std::min(wx - sx * 0.5f, mapCenterX_));
        float cz = std::max(sz * 0.5f, std::min(wz - sz * 0.5f, mapCenterZ_));
        x0 = cx - sx * 0.5f; x1 = cx + sx * 0.5f;
        z0 = cz - sz * 0.5f; z1 = cz + sz * 0.5f;
    }
    else
    {
        float half = 200.0f / std::max(1.0f, mapZoom_);
        x0 = mapCenterX_ - half; x1 = mapCenterX_ + half;
        z0 = mapCenterZ_ - half; z1 = mapCenterZ_ + half;
    }
}

void Game::drawSurveyMap()
{
    Rect mr = surveyMapRect();
    float pad = 8.0f * sc_;
    rect(0, 0, (float)W_, (float)H_, 0.02f, 0.03f, 0.05f, 0.55f);
    rect(mr.x - pad, mr.y - 26 * sc_, mr.w + 2 * pad, mr.h + 26 * sc_ + pad, 0.06f, 0.09f, 0.14f, 0.96f);
    drawOutlineRect(mr.x - pad, mr.y - 26 * sc_, mr.w + 2 * pad, mr.h + 26 * sc_ + pad, 1.5f * sc_, 0.25f, 0.72f, 0.95f, 0.9f);
    std::string hdr = (terrain_.loaded ? ("MAP: " + terrain_.name) : "MAP: Flat Test Arena") + "  |  Tap anywhere to TELEPORT";
    text(mr.x, mr.y - 20 * sc_, fit(hdr, mr.w, 1.35f * sc_), 1.35f * sc_, 0.85f, 0.95f, 1.0f);

    float x0, z0, x1, z1;
    getSurveyBounds(x0, z0, x1, z1);

    // Рисуем фон карты (текстуру террейна или сетку плоской арены)
    if (terrain_.loaded && terrain_.surveyTex)
    {
        flushUI();
        float wx = std::max(10.0f, terrain_.field.worldX), wz = std::max(10.0f, terrain_.field.worldZ);
        float u0 = x0 / wx, u1 = x1 / wx, v0 = z0 / wz, v1 = z1 / wz;
        float quad[4 * 8] = {
            mr.x,        mr.y,        0, 0,0,1, u0, v0,
            mr.x + mr.w, mr.y,        0, 0,0,1, u1, v0,
            mr.x + mr.w, mr.y + mr.h, 0, 0,0,1, u1, v1,
            mr.x,        mr.y + mr.h, 0, 0,0,1, u0, v1
        };
        uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
        float savedMvp[16];
        std::memcpy(savedMvp, mvp_, sizeof(mvp_));
        std::memset(mvp_, 0, sizeof(mvp_));
        mvp_[0] = 2.0f / (float)W_; mvp_[5] = -2.0f / (float)H_; mvp_[10] = -1.0f;
        mvp_[12] = -1.0f; mvp_[13] = 1.0f; mvp_[15] = 1.0f;
        glDisable(GL_DEPTH_TEST);
        glUseProgram(progTex_);
        glUniform1f(locTexEmissive_, 1.0f);
        drawTexturedBatch(quad, idx, 6, terrain_.surveyTex, 1.0f, 1.0f, 1.0f, 1.0f, false, 4);
        glUniform1f(locTexEmissive_, 0.0f);
        std::memcpy(mvp_, savedMvp, sizeof(mvp_));
    }
    else
    {
        rect(mr.x, mr.y, mr.w, mr.h, 0.14f, 0.22f, 0.15f, 1.0f);
        for (int g = 1; g < 8; g++)
        {
            float gx = mr.x + mr.w * ((float)g / 8.0f), gy = mr.y + mr.h * ((float)g / 8.0f);
            rect(gx, mr.y, 1.0f, mr.h, 0.24f, 0.34f, 0.25f, 0.6f);
            rect(mr.x, gy, mr.w, 1.0f, 0.24f, 0.34f, 0.25f, 0.6f);
        }
    }
    drawOutlineRect(mr.x, mr.y, mr.w, mr.h, 1.2f * sc_, 0.35f, 0.55f, 0.72f, 0.85f);

    auto toMap = [&](float wx, float wz, float& sx, float& sy) {
        sx = mr.x + ((wx - x0) / std::max(1.0f, x1 - x0)) * mr.w;
        sy = mr.y + ((wz - z0) / std::max(1.0f, z1 - z0)) * mr.h;
    };

    // Локальные и заспавненные удалённые машины
    std::vector<int> drawnRemoteSources;
    for (size_t i = 0; i < actors_.size(); i++)
    {
        const Actor& a = actors_[i];
        mini::Stats st = a.sim.stats();
        float sx = 0, sy = 0;
        toMap(st.com_x, st.com_z, sx, sy);
        if (!mr.hit(sx, sy)) continue;

        float cr = 1.0f, cg = 0.72f, cb = 0.18f;
        std::string lbl;
        if ((int)i == activeActor_ && !a.isRemote)
        {
            cr = 0.22f; cg = 0.98f; cb = 0.48f;
            lbl = "YOU";
        }
        else if (a.isRemote)
        {
            MpColorRGB(a.netColor, cr, cg, cb);
            lbl = a.netUsername.empty() ? "Player" : a.netUsername;
            drawnRemoteSources.push_back(a.netSourceId);
        }
        else
        {
            lbl = (a.ai.mode != rorai::AI_OFF) ? "AI" : fit(a.name, 70 * sc_, 1.15f * sc_);
        }

        float fx = 1, fz = 0; a.sim.forward(fx, fz);
        float rx = -fz, rz = fx;
        float sz = ((int)i == activeActor_) ? 7.0f * sc_ : 5.5f * sc_;
        float tipX = sx + fx * sz * 1.4f, tipY = sy + fz * sz * 1.4f;
        float p1x = sx - fx * sz + rx * sz * 0.8f, p1y = sy - fz * sz + rz * sz * 0.8f;
        float p2x = sx - fx * sz - rx * sz * 0.8f, p2y = sy - fz * sz - rz * sz * 0.8f;
        float tv[18] = {
            tipX, tipY, cr, cg, cb, 1.0f,
            p1x,  p1y,  cr, cg, cb, 1.0f,
            p2x,  p2y,  cr, cg, cb, 1.0f
        };
        uiVerts_.insert(uiVerts_.end(), tv, tv + 18);

        if (!lbl.empty())
        {
            float lw = textWidth(lbl, 1.2f * sc_);
            float lx = std::min(mr.x + mr.w - lw - 4 * sc_, std::max(mr.x + 2 * sc_, sx + 9 * sc_));
            float ly = std::min(mr.y + mr.h - 15 * sc_, std::max(mr.y + 2 * sc_, sy - 6 * sc_));
            rect(lx - 2 * sc_, ly - 2 * sc_, lw + 4 * sc_, 14 * sc_, 0.04f, 0.06f, 0.10f, 0.78f);
            text(lx, ly, lbl, 1.2f * sc_, cr, cg, cb);
        }
    }

    // Удалённые MP-игроки, чьи моды не установлены у нас (по сырым позициям VehicleState)
    if (net_.state() == rornet::NetClient::ST_CONNECTED)
    {
        auto mpUsers = net_.usersSnapshot();
        auto streams = net_.streamsSnapshot();
        for (const auto& kv : streams)
        {
            const auto& rd = kv.second;
            bool already = false;
            for (int sid : drawnRemoteSources) if (sid == rd.source) { already = true; break; }
            if (already) continue;
            float sx = 0, sy = 0;
            toMap(rd.refX, rd.refZ, sx, sy);
            if (!mr.hit(sx, sy)) continue;
            std::string uname = "Player"; int ucol = 0;
            for (const auto& u : mpUsers)
                if ((int)u.uniqueid == rd.source) { uname = u.username; ucol = u.colournum; break; }
            float cr, cg, cb; MpColorRGB(ucol, cr, cg, cb);
            float d = 5.0f * sc_;
            rect(sx - d, sy - d, d * 2, d * 2, cr, cg, cb, 1.0f);
            float lw = textWidth(uname, 1.2f * sc_);
            float lx = std::min(mr.x + mr.w - lw - 4 * sc_, std::max(mr.x + 2 * sc_, sx + 8 * sc_));
            float ly = std::min(mr.y + mr.h - 15 * sc_, std::max(mr.y + 2 * sc_, sy - 6 * sc_));
            rect(lx - 2 * sc_, ly - 2 * sc_, lw + 4 * sc_, 14 * sc_, 0.04f, 0.06f, 0.10f, 0.78f);
            text(lx, ly, uname, 1.2f * sc_, cr, cg, cb);
        }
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
    if (dt > 0.0 && dt < 1.0)
    {
        fpsAccum_ += dt;
        fpsFrames_++;
        if (fpsAccum_ >= 0.35)
        {
            curFps_ = (float)((double)fpsFrames_ / fpsAccum_);
            fpsAccum_ = 0.0;
            fpsFrames_ = 0;
        }
    }
    dt = std::min(dt, 0.05);
    {
        std::vector<TextEvt> ins;
        {
            std::lock_guard<std::mutex> lk(textInputMtx_);
            ins.swap(pendingTextInputs_);
        }
        for (const auto& ev : ins)
        {
            int rid = ev.reqId;
            std::string val = ev.text;
            while (!val.empty() && (val.back() == '\r' || val.back() == '\n')) val.pop_back();
            if (rid == 0)      { activeInputReq_ = 0; }
            else if (rid == 1) { cfg_.mpHost = val.substr(0, 64); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 2) { int p = std::atoi(val.c_str()); cfg_.mpPort = (p > 0 && p <= 65535) ? p : 12000; mpPortStr_ = std::to_string(cfg_.mpPort); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 3) { cfg_.mpPass = val.substr(0, 40); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 4) { cfg_.mpUser = val.substr(0, 32); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 5) { cfg_.mpToken = val.substr(0, 64); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 6) { repo_.search_ = val.substr(0, 48); repo_.applyFilterAndSort(); scroll_ = 0; }
            else if (rid == 7) { if (!val.empty()) { net_.sendChat(val.substr(0, 200)); chatTimer_ = 8.0f; } if (ev.submit) activeInputReq_ = 0; }
        }
    }
    netClockSec_ += dt;
    pollNetwork();
    if (pendingClearCars_ && !mapLoading_.load() && !mapUploading_)
    {
        pendingClearCars_ = false;
        for (int i = (int)actors_.size() - 1; i >= 0; i--)
        {
            if (actors_[i].isRemote) continue;
            if (actors_[i].netStreamId) net_.unregisterStream(actors_[i].netStreamId);
            clearActorAssets(actors_[i]);
            actors_.erase(actors_.begin() + i);
        }
        rebuildPairCaches(); activeActor_ = 0;
        status_ = "Local vehicles cleared";
    }
    if (pendingMapIdx_ != -999 && !mapLoading_.load() && !mapUploading_)
    {
        int mIdx = pendingMapIdx_;
        pendingMapIdx_ = -999;
        selectMap(mIdx);
    }
    pollMapLoad();
    {
        bool installedNew = false;
        if (repo_.poll(installedNew) && installedNew) rescan();
    }
    if (pendingSpawnIdx_ >= 0 && !mapLoading_.load() && !mapUploading_)
    {
        if (pendingSpawnWait_ > 0) pendingSpawnWait_--;
        else
        {
            int idx = pendingSpawnIdx_;
            bool add = pendingSpawnAdd_;
            pendingSpawnIdx_ = -1;
            rorai::AIMode am = (spawnMode_ == SP_AI_LOOP) ? rorai::AI_LOOP : ((spawnMode_ == SP_AI_CHASE) ? rorai::AI_CHASE : rorai::AI_OFF);
            spawnVehicle((size_t)idx, add, am);
        }
    }
    glViewport(0, 0, W_, H_);
    layout();
    lightAnimSec_ += dt;
    if (state_ == DRIVE)
    {
        if (cfg_.timeOfDay == 0) glClearColor(0.55f, 0.74f, 0.92f, 1);
        else if (cfg_.timeOfDay == 1) glClearColor(0.42f, 0.28f, 0.36f, 1);
        else glClearColor(0.03f, 0.04f, 0.08f, 1);
    }
    else glClearColor(0.06f, 0.09f, 0.14f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (editHudMode_)
    {
        if (state_ == DRIVE && !actors_.empty()) drawScene(dt);
        rect(0, 0, (float)W_, (float)H_, 0.03f, 0.05f, 0.08f, actors_.empty() ? 0.96f : 0.45f);
        static const char* slNames[HS_COUNT] = {
            "LEFT", "RIGHT", "GAS", "BRAKE", "GEAR", "HANDBRAKE", "HORN", "CLUTCH",
            "MENU", "RESET", "CAMERA", "CENTER CAM", "WIRE", "GRAB", "MAP", "CTRL", "CMD"
        };
        float scVal = 1.0f;
        if (cfg_.hudPreset > 0 && editHudSel_ >= 0 && editHudSel_ < HS_COUNT && cfg_.hudPresets[cfg_.hudPreset][editHudSel_].custom)
            scVal = cfg_.hudPresets[cfg_.hudPreset][editHudSel_].scale;
        char tip[128];
        std::snprintf(tip, sizeof(tip), "Drag buttons to move | Selected: %s (%.1fx)",
                      (editHudSel_ >= 0 && editHudSel_ < HS_COUNT) ? slNames[editHudSel_] : "?", scVal);
        float tw = textWidth(tip, 1.35f * sc_);
        rect((W_ - tw) * 0.5f - 8 * sc_, 46 * sc_, tw + 16 * sc_, 18 * sc_, 0.04f, 0.06f, 0.10f, 0.85f);
        text((W_ - tw) * 0.5f, 48 * sc_, tip, 1.35f * sc_, 0.95f, 0.92f, 0.45f);
        for (const Btn& bt : btns_)
        {
            drawButton(bt, false, false);
            if (btnIdToHudSlot(bt.id) == editHudSel_)
                drawOutlineRect(bt.r.x - 2 * sc_, bt.r.y - 2 * sc_, bt.r.w + 4 * sc_, bt.r.h + 4 * sc_, 2.5f * sc_, 1.0f, 0.92f, 0.2f, 1.0f);
        }
    }
    else if (state_ == DRIVE) drawDrive(dt); else { sound_.setDriveActive(false); drawMenu(); }
    flushUI();
}
