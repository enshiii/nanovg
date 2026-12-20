#include "menu.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {
constexpr const char* kExpectedLoginKey = "WhiteCatEnshii";

struct PanelLayout {
    float x, y, w, h;
    float titleH;
    float tabY, tabH, tabW, tabGap;
    float contentX, contentW;
    float startY, rowH, rowGap;
};

bool hitRect(float px, float py, float rx, float ry, float rw, float rh) {
    return px >= rx && px <= rx + rw && py >= ry && py <= ry + rh;
}

PanelLayout calcLayout(const MenuState& state) {
    PanelLayout p{};
    p.x = state.panelX;
    p.y = state.panelY;
    p.w = state.panelW * state.uiScale;
    p.h = state.panelH * state.uiScale;
    p.titleH = 42.0f * state.uiScale;
    p.tabGap = 8.0f * state.uiScale;
    p.tabY = p.y + p.titleH + 8.0f * state.uiScale;
    p.tabH = 34.0f * state.uiScale;
    p.contentX = p.x + 14.0f * state.uiScale;
    p.contentW = p.w - 28.0f * state.uiScale;
    p.tabW = (p.contentW - p.tabGap * 3.0f) / 4.0f;
    p.startY = p.tabY + p.tabH + 16.0f * state.uiScale;
    p.rowH = 46.0f * state.uiScale;
    p.rowGap = 10.0f * state.uiScale;
    return p;
}

void setKeyInput(MenuState& state, const char* src) {
    std::snprintf(state.keyInput, sizeof(state.keyInput), "%s", src ? src : "");
    state.keyLen = static_cast<int>(std::strlen(state.keyInput));
}

void appendKeyChar(MenuState& state, char ch) {
    if (state.keyLen < static_cast<int>(sizeof(state.keyInput)) - 1) {
        state.keyInput[state.keyLen++] = ch;
        state.keyInput[state.keyLen] = '\0';
    }
}

void popKeyChar(MenuState& state) {
    if (state.keyLen > 0) {
        state.keyInput[--state.keyLen] = '\0';
    }
}

void getSliderTrack(const PanelLayout& p, float rowY, float& tx, float& ty, float& tw, float& th) {
    tw = p.contentW * 0.42f;
    th = 10.0f * (p.rowH / 46.0f);
    tx = p.contentX + p.contentW - tw - 12.0f;
    ty = rowY + (p.rowH - th) * 0.5f;
}

void applySliderValue(MenuState& state, int sliderId, float touchX, float tx, float tw) {
    float t = 0.0f;
    if (tw > 1.0f) {
        t = (touchX - tx) / tw;
        t = std::clamp(t, 0.0f, 1.0f);
    }

    if (sliderId == 0) {
        state.movementSpeed = 1.0f + t * 9.0f;
    } else if (sliderId == 1) {
        state.multiAttack = 1 + static_cast<int>(t * 99.0f + 0.5f);
    } else if (sliderId == 2) {
        state.multiSkill = 1 + static_cast<int>(t * 4.0f + 0.5f);
    } else if (sliderId == 3) {
        state.menuAlpha = 0.35f + t * 0.65f;
    } else if (sliderId == 4) {
        state.uiScale = 0.80f + t * 0.45f;
    }
}

void drawText(NVGcontext* vg, int font, float x, float y, float size, NVGcolor col, int align, const char* text) {
    if (font >= 0) {
        nvgFontFaceId(vg, font);
    }
    nvgFontSize(vg, size);
    nvgFillColor(vg, col);
    nvgTextAlign(vg, align);
    nvgText(vg, x, y, text, nullptr);
}

void drawToggleRow(NVGcontext* vg, const PanelLayout& p, int rowIdx, const char* label, bool value, int font) {
    float ry = p.startY + rowIdx * (p.rowH + p.rowGap);
    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.contentX, ry, p.contentW, p.rowH, 6.0f);
    nvgFillColor(vg, nvgRGBA(36, 42, 54, 220));
    nvgFill(vg);

    drawText(vg, font, p.contentX + 14.0f, ry + p.rowH * 0.5f + 5.0f, 16.0f * (p.rowH / 46.0f),
             nvgRGBA(232, 238, 248, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, label);

    float bw = 72.0f;
    float bh = 28.0f;
    float bx = p.contentX + p.contentW - bw - 12.0f;
    float by = ry + (p.rowH - bh) * 0.5f;

    nvgBeginPath(vg);
    nvgRoundedRect(vg, bx, by, bw, bh, 5.0f);
    nvgFillColor(vg, value ? nvgRGBA(24, 158, 92, 255) : nvgRGBA(64, 72, 88, 255));
    nvgFill(vg);

    drawText(vg, font, bx + bw * 0.5f, by + bh * 0.5f + 1.0f, 13.0f,
             nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, value ? "ON" : "OFF");
}

void drawSliderRow(NVGcontext* vg, const PanelLayout& p, int rowIdx, const char* label,
                   const char* valueText, float norm01, int font) {
    float ry = p.startY + rowIdx * (p.rowH + p.rowGap);
    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.contentX, ry, p.contentW, p.rowH, 6.0f);
    nvgFillColor(vg, nvgRGBA(36, 42, 54, 220));
    nvgFill(vg);

    drawText(vg, font, p.contentX + 14.0f, ry + 16.0f, 15.0f,
             nvgRGBA(232, 238, 248, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, label);
    drawText(vg, font, p.contentX + 14.0f, ry + 34.0f, 12.0f,
             nvgRGBA(165, 178, 198, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, valueText);

    float tx, ty, tw, th;
    getSliderTrack(p, ry, tx, ty, tw, th);
    norm01 = std::clamp(norm01, 0.0f, 1.0f);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, tx, ty, tw, th, th * 0.5f);
    nvgFillColor(vg, nvgRGBA(68, 78, 96, 255));
    nvgFill(vg);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, tx, ty, tw * norm01, th, th * 0.5f);
    nvgFillColor(vg, nvgRGBA(48, 134, 245, 255));
    nvgFill(vg);

    float kx = tx + tw * norm01;
    nvgBeginPath(vg);
    nvgCircle(vg, kx, ty + th * 0.5f, 9.0f);
    nvgFillColor(vg, nvgRGBA(245, 248, 255, 255));
    nvgFill(vg);
}

void drawLoginView(NVGcontext* vg, const PanelLayout& p, const MenuState& state, int font) {
    float boxX = p.contentX;
    float boxY = p.y + p.titleH + 18.0f;
    float boxW = p.contentW;

    drawText(vg, font, boxX, boxY + 12.0f, 18.0f,
             nvgRGBA(238, 244, 255, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "LOGIN REQUIRED");
    drawText(vg, font, boxX, boxY + 36.0f, 13.0f,
             state.authError ? nvgRGBA(240, 92, 92, 255) : nvgRGBA(162, 176, 198, 255),
             NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, state.authStatus);

    float fieldY = boxY + 56.0f;
    float fieldH = 44.0f;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, boxX, fieldY, boxW, fieldH, 6.0f);
    nvgFillColor(vg, nvgRGBA(20, 24, 32, 245));
    nvgFill(vg);
    nvgStrokeColor(vg, state.authError ? nvgRGBA(235, 80, 80, 255) : nvgRGBA(72, 126, 220, 255));
    nvgStrokeWidth(vg, 1.5f);
    nvgStroke(vg);

    char masked[64] = "";
    int showLen = std::min(state.keyLen, static_cast<int>(sizeof(masked)) - 1);
    for (int i = 0; i < showLen; ++i) masked[i] = '*';
    masked[showLen] = '\0';

    drawText(vg, font, boxX + 14.0f, fieldY + fieldH * 0.5f + 1.0f, 16.0f,
             nvgRGBA(235, 242, 255, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE,
             state.keyLen > 0 ? masked : "Enter access key...");

    float btnY = fieldY + fieldH + 14.0f;
    float btnH = 44.0f;
    float gap = 10.0f;
    float w1 = (boxW - gap * 2.0f) * 0.34f;
    float w2 = (boxW - gap * 2.0f) * 0.24f;
    float w3 = boxW - gap * 2.0f - w1 - w2;

    const char* labels[3] = {"FILL KEY", "DEL", "LOGIN"};
    float xs[3] = {boxX, boxX + w1 + gap, boxX + w1 + gap + w2 + gap};
    float ws[3] = {w1, w2, w3};
    NVGcolor cols[3] = {
        nvgRGBA(52, 64, 84, 255),
        nvgRGBA(120, 56, 56, 255),
        nvgRGBA(24, 158, 92, 255),
    };

    for (int i = 0; i < 3; ++i) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, xs[i], btnY, ws[i], btnH, 6.0f);
        nvgFillColor(vg, cols[i]);
        nvgFill(vg);
        drawText(vg, font, xs[i] + ws[i] * 0.5f, btnY + btnH * 0.5f + 1.0f, 14.0f,
                 nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, labels[i]);
    }

    float qY = btnY + btnH + 12.0f;
    float qH = 38.0f;
    const char* quick[4] = {"White", "Cat", "Enshii", "CLR"};
    float qw = (boxW - gap * 3.0f) / 4.0f;
    for (int i = 0; i < 4; ++i) {
        float qx = boxX + i * (qw + gap);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, qx, qY, qw, qH, 6.0f);
        nvgFillColor(vg, nvgRGBA(40, 48, 64, 255));
        nvgFill(vg);
        drawText(vg, font, qx + qw * 0.5f, qY + qH * 0.5f + 1.0f, 13.0f,
                 nvgRGBA(220, 230, 246, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, quick[i]);
    }
}
} // namespace

void initDefaultMenu(MenuState& state) {
    state.visible = true;
    state.minimized = false;
    state.activeTab = 0;

    state.loggedIn = false;
    setKeyInput(state, "");
    std::snprintf(state.authStatus, sizeof(state.authStatus), "Tap FILL KEY lalu LOGIN");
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

    state.hideBtnX = 60.0f;
    state.hideBtnY = 140.0f;
    state.hideBtnW = 110.0f;
    state.hideBtnH = 44.0f;

    state.dragTarget = 0;
    state.movedDuringDrag = false;
    state.activeSlider = -1;
}

void onTouchEvent(MenuState& state, int action, float x, float y) {
    PanelLayout p = calcLayout(state);

    if (action == 0) { // DOWN
        state.dragTarget = 0;
        state.movedDuringDrag = false;
        state.activeSlider = -1;

        if (hitRect(x, y, state.hideBtnX, state.hideBtnY, state.hideBtnW, state.hideBtnH)) {
            state.dragTarget = 2;
            state.dragOffsetX = x - state.hideBtnX;
            state.dragOffsetY = y - state.hideBtnY;
            return;
        }

        if (!state.visible) return;

        if (hitRect(x, y, p.x, p.y, p.w, p.titleH)) {
            state.dragTarget = 1;
            state.dragOffsetX = x - state.panelX;
            state.dragOffsetY = y - state.panelY;
            return;
        }

        if (state.minimized) return;

        if (!state.loggedIn) {
            float boxX = p.contentX;
            float boxY = p.y + p.titleH + 18.0f;
            float boxW = p.contentW;
            float fieldY = boxY + 56.0f;
            float fieldH = 44.0f;
            float btnY = fieldY + fieldH + 14.0f;
            float btnH = 44.0f;
            float gap = 10.0f;
            float w1 = (boxW - gap * 2.0f) * 0.34f;
            float w2 = (boxW - gap * 2.0f) * 0.24f;
            float w3 = boxW - gap * 2.0f - w1 - w2;

            if (hitRect(x, y, boxX, btnY, w1, btnH)) {
                setKeyInput(state, kExpectedLoginKey);
                state.authError = false;
                std::snprintf(state.authStatus, sizeof(state.authStatus), "Key terisi, tap LOGIN");
                return;
            }
            if (hitRect(x, y, boxX + w1 + gap, btnY, w2, btnH)) {
                popKeyChar(state);
                return;
            }
            if (hitRect(x, y, boxX + w1 + gap + w2 + gap, btnY, w3, btnH)) {
                if (std::strcmp(state.keyInput, kExpectedLoginKey) == 0) {
                    state.loggedIn = true;
                    state.authError = false;
                    std::snprintf(state.authStatus, sizeof(state.authStatus), "Authenticated");
                } else {
                    state.loggedIn = false;
                    state.authError = true;
                    std::snprintf(state.authStatus, sizeof(state.authStatus), "Key salah! Coba lagi");
                }
                return;
            }

            float qY = btnY + btnH + 12.0f;
            float qH = 38.0f;
            float qw = (boxW - gap * 3.0f) / 4.0f;
            if (hitRect(x, y, boxX, qY, qw, qH)) {
                setKeyInput(state, "White");
                return;
            }
            if (hitRect(x, y, boxX + qw + gap, qY, qw, qH)) {
                setKeyInput(state, "Cat");
                return;
            }
            if (hitRect(x, y, boxX + (qw + gap) * 2.0f, qY, qw, qH)) {
                setKeyInput(state, "Enshii");
                return;
            }
            if (hitRect(x, y, boxX + (qw + gap) * 3.0f, qY, qw, qH)) {
                setKeyInput(state, "");
                state.authError = false;
                std::snprintf(state.authStatus, sizeof(state.authStatus), "Cleared");
                return;
            }
            return;
        }

        // Tabs
        for (int t = 0; t < 4; ++t) {
            float tx = p.contentX + t * (p.tabW + p.tabGap);
            if (hitRect(x, y, tx, p.tabY, p.tabW, p.tabH)) {
                state.activeTab = t;
                return;
            }
        }

        if (state.activeTab == 0) {
            for (int i = 0; i < 6; ++i) {
                float ry = p.startY + i * (p.rowH + p.rowGap);
                if (!hitRect(x, y, p.contentX, ry, p.contentW, p.rowH)) continue;

                if (i == 0) state.skillDelay = !state.skillDelay;
                else if (i == 1) state.itemDelay = !state.itemDelay;
                else if (i == 2) state.noCastTime = !state.noCastTime;
                else if (i == 3) state.walkthrough = !state.walkthrough;
                else if (i == 4) state.noSkillMotion = !state.noSkillMotion;
                else if (i == 5) {
                    float tx, ty, tw, th;
                    getSliderTrack(p, ry, tx, ty, tw, th);
                    state.activeSlider = 0;
                    applySliderValue(state, 0, x, tx, tw);
                }
                break;
            }
        } else if (state.activeTab == 1) {
            float r0 = p.startY;
            float r1 = p.startY + (p.rowH + p.rowGap);
            float halfW = (p.contentW - 10.0f) * 0.5f;
            if (hitRect(x, y, p.contentX, r0, halfW, p.rowH)) {
                state.selectedWarp = 0;
            } else if (hitRect(x, y, p.contentX + halfW + 10.0f, r0, halfW, p.rowH)) {
                state.selectedWarp = 1;
            } else if (hitRect(x, y, p.contentX, r1, p.contentW, p.rowH)) {
                state.lastWarpId = state.selectedWarp;
                std::snprintf(state.warpStatus, sizeof(state.warpStatus),
                              state.selectedWarp == 0 ? "Queued Wind Ark" : "Queued Wind Ark Boss");
            }
        } else if (state.activeTab == 2) {
            for (int i = 0; i < 4; ++i) {
                float ry = p.startY + i * (p.rowH + p.rowGap);
                if (!hitRect(x, y, p.contentX, ry, p.contentW, p.rowH)) continue;
                int sliderId = i + 1;
                float tx, ty, tw, th;
                getSliderTrack(p, ry, tx, ty, tw, th);
                state.activeSlider = sliderId;
                applySliderValue(state, sliderId, x, tx, tw);
                break;
            }
        }
    } else if (action == 2) { // MOVE
        if (state.dragTarget == 1) {
            state.panelX = x - state.dragOffsetX;
            state.panelY = y - state.dragOffsetY;
            state.movedDuringDrag = true;
        } else if (state.dragTarget == 2) {
            state.hideBtnX = x - state.dragOffsetX;
            state.hideBtnY = y - state.dragOffsetY;
            state.movedDuringDrag = true;
        } else if (state.activeSlider != -1 && state.loggedIn) {
            float rowY = p.startY;
            if (state.activeSlider == 0) rowY = p.startY + 5 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 1) rowY = p.startY + 0 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 2) rowY = p.startY + 1 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 3) rowY = p.startY + 2 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 4) rowY = p.startY + 3 * (p.rowH + p.rowGap);

            float tx, ty, tw, th;
            getSliderTrack(p, rowY, tx, ty, tw, th);
            applySliderValue(state, state.activeSlider, x, tx, tw);
        }
    } else if (action == 1) { // UP
        if (state.dragTarget == 2 && !state.movedDuringDrag) {
            state.visible = !state.visible;
        }
        state.dragTarget = 0;
        state.movedDuringDrag = false;
        state.activeSlider = -1;
    }
}

void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font) {
    (void)screenW;
    (void)screenH;

    // HIDE / MENU button
    nvgBeginPath(vg);
    nvgRoundedRect(vg, state.hideBtnX, state.hideBtnY, state.hideBtnW, state.hideBtnH, 6.0f);
    nvgFillColor(vg, nvgRGBA(28, 33, 43, 235));
    nvgFill(vg);
    drawText(vg, font, state.hideBtnX + state.hideBtnW * 0.5f, state.hideBtnY + state.hideBtnH * 0.5f + 1.0f,
             15.0f, nvgRGBA(236, 242, 252, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE,
             state.visible ? "HIDE" : "MENU");

    if (!state.visible) return;

    PanelLayout p = calcLayout(state);
    unsigned char alphaByte = static_cast<unsigned char>(std::clamp(state.menuAlpha, 0.35f, 1.0f) * 255.0f);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.x, p.y, p.w, state.minimized ? p.titleH : p.h, 8.0f);
    nvgFillColor(vg, nvgRGBA(24, 29, 38, alphaByte));
    nvgFill(vg);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.x, p.y, p.w, p.titleH, 8.0f);
    nvgFillColor(vg, nvgRGBA(33, 40, 52, alphaByte));
    nvgFill(vg);

    drawText(vg, font, p.x + 14.0f, p.y + p.titleH * 0.5f + 1.0f, 15.0f,
             nvgRGBA(235, 242, 255, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "IRUNA NANOVG MOD");

    if (state.minimized) return;

    if (!state.loggedIn) {
        drawLoginView(vg, p, state, font);
        return;
    }

    const char* tabs[4] = {"Main", "Warp", "Misc", "Info"};
    for (int t = 0; t < 4; ++t) {
        float tx = p.contentX + t * (p.tabW + p.tabGap);
        bool active = (state.activeTab == t);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, tx, p.tabY, p.tabW, p.tabH, 5.0f);
        nvgFillColor(vg, active ? nvgRGBA(44, 126, 238, 255) : nvgRGBA(45, 53, 68, 235));
        nvgFill(vg);
        drawText(vg, font, tx + p.tabW * 0.5f, p.tabY + p.tabH * 0.5f + 1.0f, 14.0f,
                 nvgRGBA(245, 248, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, tabs[t]);
    }

    if (state.activeTab == 0) {
        drawToggleRow(vg, p, 0, "Skill Delay", state.skillDelay, font);
        drawToggleRow(vg, p, 1, "Item Delay", state.itemDelay, font);
        drawToggleRow(vg, p, 2, "No Cast Time", state.noCastTime, font);
        drawToggleRow(vg, p, 3, "Walkthrough", state.walkthrough, font);
        drawToggleRow(vg, p, 4, "No Skill Motion", state.noSkillMotion, font);

        char speedVal[32];
        std::snprintf(speedVal, sizeof(speedVal), "%.1f / 10.0", state.movementSpeed);
        drawSliderRow(vg, p, 5, "Movement Speed", speedVal, (state.movementSpeed - 1.0f) / 9.0f, font);
    } else if (state.activeTab == 1) {
        float r0 = p.startY;
        float r1 = p.startY + (p.rowH + p.rowGap);
        float halfW = (p.contentW - 10.0f) * 0.5f;

        nvgBeginPath(vg);
        nvgRoundedRect(vg, p.contentX, r0, halfW, p.rowH, 6.0f);
        nvgFillColor(vg, state.selectedWarp == 0 ? nvgRGBA(44, 126, 238, 255) : nvgRGBA(42, 49, 63, 235));
        nvgFill(vg);
        drawText(vg, font, p.contentX + halfW * 0.5f, r0 + p.rowH * 0.5f + 1.0f, 14.0f,
                 nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, "Wind Ark");

        nvgBeginPath(vg);
        nvgRoundedRect(vg, p.contentX + halfW + 10.0f, r0, halfW, p.rowH, 6.0f);
        nvgFillColor(vg, state.selectedWarp == 1 ? nvgRGBA(44, 126, 238, 255) : nvgRGBA(42, 49, 63, 235));
        nvgFill(vg);
        drawText(vg, font, p.contentX + halfW + 10.0f + halfW * 0.5f, r0 + p.rowH * 0.5f + 1.0f, 14.0f,
                 nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, "Wind Ark Boss");

        nvgBeginPath(vg);
        nvgRoundedRect(vg, p.contentX, r1, p.contentW, p.rowH, 6.0f);
        nvgFillColor(vg, nvgRGBA(24, 158, 92, 255));
        nvgFill(vg);
        drawText(vg, font, p.contentX + p.contentW * 0.5f, r1 + p.rowH * 0.5f + 1.0f, 15.0f,
                 nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, "CALL WARP");

        drawText(vg, font, p.contentX, r1 + p.rowH + 24.0f, 14.0f,
                 nvgRGBA(185, 198, 218, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, state.warpStatus);
    } else if (state.activeTab == 2) {
        char atkTxt[32], sklTxt[32], alpTxt[32], sclTxt[32];
        std::snprintf(atkTxt, sizeof(atkTxt), "%dx (1-100)", state.multiAttack);
        std::snprintf(sklTxt, sizeof(sklTxt), "%dx (hook max 5)", state.multiSkill);
        std::snprintf(alpTxt, sizeof(alpTxt), "%d%%", static_cast<int>(state.menuAlpha * 100.0f));
        std::snprintf(sclTxt, sizeof(sclTxt), "%.2f", state.uiScale);

        drawSliderRow(vg, p, 0, "Multi Attack", atkTxt, (state.multiAttack - 1) / 99.0f, font);
        drawSliderRow(vg, p, 1, "Multi Skill", sklTxt, (state.multiSkill - 1) / 4.0f, font);
        drawSliderRow(vg, p, 2, "Menu Alpha", alpTxt, (state.menuAlpha - 0.35f) / 0.65f, font);
        drawSliderRow(vg, p, 3, "UI Scale", sclTxt, (state.uiScale - 0.80f) / 0.45f, font);
    } else {
        drawText(vg, font, p.contentX, p.startY + 12.0f, 15.0f,
                 nvgRGBA(232, 238, 248, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "Target: com.asobimo.iruna_en (arm64-v8a)");
        drawText(vg, font, p.contentX, p.startY + 42.0f, 14.0f,
                 nvgRGBA(175, 189, 210, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "Renderer: NanoVG GLES3 + DobbyHook");
        drawText(vg, font, p.contentX, p.startY + 72.0f, 14.0f,
                 nvgRGBA(120, 224, 165, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "Auth: Verified");
    }
}
