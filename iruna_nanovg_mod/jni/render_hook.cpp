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

        if (w > 100 && h > 100) { // hindari surface kecil/offscreen
            ensureInit();
            if (g_vg) {
                GLint prevViewport[4] = {0};
                GLint prevScissor[4] = {0};
                GLint prevProgram = 0;
                GLint prevArrayBuf = 0;
                GLint prevElemBuf = 0;
                GLint prevVao = 0;
                GLint prevActiveTex = 0;
                GLint prevTex2D = 0;

                glGetIntegerv(GL_VIEWPORT, prevViewport);
                glGetIntegerv(GL_SCISSOR_BOX, prevScissor);
                glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
                glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuf);
                glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prevElemBuf);
                glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
                glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex2D);

                GLboolean blendOn = glIsEnabled(GL_BLEND);
                GLboolean scissorOn = glIsEnabled(GL_SCISSOR_TEST);
                GLboolean depthOn = glIsEnabled(GL_DEPTH_TEST);
                GLboolean cullOn = glIsEnabled(GL_CULL_FACE);

                glDisable(GL_DEPTH_TEST);
                glDisable(GL_CULL_FACE);
                glDisable(GL_SCISSOR_TEST);
                glEnable(GL_BLEND);
                glViewport(0, 0, w, h);

                nvgBeginFrame(g_vg, static_cast<float>(w), static_cast<float>(h), 1.0f);
                renderMenu(g_vg, g_menu, static_cast<float>(w), static_cast<float>(h), g_font);
                nvgEndFrame(g_vg);

                // Restore state GLES3
                glBindVertexArray(prevVao);
                glBindBuffer(GL_ARRAY_BUFFER, prevArrayBuf);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, prevElemBuf);
                glUseProgram(prevProgram);

                glActiveTexture(prevActiveTex);
                glBindTexture(GL_TEXTURE_2D, prevTex2D);

                glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
                glScissor(prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3]);

                if (blendOn) glEnable(GL_BLEND); else glDisable(GL_BLEND);
                if (scissorOn) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
                if (depthOn) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
                if (cullOn) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
            }
        }
    }
    return orig_eglSwapBuffers ? orig_eglSwapBuffers(dpy, surface) : EGL_FALSE;
}
