#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#if defined(__has_include)
#if __has_include("nanovg.h")
#include "nanovg.h"
#elif __has_include("NanoVG/nanovg.h")
#include "NanoVG/nanovg.h"
#endif
#endif

namespace iruna_menu {

enum TabId {
    TAB_MAIN = 0,
    TAB_WARP = 1,
    TAB_MISC = 2,
    TAB_INFO = 3
};

struct PanelRect {
    float x = 220.f;
    float y = 70.f;
    float w = 540.f;
    float h = 360.f;
    float titleH = 44.f;
};

struct MenuState {
    bool hidden = false;
    bool loggedIn = false;
    bool keyboardRequested = false;
    bool hasLoginError = false;

    int activeTab = TAB_MAIN;

    float hideBtnX = 20.f;
    float hideBtnY = 220.f;
    float hideBtnW = 124.f;
    float hideBtnH = 60.f;

    float screenW = 1280.f;
    float screenH = 720.f;
    float uiScale = 1.f;

    std::string keyInput;
    std::string statusMsg = "Masukkan key untuk masuk";
};

struct TouchDragState {
    int dragTarget = 0;       // 0 = none, 1 = panel, 2 = hide/menu button
    float downX = 0.f;
    float downY = 0.f;
    float offsetX = 0.f;
    float offsetY = 0.f;
    bool movedTooFar = false;
};

static MenuState gState;
static PanelRect gPanel;
static TouchDragState gTouch;

static float clampf(float v, float lo, float hi) {
    if (hi < lo) return lo;
    return std::max(lo, std::min(v, hi));
}

static bool hitRect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}

static bool hitRectPad(float px, float py, float x, float y, float w, float h, float pad) {
    return px >= (x - pad) && px <= (x + w + pad) &&
           py >= (y - pad) && py <= (y + h + pad);
}

static void syncLayoutMetrics() {
    const float scale = (gState.uiScale > 0.f) ? gState.uiScale : 1.f;

    gState.hideBtnW = std::max(124.f * scale, gState.hideBtnW);
    gState.hideBtnH = std::max(60.f * scale, gState.hideBtnH);
    gState.hideBtnX = clampf(gState.hideBtnX, 8.f * scale, gState.screenW - gState.hideBtnW - 8.f * scale);
    gState.hideBtnY = clampf(gState.hideBtnY, 8.f * scale, gState.screenH - gState.hideBtnH - 8.f * scale);

    gPanel.w = std::min(560.f * scale, std::max(320.f * scale, gState.screenW * 0.56f));
    gPanel.h = std::min(380.f * scale, std::max(240.f * scale, gState.screenH * 0.68f));
    gPanel.titleH = 48.f * scale;
    gPanel.x = clampf(gPanel.x, 8.f * scale, gState.screenW - gPanel.w - 8.f * scale);
    gPanel.y = clampf(gPanel.y, 8.f * scale, gState.screenH - gPanel.h - 8.f * scale);
}

static void setViewport(float w, float h) {
    if (w > 1.f && h > 1.f) {
        gState.screenW = w;
        gState.screenH = h;
        gState.uiScale = clampf(std::min(w / 1280.f, h / 720.f), 0.85f, 1.8f);
        syncLayoutMetrics();
    }
}

static void setKeyInput(const char* text) {
    gState.keyInput = text ? text : "";
    gState.hasLoginError = false;
}

static void appendKeyChar(char ch) {
    if (gState.keyInput.size() < 64) {
        gState.keyInput.push_back(ch);
        gState.hasLoginError = false;
    }
}

static void deleteLastKeyChar() {
    if (!gState.keyInput.empty()) {
        gState.keyInput.pop_back();
    }
}

static bool consumeKeyboardRequest() {
    bool req = gState.keyboardRequested;
    gState.keyboardRequested = false;
    return req;
}

static bool submitLogin() {
    if (gState.keyInput == "WhiteCatEnshii") {
        gState.loggedIn = true;
        gState.hasLoginError = false;
        gState.keyboardRequested = false;
        gState.statusMsg = "Login berhasil";
        return true;
    }
    gState.loggedIn = false;
    gState.hasLoginError = true;
    gState.statusMsg = "Key salah";
    return false;
}

static void handleLoginTouch(float x, float y) {
    const float scale = gState.uiScale;
    const float pad = 12.f * scale;

    const float boxX = gPanel.x + 24.f * scale;
    const float boxY = gPanel.y + 122.f * scale;
    const float boxW = gPanel.w - 48.f * scale;
    const float boxH = 54.f * scale;

    const float btnY = boxY + 76.f * scale;
    const float btnH = 54.f * scale;
    const float gap = 14.f * scale;
    const float delW = (boxW - gap) * 0.36f;
    const float loginW = boxW - gap - delW;
    const float loginX = boxX + delW + gap;

    if (hitRectPad(x, y, boxX, boxY, boxW, boxH, pad)) {
        gState.keyboardRequested = true;
        gState.statusMsg = "Membuka keyboard...";
        return;
    }

    if (hitRectPad(x, y, boxX, btnY, delW, btnH, pad)) {
        deleteLastKeyChar();
        return;
    }

    if (hitRectPad(x, y, loginX, btnY, loginW, btnH, pad)) {
        submitLogin();
        return;
    }
}

static void handleMainPanelTouch(float x, float y) {
    const float scale = gState.uiScale;
    const float tabY = gPanel.y + gPanel.titleH + 8.f * scale;
    const float tabH = 40.f * scale;
    const float tabW = (gPanel.w - 32.f * scale) / 4.f;

    for (int i = 0; i < 4; ++i) {
        float tx = gPanel.x + 16.f * scale + i * tabW;
        if (hitRectPad(x, y, tx, tabY, tabW - 4.f * scale, tabH, 6.f * scale)) {
            gState.activeTab = i;
            return;
        }
    }
}

static void onTouchEvent(int action, float x, float y) {
    syncLayoutMetrics();

    const float scale = gState.uiScale;
    const float hidePad = 24.f * scale;   // area sentuh ekstra di luar tombol HIDE/MENU
    const float titlePad = 10.f * scale;  // area sentuh ekstra di title bar
    const float dragSlop = 16.f * scale;  // batas geser agar tidak dianggap tap

    if (action == 0) { // ACTION_DOWN
        gTouch.dragTarget = 0;
        gTouch.downX = x;
        gTouch.downY = y;
        gTouch.movedTooFar = false;

        if (hitRectPad(x, y, gState.hideBtnX, gState.hideBtnY, gState.hideBtnW, gState.hideBtnH, hidePad)) {
            gTouch.dragTarget = 2;
            gTouch.offsetX = x - gState.hideBtnX;
            gTouch.offsetY = y - gState.hideBtnY;
            return;
        }

        if (!gState.hidden && hitRectPad(x, y, gPanel.x, gPanel.y, gPanel.w, gPanel.titleH, titlePad)) {
            gTouch.dragTarget = 1;
            gTouch.offsetX = x - gPanel.x;
            gTouch.offsetY = y - gPanel.y;
            return;
        }

        if (!gState.hidden) {
            if (!gState.loggedIn) {
                handleLoginTouch(x, y);
            } else {
                handleMainPanelTouch(x, y);
            }
        }
        return;
    }

    if (action == 2) { // ACTION_MOVE
        if (gTouch.dragTarget == 2) {
            if (std::fabs(x - gTouch.downX) > dragSlop || std::fabs(y - gTouch.downY) > dragSlop) {
                gTouch.movedTooFar = true;
            }
            gState.hideBtnX = clampf(x - gTouch.offsetX, 8.f * scale, gState.screenW - gState.hideBtnW - 8.f * scale);
            gState.hideBtnY = clampf(y - gTouch.offsetY, 8.f * scale, gState.screenH - gState.hideBtnH - 8.f * scale);
            return;
        }

        if (gTouch.dragTarget == 1) {
            gPanel.x = clampf(x - gTouch.offsetX, 8.f * scale, gState.screenW - gPanel.w - 8.f * scale);
            gPanel.y = clampf(y - gTouch.offsetY, 8.f * scale, gState.screenH - gPanel.h - 8.f * scale);
            return;
        }
        return;
    }

    if (action == 1) { // ACTION_UP
        if (gTouch.dragTarget == 2 && !gTouch.movedTooFar) {
            gState.hidden = !gState.hidden;
        }
        gTouch.dragTarget = 0;
        gTouch.movedTooFar = false;
    }
}

#ifdef NVG_H
static void drawRoundedRect(NVGcontext* vg, float x, float y, float w, float h, float r, NVGcolor fill, NVGcolor stroke) {
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, w, h, r);
    nvgFillColor(vg, fill);
    nvgFill(vg);
    if (stroke.a > 0.f) {
        nvgStrokeColor(vg, stroke);
        nvgStrokeWidth(vg, 1.5f);
        nvgStroke(vg);
    }
}

static void renderMenu(NVGcontext* vg, float screenW, float screenH) {
    if (!vg) return;
    setViewport(screenW, screenH);

    const float scale = gState.uiScale;

    // Tombol floating HIDE / MENU (ukuran diperbesar agar mudah disentuh)
    const char* btnLabel = gState.hidden ? "MENU" : "HIDE";
    drawRoundedRect(
        vg,
        gState.hideBtnX, gState.hideBtnY, gState.hideBtnW, gState.hideBtnH,
        10.f * scale,
        nvgRGBA(24, 28, 36, 235),
        nvgRGBA(90, 110, 140, 180)
    );
    nvgFontSize(vg, 18.f * scale);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, nvgRGBA(235, 240, 248, 255));
    nvgText(vg, gState.hideBtnX + gState.hideBtnW * 0.5f, gState.hideBtnY + gState.hideBtnH * 0.5f, btnLabel, nullptr);

    if (gState.hidden) return;

    // Panel utama
    drawRoundedRect(
        vg,
        gPanel.x, gPanel.y, gPanel.w, gPanel.h,
        12.f * scale,
        nvgRGBA(18, 21, 28, 242),
        nvgRGBA(64, 76, 98, 200)
    );

    // Title bar (area drag)
    drawRoundedRect(
        vg,
        gPanel.x, gPanel.y, gPanel.w, gPanel.titleH,
        12.f * scale,
        nvgRGBA(30, 36, 48, 255),
        nvgRGBA(0, 0, 0, 0)
    );
    nvgFontSize(vg, 17.f * scale);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, nvgRGBA(230, 236, 245, 255));
    nvgText(vg, gPanel.x + 18.f * scale, gPanel.y + gPanel.titleH * 0.5f, "IRUNA NANOVG MOD", nullptr);

    const float boxX = gPanel.x + 24.f * scale;
    const float boxY = gPanel.y + 122.f * scale;
    const float boxW = gPanel.w - 48.f * scale;
    const float boxH = 54.f * scale;

    if (!gState.loggedIn) {
        nvgFontSize(vg, 19.f * scale);
        nvgFillColor(vg, nvgRGBA(240, 244, 250, 255));
        nvgText(vg, boxX, gPanel.y + 74.f * scale, "LOGIN REQUIRED", nullptr);

        nvgFontSize(vg, 14.f * scale);
        nvgFillColor(vg, gState.hasLoginError ? nvgRGBA(240, 110, 110, 255) : nvgRGBA(165, 176, 194, 255));
        nvgText(vg, boxX, gPanel.y + 98.f * scale, gState.statusMsg.c_str(), nullptr);

        // Input box
        drawRoundedRect(
            vg, boxX, boxY, boxW, boxH, 8.f * scale,
            nvgRGBA(38, 44, 56, 255),
            nvgRGBA(110, 130, 165, 200)
        );
        std::string masked(gState.keyInput.size(), '*');
        const char* displayText = gState.keyInput.empty() ? "Tap untuk buka keyboard..." : masked.c_str();
        nvgFontSize(vg, 16.f * scale);
        nvgFillColor(vg, gState.keyInput.empty() ? nvgRGBA(140, 152, 172, 255) : nvgRGBA(245, 248, 255, 255));
        nvgText(vg, boxX + 14.f * scale, boxY + boxH * 0.5f, displayText, nullptr);

        // Tombol DEL & LOGIN
        const float btnY = boxY + 76.f * scale;
        const float btnH = 54.f * scale;
        const float gap = 14.f * scale;
        const float delW = (boxW - gap) * 0.36f;
        const float loginW = boxW - gap - delW;
        const float loginX = boxX + delW + gap;

        drawRoundedRect(vg, boxX, btnY, delW, btnH, 8.f * scale, nvgRGBA(120, 48, 52, 255), nvgRGBA(0, 0, 0, 0));
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(255, 240, 240, 255));
        nvgText(vg, boxX + delW * 0.5f, btnY + btnH * 0.5f, "DEL", nullptr);

        drawRoundedRect(vg, loginX, btnY, loginW, btnH, 8.f * scale, nvgRGBA(42, 148, 86, 255), nvgRGBA(0, 0, 0, 0));
        nvgFillColor(vg, nvgRGBA(245, 255, 248, 255));
        nvgText(vg, loginX + loginW * 0.5f, btnY + btnH * 0.5f, "LOGIN", nullptr);
        return;
    }

    // Tab bar setelah login
    const char* tabs[4] = {"Main", "Warp", "Misc", "Info"};
    const float tabY = gPanel.y + gPanel.titleH + 8.f * scale;
    const float tabH = 40.f * scale;
    const float tabW = (gPanel.w - 32.f * scale) / 4.f;

    for (int i = 0; i < 4; ++i) {
        float tx = gPanel.x + 16.f * scale + i * tabW;
        bool active = (gState.activeTab == i);
        drawRoundedRect(
            vg, tx, tabY, tabW - 4.f * scale, tabH, 6.f * scale,
            active ? nvgRGBA(58, 108, 198, 255) : nvgRGBA(32, 38, 50, 255),
            nvgRGBA(0, 0, 0, 0)
        );
        nvgFontSize(vg, 15.f * scale);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(240, 245, 255, 255));
        nvgText(vg, tx + (tabW - 4.f * scale) * 0.5f, tabY + tabH * 0.5f, tabs[i], nullptr);
    }
}
#endif

} // namespace iruna_menu

extern "C" {

void Menu_SetViewport(float w, float h) {
    iruna_menu::setViewport(w, h);
}

void Menu_OnTouch(int action, float x, float y) {
    iruna_menu::onTouchEvent(action, x, y);
}

void Menu_SetKeyInput(const char* text) {
    iruna_menu::setKeyInput(text);
}

void Menu_AppendKeyChar(char ch) {
    iruna_menu::appendKeyChar(ch);
}

void Menu_DeleteKeyChar() {
    iruna_menu::deleteLastKeyChar();
}

bool Menu_ConsumeKeyboardRequest() {
    return iruna_menu::consumeKeyboardRequest();
}

bool Menu_SubmitLogin() {
    return iruna_menu::submitLogin();
}

bool Menu_IsLoggedIn() {
    return iruna_menu::gState.loggedIn;
}

#ifdef NVG_H
void Menu_Render(void* vg, float w, float h) {
    iruna_menu::renderMenu(static_cast<NVGcontext*>(vg), w, h);
}
#endif

}
