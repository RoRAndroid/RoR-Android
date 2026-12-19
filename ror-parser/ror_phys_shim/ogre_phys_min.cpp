#include "ogre_min.h"
#include "embedded_ground_models.h"
#include "embedded_torque_models.h"
#include "embedded_inertia_models.h"
#include <OgreWireBoundingBox.h>
// Minimal self-contained OgreMain replacement for RoR original physics on Android NDK (GPLv3 / MIT OGRE math).
#include <Ogre.h>
#include <OgreConfigFile.h>
#include <OgreSimpleSpline.h>
#include <OgreTimer.h>
#include <OgreStringConverter.h>
#include <OgreParticleSystem.h>
#include <OgreBillboardSet.h>
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

bool ReadBuiltinAsset(const std::string& relPath, std::string& outData);
static bool ReadAirfoilBuiltin(const std::string& name, std::string& outData) {
    std::string bn = name;
    size_t sl = bn.find_last_of("/\\");
    if (sl != std::string::npos) bn = bn.substr(sl + 1);
    std::string lo = bn;
    for (char& c : lo) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (ReadBuiltinAsset("ror_res/airfoils/" + bn, outData) && !outData.empty()) return true;
    if (lo != bn && ReadBuiltinAsset("ror_res/airfoils/" + lo, outData) && !outData.empty()) return true;
    if (lo.find('.') == std::string::npos) {
        if (ReadBuiltinAsset("ror_res/airfoils/" + bn + ".afl", outData) && !outData.empty()) return true;
        if (lo != bn && ReadBuiltinAsset("ror_res/airfoils/" + lo + ".afl", outData) && !outData.empty()) return true;
    }
    return false;
}

namespace Ogre {

// --- Static constants ---
const Vector2 VectorBase<2, float>::ZERO(0, 0);
const Vector3 VectorBase<3, float>::ZERO(0, 0, 0);
const Vector3 VectorBase<3, float>::UNIT_X(1, 0, 0);
const Vector3 VectorBase<3, float>::UNIT_Y(0, 1, 0);
const Vector3 VectorBase<3, float>::UNIT_Z(0, 0, 1);
const Quaternion Quaternion::ZERO(0, 0, 0, 0);
const Quaternion Quaternion::IDENTITY(1, 0, 0, 0);
const AxisAlignedBox AxisAlignedBox::BOX_NULL;
const ColourValue ColourValue::ZERO(0, 0, 0, 0);
const ColourValue ColourValue::Black(0, 0, 0, 1);
const ColourValue ColourValue::White(1, 1, 1, 1);
const Real Math::HALF_PI = Real(1.5707963267948966);
const Real Math::TWO_PI  = Real(6.2831853071795865);
const Real Math::fDeg2Rad = Real(3.1415926535897932 / 180.0);
const Real Math::fRad2Deg = Real(180.0 / 3.1415926535897932);
const String ResourceGroupManager::AUTODETECT_RESOURCE_GROUP_NAME = "Autodetect";
const String ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME = "General";
const char* const RGN_AUTODETECT = "Autodetect";
const char* const RGN_DEFAULT = "General";
String ParticleSystemFactory::FACTORY_TYPE_NAME = "ParticleSystem";

// --- Math ---
const Matrix3 Matrix3::ZERO(0,0,0, 0,0,0, 0,0,0);
Radian Math::ACos(Real v) { return Radian(std::acos(std::max(Real(-1), std::min(Real(1), v)))); }
Real Math::SinTable(Real v) { return std::sin(v); }
Matrix3 Matrix3::operator*(const Matrix3& r) const {
    Matrix3 kProd;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            kProd.m[i][j] = m[i][0]*r.m[0][j] + m[i][1]*r.m[1][j] + m[i][2]*r.m[2][j];
    return kProd;
}

Real Math::UnitRandom() { return Real(std::rand()) / Real(RAND_MAX); }

std::pair<bool, Real> Math::intersects(const Ray& ray, const Vector3& a, const Vector3& b, const Vector3& c, bool positiveSide, bool negativeSide) {
    Vector3 e1 = b - a, e2 = c - a, n = e1.crossProduct(e2);
    Real det = n.dotProduct(ray.getDirection());
    if (det > -1e-6f && det < 1e-6f) return {false, 0};
    if ((det > 0 && !negativeSide) || (det < 0 && !positiveSide)) return {false, 0};
    Vector3 pvec = ray.getDirection().crossProduct(e2);
    Real d = e1.dotProduct(pvec);
    if (std::fabs(d) < 1e-8f) return {false, 0};
    Real inv = 1.0f / d;
    Vector3 tvec = ray.getOrigin() - a;
    Real u = tvec.dotProduct(pvec) * inv;
    if (u < 0.0f || u > 1.0f) return {false, 0};
    Vector3 qvec = tvec.crossProduct(e1);
    Real v = ray.getDirection().dotProduct(qvec) * inv;
    if (v < 0.0f || u + v > 1.0f) return {false, 0};
    Real t = e2.dotProduct(qvec) * inv;
    if (t < 0.0f) return {false, 0};
    return {true, t};
}

std::pair<bool, Real> Math::intersects(const Ray& ray, const AxisAlignedBox& box) {
    if (box.isNull()) return {false, 0};
    const Vector3& mn = box.getMinimum(), &mx = box.getMaximum();
    const Vector3& o = ray.getOrigin(), &d = ray.getDirection();
    Real tmin = -1e30f, tmax = 1e30f;
    for (int i = 0; i < 3; i++) {
        if (std::fabs(d[i]) < 1e-8f) { if (o[i] < mn[i] || o[i] > mx[i]) return {false, 0}; }
        else {
            Real t1 = (mn[i] - o[i]) / d[i], t2 = (mx[i] - o[i]) / d[i];
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1); tmax = std::min(tmax, t2);
            if (tmin > tmax) return {false, 0};
        }
    }
    if (tmax < 0) return {false, 0};
    return {true, tmin >= 0 ? tmin : tmax};
}

// --- Quaternion & Matrix3 ---
void Quaternion::FromAngleAxis(const Radian& rfAngle, const Vector3& rkAxis) {
    Real fHalf = 0.5f * rfAngle.valueRadians(), fSin = Math::Sin(fHalf);
    w = Math::Cos(fHalf); x = fSin * rkAxis.x; y = fSin * rkAxis.y; z = fSin * rkAxis.z;
}
void Quaternion::ToAngleAxis(Radian& rfAngle, Vector3& rkAxis) const {
    Real sq = x*x + y*y + z*z;
    if (sq > 1e-12f) { rfAngle = 2.0f * Math::ACos(std::max(-1.0f, std::min(1.0f, w))); Real inv = 1.0f / std::sqrt(sq); rkAxis.x = x*inv; rkAxis.y = y*inv; rkAxis.z = z*inv; }
    else { rfAngle = Radian(0); rkAxis = Vector3::UNIT_X; }
}
void Quaternion::FromAxes(const Vector3& xa, const Vector3& ya, const Vector3& za) {
    Matrix3 kRot;
    kRot[0][0] = xa.x; kRot[1][0] = xa.y; kRot[2][0] = xa.z;
    kRot[0][1] = ya.x; kRot[1][1] = ya.y; kRot[2][1] = ya.z;
    kRot[0][2] = za.x; kRot[1][2] = za.y; kRot[2][2] = za.z;
    Real trace = kRot[0][0] + kRot[1][1] + kRot[2][2];
    if (trace > 0) {
        Real r = std::sqrt(trace + 1.0f); w = 0.5f * r; r = 0.5f / r;
        x = (kRot[2][1] - kRot[1][2]) * r; y = (kRot[0][2] - kRot[2][0]) * r; z = (kRot[1][0] - kRot[0][1]) * r;
    } else {
        static const size_t nxt[3] = {1, 2, 0};
        size_t i = 0;
        if (kRot[1][1] > kRot[0][0]) i = 1;
        if (kRot[2][2] > kRot[i][i]) i = 2;
        size_t j = nxt[i], k = nxt[j];
        Real r = std::sqrt(kRot[i][i] - kRot[j][j] - kRot[k][k] + 1.0f);
        Real* apk[3] = {&x, &y, &z};
        *apk[i] = 0.5f * r; r = 0.5f / r;
        w = (kRot[k][j] - kRot[j][k]) * r;
        *apk[j] = (kRot[j][i] + kRot[i][j]) * r;
        *apk[k] = (kRot[k][i] + kRot[i][k]) * r;
    }
}
Quaternion Quaternion::Inverse() const {
    Real n = w*w + x*x + y*y + z*z;
    if (n > 0) { Real i = 1.0f / n; return Quaternion(w*i, -x*i, -y*i, -z*i); }
    return ZERO;
}
Quaternion Quaternion::operator*(const Quaternion& r) const {
    return Quaternion(
        w*r.w - x*r.x - y*r.y - z*r.z,
        w*r.x + x*r.w + y*r.z - z*r.y,
        w*r.y + y*r.w + z*r.x - x*r.z,
        w*r.z + z*r.w + x*r.y - y*r.x);
}
Vector3 Quaternion::operator*(const Vector3& v) const {
    Vector3 qv(x, y, z), uv = qv.crossProduct(v), uuv = qv.crossProduct(uv);
    return v + uv * (2.0f * w) + uuv * 2.0f;
}
void Matrix3::FromEulerAnglesXYZ(const Radian& ya, const Radian& pa, const Radian& ra) {
    Real cx = Math::Cos(ya), sx = Math::Sin(ya), cy = Math::Cos(pa), sy = Math::Sin(pa), cz = Math::Cos(ra), sz = Math::Sin(ra);
    Matrix3 xm(1,0,0, 0,cx,-sx, 0,sx,cx);
    Matrix3 ym(cy,0,sy, 0,1,0, -sy,0,cy);
    Matrix3 zm(cz,-sz,0, sz,cz,0, 0,0,1);
    *this = xm * (ym * zm);
}
Matrix3 Matrix3::Inverse(Real fTolerance) const {
    Matrix3 kInv;
    kInv[0][0] = m[1][1]*m[2][2] - m[1][2]*m[2][1];
    kInv[0][1] = m[0][2]*m[2][1] - m[0][1]*m[2][2];
    kInv[0][2] = m[0][1]*m[1][2] - m[0][2]*m[1][1];
    kInv[1][0] = m[1][2]*m[2][0] - m[1][0]*m[2][2];
    kInv[1][1] = m[0][0]*m[2][2] - m[0][2]*m[2][0];
    kInv[1][2] = m[0][2]*m[1][0] - m[0][0]*m[1][2];
    kInv[2][0] = m[1][0]*m[2][1] - m[1][1]*m[2][0];
    kInv[2][1] = m[0][1]*m[2][0] - m[0][0]*m[2][1];
    kInv[2][2] = m[0][0]*m[1][1] - m[0][1]*m[1][0];
    Real det = m[0][0]*kInv[0][0] + m[0][1]*kInv[1][0] + m[0][2]*kInv[2][0];
    if (std::fabs(det) <= fTolerance) return Matrix3::ZERO;
    Real inv = 1.0f / det;
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) kInv[r][c] *= inv;
    return kInv;
}

// --- SimpleSpline (linear/Catmull-Rom) ---
SimpleSpline::SimpleSpline() : mAutoCalc(true) {}
SimpleSpline::~SimpleSpline() {}
void SimpleSpline::addPoint(const Vector3& p) { mPoints.push_back(p); }
const Vector3& SimpleSpline::getPoint(unsigned short idx) const { return mPoints.at(idx); }
unsigned short SimpleSpline::getNumPoints() const { return (unsigned short)mPoints.size(); }
void SimpleSpline::clear() { mPoints.clear(); mTangents.clear(); }
Vector3 SimpleSpline::interpolate(Real t) const {
    if (mPoints.empty()) return Vector3::ZERO;
    if (mPoints.size() == 1 || t <= 0) return mPoints.front();
    if (t >= 1) return mPoints.back();
    Real fSeg = t * (mPoints.size() - 1);
    size_t i = (size_t)fSeg;
    if (i >= mPoints.size() - 1) return mPoints.back();
    Real f = fSeg - i;
    return mPoints[i] * (1.0f - f) + mPoints[i + 1] * f;
}

// --- Exception ---
Exception::Exception(int, const String& d, const String& s) : line(0), typeName("Exception"), description(d), source(s), file("") {}
Exception::Exception(int, const String& d, const String& s, const char* t, const char* f, long l) : line(l), typeName(t), description(d), source(s), file(f) {}
Exception::Exception(const Exception& r) : line(r.line), typeName(r.typeName), description(r.description), source(r.source), file(r.file) {}
const String& Exception::getFullDescription() const {
    if (fullDesc.empty()) fullDesc = "OGRE EXCEPTION: " + description + " in " + source;
    return fullDesc;
}

// --- Timer ---
static auto g_t0 = std::chrono::steady_clock::now();
Timer::Timer() { reset(); }
void Timer::reset() { zeroClock = 0; g_t0 = std::chrono::steady_clock::now(); }
uint64_t Timer::getMilliseconds() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_t0).count();
}

// --- StringUtil & StringConverter ---
void StringUtil::trim(String& s, bool l, bool r) {
    static const String delims = " \t\r\n";
    if (r) { auto p = s.find_last_not_of(delims); s.erase(p == String::npos ? 0 : p + 1); }
    if (l) { auto p = s.find_first_not_of(delims); s.erase(0, p == String::npos ? s.size() : p); }
}
std::vector<String> StringUtil::split(const String& str, const String& delims, unsigned int maxSplits, bool preserve) {
    std::vector<String> ret; unsigned int n = 0; size_t start = 0, pos;
    do {
        pos = str.find_first_of(delims, start);
        if (pos == start) { if (preserve) ret.push_back(str.substr(start, 1)); start = pos + 1; }
        else if (pos == String::npos || (maxSplits && n == maxSplits)) { ret.push_back(str.substr(start)); break; }
        else { ret.push_back(str.substr(start, pos - start)); if (preserve) ret.push_back(str.substr(pos, 1)); start = pos + 1; }
        start = str.find_first_not_of(delims, start); ++n;
    } while (pos != String::npos);
    return ret;
}
void StringUtil::toLowerCase(String& s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return (char)std::tolower(c); }); }
void StringUtil::toUpperCase(String& s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return (char)std::toupper(c); }); }
bool StringUtil::startsWith(const String& str, const String& pat, bool lc) {
    if (str.size() < pat.size() || pat.empty()) return false;
    String a = str.substr(0, pat.size()), b = pat;
    if (lc) { toLowerCase(a); toLowerCase(b); }
    return a == b;
}
bool StringUtil::endsWith(const String& str, const String& pat, bool lc) {
    if (str.size() < pat.size() || pat.empty()) return false;
    String a = str.substr(str.size() - pat.size()), b = pat;
    if (lc) { toLowerCase(a); toLowerCase(b); }
    return a == b;
}
void StringUtil::splitFilename(const String& q, String& base, String& path) {
    size_t i = q.find_last_of("/\\");
    if (i == String::npos) { path.clear(); base = q; }
    else { base = q.substr(i + 1); path = q.substr(0, i + 1); }
}
String StringUtil::format(const char* fmt, ...) {
    char buf[1024]; va_list ap; va_start(ap, fmt); std::vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap); return String(buf);
}
bool StringConverter::parse(const String& v, float& ret) { char* e = nullptr; float f = std::strtof(v.c_str(), &e); if (e == v.c_str()) return false; ret = f; return true; }
bool StringConverter::parse(const String& v, int& ret) { char* e = nullptr; long l = std::strtol(v.c_str(), &e, 10); if (e == v.c_str()) return false; ret = (int)l; return true; }
bool StringConverter::parse(const String& v, bool& ret) {
    String s = v; StringUtil::toLowerCase(s);
    if (s == "true" || s == "yes" || s == "1" || s == "on") { ret = true; return true; }
    if (s == "false" || s == "no" || s == "0" || s == "off") { ret = false; return true; }
    return false;
}
bool StringConverter::parse(const String& v, ColourValue& ret) {
    auto p = StringUtil::split(v);
    if (p.size() < 3) return false;
    parse(p[0], ret.r); parse(p[1], ret.g); parse(p[2], ret.b);
    ret.a = p.size() >= 4 ? std::strtof(p[3].c_str(), nullptr) : 1.0f;
    return true;
}
String StringConverter::toString(float val, unsigned short prec, unsigned short, char, std::ios::fmtflags) {
    char buf[64]; std::snprintf(buf, sizeof(buf), "%.*g", (int)prec, (double)val); return String(buf);
}

// --- ConfigFile real INI parser (+ embedded authentic RoR ground_models.cfg) ---
ConfigFile::ConfigFile() {}
void ConfigFile::loadDirect(const String& filename, const String& separators, bool trimWhitespace) {
    mSettings.clear();
    mSettingsPtr.clear();
    std::string content;
    std::ifstream ifs(filename);
    if (ifs.is_open()) {
        std::ostringstream oss; oss << ifs.rdbuf(); content = oss.str();
    } else if (filename.find("ground_models.cfg") != String::npos) {
        content = kEmbeddedGroundModelsCfg;
    } else {
        return;
    }
    std::istringstream iss(content);
    std::string line, currentSection;
    SettingsMultiMap* curMap = &mSettings[currentSection];
    while (std::getline(iss, line)) {
        StringUtil::trim(line);
        if (line.empty() || line[0] == '#' || line[0] == '@' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') {
            currentSection = line.substr(1, line.size() - 2);
            curMap = &mSettings[currentSection];
            continue;
        }
        size_t pos = line.find_first_of(separators);
        if (pos == std::string::npos) continue;
        std::string key = line.substr(0, pos);
        std::string val = line.substr(pos + 1);
        if (trimWhitespace) { StringUtil::trim(key); StringUtil::trim(val); }
        curMap->emplace(key, val);
    }
    for (auto& kv : mSettings) mSettingsPtr[kv.first] = &kv.second;
}
void ConfigFile::loadFromResourceSystem(const String& resourceName, const String&, const String& separators, bool trimWhitespace) {
    loadDirect(resourceName, separators, trimWhitespace);
}
ConfigFile::SectionIterator ConfigFile::getSectionIterator() { return SectionIterator(mSettingsPtr.begin(), mSettingsPtr.end()); }


size_t DataStream::readLine(char* buf, size_t maxCount, const String& delim) {
    size_t n = 0; char c;
    while (n < maxCount && read(&c, 1) == 1) { if (delim.find(c) != String::npos) break; buf[n++] = c; }
    if (n > 0 && buf[n - 1] == '\r') n--;
    if (n < maxCount) buf[n] = 0;
    return n;
}
String DataStream::getLine(bool trimAfter) {
    String s; char c;
    while (read(&c, 1) == 1) { if (c == '\n') break; s.push_back(c); }
    if (trimAfter) StringUtil::trim(s);
    return s;
}
String DataStream::getAsString() { String s; char c; while (read(&c, 1) == 1) s.push_back(c); return s; }
size_t DataStream::skipLine(const String& delim) {
    size_t n = 0; char c;
    while (read(&c, 1) == 1) { n++; if (delim.find(c) != String::npos) break; }
    return n;
}

} // namespace Ogre

namespace Ogre {
// --- Safe live stub proxies (live vtable for SceneNode; no-op non-virtual proxies for SceneManager/Materials) ---
template<typename T> static T& dummy() { alignas(16) static unsigned char buf[16384]{}; return *reinterpret_cast<T*>(buf); }
template<typename T> static void noopDeleter(T*) {}

struct StubSceneNode : public SceneNode {
    StubSceneNode() : SceneNode(nullptr, "ror_stub_node") {}
    Node* createChildImpl(void) override { return this; }
    Node* createChildImpl(const String&) override { return this; }
    SceneNode* createChildSceneNode(const Vector3& = Vector3::ZERO, const Quaternion& = Quaternion::IDENTITY) override { return this; }
    SceneNode* createChildSceneNode(const String&, const Vector3& = Vector3::ZERO, const Quaternion& = Quaternion::IDENTITY) override { return this; }
    void attachObject(MovableObject*) override {}
    void detachObject(MovableObject*) override {}
    void detachAllObjects(void) override {}
    void _update(bool, bool) override {}
};
static StubSceneNode* stubNode() { static StubSceneNode n; return &n; }
SceneManager* rorStubGetSceneManager() { return &dummy<SceneManager>(); }
Camera* rorStubGetCamera() { return &dummy<Camera>(); }

static MaterialPtr stubMatPtr() { static MaterialPtr p(&dummy<Material>(), noopDeleter<Material>); return p; }
static TexturePtr stubTexPtr() { static TexturePtr p(&dummy<Texture>(), noopDeleter<Texture>); return p; }
Resource::Resource(ResourceManager* creator, const String& name, ResourceHandle handle, const String& group, bool isManual, ManualResourceLoader* loader)
    : mCreator(creator), mName(name), mHandle(handle), mGroup(group), mLoadingState(LOADSTATE_UNLOADED), mIsBackgroundLoaded(0), mIsManual(isManual ? 1 : 0), mSize(0), mLoader(loader), mStateCount(0) {}
Resource::~Resource() {}
void Resource::prepare(bool) {}
void Resource::load(bool) { mLoadingState = LOADSTATE_LOADED; }
void Resource::reload(LoadingFlags) {}
void Resource::unload() {}
void Resource::touch() {}
void Resource::escalateLoading() {}
void Resource::addListener(Listener*) {}
void Resource::removeListener(Listener*) {}
void Resource::changeGroupOwnership(const String& g) { mGroup = g; }
void Resource::_dirtyState() {}
size_t Resource::calculateSize() const { return 0; }

Mesh::Mesh(ResourceManager* creator, const String& name, ResourceHandle handle, const String& group, bool isManual, ManualResourceLoader* loader)
    : Resource(creator, name, handle, group, isManual, loader) {}
Mesh::~Mesh() {}
void Mesh::loadImpl() {}
void Mesh::unloadImpl() {}
void Mesh::prepareImpl() {}
void Mesh::unprepareImpl() {}
void Mesh::postLoadImpl() {}
void Mesh::reload(LoadingFlags) {}
size_t Mesh::calculateSize() const { return 0; }
VertexAnimationType Mesh::getSharedVertexDataAnimationType() const { return VAT_NONE; }
Animation* Mesh::createAnimation(const String&, Real) { return nullptr; }
Animation* Mesh::getAnimation(const String&) const { return nullptr; }
Animation* Mesh::_getAnimationImpl(const String&) const { return nullptr; }
bool Mesh::hasAnimation(const String&) const { return false; }
void Mesh::removeAnimation(const String&) {}
unsigned short Mesh::getNumAnimations() const { return 0; }
Animation* Mesh::getAnimation(unsigned short) const { return nullptr; }
void Mesh::removeAllAnimations() {}

struct StubMesh : public Mesh {
    StubMesh() : Mesh(nullptr, "ror_stub_mesh", 0, "General", true, nullptr) {}
};
static MeshPtr stubMeshPtr() {
    static StubMesh s;
    static MeshPtr p(&s, noopDeleter<Mesh>);
    return p;
}

MaterialManager& MaterialManager::getSingleton() { return dummy<MaterialManager>(); }
MaterialPtr MaterialManager::getByName(const String&, const String&) { return stubMatPtr(); }
MaterialPtr MaterialManager::create(const String&, const String&, bool, ManualResourceLoader*, const NameValuePairList*) { return stubMatPtr(); }
MaterialPtr Material::clone(const String&, bool, const String&) const { return stubMatPtr(); }
void Material::compile(bool) {}
unsigned short Material::getNumTechniques() const { return 1; }
Technique* Material::getTechnique(unsigned short) const { return &dummy<Technique>(); }
Technique* Material::getTechnique(const String&) const { return &dummy<Technique>(); }
void Material::setDepthWriteEnabled(bool) {}
void Material::setLightingEnabled(bool) {}
void Material::setSceneBlending(SceneBlendType) {}

unsigned short Technique::getNumPasses() const { return 1; }
Pass* Technique::getPass(unsigned short) const { return &dummy<Pass>(); }
Pass* Technique::getPass(const String&) const { return &dummy<Pass>(); }
void Technique::removePass(unsigned short) {}

TextureUnitState* Pass::createTextureUnitState() { return &dummy<TextureUnitState>(); }
TextureUnitState* Pass::getTextureUnitState(unsigned short) const { return &dummy<TextureUnitState>(); }
TextureUnitState* Pass::getTextureUnitState(const String&) const { return &dummy<TextureUnitState>(); }
const ColourValue& Pass::getSelfIllumination() const { return ColourValue::ZERO; }
void Pass::setAlphaRejectSettings(CompareFunction, unsigned char, bool) {}
void Pass::setAmbient(const ColourValue&) {}
void Pass::setCullingMode(CullingMode) {}
void Pass::setDepthWriteEnabled(bool) {}
void Pass::setLightingEnabled(bool) {}
void Pass::setSelfIllumination(const ColourValue&) {}

const SamplerPtr& TextureUnitState::_getLocalSampler() { static SamplerPtr s(&dummy<Sampler>(), noopDeleter<Sampler>); return s; }
void TextureUnitState::_setTexturePtr(const TexturePtr&, size_t) {}
const String& TextureUnitState::getFrameTextureName(unsigned int) const { static String s; return s; }
unsigned int TextureUnitState::getNumFrames() const { return 0; }
const String& TextureUnitState::getTextureName() const { static String s; return s; }
void TextureUnitState::setColourOperationEx(LayerBlendOperationEx, LayerBlendSource, LayerBlendSource, const ColourValue&, const ColourValue&, Real) {}
void TextureUnitState::setFrameTextureName(const String&, unsigned int) {}
void TextureUnitState::setTexture(const TexturePtr&) {}
void TextureUnitState::setTextureName(const String&) {}
void TextureUnitState::setTextureUScale(Real) {}
void Sampler::setFiltering(TextureFilterOptions) {}

TextureManager& TextureManager::getSingleton() { return dummy<TextureManager>(); }
TexturePtr TextureManager::getByName(const String&, const String&) { return stubTexPtr(); }
TexturePtr TextureManager::create(const String&, const String&, bool, ManualResourceLoader*, const NameValuePairList*) { return stubTexPtr(); }
TexturePtr TextureManager::load(const String&, const String&, TextureType, int, Real, PixelFormat, bool) { return stubTexPtr(); }

ResourceGroupManager& ResourceGroupManager::getSingleton() { return dummy<ResourceGroupManager>(); }
static const char* findEmbeddedCfg(const String& resName, size_t& outLen) {
    String bn = resName;
    size_t sl = bn.find_last_of("/\\");
    if (sl != String::npos) bn = bn.substr(sl + 1);
    StringUtil::toLowerCase(bn);
    if (bn == "torque_models.cfg") { outLen = sizeof(kEmbeddedTorqueModelsCfg) - 1; return kEmbeddedTorqueModelsCfg; }
    if (bn == "inertia_models.cfg") { outLen = sizeof(kEmbeddedInertiaModelsCfg) - 1; return kEmbeddedInertiaModelsCfg; }
    outLen = 0; return nullptr;
}
bool ResourceGroupManager::resourceExists(const String&, const String& resName) const {
    size_t n = 0; return findEmbeddedCfg(resName, n) != nullptr;
}
static bool isAirfoilResName(const String& name) {
    String lo = name; StringUtil::toLowerCase(lo);
    if (lo.size() >= 4 && lo.compare(lo.size() - 4, 4, ".afl") == 0) return true;
    return lo.find('.') == String::npos && !lo.empty();
}
const String& ResourceGroupManager::findGroupContainingResource(const String& resName) const {
    static const String kGeneral = "General";
    static const String kEmpty = "";
    size_t n = 0;
    if (findEmbeddedCfg(resName, n)) return kGeneral;
    if (isAirfoilResName(resName)) {
        std::string tmp;
        if (ReadAirfoilBuiltin(resName, tmp) && !tmp.empty()) return kGeneral;
    }
    return kEmpty;
}
DataStreamPtr ResourceGroupManager::createResource(const String&, const String&, bool, const String&) { return DataStreamPtr(); }
DataStreamPtr ResourceGroupManager::openResourceImpl(const String& resName, const String&, bool, Resource*, bool) const {
    size_t n = 0;
    if (const char* cfg = findEmbeddedCfg(resName, n)) {
        return DataStreamPtr(new MemStream(resName, cfg, n));
    }
    if (isAirfoilResName(resName)) {
        std::string data;
        if (ReadAirfoilBuiltin(resName, data) && !data.empty()) {
            return DataStreamPtr(new MemStream(resName, data.data(), data.size()));
        }
    }
    return DataStreamPtr();
}
void ResourceManager::remove(const String&, const String&) {}
void ResourceManager::remove(ResourceHandle) {}

MeshManager& MeshManager::getSingleton() { return dummy<MeshManager>(); }
MeshPtr MeshManager::createManual(const String&, const String&, ManualResourceLoader*) { return stubMeshPtr(); }
MeshPtr MeshManager::load(const String&, const String&, HardwareBuffer::Usage, HardwareBuffer::Usage, bool, bool) { return stubMeshPtr(); }
SubMesh* Mesh::createSubMesh() { SubMesh& s = dummy<SubMesh>(); s.indexData = &dummy<IndexData>(); return &s; }
MeshPtr Mesh::clone(const String&, const String&) { return stubMeshPtr(); }
const AxisAlignedBox& Mesh::getBounds() const { return AxisAlignedBox::BOX_NULL; }
void Mesh::_setBounds(const AxisAlignedBox&, bool) {}
void SubMesh::setMaterialName(const String&, const String&) {}

SceneNode* SceneManager::getRootSceneNode() { return stubNode(); }
Entity* SceneManager::createEntity(const String&) { return &dummy<Entity>(); }
Entity* SceneManager::createEntity(const String&, const String&, const String&) { return &dummy<Entity>(); }
void SceneManager::destroyEntity(Entity*) {}
void SceneManager::destroyEntity(const String&) {}
ManualObject* SceneManager::createManualObject() { return nullptr; }
ManualObject* SceneManager::createManualObject(const String&) { return nullptr; }
BillboardSet* SceneManager::createBillboardSet(const String&, unsigned int) { return &dummy<BillboardSet>(); }
BillboardSet* SceneManager::createBillboardSet(unsigned int) { return &dummy<BillboardSet>(); }
void SceneManager::destroyBillboardSet(BillboardSet*) {}
ParticleSystem* SceneManager::createParticleSystem(const String&, const String&) { return nullptr; }
ParticleSystem* SceneManager::createParticleSystem(const String&, size_t, const String&) { return nullptr; }
MovableObject* SceneManager::createMovableObject(const String&, const String&, const NameValuePairList*) { return nullptr; }

Node* Node::createChild(const Vector3&, const Quaternion&) { return this; }
Node* Node::createChild(const String&, const Vector3&, const Quaternion&) { return this; }
void Node::needUpdate(bool) {}
void Node::pitch(const Radian&, TransformSpace) {}
void Node::removeAllChildren() {}
Node* Node::removeChild(Node* c) { return c; }
Node* Node::removeChild(const String&) { return nullptr; }
Node* Node::removeChild(unsigned short) { return nullptr; }
void Node::roll(const Radian&, TransformSpace) {}
void Node::setPosition(const Vector3&) {}
void Node::setOrientation(const Quaternion&) {}
void Node::setScale(Real, Real, Real) {}
void Node::scale(Real, Real, Real) {}


Node::Node() {}

void Node::setParent(Node*) {}
void Node::updateFromParentImpl() const {}
void Node::yaw(const Radian&, TransformSpace) {}
void Node::_update(bool, bool) {}

Node::~Node() {}
void SceneNode::_update(bool, bool) {}
void SceneNode::attachObject(MovableObject*) {}
Node* SceneNode::createChildImpl() { return this; }
Node* SceneNode::createChildImpl(const String&) { return this; }
SceneNode* SceneNode::createChildSceneNode(const Vector3&, const Quaternion&) { return this; }
SceneNode* SceneNode::createChildSceneNode(const String&, const Vector3&, const Quaternion&) { return this; }
void SceneNode::detachAllObjects() {}
void SceneNode::detachObject(MovableObject*) {}

SceneNode::SceneNode(SceneManager*, const String&) : Node() {}
SceneNode::~SceneNode() {}
void SceneNode::_updateBounds() {}
MovableObject* SceneNode::detachObject(const String&) { return nullptr; }
MovableObject* SceneNode::detachObject(unsigned short) { return nullptr; }
MovableObject* SceneNode::getAttachedObject(unsigned short) { return nullptr; }
SceneNode* SceneNode::getParentSceneNode() const { return stubNode(); }
void SceneNode::removeAndDestroyAllChildren() {}
void SceneNode::setInSceneGraph(bool) {}
void SceneNode::setParent(Node*) {}
void SceneNode::setVisible(bool, bool) const {}
void SceneNode::updateFromParentImpl() const {}
void SceneNode::yaw(const Radian&, TransformSpace) {}
void MovableObject::detachFromParent() {}

void Entity::detachAllObjectsFromBone() {}
const MeshPtr& Entity::getMesh() const { static MeshPtr m = stubMeshPtr(); return m; }
size_t Entity::getNumSubEntities() const { return 0; }
SubEntity* Entity::getSubEntity(size_t) const { return nullptr; }
void Entity::setMaterial(const MaterialPtr&) {}
void Entity::setMaterialName(const String&, const String&) {}
const String& SubEntity::getMaterialName() const { static String s; return s; }
SubMesh* SubEntity::getSubMesh() { return &dummy<SubMesh>(); }
void SubEntity::setMaterial(const MaterialPtr&) {}

Billboard* BillboardSet::createBillboard(const Vector3&, const ColourValue&) { return &dummy<Billboard>(); }
void Light::setType(LightTypes) {}
void Light::setDiffuseColour(const ColourValue&) {}
void Light::setSpecularColour(const ColourValue&) {}
void Light::setSpotlightRange(const Radian&, const Radian&, Real) {}
ParticleEmitter* ParticleSystem::getEmitter(unsigned short) const { return nullptr; }
unsigned short ParticleSystem::getNumEmitters() const { return 0; }
void ParticleSystem::removeAllEmitters() {}
void ManualObject::declareElement(VertexElementType, VertexElementSemantic) {}

Real Camera::getFarClipDistance() const { return 1000.0f; }
void Frustum::setAspectRatio(Real) {}
void Frustum::setFOVy(const Radian&) {}
void Frustum::setFarClipDistance(Real) {}
void Frustum::setNearClipDistance(Real) {}
void RenderWindow::setDeactivateOnFocusChange(bool) {}
int Viewport::getActualHeight() const { return 256; }
int Viewport::getActualWidth() const { return 256; }
const ColourValue& Viewport::getBackgroundColour() const { return ColourValue::Black; }
void Viewport::setBackgroundColour(const ColourValue&) {}
void Viewport::setClearEveryFrame(bool, unsigned int) {}
void Viewport::setOverlaysEnabled(bool) {}

HardwareBufferManagerBase::HardwareBufferManagerBase() {}
HardwareBufferManagerBase::~HardwareBufferManagerBase() {}
void HardwareBufferManagerBase::destroyAllDeclarations() {}
void HardwareBufferManagerBase::destroyAllBindings() {}
VertexDeclaration* HardwareBufferManagerBase::createVertexDeclarationImpl() { return &dummy<VertexDeclaration>(); }
void HardwareBufferManagerBase::destroyVertexDeclarationImpl(VertexDeclaration*) {}
VertexBufferBinding* HardwareBufferManagerBase::createVertexBufferBindingImpl() { return &dummy<VertexBufferBinding>(); }
void HardwareBufferManagerBase::destroyVertexBufferBindingImpl(VertexBufferBinding*) {}
HardwareVertexBufferSharedPtr HardwareBufferManagerBase::makeBufferCopy(const HardwareVertexBufferSharedPtr&, HardwareBuffer::Usage, bool) { return HardwareVertexBufferSharedPtr(); }
RenderToVertexBufferSharedPtr HardwareBufferManagerBase::createRenderToVertexBuffer() { return RenderToVertexBufferSharedPtr(); }
HardwareUniformBufferSharedPtr HardwareBufferManagerBase::createUniformBuffer(size_t, HardwareBuffer::Usage, bool, const String&) { return HardwareUniformBufferSharedPtr(); }
HardwareCounterBufferSharedPtr HardwareBufferManagerBase::createCounterBuffer(size_t, HardwareBuffer::Usage, bool, const String&) { return HardwareCounterBufferSharedPtr(); }
void HardwareBufferManagerBase::registerVertexBufferSourceAndCopy(const HardwareVertexBufferSharedPtr&, const HardwareVertexBufferSharedPtr&) {}
HardwareBufferManager::HardwareBufferManager() {}
HardwareBufferManager::~HardwareBufferManager() {}
template<> HardwareBufferManager* Singleton<HardwareBufferManager>::msSingleton = nullptr;

HardwareVertexBuffer::HardwareVertexBuffer(HardwareBufferManagerBase* mgr, size_t vertexSize, size_t numVertices, HardwareBuffer::Usage usage, bool useSystemMemory, bool useShadowBuffer)
    : HardwareBuffer(usage, useSystemMemory, useShadowBuffer), mIsInstanceData(false), mMgr(mgr), mNumVertices(numVertices), mVertexSize(vertexSize), mInstanceDataStepRate(1)
{
    mSizeInBytes = vertexSize * numVertices;
}
HardwareVertexBuffer::~HardwareVertexBuffer() {}
bool HardwareVertexBuffer::checkIfVertexInstanceDataIsSupported() { return false; }

HardwareIndexBuffer::HardwareIndexBuffer(HardwareBufferManagerBase* mgr, IndexType idxType, size_t numIndexes, HardwareBuffer::Usage usage, bool useSystemMemory, bool useShadowBuffer)
    : HardwareBuffer(usage, useSystemMemory, useShadowBuffer)
{
    mIndexType = idxType; mNumIndexes = numIndexes; mIndexSize = (idxType == IT_32BIT ? 4 : 2); mMgr = mgr;
    mSizeInBytes = (idxType == IT_32BIT ? 4 : 2) * numIndexes;
}
HardwareIndexBuffer::~HardwareIndexBuffer() {}

struct StubVertexBuffer : public HardwareVertexBuffer {
    std::vector<unsigned char> mBuf;
    StubVertexBuffer(size_t vs, size_t nv, HardwareBuffer::Usage u)
        : HardwareVertexBuffer(nullptr, vs, nv, u, true, false), mBuf(std::max<size_t>(16, vs * nv), 0) {}
    void* lockImpl(size_t offset, size_t, LockOptions) override {
        return mBuf.data() + std::min(offset, mBuf.size() - 1);
    }
    void unlockImpl(void) override {}
    void readData(size_t offset, size_t length, void* pDest) override {
        if (!pDest || !length) return;
        size_t avail = offset < mBuf.size() ? mBuf.size() - offset : 0;
        size_t n = std::min(length, avail);
        if (n) std::memcpy(pDest, mBuf.data() + offset, n);
        if (n < length) std::memset(static_cast<unsigned char*>(pDest) + n, 0, length - n);
    }
    void writeData(size_t offset, size_t length, const void* pSource, bool) override {
        if (!pSource || !length || offset >= mBuf.size()) return;
        size_t n = std::min(length, mBuf.size() - offset);
        std::memcpy(mBuf.data() + offset, pSource, n);
    }
};

struct StubIndexBuffer : public HardwareIndexBuffer {
    std::vector<unsigned char> mBuf;
    StubIndexBuffer(IndexType it, size_t ni, HardwareBuffer::Usage u)
        : HardwareIndexBuffer(nullptr, it, ni, u, true, false), mBuf(std::max<size_t>(16, (it == IT_32BIT ? 4 : 2) * ni), 0) {}
    void* lockImpl(size_t offset, size_t, LockOptions) override {
        return mBuf.data() + std::min(offset, mBuf.size() - 1);
    }
    void unlockImpl(void) override {}
    void readData(size_t offset, size_t length, void* pDest) override {
        if (!pDest || !length) return;
        size_t avail = offset < mBuf.size() ? mBuf.size() - offset : 0;
        size_t n = std::min(length, avail);
        if (n) std::memcpy(pDest, mBuf.data() + offset, n);
        if (n < length) std::memset(static_cast<unsigned char*>(pDest) + n, 0, length - n);
    }
    void writeData(size_t offset, size_t length, const void* pSource, bool) override {
        if (!pSource || !length || offset >= mBuf.size()) return;
        size_t n = std::min(length, mBuf.size() - offset);
        std::memcpy(mBuf.data() + offset, pSource, n);
    }
};

struct StubHardwareBufferManager : public HardwareBufferManager {
    HardwareVertexBufferSharedPtr createVertexBuffer(size_t vs, size_t nv, HardwareBuffer::Usage u, bool = false) override {
        return HardwareVertexBufferSharedPtr(new StubVertexBuffer(vs, nv, u));
    }
    HardwareIndexBufferSharedPtr createIndexBuffer(HardwareIndexBuffer::IndexType it, size_t ni, HardwareBuffer::Usage u, bool = false) override {
        return HardwareIndexBufferSharedPtr(new StubIndexBuffer(it, ni, u));
    }
};

HardwareBufferManager& HardwareBufferManager::getSingleton() {
    static StubHardwareBufferManager s;
    return s;
}
VertexDeclaration* HardwareBufferManagerBase::createVertexDeclaration() { return &dummy<VertexDeclaration>(); }
VertexData::VertexData(HardwareBufferManagerBase*) {
    vertexDeclaration = &dummy<VertexDeclaration>();
    vertexBufferBinding = &dummy<VertexBufferBinding>();
    mDeleteDclBinding = false;
    vertexStart = 0;
    vertexCount = 0;
}
void VertexData::closeGapsInBindings() {}
void VertexData::removeUnusedBuffers() {}
void VertexData::reorganiseBuffers(VertexDeclaration*, const BufferUsageList&, HardwareBufferManagerBase*) {}
const VertexElement& VertexDeclaration::addElement(unsigned short, size_t, VertexElementType, VertexElementSemantic, unsigned short) { return dummy<VertexElement>(); }
VertexDeclaration* VertexDeclaration::clone(HardwareBufferManagerBase*) const { return &dummy<VertexDeclaration>(); }
void VertexDeclaration::closeGapsInSource() {}
const VertexElement* VertexDeclaration::findElementBySemantic(VertexElementSemantic, unsigned short) const { return nullptr; }
unsigned short VertexDeclaration::getMaxSource() const { return 0; }
void VertexDeclaration::sort() {}
size_t VertexElement::getSize() const { return 0; }
size_t VertexElement::getTypeSize(VertexElementType) { return 4; }
const HardwareVertexBufferSharedPtr& VertexBufferBinding::getBuffer(unsigned short) const { static HardwareVertexBufferSharedPtr p; return p; }
void VertexBufferBinding::setBinding(unsigned short, const HardwareVertexBufferSharedPtr&) {}

} // namespace Ogre
