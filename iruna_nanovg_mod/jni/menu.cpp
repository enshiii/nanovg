#include "menu.h"
#include "nanovg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

float clampf(float v, float lo, float hi) {
    if (hi < lo) return lo;
    return std::max(lo, std::min(v, hi));
}

bool hitRectPad(float px, float py, float x, float y, float w, float h, float pad) {
    return px >= (x - pad) && px <= (x + w + pad) &&
           py >= (y - pad) && py <= (y + h + pad);
}

float getScale(const MenuState& state, float screenW, float screenH) {
    float baseScale = (state.uiScale > 0.25f) ? state.uiScale : 1.0f;
    float fitScale = clampf(std::min(screenW / 1280.0f, screenH / 720.0f), 0.85f, 1.8f);
    return clampf(baseScale * fitScale, 0.85f, 2.0f);
}

void syncButtonsAndPanel(MenuState& state, float screenW, float screenH) {
    const float s = getScale(state, screenW, screenH);

    state.hideBtnW = std::max(128.0f * s, state.hideBtnW);
    state.hideBtnH = std::max(62.0f * s, state.hideBtnH);
    state.hideBtnX = clampf(state.hideBtnX, 8.0f * s, screenW - state.hideBtnW - 8.0f * s);
    state.hideBtnY = clampf(state.hideBtnY, 8.0f * s, screenH - state.hideBtnH - 8.0f * s);

    state.panelW = std::min(580.0f * s, std::max(340.0f * s, screenW * 0.56f));
    state.panelH = std::min(445.0f * s, std::max(280.0f * s, screenH * 0.72f));
    state.panelX = clampf(state.panelX, 8.0f * s, screenW - state.panelW - 8.0f * s);
    state.panelY = clampf(state.panelY, 8.0f * s, screenH - state.panelH - 8.0f * s);
}

void drawBox(NVGcontext* vg, float x, float y, float w, float h, float r, NVGcolor fill, NVGcolor stroke) {
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, w, h, r);
    nvgFillColor(vg, fill);
    nvgFill(vg);
    if (stroke.a > 0.0f) {
        nvgStrokeColor(vg, stroke);
        nvgStrokeWidth(vg, 1.5f);
        nvgStroke(vg);
    }
}

void drawRowButton(NVGcontext* vg, float x, float y, float w, float h, float s,
                   const char* label, const char* badge, NVGcolor badgeBg) {
    drawBox(vg, x, y, w, h, 7.0f * s,
            nvgRGBA(34, 41, 54, 255), nvgRGBA(76, 92, 120, 175));

    nvgFontSize(vg, 15.0f * s);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, nvgRGBA(238, 244, 252, 255));
    nvgText(vg, x + 14.0f * s, y + h * 0.5f, label, nullptr);

    if (badge && badge[0] != '\0') {
        float bw = 78.0f * s;
        float bh = h - 14.0f * s;
        float bx = x + w - bw - 10.0f * s;
        float by = y + 7.0f * s;
        drawBox(vg, bx, by, bw, bh, 5.0f * s, badgeBg, nvgRGBA(0, 0, 0, 0));
        nvgFontSize(vg, 13.0f * s);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(248, 252, 255, 255));
        nvgText(vg, bx + bw * 0.5f, by + bh * 0.5f, badge, nullptr);
    }
}

void handleLoginTouch(MenuState& state, float x, float y, float s) {
    const float titleH = 48.0f * s;
    const float pad = 12.0f * s;

    const float boxX = state.panelX + 24.0f * s;
    const float boxY = state.panelY + titleH + 78.0f * s;
    const float boxW = state.panelW - 48.0f * s;
    const float boxH = 56.0f * s;

    const float btnY = boxY + 78.0f * s;
    const float btnH = 56.0f * s;
    const float gap = 14.0f * s;
    const float delW = (boxW - gap) * 0.35f;
    const float loginW = boxW - gap - delW;
    const float loginX = boxX + delW + gap;

    if (hitRectPad(x, y, boxX, boxY, boxW, boxH, pad)) {
        state.requestKeyboard = true;
        return;
    }

    if (hitRectPad(x, y, boxX, btnY, delW, btnH, pad)) {
        if (state.keyLen > 0) {
            state.keyLen--;
            state.keyInput[state.keyLen] = '\0';
        }
        return;
    }

    if (hitRectPad(x, y, loginX, btnY, loginW, btnH, pad)) {
        verifyMenuLogin(state);
    }
}

void handleMainTouch(MenuState& state, float x, float y, float s) {
    const float titleH = 48.0f * s;
    const float tabY = state.panelY + titleH + 10.0f * s;
    const float tabH = 42.0f * s;
    const float tabW = (state.panelW - 32.0f * s) / 4.0f;

    for (int i = 0; i < 4; ++i) {
        float tx = state.panelX + 16.0f * s + i * tabW;
        if (hitRectPad(x, y, tx, tabY, tabW - 4.0f * s, tabH, 6.0f * s)) {
            state.activeTab = i;
            return;
        }
    }

    const float rowBaseY = tabY + tabH + 18.0f * s;
    const float rowH = 46.0f * s;
    const float rowGap = 10.0f * s;
    const float rowX = state.panelX + 20.0f * s;
    const float rowW = state.panelW - 40.0f * s;

    if (state.activeTab == 0) {
        if (hitRectPad(x, y, rowX, rowBaseY, rowW, rowH, 6.0f * s)) {
            state.walkthrough = !state.walkthrough;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 6.0f * s)) {
            state.movementSpeed = (state.movementSpeed > 1.5f) ? 1.0f : 2.5f;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap) * 2, rowW, rowH, 6.0f * s)) {
            state.itemDelay = !state.itemDelay;
        }
    } else if (state.activeTab == 1) {
        if (hitRectPad(x, y, rowX, rowBaseY, rowW, rowH, 6.0f * s)) {
            state.selectedWarp = 0;
            state.lastWarpId = 0;
            std::snprintf(state.warpStatus, sizeof(state.warpStatus), "Warp 8 queued");
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 6.0f * s)) {
            state.selectedWarp = 1;
            state.lastWarpId = 1;
            std::snprintf(state.warpStatus, sizeof(state.warpStatus), "Warp 9 queued");
        }
    } else if (state.activeTab == 2) {
        float y3 = rowBaseY + (rowH + rowGap) * 3;
        float halfW = (rowW - 12.0f * s) * 0.5f;
        float rx = rowX + halfW + 12.0f * s;

        if (hitRectPad(x, y, rowX, rowBaseY, rowW, rowH, 6.0f * s)) {
            state.skillDelay = !state.skillDelay;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, 6.0f * s)) {
            state.noSkillMotion = !state.noSkillMotion;
        } else if (hitRectPad(x, y, rowX, rowBaseY + (rowH + rowGap) * 2, rowW, rowH, 6.0f * s)) {
            state.noCastTime = !state.noCastTime;
        } else if (hitRectPad(x, y, rowX, y3, halfW, rowH, 6.0f * s)) {
            state.multiAttack = (state.multiAttack >= 100) ? 1 : std::min(100, state.multiAttack + 5);
        } else if (hitRectPad(x, y, rx, y3, halfW, rowH, 6.0f * s)) {
            state.multiSkill = (state.multiSkill >= 5) ? 1 : state.multiSkill + 1;
        }
    }
}

float g_lastScreenW = 1280.0f;
float g_lastScreenH = 720.0f;
float g_downX = 0.0f;
float g_downY = 0.0f;

} // namespace

void initDefaultMenu(MenuState& state) {
    state.visible = true;
    state.minimized = false;
    state.activeTab = 0;

    state.loggedIn = false;
    state.requestKeyboard = false;
    state.keyInput[0] = '\0';
    state.keyLen = 0;
    std::snprintf(state.authStatus, sizeof(state.authStatus), "Masukkan key untuk masuk");
    state.authError = false;

    state.skillDelay = false;
    state.itemDelay = false;
    state.noCastTime = false;
    state.walkthrough = false;
    state.noSkillMotion = false;
    state.movementSpeed = 1.0f;

    state.selectedWarp = 0;
    state.lastWarpId = -1;
    std::snprintf(state.warpStatus, sizeof(state.warpStatus), "Ready");

    state.multiAttack = 1;
    state.multiSkill = 1;
    state.menuAlpha = 0.92f;
    state.uiScale = 1.0f;

    state.panelX = 240.0f;
    state.panelY = 80.0f;
    state.panelW = 540.0f;
    state.panelH = 445.0f;

    state.hideBtnX = 20.0f;
    state.hideBtnY = 220.0f;
    state.hideBtnW = 128.0f;
    state.hideBtnH = 62.0f;

    state.dragTarget = 0;
    state.dragOffsetX = 0.0f;
    state.dragOffsetY = 0.0f;
    state.movedDuringDrag = false;
    state.activeSlider = -1;
}

void setMenuKeyInput(MenuState& state, const char* key) {
    if (!key) {
        state.keyInput[0] = '\0';
        state.keyLen = 0;
    } else {
        std::snprintf(state.keyInput, sizeof(state.keyInput), "%s", key);
        state.keyLen = static_cast<int>(std::strlen(state.keyInput));
    }
    state.authError = false;
}

bool verifyMenuLogin(MenuState& state) {
    if (std::strcmp(state.keyInput, "WhiteCatEnshii") == 0) {
        state.loggedIn = true;
        state.authError = false;
        state.requestKeyboard = false;
        std::snprintf(state.authStatus, sizeof(state.authStatus), "Login berhasil");
        return true;
    }
    state.loggedIn = false;
    state.authError = true;
    std::snprintf(state.authStatus, sizeof(state.authStatus), "Key salah");
    return false;
}

void onTouchEvent(MenuState& state, int action, float x, float y) {
    if (!state.visible) return;

    syncButtonsAndPanel(state, g_lastScreenW, g_lastScreenH);
    const float s = getScale(state, g_lastScreenW, g_lastScreenH);
    const float titleH = 48.0f * s;

    const float hidePad = 24.0f * s;
    const float titlePad = 12.0f * s;
    const float dragSlop = 16.0f * s;

    if (action == 0) {
        state.dragTarget = 0;
        state.movedDuringDrag = false;
        g_downX = x;
        g_downY = y;

        if (hitRectPad(x, y, state.hideBtnX, state.hideBtnY, state.hideBtnW, state.hideBtnH, hidePad)) {
            state.dragTarget = 2;
            state.dragOffsetX = x - state.hideBtnX;
            state.dragOffsetY = y - state.hideBtnY;
            return;
        }

        if (!state.minimized && hitRectPad(x, y, state.panelX, state.panelY, state.panelW, titleH, titlePad)) {
            state.dragTarget = 1;
            state.dragOffsetX = x - state.panelX;
            state.dragOffsetY = y - state.panelY;
            return;
        }

        if (!state.minimized) {
            if (!state.loggedIn) {
                handleLoginTouch(state, x, y, s);
            } else {
                handleMainTouch(state, x, y, s);
            }
        }
        return;
    }

    if (action == 2) {
        if (state.dragTarget == 2) {
            if (std::fabs(x - g_downX) > dragSlop || std::fabs(y - g_downY) > dragSlop) {
                state.movedDuringDrag = true;
            }
            state.hideBtnX = clampf(x - state.dragOffsetX, 8.0f * s, g_lastScreenW - state.hideBtnW - 8.0f * s);
            state.hideBtnY = clampf(y - state.dragOffsetY, 8.0f * s, g_lastScreenH - state.hideBtnH - 8.0f * s);
            return;
        }

        if (state.dragTarget == 1) {
            state.panelX = clampf(x - state.dragOffsetX, 8.0f * s, g_lastScreenW - state.panelW - 8.0f * s);
            state.panelY = clampf(y - state.dragOffsetY, 8.0f * s, g_lastScreenH - state.panelH - 8.0f * s);
        }
        return;
    }

    if (action == 1) {
        if (state.dragTarget == 2 && !state.movedDuringDrag) {
            state.minimized = !state.minimized;
        }
        state.dragTarget = 0;
        state.movedDuringDrag = false;
    }
}

void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font) {
    if (!vg || !state.visible) return;

    g_lastScreenW = screenW;
    g_lastScreenH = screenH;
    syncButtonsAndPanel(state, screenW, screenH);

    const float s = getScale(state, screenW, screenH);
    const float titleH = 48.0f * s;
    const unsigned char alphaByte = static_cast<unsigned char>(clampf(state.menuAlpha, 0.35f, 1.0f) * 255.0f);

    if (font >= 0) {
        nvgFontFaceId(vg, font);
    }

    const char* btnLabel = state.minimized ? "MENU" : "HIDE";
    drawBox(vg, state.hideBtnX, state.hideBtnY, state.hideBtnW, state.hideBtnH, 10.0f * s,
            nvgRGBA(24, 28, 36, alphaByte), nvgRGBA(100, 122, 156, 210));
    nvgFontSize(vg, 18.0f * s);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, nvgRGBA(238, 242, 248, 255));
    nvgText(vg, state.hideBtnX + state.hideBtnW * 0.5f, state.hideBtnY + state.hideBtnH * 0.5f, btnLabel, nullptr);

    if (state.minimized) return;

    drawBox(vg, state.panelX, state.panelY, state.panelW, state.panelH, 12.0f * s,
            nvgRGBA(18, 21, 28, alphaByte), nvgRGBA(64, 76, 98, 210));
    drawBox(vg, state.panelX, state.panelY, state.panelW, titleH, 12.0f * s,
            nvgRGBA(30, 36, 48, 255), nvgRGBA(0, 0, 0, 0));

    nvgFontSize(vg, 17.0f * s);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, nvgRGBA(232, 238, 246, 255));
    nvgText(vg, state.panelX + 18.0f * s, state.panelY + titleH * 0.5f, "IRUNA NANOVG MOD", nullptr);

    const float boxX = state.panelX + 24.0f * s;
    const float boxY = state.panelY + titleH + 78.0f * s;
    const float boxW = state.panelW - 48.0f * s;
    const float boxH = 56.0f * s;

    if (!state.loggedIn) {
        nvgFontSize(vg, 19.0f * s);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(240, 244, 250, 255));
        nvgText(vg, boxX, state.panelY + titleH + 28.0f * s, "LOGIN REQUIRED", nullptr);

        nvgFontSize(vg, 14.0f * s);
        nvgFillColor(vg, state.authError ? nvgRGBA(240, 110, 110, 255) : nvgRGBA(165, 176, 194, 255));
        nvgText(vg, boxX, state.panelY + titleH + 53.0f * s, state.authStatus, nullptr);

        drawBox(vg, boxX, boxY, boxW, boxH, 8.0f * s, nvgRGBA(38, 44, 56, 255), nvgRGBA(110, 130, 165, 200));
        int len = std::min(state.keyLen, static_cast<int>(sizeof(state.keyInput) - 1));
        char masked[64] = {0};
        for (int i = 0; i < len && i < static_cast<int>(sizeof(masked) - 1); ++i) masked[i] = '*';
        const char* displayText = (len == 0) ? "Tap untuk buka keyboard..." : masked;

        nvgFontSize(vg, 16.0f * s);
        nvgFillColor(vg, (len == 0) ? nvgRGBA(140, 152, 172, 255) : nvgRGBA(245, 248, 255, 255));
        nvgText(vg, boxX + 14.0f * s, boxY + boxH * 0.5f, displayText, nullptr);

        const float btnY = boxY + 78.0f * s;
        const float btnH = 56.0f * s;
        const float gap = 14.0f * s;
        const float delW = (boxW - gap) * 0.35f;
        const float loginW = boxW - gap - delW;
        const float loginX = boxX + delW + gap;

        drawBox(vg, boxX, btnY, delW, btnH, 8.0f * s, nvgRGBA(120, 48, 52, 255), nvgRGBA(0, 0, 0, 0));
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(255, 240, 240, 255));
        nvgText(vg, boxX + delW * 0.5f, btnY + btnH * 0.5f, "DEL", nullptr);

        drawBox(vg, loginX, btnY, loginW, btnH, 8.0f * s, nvgRGBA(42, 148, 86, 255), nvgRGBA(0, 0, 0, 0));
        nvgFillColor(vg, nvgRGBA(245, 255, 248, 255));
        nvgText(vg, loginX + loginW * 0.5f, btnY + btnH * 0.5f, "LOGIN", nullptr);
        return;
    }

    const char* tabs[4] = {"Main", "Warp", "Misc", "Info"};
    const float tabY = state.panelY + titleH + 10.0f * s;
    const float tabH = 42.0f * s;
    const float tabW = (state.panelW - 32.0f * s) / 4.0f;

    for (int i = 0; i < 4; ++i) {
        float tx = state.panelX + 16.0f * s + i * tabW;
        bool active = (state.activeTab == i);
        drawBox(vg, tx, tabY, tabW - 4.0f * s, tabH, 6.0f * s,
                active ? nvgRGBA(58, 108, 198, 255) : nvgRGBA(32, 38, 50, 255), nvgRGBA(0, 0, 0, 0));
        nvgFontSize(vg, 15.0f * s);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(240, 245, 255, 255));
        nvgText(vg, tx + (tabW - 4.0f * s) * 0.5f, tabY + tabH * 0.5f, tabs[i], nullptr);
    }

    const float rowBaseY = tabY + tabH + 18.0f * s;
    const float rowH = 46.0f * s;
    const float rowGap = 10.0f * s;
    const float rowX = state.panelX + 20.0f * s;
    const float rowW = state.panelW - 40.0f * s;

    char buf[64];

    if (state.activeTab == 0) {
        drawRowButton(vg, rowX, rowBaseY, rowW, rowH, s,
                      "Walkthrough (Fly)",
                      state.walkthrough ? "ON" : "OFF",
                      state.walkthrough ? nvgRGBA(42, 148, 86, 255) : nvgRGBA(70, 78, 92, 255));

        std::snprintf(buf, sizeof(buf), "%.1fx", state.movementSpeed);
        drawRowButton(vg, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, s,
                      "Movement Speed",
                      buf,
                      (state.movementSpeed > 1.05f) ? nvgRGBA(58, 108, 198, 255) : nvgRGBA(70, 78, 92, 255));

        drawRowButton(vg, rowX, rowBaseY + (rowH + rowGap) * 2, rowW, rowH, s,
                      "No Item Delay",
                      state.itemDelay ? "ON" : "OFF",
                      state.itemDelay ? nvgRGBA(42, 148, 86, 255) : nvgRGBA(70, 78, 92, 255));
    } else if (state.activeTab == 1) {
        drawRowButton(vg, rowX, rowBaseY, rowW, rowH, s,
                      "Wind Ark (Area 80000)", "WARP", nvgRGBA(44, 88, 152, 255));
        drawRowButton(vg, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, s,
                      "Wind Ark Boss (Area 80010)", "WARP", nvgRGBA(44, 88, 152, 255));
    } else if (state.activeTab == 2) {
        float y3 = rowBaseY + (rowH + rowGap) * 3;
        float halfW = (rowW - 12.0f * s) * 0.5f;
        float rx = rowX + halfW + 12.0f * s;

        drawRowButton(vg, rowX, rowBaseY, rowW, rowH, s,
                      "No Skill Delay",
                      state.skillDelay ? "ON" : "OFF",
                      state.skillDelay ? nvgRGBA(42, 148, 86, 255) : nvgRGBA(70, 78, 92, 255));

        drawRowButton(vg, rowX, rowBaseY + (rowH + rowGap), rowW, rowH, s,
                      "No Skill Motion",
                      state.noSkillMotion ? "ON" : "OFF",
                      state.noSkillMotion ? nvgRGBA(42, 148, 86, 255) : nvgRGBA(70, 78, 92, 255));

        drawRowButton(vg, rowX, rowBaseY + (rowH + rowGap) * 2, rowW, rowH, s,
                      "No Cast Time",
                      state.noCastTime ? "ON" : "OFF",
                      state.noCastTime ? nvgRGBA(42, 148, 86, 255) : nvgRGBA(70, 78, 92, 255));

        std::snprintf(buf, sizeof(buf), "x%d", state.multiAttack);
        drawRowButton(vg, rowX, y3, halfW, rowH, s, "Multi Atk", buf, nvgRGBA(58, 108, 198, 255));

        std::snprintf(buf, sizeof(buf), "x%d", state.multiSkill);
        drawRowButton(vg, rx, y3, halfW, rowH, s, "Multi Skill", buf, nvgRGBA(58, 108, 198, 255));
    } else {
        drawBox(vg, rowX, rowBaseY, rowW, rowH * 2.0f, 7.0f * s,
                nvgRGBA(34, 41, 54, 255), nvgRGBA(76, 92, 120, 175));
        nvgFontSize(vg, 15.0f * s);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(220, 230, 245, 255));
        nvgText(vg, rowX + 14.0f * s, rowBaseY + rowH * 0.65f, "Target: com.asobimo.iruna_en (arm64-v8a)", nullptr);
        nvgText(vg, rowX + 14.0f * s, rowBaseY + rowH * 1.45f, "NanoVG Overlay + TouchBridge IME", nullptr);
    }
}
