#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>
#include <pthread.h>
#include <dlfcn.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <android/log.h>

#include "nanovg.h"
#define NANOVG_GLES3_IMPLEMENTATION
#include "nanovg_gl.h"
#include "menu.h"
#include "font_data.h"
#include "dobby.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "IRUNA_NVG", __VA_ARGS__)

namespace {
NVGcontext* g_vg = nullptr;
int g_font = -1;
bool g_inited = false;
MenuState g_menu;

using eglSwapBuffers_fn = EGLBoolean (*)(EGLDisplay, EGLSurface);
eglSwapBuffers_fn orig_eglSwapBuffers = nullptr;

bool isLibraryLoaded(const char* name) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (std::fgets(line, sizeof(line), fp)) {
        if (std::strstr(line, name)) {
            found = true;
            break;
        }
    }
    std::fclose(fp);
    return found;
}

void ensureInit() {
    if (g_inited) return;
    g_vg = nvgCreateGLES3(NVG_ANTIALIAS | NVG_STENCIL_STROKES);
    if (!g_vg) {
        LOGI("nvgCreateGLES3 gagal");
        return;
    }
    if (kUiFontTtfLen > 16) {
        g_font = nvgCreateFontMem(g_vg, "ui",
                                  const_cast<unsigned char*>(kUiFontTtf),
                                  static_cast<int>(kUiFontTtfLen), 0);
    }
    initDefaultMenu(g_menu);
    g_inited = true;
}

EGLBoolean hooked_eglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    if (eglGetCurrentContext() != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE) {
        EGLint w = 0, h = 0;
        eglQuerySurface(dpy, surface, EGL_WIDTH, &w);
        eglQuerySurface(dpy, surface, EGL_HEIGHT, &h);
        if (w > 0 && h > 0) {
            ensureInit();
            if (g_vg) {
                GLint prevViewport[4];
                glGetIntegerv(GL_VIEWPORT, prevViewport);
                GLboolean blendOn = glIsEnabled(GL_BLEND);

                glViewport(0, 0, w, h);
                nvgBeginFrame(g_vg, static_cast<float>(w), static_cast<float>(h), 1.0f);
                renderMenu(g_vg, g_menu, static_cast<float>(w), static_cast<float>(h), g_font);
                nvgEndFrame(g_vg);

                if (!blendOn) glDisable(GL_BLEND);
                glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
            }
        }
    }
    return orig_eglSwapBuffers ? orig_eglSwapBuffers(dpy, surface) : EGL_FALSE;
}

void* hookThread(void*) {
    while (!isLibraryLoaded("libEGL.so")) {
        usleep(200000);
    }

    void* eglHandle = dlopen("libEGL.so", RTLD_LAZY);
    void* sym = eglHandle ? dlsym(eglHandle, "eglSwapBuffers")
                          : reinterpret_cast<void*>(eglSwapBuffers);

    if (sym) {
        int ret = DobbyHook(sym,
                            reinterpret_cast<void*>(hooked_eglSwapBuffers),
                            reinterpret_cast<void**>(&orig_eglSwapBuffers));
        LOGI("DobbyHook eglSwapBuffers ret=%d orig=%p", ret, orig_eglSwapBuffers);
    } else {
        LOGI("Gagal menemukan simbol eglSwapBuffers");
    }
    return nullptr;
}
} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_example_mod_TouchBridge_nativeOnTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    onTouchEvent(g_menu, action, x, y);
}

__attribute__((constructor))
static void onLibraryLoad() {
    pthread_t t;
    pthread_create(&t, nullptr, hookThread, nullptr);
}
