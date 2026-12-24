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

// android_main.cpp — точка входа NativeActivity: окно EGL/GLES2, касания, папки модов,
// запрос доступа к памяти телефона. Вся логика — в Game (game.cpp).
#include "game.h"
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#define PKG "org.rorandroid.drive"

void PlatformLog(const char* m)
{
    __android_log_print(ANDROID_LOG_INFO, "RoRDrive", "%s", m);
}

namespace {

struct App
{
    android_app* app = nullptr;
    JavaVM* vm = nullptr;
    JNIEnv* env = nullptr;
    jclass netCls = nullptr;
    jmethodID mHttpGet = nullptr, mDlFile = nullptr, mCurBytes = nullptr, mTotBytes = nullptr, mShowInput = nullptr, mPollText = nullptr;
    jmethodID mOpenSaf = nullptr, mHasSaf = nullptr, mGetSafDir = nullptr, mSyncSaf = nullptr, mPollSaf = nullptr, mInstallApk = nullptr, mUpdDir = nullptr;
    EGLDisplay dpy = EGL_NO_DISPLAY;
    EGLSurface surf = EGL_NO_SURFACE;
    EGLContext ctx = EGL_NO_CONTEXT;
    bool hasWindow = false, resumed = false, hasFocus = true;
    int w = 0, h = 0;
    int swapInterval = 1;
    Game game;
    std::vector<std::string> dirs;
} g;

extern "C" double g_rorProfSwapMs, g_rorProfPreSwapSec;
double nowSec()
{
    timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

// ---------------------------------------------------------------- JNI: доступ к памяти
bool clearEx()
{
    if (g.env->ExceptionCheck()) { g.env->ExceptionClear(); return true; }
    return false;
}

void initNetHelper()
{
    JNIEnv* env = g.env;
    jobject act = g.app->activity->clazz;
    jclass ac = env->GetObjectClass(act);
    jmethodID getCL = ac ? env->GetMethodID(ac, "getClassLoader", "()Ljava/lang/ClassLoader;") : nullptr;
    jobject cl = getCL ? env->CallObjectMethod(act, getCL) : nullptr;
    jclass clCls = env->FindClass("java/lang/ClassLoader");
    jmethodID loadCls = (cl && clCls) ? env->GetMethodID(clCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;") : nullptr;
    if (loadCls)
    {
        jstring cname = env->NewStringUTF("org.rorandroid.drive.NetHelper");
        jclass loc = (jclass)env->CallObjectMethod(cl, loadCls, cname);
        if (!clearEx() && loc)
        {
            g.netCls = (jclass)env->NewGlobalRef(loc);
            g.mHttpGet  = env->GetStaticMethodID(g.netCls, "httpGet", "(Ljava/lang/String;)Ljava/lang/String;");
            g.mDlFile   = env->GetStaticMethodID(g.netCls, "downloadFile", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
            g.mCurBytes = env->GetStaticMethodID(g.netCls, "getCurBytes", "()J");
            g.mTotBytes = env->GetStaticMethodID(g.netCls, "getTotalBytes", "()J");
            g.mShowInput = env->GetStaticMethodID(g.netCls, "syncTextBar",
                "(Landroid/app/Activity;ZIIIIILjava/lang/String;Ljava/lang/String;ZZZZZ)V");
            g.mPollText  = env->GetStaticMethodID(g.netCls, "pollTextEvents", "()[Ljava/lang/String;");
            g.mOpenSaf   = env->GetStaticMethodID(g.netCls, "openSafFolder", "(Landroid/app/Activity;)V");
            g.mHasSaf    = env->GetStaticMethodID(g.netCls, "hasSafFolder", "(Landroid/app/Activity;)Z");
            g.mGetSafDir = env->GetStaticMethodID(g.netCls, "getSafDirPath", "(Landroid/app/Activity;)Ljava/lang/String;");
            g.mSyncSaf   = env->GetStaticMethodID(g.netCls, "syncSafFolderAsync", "(Landroid/app/Activity;)V");
            g.mPollSaf   = env->GetStaticMethodID(g.netCls, "consumeSafChanged", "()Z");
            g.mInstallApk = env->GetStaticMethodID(g.netCls, "installApk", "(Landroid/app/Activity;Ljava/lang/String;)Ljava/lang/String;");
            g.mUpdDir     = env->GetStaticMethodID(g.netCls, "getUpdateCacheDir", "(Landroid/app/Activity;)Ljava/lang/String;");
            clearEx();
        }
        if (cname) env->DeleteLocalRef(cname);
    }
    clearEx();
}

int getDeviceSdkInt()
{
    static int cached = 0;
    if (cached > 0) return cached;
    JNIEnv* env = g.env;
    jclass vc = env ? env->FindClass("android/os/Build$VERSION") : nullptr;
    if (!clearEx() && vc)
    {
        jfieldID fid = env->GetStaticFieldID(vc, "SDK_INT", "I");
        if (!clearEx() && fid)
        {
            cached = (int)env->GetStaticIntField(vc, fid);
            if (!clearEx() && cached > 0) return cached;
        }
    }
    clearEx();
    return g.app->activity->sdkVersion;
}

std::string getSafDir()
{
    if (!g.env || !g.netCls || !g.mGetSafDir || !g.app) return "";
    jstring js = (jstring)g.env->CallStaticObjectMethod(g.netCls, g.mGetSafDir, g.app->activity->clazz);
    if (clearEx() || !js) return "";
    const char* utf = g.env->GetStringUTFChars(js, nullptr);
    std::string out = utf ? utf : "";
    if (utf) g.env->ReleaseStringUTFChars(js, utf);
    g.env->DeleteLocalRef(js);
    return out;
}

bool checkStorage()
{
    JNIEnv* env = g.env; jobject act = g.app->activity->clazz;
    if (g.netCls && g.mHasSaf)
    {
        jboolean has = env->CallStaticBooleanMethod(g.netCls, g.mHasSaf, act);
        if (!clearEx() && has == JNI_TRUE) return true;
    }
    int sdk = getDeviceSdkInt();
    if (sdk >= 23 && sdk < 30)
    {
        jclass ac = env->GetObjectClass(act);
        jmethodID m = env->GetMethodID(ac, "checkSelfPermission", "(Ljava/lang/String;)I");
        if (clearEx() || !m) return false;
        jstring p = env->NewStringUTF("android.permission.READ_EXTERNAL_STORAGE");
        jint r = env->CallIntMethod(act, m, p);
        if (clearEx()) return false;
        return r == 0;
    }
    return false;
}

void requestStorage()
{
    if (!g.env || !g.netCls || !g.mOpenSaf || !g.app) return;
    g.env->CallStaticVoidMethod(g.netCls, g.mOpenSaf, g.app->activity->clazz);
    clearEx();
}

void refreshFolders(bool forceRescan = false)
{
    bool prev = g.game.storageOk;
    g.game.storageOk = checkStorage();
    for (const std::string& d : g.dirs) MakeDirs(d);
    if ((forceRescan || (!prev && g.game.storageOk) || g.game.entryCount() == 0) && !g.game.isMapBusy())
        g.game.rescan();
}

// ---------------------------------------------------------------- EGL
void termEgl()
{
    PlatformSyncTextBar(TextBarSpec{});
    g.game.gfxLost();
    if (g.dpy != EGL_NO_DISPLAY)
    {
        eglMakeCurrent(g.dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g.ctx != EGL_NO_CONTEXT) eglDestroyContext(g.dpy, g.ctx);
        if (g.surf != EGL_NO_SURFACE) eglDestroySurface(g.dpy, g.surf);
        eglTerminate(g.dpy);
    }
    g.dpy = EGL_NO_DISPLAY; g.ctx = EGL_NO_CONTEXT; g.surf = EGL_NO_SURFACE;
}

bool initEgl()
{
    g.dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(g.dpy, nullptr, nullptr)) return false;
    EGLConfig cfg = nullptr; EGLint n = 0;
    for (int depth : {24, 16})
    {
        const EGLint attrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                                EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, depth, EGL_NONE};
        if (eglChooseConfig(g.dpy, attrs, &cfg, 1, &n) && n > 0) break;
        n = 0;
    }
    if (!n) return false;
    EGLint fmt; eglGetConfigAttrib(g.dpy, cfg, EGL_NATIVE_VISUAL_ID, &fmt);
    ANativeWindow_setBuffersGeometry(g.app->window, 0, 0, fmt);
    g.surf = eglCreateWindowSurface(g.dpy, cfg, g.app->window, nullptr);
    const EGLint cattr[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    g.ctx = eglCreateContext(g.dpy, cfg, EGL_NO_CONTEXT, cattr);
    if (g.surf == EGL_NO_SURFACE || g.ctx == EGL_NO_CONTEXT) return false;
    if (!eglMakeCurrent(g.dpy, g.surf, g.surf, g.ctx)) return false;
    g.swapInterval = (g.game.fpsLimit() == 0) ? 0 : 1;
    eglSwapInterval(g.dpy, g.swapInterval);
    eglQuerySurface(g.dpy, g.surf, EGL_WIDTH, &g.w);
    eglQuerySurface(g.dpy, g.surf, EGL_HEIGHT, &g.h);
    g.game.resize(g.w, g.h);
    g.game.gfxInit();
    return true;
}

// ---------------------------------------------------------------- события
void onCmd(android_app* app, int32_t cmd)
{
    auto syncAudio = []() { g.game.setAudioPaused(!(g.hasWindow && g.resumed)); };
    switch (cmd)
    {
    case APP_CMD_INIT_WINDOW:
        if (app->window) { g.hasWindow = initEgl(); if (!g.hasWindow) PlatformLog("EGL init failed"); }
        syncAudio();
        break;
    case APP_CMD_TERM_WINDOW:
        g.hasWindow = false; syncAudio(); termEgl();
        break;
    case APP_CMD_RESUME:
        g.resumed = true;
        if (g.env && g.netCls && g.mSyncSaf) { g.env->CallStaticVoidMethod(g.netCls, g.mSyncSaf, g.app->activity->clazz); clearEx(); }
        refreshFolders(false);
        syncAudio();
        break;
    case APP_CMD_PAUSE:
        g.resumed = false; g.game.onPause(); syncAudio();
        break;
    case APP_CMD_GAINED_FOCUS:
        g.hasFocus = true; syncAudio();
        break;
    case APP_CMD_LOST_FOCUS:
        g.hasFocus = false; g.game.clearKeys(); syncAudio();
        break;
    default: break;
    }
}

int32_t onInput(android_app*, AInputEvent* e)
{
    if (AInputEvent_getType(e) == AINPUT_EVENT_TYPE_MOTION)
    {
        int32_t a = AMotionEvent_getAction(e);
        int act = a & AMOTION_EVENT_ACTION_MASK;
        int idx = (a & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
        size_t cnt = AMotionEvent_getPointerCount(e);
        switch (act)
        {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN:
            g.game.touch(AMotionEvent_getPointerId(e, idx), Game::TOUCH_DOWN, AMotionEvent_getX(e, idx), AMotionEvent_getY(e, idx));
            break;
        case AMOTION_EVENT_ACTION_MOVE:
            for (size_t i = 0; i < cnt; i++)
                g.game.touch(AMotionEvent_getPointerId(e, i), Game::TOUCH_MOVE, AMotionEvent_getX(e, i), AMotionEvent_getY(e, i));
            break;
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP:
            g.game.touch(AMotionEvent_getPointerId(e, idx), Game::TOUCH_UP, AMotionEvent_getX(e, idx), AMotionEvent_getY(e, idx));
            break;
        case AMOTION_EVENT_ACTION_CANCEL:
            for (size_t i = 0; i < cnt; i++)
                g.game.touch(AMotionEvent_getPointerId(e, i), Game::TOUCH_UP, AMotionEvent_getX(e, i), AMotionEvent_getY(e, i));
            break;
        }
        return 1;
    }
    if (AInputEvent_getType(e) == AINPUT_EVENT_TYPE_KEY)
    {
        int kc = AKeyEvent_getKeyCode(e);
        int act = AKeyEvent_getAction(e);
        if (kc == AKEYCODE_VOLUME_UP || kc == AKEYCODE_VOLUME_DOWN || kc == AKEYCODE_VOLUME_MUTE ||
            kc == AKEYCODE_POWER || kc == AKEYCODE_HOME || kc == AKEYCODE_APP_SWITCH)
            return 0;
        if (kc == AKEYCODE_BACK)
        {
            if (act == AKEY_EVENT_ACTION_UP) return g.game.back() ? 1 : 0;
            return g.game.inDrive() ? 1 : 0;
        }
        if (g.game.isCapturingKey())
        {
            if (kc == AKEYCODE_BACK) { if (act == AKEY_EVENT_ACTION_UP) g.game.cancelKeyCapture(); return 1; }
            if (act == AKEY_EVENT_ACTION_DOWN && AKeyEvent_getRepeatCount(e) == 0) g.game.keyEvent(kc, true);
            return 1;
        }

        if (g.game.inDrive())
        {
            if ((act == AKEY_EVENT_ACTION_DOWN || act == AKEY_EVENT_ACTION_UP) && AKeyEvent_getRepeatCount(e) == 0)
            {
                g.game.keyEvent(kc, act == AKEY_EVENT_ACTION_DOWN);
                return 1;
            }
            if (act == AKEY_EVENT_ACTION_DOWN) return 1;
        }
    }
    return 0;
}

} // namespace

void PlatformOpenUrl(const std::string& url)
{
    if (!g.vm || !g.netCls || !g.app || !g.app->activity || url.empty()) return;
    JNIEnv* env = nullptr; bool att = false;
    if (g.vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED) {
        if (g.vm->AttachCurrentThread(&env, nullptr) != 0) return;
        att = true;
    }
    if (jmethodID mid = env->GetStaticMethodID(g.netCls, "openUrl", "(Landroid/app/Activity;Ljava/lang/String;)V")) {
        jstring ju = env->NewStringUTF(url.c_str());
        env->CallStaticVoidMethod(g.netCls, mid, g.app->activity->clazz, ju);
        env->DeleteLocalRef(ju);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (att) g.vm->DetachCurrentThread();
}

bool PlatformHttpGet(const std::string& url, std::string& outBody, std::string& outErr)
{
    if (!g.vm || !g.netCls || !g.mHttpGet) { outErr = "NetHelper not ready"; return false; }
    JNIEnv* env = nullptr; bool att = false;
    if (g.vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED)
    {
        if (g.vm->AttachCurrentThread(&env, nullptr) != 0) { outErr = "JNI attach failed"; return false; }
        att = true;
    }
    jstring jurl = env->NewStringUTF(url.c_str());
    jstring jres = (jstring)env->CallStaticObjectMethod(g.netCls, g.mHttpGet, jurl);
    env->DeleteLocalRef(jurl);
    bool ok = false;
    if (env->ExceptionCheck()) { env->ExceptionClear(); outErr = "JNI exception"; }
    else if (jres)
    {
        const char* utf = env->GetStringUTFChars(jres, nullptr);
        if (utf)
        {
            if (std::strncmp(utf, "OK:", 3) == 0) { outBody = utf + 3; ok = true; }
            else if (std::strncmp(utf, "ERR:", 4) == 0) outErr = utf + 4;
            else outErr = utf;
            env->ReleaseStringUTFChars(jres, utf);
        }
        env->DeleteLocalRef(jres);
    }
    if (att) g.vm->DetachCurrentThread();
    return ok;
}

bool PlatformHttpDownload(const std::string& url, const std::string& destPath, std::string& outErr)
{
    if (!g.vm || !g.netCls || !g.mDlFile) { outErr = "NetHelper not ready"; return false; }
    JNIEnv* env = nullptr; bool att = false;
    if (g.vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED)
    {
        if (g.vm->AttachCurrentThread(&env, nullptr) != 0) { outErr = "JNI attach failed"; return false; }
        att = true;
    }
    jstring jurl = env->NewStringUTF(url.c_str());
    jstring jdst = env->NewStringUTF(destPath.c_str());
    jstring jres = (jstring)env->CallStaticObjectMethod(g.netCls, g.mDlFile, jurl, jdst);
    env->DeleteLocalRef(jurl); env->DeleteLocalRef(jdst);
    bool ok = false;
    if (env->ExceptionCheck()) { env->ExceptionClear(); outErr = "JNI exception"; }
    else if (jres)
    {
        const char* utf = env->GetStringUTFChars(jres, nullptr);
        if (utf)
        {
            if (std::strcmp(utf, "OK") == 0) ok = true;
            else if (std::strncmp(utf, "ERR:", 4) == 0) outErr = utf + 4;
            else outErr = utf;
            env->ReleaseStringUTFChars(jres, utf);
        }
        env->DeleteLocalRef(jres);
    }
    if (att) g.vm->DetachCurrentThread();
    return ok;
}

void PlatformSyncTextBar(const TextBarSpec& sp)
{
    if (!g.env || !g.netCls || !g.mShowInput || !g.app) return;
    static bool prevVis = false;
    static int prevX = -1, prevY = -1, prevW = -1, prevH = -1, prevReq = -1, prevRev = -1;
    bool changed = (sp.visible != prevVis);
    if (sp.visible)
    {
        if (sp.x != prevX || sp.y != prevY || sp.w != prevW || sp.h != prevH ||
            sp.reqId != prevReq || sp.textRev != prevRev)
            changed = true;
    }
    if (!changed) return;

    bool forceText = (sp.reqId != prevReq || sp.textRev != prevRev);
    bool doFocus = sp.focusNow && (!prevVis || sp.reqId != prevReq || sp.textRev != prevRev);
    prevVis = sp.visible; prevX = sp.x; prevY = sp.y; prevW = sp.w; prevH = sp.h;
    prevReq = sp.reqId; prevRev = sp.textRev;

    jstring jhint = g.env->NewStringUTF(sp.hint.c_str());
    jstring jtxt  = g.env->NewStringUTF(sp.text.c_str());
    g.env->CallStaticVoidMethod(g.netCls, g.mShowInput, g.app->activity->clazz,
                                (jboolean)sp.visible, (jint)sp.x, (jint)sp.y, (jint)sp.w, (jint)sp.h,
                                (jint)sp.reqId, jhint, jtxt,
                                (jboolean)forceText, (jboolean)doFocus,
                                (jboolean)sp.isPassword, (jboolean)sp.numeric, (jboolean)sp.showButtons);
    g.env->DeleteLocalRef(jhint);
    g.env->DeleteLocalRef(jtxt);
    clearEx();
}



std::string PlatformUpdateCacheDir()
{
    if (!g.env || !g.netCls || !g.mUpdDir || !g.app) return "";
    jstring js = (jstring)g.env->CallStaticObjectMethod(g.netCls, g.mUpdDir, g.app->activity->clazz);
    if (clearEx() || !js) return "";
    const char* utf = g.env->GetStringUTFChars(js, nullptr);
    std::string out = utf ? utf : "";
    if (utf) g.env->ReleaseStringUTFChars(js, utf);
    g.env->DeleteLocalRef(js);
    return out;
}

std::string PlatformInstallApk(const std::string& path)
{
    if (!g.env || !g.netCls || !g.mInstallApk || !g.app) return "ERR:JNI not ready";
    jstring jp = g.env->NewStringUTF(path.c_str());
    jstring jres = (jstring)g.env->CallStaticObjectMethod(g.netCls, g.mInstallApk, g.app->activity->clazz, jp);
    g.env->DeleteLocalRef(jp);
    if (clearEx() || !jres) return "ERR:JNI exception";
    const char* utf = g.env->GetStringUTFChars(jres, nullptr);
    std::string out = utf ? utf : "ERR:Empty";
    if (utf) g.env->ReleaseStringUTFChars(jres, utf);
    g.env->DeleteLocalRef(jres);
    return out;
}

void PlatformHttpProgress(long long& outCur, long long& outTotal)
{
    outCur = 0; outTotal = 0;
    if (!g.env || !g.netCls || !g.mCurBytes || !g.mTotBytes) return;
    outCur = (long long)g.env->CallStaticLongMethod(g.netCls, g.mCurBytes);
    outTotal = (long long)g.env->CallStaticLongMethod(g.netCls, g.mTotBytes);
    clearEx();
}

void android_main(android_app* app)
{
    PlatformLog("android_main start");
    g.app = app;
    g.vm = app->activity->vm;
    app->onAppCmd = onCmd;
    app->onInputEvent = onInput;
    app->activity->vm->AttachCurrentThread(&g.env, nullptr);
    initNetHelper();

    // Папки модов: общая (удобно закидывать из файлового менеджера) и папка приложения.
    g.dirs.push_back("/sdcard/RoR-Android/mods"); g.dirs.push_back("/sdcard/RoR-Android/vehicles"); g.dirs.push_back("/sdcard/RoR-Android/terrains");
    std::string safDir = getSafDir();
    if (!safDir.empty()) g.dirs.push_back(safDir);
    if (app->activity->externalDataPath) { g.dirs.push_back(std::string(app->activity->externalDataPath) + "/mods"); g.dirs.push_back(std::string(app->activity->externalDataPath) + "/vehicles"); g.dirs.push_back(std::string(app->activity->externalDataPath) + "/terrains"); }
    g.game.setAssetManager(app->activity->assetManager);
    std::string wrBase = app->activity->externalDataPath ? std::string(app->activity->externalDataPath) : safDir;
    if (!wrBase.empty()) g.game.setWritableDirs(wrBase + "/vehicles", wrBase + "/terrains");
    g.game.setModDirs(g.dirs);
    g.game.requestStorage = requestStorage;
    refreshFolders(true);

    double last = nowSec();
    while (true)
    {
        int events; android_poll_source* src;
        while (ALooper_pollOnce((g.hasWindow && g.resumed) ? 0 : -1, nullptr, &events, (void**)&src) >= 0)
        {
            if (src) src->process(app, src);
            if (app->destroyRequested)
            {
                termEgl();
                app->activity->vm->DetachCurrentThread();
                return;
            }
        }
        if (g.hasWindow && g.resumed && g.dpy != EGL_NO_DISPLAY)
        {
            double fStart = nowSec();
            double dt = fStart - last; last = fStart;
            int fpsLim = g.game.fpsLimit();
            int wantSwap = (fpsLim == 0) ? 0 : 1;
            if (wantSwap != g.swapInterval)
            {
                eglSwapInterval(g.dpy, wantSwap);
                g.swapInterval = wantSwap;
            }
            EGLint w = 0, h = 0;
            eglQuerySurface(g.dpy, g.surf, EGL_WIDTH, &w); eglQuerySurface(g.dpy, g.surf, EGL_HEIGHT, &h);
            if (w != g.w || h != g.h) { g.w = w; g.h = h; g.game.resize(w, h); }
            if (g.env && g.netCls && g.mPollText)
            {
                jobjectArray arr = (jobjectArray)g.env->CallStaticObjectMethod(g.netCls, g.mPollText);
                if (!clearEx() && arr)
                {
                    jsize len = g.env->GetArrayLength(arr);
                    for (jsize i = 0; i < len; i++)
                    {
                        jstring js = (jstring)g.env->GetObjectArrayElement(arr, i);
                        if (js)
                        {
                            const char* utf = g.env->GetStringUTFChars(js, nullptr);
                            if (utf)
                            {
                                std::string item(utf);
                                g.env->ReleaseStringUTFChars(js, utf);
                                size_t c1 = item.find(':');
                                size_t c2 = (c1 != std::string::npos) ? item.find(':', c1 + 1) : std::string::npos;
                                if (c2 != std::string::npos)
                                {
                                    int rid = std::atoi(item.substr(0, c1).c_str());
                                    bool sub = (item.substr(c1 + 1, c2 - c1 - 1) == "1");
                                    g.game.enqueueTextInput(rid, sub, item.substr(c2 + 1));
                                }
                            }
                            g.env->DeleteLocalRef(js);
                        }
                    }
                    g.env->DeleteLocalRef(arr);
                }
            }
            if (g.env && g.netCls && g.mPollSaf)
            {
                jboolean chg = g.env->CallStaticBooleanMethod(g.netCls, g.mPollSaf);
                if (!clearEx() && chg == JNI_TRUE) refreshFolders(true);
            }
            g.game.frame(dt);
            PlatformSyncTextBar(g.game.textBarSpec());
            double _sw0 = nowSec();
            g_rorProfPreSwapSec = _sw0;
            if (!eglSwapBuffers(g.dpy, g.surf))
            {
                EGLint err = eglGetError();
                char eb[64]; snprintf(eb, sizeof(eb), "eglSwapBuffers err=0x%x", (unsigned)err);
                PlatformLog(eb);
                if (err == EGL_CONTEXT_LOST && app->window) { termEgl(); g.hasWindow = initEgl(); g.game.setAudioPaused(!(g.hasWindow && g.resumed)); }
            }
            g_rorProfSwapMs = g_rorProfSwapMs * 0.90 + (nowSec() - _sw0) * 1000.0 * 0.10;
            if (fpsLim > 0)
            {
                double target = (1.0 / (double)fpsLim) - 0.0002;
                double spent = nowSec() - fStart;
                if (spent < target)
                    usleep((useconds_t)((target - spent) * 1000000.0));
            }
        }
    }
}
