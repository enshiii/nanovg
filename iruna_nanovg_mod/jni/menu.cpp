#include "menu.h"
#include "nanovg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

struct DragTracker {
    int dragTarget = 0;      // 0 = none, 1 = panel, 2 = hide/menu button
    float downX = 0.f;
    float downY = 0.f;
    float offsetX = 0.f;
    float offsetY = 0.f;
    bool movedTooFar = false;
};

struct LayoutCache {
    float screenW = 1280.f;
    float screenH = 720.f;
    float uiScale = 1.f;

    float hideX = 20.f;
    float hideY = 220.f;
    float hideW = 128.f;
    float hideH = 62.f;

    float panelX = 240.f;
    float panelY = 70.f;
    float panelW = 560.f;
    float panelH = 380.f;
    float titleH = 48.f;

    bool initialized = false;
};

DragTracker g_drag;
LayoutCache g_layout;

float clampf(float v, float lo, float hi) {
    if (hi < lo) return lo;
    return std::max(lo, std::min(v, hi));
}

bool hitRectPad(float px, float py, float x, float y, float w, float h, float pad) {
    return px >= (x - pad) && px <= (x + w + pad) &&
           py >= (y - pad) && py <= (y + h + pad);
}

void ensureLayout(float screenW, float screenH) {
    if (screenW > 100.f && screenH > 100.f) {
        g_layout.screenW = screenW;
        g_layout.screenH = screenH;
        g_layout.uiScale = clampf(std::min(screenW / 1280.f, screenH / 720.f), 0.85f, 1.8f);
    }

    const float s = g_layout.uiScale;
    g_layout.hideW = std::max(128.f * s, g_layout.hideW);
    g_layout.hideH = std::max(62.f * s, g_layout.hideH);
    g_layout.panelW = std::min(580.f * s, std::max(340.f * s, g_layout.screenW * 0.56f));
    g_layout.panelH = std::min(400.f * s, std::max(260.f * s, g_layout.screenH * 0.68f));
    g_layout.titleH = 48.f * s;

    if (!g_layout.initialized) {
        g_layout.hideX = 20.f * s;
        g_layout.hideY = clampf(g_layout.screenH * 0.32f, 12.f * s, g_layout.screenH - g_layout.hideH - 12.f * s);
        g_layout.panelX = clampf((g_layout.screenW - g_layout.panelW) * 0.5f, 12.f * s, g_layout.screenW - g_layout.panelW - 12.f * s);
        g_layout.panelY = clampf((g_layout.screenH - g_layout.panelH) * 0.5f, 12.f * s, g_layout.screenH - g_layout.panelH - 12.f * s);
        g_layout.initialized = true;
    }

    g_layout.hideX = clampf(g_layout.hideX, 8.f * s, g_layout.screenW - g_layout.hideW - 8.f * s);
    g_layout.hideY = clampf(g_layout.hideY, 8.f * s, g_layout.screenH - g_layout.hideH - 8.f * s);
    g_layout.panelX = clampf(g_layout.panelX, 8.f * s, g_layout.screenW - g_layout.panelW - 8.f * s);
    g_layout.panelY = clampf(g_layout.panelY, 8.f * s, g_layout.screenH - g_layout.panelH - 8.f * s);
}

void drawBox(NVGcontext* vg, float x, float y, float w, float h, float r, NVGcolor fill, NVGcolor stroke) {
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

void handleLoginTouch(MenuState& state, float x, float y) {
    const float s = g_layout.uiScale;
    const float pad = 12.f * s;

    const float boxX = g_layout.panelX + 24.f * s;
    const float boxY = g_layout.panelY + 126.f * s;
    const float boxW = g_layout.panelW - 48.f * s;
    const float boxH = 56.f * s;

    const float btnY = boxY + 78.f * s;
    const float btnH = 56.f * s;
    const float gap = 14.f * s;
    const float delW = (boxW - gap) * 0.35f;
    const float loginW = boxW - gap - delW;
    const float loginX = boxX + delW + gap;

    if (hitRectPad(x, y, boxX, boxY, boxW, boxH, pad)) {
        state.requestKeyboard = true;
        return;
    }

    if (hitRectPad(x, y, boxX, btnY, delW, btnH, pad)) {
        if (!state.keyInput.empty()) {
            state.keyInput.pop_back();
        }
        return;
    }

    if (hitRectPad(x, y, loginX, btnY, loginW, btnH, pad)) {
        verifyMenuLogin(state);
    }
}

void handleMainTouch(MenuState& state, float x, float y) {
    const float s = g_layout.uiScale;
    const float tabY = g_layout.panelY + g_layout.titleH + 10.f * s;
    const float tabH = 42.f * s;
    const float tabW = (g_layout.panelW - 32.f * s) / 4.f;

    for (int i = 0; i < 4; ++i) {
        float tx = g_layout.panelX + 16.f * s + i * tabW;
        if (hitRectPad(x, y, tx, tabY, tabW - 4.f * s, tabH, 6.f * s)) {
            state.activeTab = i;
            return;
        }
    }

    const float rowBaseY = tabY + tabH + 18.f * s;
    const float rowH = 46.f * s;
    const float rowGap = 10.f * s;
    const float rowX = g_layout.panelX + 20.f * s;
    const float rowW = g_layout.panelW - 40.f * s;

    if (state.activeTab == 0) { // Main
        if (hitRectPad(x, y, rowX, rowBaseY, rowW, rowH, 6.f * s)) {
            state.walkthrough = !state.walkthrough;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 6.f * s)) {
            state.movementSpeed = (state.movementSpeed > 1.5f) ? 1.0f : 2.5f;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap) * 2, rowW, rowH, 6.f * s)) {
            state.itemDelay = !state.itemDelay;
        }
    } else if (state.activeTab == 1) { // Warp
        if (hitRectPad(x, y, rowX, rowBaseY, rowW, rowH, 6.f * s)) {
            state.lastWarpId = 0;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 6.f * s)) {
            state.lastWarpId = 1;
        }
    } else if (state.activeTab == 2) { // Misc
        if (hitRectPad(x, y, rowX, rowBaseY, rowW, rowH, 6.f * s)) {
            state.skillDelay = !state.skillDelay;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 6.f * s)) {
            state.noSkillMotion = !state.noSkillMotion;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap) * 2, rowW, rowH, 6.f * s)) {
            state.noCastTime = !state.noCastTime;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap) * 3, rowW * 0.48f, rowH, 6.f * s)) {
            state.multiAttack = (state.multiAttack >= 5) ? 1 : state.multiAttack + 1;
        } else if (hitRectPad(x, y, rowX + rowW * 0.52f, rowBaseY + (rowH + rowGap) * 3, rowW * 0.48f, rowH, 6.f * s)) {
            state.multiSkill = (state.multiSkill >= 5) ? 1 : state.multiSkill + 1;
        }
    }
}

} // namespace

void initDefaultMenu(MenuState& state) {
    state.hidden = false;
    state.loggedIn = false;
    state.requestKeyboard = false;
    state.loginError = false;
    state.activeTab = 0;
    state.lastWarpId = -1;
    state.keyInput.clear();
    state.statusText = "Masukkan key untuk masuk";

    state.walkthrough = false;
    state.movementSpeed = 1.0f;
    state.multiAttack = 1;
    state.multiSkill = 1;
    state.itemDelay = false;
    state.skillDelay = false;
    state.noSkillMotion = false;
    state.noCastTime = false;

    g_drag = DragTracker{};
    g_layout.initialized = false;
    ensureLayout(g_layout.screenW, g_layout.screenH);
}

void setMenuKeyInput(MenuState& state, const char* key) {
    state.keyInput = key ? key : "";
    state.loginError = false;
}

bool verifyMenuLogin(MenuState& state) {
    if (state.keyInput == "WhiteCatEnshii") {
        state.loggedIn = true;
        state.loginError = false;
        state.requestKeyboard = false;
        state.statusText = "Login berhasil";
        return true;
    }
    state.loggedIn = false;
    state.loginError = true;
    state.statusText = "Key salah";
    return false;
}

void onTouchEvent(MenuState& state, int action, float x, float y) {
    ensureLayout(g_layout.screenW, g_layout.screenH);

    const float s = g_layout.uiScale;
    const float hidePad = 24.f * s;
    const float titlePad = 12.f * s;
    const float dragSlop = 16.f * s;

    if (action == 0) { // ACTION_DOWN
        g_drag.dragTarget = 0;
        g_drag.downX = x;
        g_drag.downY = y;
        g_drag.movedTooFar = false;

        if (hitRectPad(x, y, g_layout.hideX, g_layout.hideY, g_layout.hideW, g_layout.hideH, hidePad)) {
            g_drag.dragTarget = 2;
            g_drag.offsetX = x - g_layout.hideX;
            g_drag.offsetY = y - g_layout.hideY;
            return;
        }

        if (!state.hidden && hitRectPad(x, y, g_layout.panelX, g_layout.panelY, g_layout.panelW, g_layout.titleH, titlePad)) {
            g_drag.dragTarget = 1;
            g_drag.offsetX = x - g_layout.panelX;
            g_drag.offsetY = y - g_layout.panelY;
            return;
        }

        if (!state.hidden) {
            if (!state.loggedIn) {
                handleLoginTouch(state, x, y);
            } else {
                handleMainTouch(state, x, y);
            }
        }
        return;
    }

    if (action == 2) { // ACTION_MOVE
        if (g_drag.dragTarget == 2) {
            if (std::fabs(x - g_drag.downX) > dragSlop || std::fabs(y - g_drag.downY) > dragSlop) {
                g_drag.movedTooFar = true;
            }
            g_layout.hideX = clampf(x - g_drag.offsetX, 8.f * s, g_layout.screenW - g_layout.hideW - 8.f * s);
            g_layout.hideY = clampf(y - g_drag.offsetY, 8.f * s, g_layout.screenH - g_layout.hideH - 8.f * s);
            return;
        }

        if (g_drag.dragTarget == 1) {
            g_layout.panelX = clampf(x - g_drag.offsetX, 8.f * s, g_layout.screenW - g_layout.panelW - 8.f * s);
            g_layout.panelY = clampf(y - g_drag.offsetY, 8.f * s, g_layout.screenH - g_layout.panelH - 8.f * s);
        }
        return;
    }

    if (action == 1) { // ACTION_UP
        if (g_drag.dragTarget == 2 && !g_drag.movedTooFar) {
            state.hidden = !state.hidden;
        }
        g_drag.dragTarget = 0;
        g_drag.movedTooFar = false;
    }
}

void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font) {
    if (!vg) return;
    ensureLayout(screenW, screenH);

    const float s = g_layout.uiScale;
    if (font >= 0) {
        nvgFontFaceId(vg, font);
    }

    // Tombol floating HIDE / MENU
    const char* btnLabel = state.hidden ? "MENU" : "HIDE";
    drawBox(
        vg,
        g_layout.hideX, g_layout.hideY, g_layout.hideW, g_layout.hideH,
        10.f * s,
        nvgRGBA(24, 28, 36, 238),
        nvgRGBA(100, 122, 156, 200)
    );
    nvgFontSize(vg, 18.f * s);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, nvgRGBA(238, 242, 248, 255));
    nvgText(vg, g_layout.hideX + g_layout.hideW * 0.5f, g_layout.hideY + g_layout.hideH * 0.5f, btnLabel, nullptr);

    if (state.hidden) return;

    // Panel utama
    drawBox(
        vg,
        g_layout.panelX, g_layout.panelY, g_layout.panelW, g_layout.panelH,
        12.f * s,
        nvgRGBA(18, 21, 28, 242),
        nvgRGBA(64, 76, 98, 200)
    );

    // Title bar
    drawBox(
        vg,
        g_layout.panelX, g_layout.panelY, g_layout.panelW, g_layout.titleH,
        12.f * s,
        nvgRGBA(30, 36, 48, 255),
        nvgRGBA(0, 0, 0, 0)
    );
    nvgFontSize(vg, 17.f * s);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, nvgRGBA(232, 238, 246, 255));
    nvgText(vg, g_layout.panelX + 18.f * s, g_layout.panelY + g_layout.titleH * 0.5f, "IRUNA NANOVG MOD", nullptr);

    const float boxX = g_layout.panelX + 24.f * s;
    const float boxY = g_layout.panelY + 126.f * s;
    const float boxW = g_layout.panelW - 48.f * s;
    const float boxH = 56.f * s;

    if (!state.loggedIn) {
        nvgFontSize(vg, 19.f * s);
        nvgFillColor(vg, nvgRGBA(240, 244, 250, 255));
        nvgText(vg, boxX, g_layout.panelY + 76.f * s, "LOGIN REQUIRED", nullptr);

        nvgFontSize(vg, 14.f * s);
        nvgFillColor(vg, state.loginError ? nvgRGBA(240, 110, 110, 255) : nvgRGBA(165, 176, 194, 255));
        nvgText(vg, boxX, g_layout.panelY + 101.f * s, state.statusText.c_str(), nullptr);

        drawBox(vg, boxX, boxY, boxW, boxH, 8.f * s, nvgRGBA(38, 44, 56, 255), nvgRGBA(110, 130, 165, 200));
        std::string masked(state.keyInput.size(), '*');
        const char* displayText = state.keyInput.empty() ? "Tap untuk buka keyboard..." : masked.c_str();
        nvgFontSize(vg, 16.f * s);
        nvgFillColor(vg, state.keyInput.empty() ? nvgRGBA(140, 152, 172, 255) : nvgRGBA(245, 248, 255, 255));
        nvgText(vg, boxX + 14.f * s, boxY + boxH * 0.5f, displayText, nullptr);

        const float btnY = boxY + 78.f * s;
        const float btnH = 56.f * s;
        const float gap = 14.f * s;
        const float delW = (boxW - gap) * 0.35f;
        const float loginW = boxW - gap - delW;
        const float loginX = boxX + delW + gap;

        drawBox(vg, boxX, btnY, delW, btnH, 8.f * s, nvgRGBA(120, 48, 52, 255), nvgRGBA(0, 0, 0, 0));
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(255, 240, 240, 255));
        nvgText(vg, boxX + delW * 0.5f, btnY + btnH * 0.5f, "DEL", nullptr);

        drawBox(vg, loginX, btnY, loginW, btnH, 8.f * s, nvgRGBA(42, 148, 86, 255), nvgRGBA(0, 0, 0, 0));
        nvgFillColor(vg, nvgRGBA(245, 255, 248, 255));
        nvgText(vg, loginX + loginW * 0.5f, btnY + btnH * 0.5f, "LOGIN", nullptr);
        return;
    }

    const char* tabs[4] = {"Main", "Warp", "Misc", "Info"};
    const float tabY = g_layout.panelY + g_layout.titleH + 10.f * s;
    const float tabH = 42.f * s;
    const float tabW = (g_layout.panelW - 32.f * s) / 4.f;

    for (int i = 0; i < 4; ++i) {
        float tx = g_layout.panelX + 16.f * s + i * tabW;
        bool active = (state.activeTab == i);
        drawBox(
            vg, tx, tabY, tabW - 4.f * s, tabH, 6.f * s,
            active ? nvgRGBA(58, 108, 198, 255) : nvgRGBA(32, 38, 50, 255),
            nvgRGBA(0, 0, 0, 0)
        );
        nvgFontSize(vg, 15.f * s);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(240, 245, 255, 255));
        nvgText(vg, tx + (tabW - 4.f * s) * 0.5f, tabY + tabH * 0.5f, tabs[i], nullptr);
    }

    const float rowBaseY = tabY + tabH + 18.f * s;
    const float rowH = 46.f * s;
    const float rowGap = 10.f * s;
    const float rowX = g_layout.panelX + 20.f * s;
    const float rowW = g_layout.panelW - 40.f * s;

    char buf[128];
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFontSize(vg, 15.f * s);

    if (state.activeTab == 0) {
        std::snprintf(buf, sizeof(buf), "Walkthrough (Fly): %s", state.walkthrough ? "ON" : "OFF");
        drawBox(vg, rowX, rowBaseY, rowW, rowH, 7.f * s, nvgRGBA(34, 41, 54, 255), nvgRGBA(0, 0, 0, 0));
        nvgFillColor(vg, nvgRGBA(235, 242, 250, 255));
        nvgText(vg, rowX + 14.f * s, rowBaseY + rowH * 0.5f, buf, nullptr);

        std::snprintf(buf, sizeof(buf), "Speed: %.1fx", state.movementSpeed);
        drawBox(vg, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 7.f * s, nvgRGBA(34, 41, 54, 255), nvgRGBA(0, 0, 0, 0));
        nvgText(vg, rowX + 14.f * s, rowBaseY + (rowH + rowGap) + rowH * 0.5f, buf, nullptr);

        std::snprintf(buf, sizeof(buf), "No Item Delay: %s", state.itemDelay ? "ON" : "OFF");
        drawBox(vg, rowX, rowBaseY + (rowH + rowGap) * 2, rowW, rowH, 7.f * s, nvgRGBA(34, 41, 54, 255), nvgRGBA(0, 0, 0, 0));
        nvgText(vg, rowX + 14.f * s, rowBaseY + (rowH + rowGap) * 2 + rowH * 0.5f, buf, nullptr);
    } else if (state.activeTab == 1) {
        drawBox(vg, rowX, rowBaseY, rowW, rowH, 7.f * s, nvgRGBA(44, 88, 152, 255), nvgRGBA(0, 0, 0, 0));
        nvgFillColor(vg, nvgRGBA(240, 246, 255, 255));
        nvgText(vg, rowX + 14.f * s, rowBaseY + rowH * 0.5f, "Warp Preset 8 (Area 80000)", nullptr);

        drawBox(vg, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 7.f * s, nvgRGBA(44, 88, 152, 255), nvgRGBA(0, 0, 0, 0));
        nvgText(vg, rowX + 14.f * s, rowBaseY + (rowH + rowGap) + rowH * 0.5f, "Warp Preset 9 (Area 80010)", nullptr);
    } else if (state.activeTab == 2) {
        std::snprintf(buf, sizeof(buf), "No Skill Delay: %s", state.skillDelay ? "ON" : "OFF");
        drawBox(vg, rowX, rowBaseY, rowW, rowH, 7.f * s, nvgRGBA(34, 41, 54, 255), nvgRGBA(0, 0, 0, 0));
        nvgFillColor(vg, nvgRGBA(235, 242, 250, 255));
        nvgText(vg, rowX + 14.f * s, rowBaseY + rowH * 0.5f, buf, nullptr);

        std::snprintf(buf, sizeof(buf), "No Skill Motion: %s", state.noSkillMotion ? "ON" : "OFF");
        drawBox(vg, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 7.f * s, nvgRGBA(34, 41, 54, 255), nvgRGBA(0, 0, 0, 0));
        nvgText(vg, rowX + 14.f * s, rowBaseY + (rowH + rowGap) + rowH * 0.5f, buf, nullptr);

        std::snprintf(buf, sizeof(buf), "No Cast Time: %s", state.noCastTime ? "ON" : "OFF");
        drawBox(vg, rowX, rowBaseY + (rowH + rowGap) * 2, rowW, rowH, 7.f * s, nvgRGBA(34, 41, 54, 255), nvgRGBA(0, 0, 0, 0));
        nvgText(vg, rowX + 14.f * s, rowBaseY + (rowH + rowGap) * 2 + rowH * 0.5f, buf, nullptr);

        std::snprintf(buf, sizeof(buf), "Atk x%d", state.multiAttack);
        drawBox(vg, rowX, rowBaseY + (rowH + rowGap) * 3, rowW * 0.48f, rowH, 7.f * s, nvgRGBA(44, 56, 76, 255), nvgRGBA(0, 0, 0, 0));
        nvgText(vg, rowX + 14.f * s, rowBaseY + (rowH + rowGap) * 3 + rowH * 0.5f, buf, nullptr);

        std::snprintf(buf, sizeof(buf), "Skill x%d", state.multiSkill);
        drawBox(vg, rowX + rowW * 0.52f, rowBaseY + (rowH + rowGap) * 3, rowW * 0.48f, rowH, 7.f * s, nvgRGBA(44, 56, 76, 255), nvgRGBA(0, 0, 0, 0));
        nvgText(vg, rowX + rowW * 0.52f + 14.f * s, rowBaseY + (rowH + rowGap) * 3 + rowH * 0.5f, buf, nullptr);
    } else {
        drawBox(vg, rowX, rowBaseY, rowW, rowH * 2.f, 7.f * s, nvgRGBA(34, 41, 54, 255), nvgRGBA(0, 0, 0, 0));
        nvgFillColor(vg, nvgRGBA(210, 220, 235, 255));
        nvgText(vg, rowX + 14.f * s, rowBaseY + rowH * 0.65f, "Target: com.asobimo.iruna_en (arm64-v8a)", nullptr);
        nvgText(vg, rowX + 14.f * s, rowBaseY + rowH * 1.45f, "NanoVG Overlay + TouchBridge IME", nullptr);
    }
}
