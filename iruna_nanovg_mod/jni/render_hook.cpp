#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>
#include <pthread.h>
#include <dlfcn.h>
#include <unistd.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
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

std::atomic<int> g_lastSeenWarpId{-1};
std::atomic<int> g_pendingWarpId{-1};
std::atomic<bool> g_gameHooksInstalled{false};

using eglSwapBuffers_fn = EGLBoolean (*)(EGLDisplay, EGLSurface);
eglSwapBuffers_fn orig_eglSwapBuffers = nullptr;

// Contoh tipe fungsi target (isi RVA setelah verifikasi dump APK aktif)
using SetBoolFn = void (*)(void* instance, bool value);
using SetFloatFn = void (*)(void* instance, float value);

SetBoolFn orig_setWalkthrough = nullptr;
SetFloatFn orig_setMoveSpeed = nullptr;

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

uintptr_t getLibBase(const char* name) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return 0;
    char line[512];
    uintptr_t base = 0;
    while (std::fgets(line, sizeof(line), fp)) {
        if (std::strstr(line, name)) {
            base = static_cast<uintptr_t>(std::strtoull(line, nullptr, 16));
            break;
        }
    }
    std::fclose(fp);
    return base;
}

void syncWarpRequestFromMenu() {
    int currentWarp = g_menu.lastWarpId;
    int prevSeen = g_lastSeenWarpId.load(std::memory_order_acquire);
    if (currentWarp != -1 && currentWarp != prevSeen) {
        g_lastSeenWarpId.store(currentWarp, std::memory_order_release);
        g_pendingWarpId.store(currentWarp, std::memory_order_release);
    }
}

void processPendingWarpOnRenderThread() {
    int warpId = g_pendingWarpId.exchange(-1, std::memory_order_acq_rel);
    if (warpId == -1) return;

    if (warpId == 0) {
        LOGI("EXECUTE WARP: Wind Ark (Use Item Teleport First)");
        // Panggil fungsi caller Wind Ark di sini setelah alamat/offset terkonfirmasi.
    } else if (warpId == 1) {
        LOGI("EXECUTE WARP: Wind Ark Boss (Use Item Teleport First)");
        // Panggil fungsi caller Wind Ark Boss di sini setelah alamat/offset terkonfirmasi.
    }
}

void hooked_setWalkthrough(void* instance, bool value) {
    bool effective = g_menu.walkthrough ? true : value;
    if (orig_setWalkthrough) orig_setWalkthrough(instance, effective);
}

void hooked_setMoveSpeed(void* instance, float value) {
    float effective = (g_menu.movementSpeed > 0.0f) ? g_menu.movementSpeed : value;
    if (orig_setMoveSpeed) orig_setMoveSpeed(instance, effective);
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
        LOGI("nvgCreateFontMem handle=%d len=%u", g_font, kUiFontTtfLen);
    } else {
        LOGI("Font stub/kosong, len=%u", kUiFontTtfLen);
    }
    initDefaultMenu(g_menu);
    g_inited = true;
}

EGLBoolean hooked_eglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    if (eglGetCurrentContext() != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE) {
        EGLSurface drawSurf = eglGetCurrentSurface(EGL_DRAW);
        if (drawSurf == EGL_NO_SURFACE || drawSurf != surface) {
            return orig_eglSwapBuffers ? orig_eglSwapBuffers(dpy, surface) : EGL_FALSE;
        }

        EGLint w = 0, h = 0;
        eglQuerySurface(dpy, surface, EGL_WIDTH, &w);
        eglQuerySurface(dpy, surface, EGL_HEIGHT, &h);

        if (w > 100 && h > 100) {
            ensureInit();
            processPendingWarpOnRenderThread();

            if (g_vg) {
                GLint prevViewport[4] = {0};
                GLint prevScissor[4] = {0};
                GLint prevProgram = 0;
                GLint prevArrayBuf = 0;
                GLint prevElemBuf = 0;
                GLint prevUnpackBuf = 0;
                GLint prevVao = 0;
                GLint prevActiveTex = 0;
                GLint prevTex2D = 0;
                GLint prevUnpackAlign = 4;
                GLint prevRowLen = 0, prevSkipRows = 0, prevSkipPixels = 0;
                GLint prevDrawFbo = 0, prevReadFbo = 0;
                GLint prevBlendSrcRgb = 0, prevBlendDstRgb = 0;
                GLint prevBlendSrcAlpha = 0, prevBlendDstAlpha = 0;
                GLint prevBlendEqRgb = 0, prevBlendEqAlpha = 0;
                GLint prevAttribEnabled[8] = {0};
                GLboolean prevColorMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};

                glGetIntegerv(GL_VIEWPORT, prevViewport);
                glGetIntegerv(GL_SCISSOR_BOX, prevScissor);
                glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
                glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuf);
                glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prevElemBuf);
                glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &prevUnpackBuf);
                glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
                glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex2D);
                glGetIntegerv(GL_UNPACK_ALIGNMENT, &prevUnpackAlign);
                glGetIntegerv(GL_UNPACK_ROW_LENGTH, &prevRowLen);
                glGetIntegerv(GL_UNPACK_SKIP_ROWS, &prevSkipRows);
                glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &prevSkipPixels);
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDrawFbo);
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFbo);
                glGetIntegerv(GL_BLEND_SRC_RGB, &prevBlendSrcRgb);
                glGetIntegerv(GL_BLEND_DST_RGB, &prevBlendDstRgb);
                glGetIntegerv(GL_BLEND_SRC_ALPHA, &prevBlendSrcAlpha);
                glGetIntegerv(GL_BLEND_DST_ALPHA, &prevBlendDstAlpha);
                glGetIntegerv(GL_BLEND_EQUATION_RGB, &prevBlendEqRgb);
                glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prevBlendEqAlpha);
                glGetBooleanv(GL_COLOR_WRITEMASK, prevColorMask);
                for (int i = 0; i < 8; ++i) {
                    glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &prevAttribEnabled[i]);
                }

                GLboolean blendOn = glIsEnabled(GL_BLEND);
                GLboolean scissorOn = glIsEnabled(GL_SCISSOR_TEST);
                GLboolean depthOn = glIsEnabled(GL_DEPTH_TEST);
                GLboolean cullOn = glIsEnabled(GL_CULL_FACE);
                GLboolean stencilOn = glIsEnabled(GL_STENCIL_TEST);

                glDisable(GL_DEPTH_TEST);
                glDisable(GL_CULL_FACE);
                glDisable(GL_SCISSOR_TEST);
                glEnable(GL_BLEND);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glViewport(0, 0, w, h);

                nvgBeginFrame(g_vg, static_cast<float>(w), static_cast<float>(h), 1.0f);
                renderMenu(g_vg, g_menu, static_cast<float>(w), static_cast<float>(h), g_font);
                nvgEndFrame(g_vg);

                // Restore state GLES3
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDrawFbo);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, prevReadFbo);

                glBindVertexArray(prevVao);
                glBindBuffer(GL_ARRAY_BUFFER, prevArrayBuf);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, prevElemBuf);
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, prevUnpackBuf);
                glUseProgram(prevProgram);

                for (int i = 0; i < 8; ++i) {
                    if (prevAttribEnabled[i]) glEnableVertexAttribArray(i);
                    else glDisableVertexAttribArray(i);
                }

                glActiveTexture(prevActiveTex);
                glBindTexture(GL_TEXTURE_2D, prevTex2D);
                glPixelStorei(GL_UNPACK_ALIGNMENT, prevUnpackAlign);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, prevRowLen);
                glPixelStorei(GL_UNPACK_SKIP_ROWS, prevSkipRows);
                glPixelStorei(GL_UNPACK_SKIP_PIXELS, prevSkipPixels);

                glBlendFuncSeparate(prevBlendSrcRgb, prevBlendDstRgb,
                                      prevBlendSrcAlpha, prevBlendDstAlpha);
                glBlendEquationSeparate(prevBlendEqRgb, prevBlendEqAlpha);

                glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
                glScissor(prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3]);

                glColorMask(prevColorMask[0], prevColorMask[1],
                            prevColorMask[2], prevColorMask[3]);

                if (blendOn) glEnable(GL_BLEND); else glDisable(GL_BLEND);
                if (scissorOn) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
                if (depthOn) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
                if (cullOn) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
                if (stencilOn) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
            }
        }
    }
    return orig_eglSwapBuffers ? orig_eglSwapBuffers(dpy, surface) : EGL_FALSE;
}

void* eglHookThread(void*) {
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

void* gameHookThread(void*) {
    while (!isLibraryLoaded("libil2cpp.so")) {
        usleep(300000);
    }

    uintptr_t base = getLibBase("libil2cpp.so");
    LOGI("libil2cpp base=%p", reinterpret_cast<void*>(base));

    // Pasang DobbyHook di sini setelah RVA/offset versi APK aktif terverifikasi:
    // constexpr uintptr_t kRvaWalkthrough = 0x0;
    // constexpr uintptr_t kRvaMoveSpeed   = 0x0;
    // if (base && kRvaWalkthrough) {
    //     DobbyHook(reinterpret_cast<void*>(base + kRvaWalkthrough),
    //               reinterpret_cast<void*>(hooked_setWalkthrough),
    //               reinterpret_cast<void**>(&orig_setWalkthrough));
    // }
    // if (base && kRvaMoveSpeed) {
    //     DobbyHook(reinterpret_cast<void*>(base + kRvaMoveSpeed),
    //               reinterpret_cast<void*>(hooked_setMoveSpeed),
    //               reinterpret_cast<void**>(&orig_setMoveSpeed));
    // }

    g_gameHooksInstalled.store(true, std::memory_order_release);
    return nullptr;
}
} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_example_mod_TouchBridge_nativeOnTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    LOGI("touch action=%d x=%.1f y=%.1f", action, x, y);
    onTouchEvent(g_menu, action, x, y);
    syncWarpRequestFromMenu();
}

__attribute__((constructor))
static void onLibraryLoad() {
    pthread_t tEgl;
    pthread_create(&tEgl, nullptr, eglHookThread, nullptr);

    pthread_t tGame;
    pthread_create(&tGame, nullptr, gameHookThread, nullptr);
}
