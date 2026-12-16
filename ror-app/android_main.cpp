// android_main.cpp — точка входа NativeActivity: окно EGL/GLES2, касания, папки модов,
// запрос доступа к памяти телефона. Вся логика — в Game (game.cpp).
#include "game.h"
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <signal.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <exception>

#define PKG "org.rorandroid.drive"

static const char* g_lastStep = "init";
void PlatformLog(const char* m)
{
    g_lastStep = m;
    __android_log_print(ANDROID_LOG_INFO, "RoRDrive", "%s", m);
    if (FILE* f = fopen("/sdcard/RoR-Android/last_run.log", "a"))
    {
        fprintf(f, "%s\n", m);
        fclose(f);
    }
}
static void crashHandler(int sig)
{
    if (FILE* f = fopen("/sdcard/RoR-Android/last_run.log", "a"))
    {
        fprintf(f, "CRASH signal=%d step=%s\n", sig, g_lastStep ? g_lastStep : "?");
        fclose(f);
    }
    _exit(128 + sig);
}

namespace {

struct App
{
    android_app* app = nullptr;
    JNIEnv* env = nullptr;
    EGLDisplay dpy = EGL_NO_DISPLAY;
    EGLSurface surf = EGL_NO_SURFACE;
    EGLContext ctx = EGL_NO_CONTEXT;
    bool hasWindow = false, resumed = false;
    int w = 0, h = 0;
    Game game;
    std::vector<std::string> dirs;
} g;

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

bool checkStorage()
{
    JNIEnv* env = g.env; jobject act = g.app->activity->clazz;
    int sdk = g.app->activity->sdkVersion;
    if (sdk >= 30)
    {
        jclass c = env->FindClass("android/os/Environment");
        if (clearEx() || !c) return false;
        jmethodID m = env->GetStaticMethodID(c, "isExternalStorageManager", "()Z");
        if (clearEx() || !m) return false;
        jboolean r = env->CallStaticBooleanMethod(c, m);
        if (clearEx()) return false;
        return r == JNI_TRUE;
    }
    if (sdk >= 23)
    {
        jclass ac = env->GetObjectClass(act);
        jmethodID m = env->GetMethodID(ac, "checkSelfPermission", "(Ljava/lang/String;)I");
        if (clearEx() || !m) return false;
        jstring p = env->NewStringUTF("android.permission.WRITE_EXTERNAL_STORAGE");
        jint r = env->CallIntMethod(act, m, p);
        if (clearEx()) return false;
        return r == 0;
    }
    return true;
}

void requestStorage()
{
    JNIEnv* env = g.env; jobject act = g.app->activity->clazz;
    int sdk = g.app->activity->sdkVersion;
    jclass ac = env->GetObjectClass(act);
    if (sdk >= 30)
    {
        jclass intentCls = env->FindClass("android/content/Intent");
        jclass uriCls = env->FindClass("android/net/Uri");
        if (clearEx() || !intentCls || !uriCls) return;
        jmethodID parse = env->GetStaticMethodID(uriCls, "parse", "(Ljava/lang/String;)Landroid/net/Uri;");
        jobject uri = env->CallStaticObjectMethod(uriCls, parse, env->NewStringUTF("package:" PKG));
        if (clearEx()) return;
        jmethodID ctor = env->GetMethodID(intentCls, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
        jobject intent = env->NewObject(intentCls, ctor, env->NewStringUTF("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION"), uri);
        if (clearEx()) return;
        jmethodID start = env->GetMethodID(ac, "startActivity", "(Landroid/content/Intent;)V");
        env->CallVoidMethod(act, start, intent);
        clearEx();
    }
    else if (sdk >= 23)
    {
        jclass strCls = env->FindClass("java/lang/String");
        jobjectArray arr = env->NewObjectArray(2, strCls, nullptr);
        env->SetObjectArrayElement(arr, 0, env->NewStringUTF("android.permission.READ_EXTERNAL_STORAGE"));
        env->SetObjectArrayElement(arr, 1, env->NewStringUTF("android.permission.WRITE_EXTERNAL_STORAGE"));
        jmethodID m = env->GetMethodID(ac, "requestPermissions", "([Ljava/lang/String;I)V");
        if (clearEx() || !m) return;
        env->CallVoidMethod(act, m, arr, 1);
        clearEx();
    }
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
    eglSwapInterval(g.dpy, 1);
    eglQuerySurface(g.dpy, g.surf, EGL_WIDTH, &g.w);
    eglQuerySurface(g.dpy, g.surf, EGL_HEIGHT, &g.h);
    g.game.resize(g.w, g.h);
    g.game.gfxInit();
    return true;
}

// ---------------------------------------------------------------- события
void onCmd(android_app* app, int32_t cmd)
{
    switch (cmd)
    {
    case APP_CMD_INIT_WINDOW:
        if (app->window) { g.hasWindow = initEgl(); if (!g.hasWindow) PlatformLog("EGL init failed"); g.game.setAudioPaused(!g.resumed); }
        break;
    case APP_CMD_TERM_WINDOW: g.hasWindow = false; g.game.setAudioPaused(true); termEgl(); break;
    case APP_CMD_RESUME: g.resumed = true; refreshFolders(false); g.game.setAudioPaused(false); break;
    case APP_CMD_PAUSE: g.resumed = false; g.game.setAudioPaused(true); break;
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
    if (AInputEvent_getType(e) == AINPUT_EVENT_TYPE_KEY && AKeyEvent_getKeyCode(e) == AKEYCODE_BACK)
    {
        if (AKeyEvent_getAction(e) == AKEY_EVENT_ACTION_UP) return g.game.back() ? 1 : 0;
        return g.game.inDrive() ? 1 : 0;   // нажатие «назад» в игре съедаем, в меню отдаём системе
    }
    return 0;
}

} // namespace

void android_main(android_app* app)
{
    remove("/sdcard/RoR-Android/last_run.log");
    static uint8_t altStk[65536];
    stack_t ss{}; ss.ss_sp = altStk; ss.ss_size = sizeof(altStk);
    sigaltstack(&ss, nullptr);
    struct sigaction sa{}; sa.sa_handler = crashHandler; sa.sa_flags = SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    for (int s : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGQUIT}) sigaction(s, &sa, nullptr);
    std::set_terminate([]() {
        PlatformLog("CRASH std::terminate");
        _exit(129);
    });
    PlatformLog("android_main start");
    g.app = app;
    app->onAppCmd = onCmd;
    app->onInputEvent = onInput;
    app->activity->vm->AttachCurrentThread(&g.env, nullptr);

    // Папки модов: общая (удобно закидывать из файлового менеджера) и папка приложения.
    g.dirs.push_back("/sdcard/RoR-Android/mods"); g.dirs.push_back("/sdcard/RoR-Android/terrains");
    if (app->activity->externalDataPath) { g.dirs.push_back(std::string(app->activity->externalDataPath) + "/mods"); g.dirs.push_back(std::string(app->activity->externalDataPath) + "/terrains"); }
    g.game.setAssetManager(app->activity->assetManager);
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
            EGLint w = 0, h = 0;
            eglQuerySurface(g.dpy, g.surf, EGL_WIDTH, &w); eglQuerySurface(g.dpy, g.surf, EGL_HEIGHT, &h);
            if (w != g.w || h != g.h) { g.w = w; g.h = h; g.game.resize(w, h); }
            g.game.frame(dt);
            if (!eglSwapBuffers(g.dpy, g.surf))
            {
                EGLint err = eglGetError();
                char eb[64]; snprintf(eb, sizeof(eb), "eglSwapBuffers err=0x%x", (unsigned)err);
                PlatformLog(eb);
                if (err == EGL_CONTEXT_LOST && app->window) { termEgl(); g.hasWindow = initEgl(); }
            }
            double spent = nowSec() - fStart;
            if (spent < 0.0165)
                usleep((useconds_t)((0.0165 - spent) * 1000000.0));
        }
    }
}
