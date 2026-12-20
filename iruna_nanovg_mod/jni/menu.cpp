#include "menu.h"
#include "nanovg.h"
#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "IRUNA_NVG", __VA_ARGS__)

namespace {
constexpr float kDragThreshold = 12.0f;
constexpr int kTabCount = 4;

struct PanelRect {
    float x, y, w, h;
    float headerH;
    float tabY, tabH, tabGap, tabW;
    float contentX, contentW, startY, rowH, rowGap;
    float scale;
};

PanelRect computePanelRect(const MenuState& s) {
    PanelRect r{};
    r.scale = std::clamp(s.uiScale, 0.75f, 1.5f);
    r.w = s.panelW * r.scale;
    r.h = s.panelH * r.scale;
    r.x = std::clamp(s.panelX, 8.0f, std::max(8.0f, s.screenW - r.w - 8.0f));
    r.y = std::clamp(s.panelY, 8.0f, std::max(8.0f, s.screenH - r.h - 8.0f));
    r.headerH = 42.0f * r.scale;
    r.tabY = r.y + r.headerH + 8.0f * r.scale;
    r.tabH = 34.0f * r.scale;
    r.tabGap = 8.0f * r.scale;
    r.contentX = r.x + 14.0f * r.scale;
    r.contentW = r.w - 28.0f * r.scale;
    r.tabW = (r.contentW - r.tabGap * (kTabCount - 1)) / static_cast<float>(kTabCount);
    r.startY = r.tabY + r.tabH + 12.0f * r.scale;
    r.rowH = 46.0f * r.scale;
    r.rowGap = 8.0f * r.scale;
    return r;
}

bool hitRect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}

void clampButton(MenuState& s) {
    s.btnX = std::clamp(s.btnX, 8.0f, std::max(8.0f, s.screenW - s.btnW - 8.0f));
    s.btnY = std::clamp(s.btnY, 8.0f, std::max(8.0f, s.screenH - s.btnH - 8.0f));
}

void getSliderTrack(const PanelRect& p, float rowY, float& outX, float& outY, float& outW, float& outH) {
    outW = p.contentW * 0.44f;
    outH = 12.0f * p.scale;
    outX = p.contentX + p.contentW - outW - 14.0f * p.scale;
    outY = rowY + (p.rowH - outH) * 0.5f;
}

void applySliderValue(MenuState& s, int sliderId, float x, float trackX, float trackW) {
    float t = std::clamp((x - trackX) / std::max(1.0f, trackW), 0.0f, 1.0f);
    if (sliderId == 0) {
        s.movementSpeed = std::round(t * 10.0f * 10.0f) / 10.0f; // 0.0 - 10.0 (step 0.1)
    } else if (sliderId == 1) {
        s.multiAttack = 1 + static_cast<int>(std::round(t * 99.0f)); // 1 - 100
    } else if (sliderId == 2) {
        s.multiSkill = 1 + static_cast<int>(std::round(t * 9.0f)); // 1 - 10
    } else if (sliderId == 3) {
        s.panelAlpha = std::clamp(0.35f + t * 0.65f, 0.35f, 1.0f); // 35% - 100%
    } else if (sliderId == 4) {
        s.uiScale = std::clamp(0.75f + t * 0.75f, 0.75f, 1.5f); // 75% - 150%
    }
}

void drawToggleRow(NVGcontext* vg, const PanelRect& p, int index, const char* label, bool value, int font) {
    float ry = p.startY + index * (p.rowH + p.rowGap);
    unsigned char bgAlpha = static_cast<unsigned char>(std::clamp(p.scale, 0.75f, 1.5f) * 0.0f + 225);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.contentX, ry, p.contentW, p.rowH, 8.0f * p.scale);
    nvgFillColor(vg, nvgRGBA(28, 34, 45, bgAlpha));
    nvgFill(vg);

    float pillW = 72.0f * p.scale;
    float pillH = 28.0f * p.scale;
    float pillX = p.contentX + p.contentW - pillW - 14.0f * p.scale;
    float pillY = ry + (p.rowH - pillH) * 0.5f;

    nvgBeginPath(vg);
    nvgRoundedRect(vg, pillX, pillY, pillW, pillH, 14.0f * p.scale);
    nvgFillColor(vg, value ? nvgRGBA(34, 197, 94, 240) : nvgRGBA(71, 85, 105, 225));
    nvgFill(vg);

    if (font >= 0) {
        nvgFontFaceId(vg, font);
        nvgFontSize(vg, 16.0f * p.scale);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(232, 238, 248, 255));
        nvgText(vg, p.contentX + 14.0f * p.scale, ry + p.rowH * 0.5f, label, nullptr);

        nvgFontSize(vg, 13.0f * p.scale);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(255, 255, 255, 255));
        nvgText(vg, pillX + pillW * 0.5f, pillY + pillH * 0.5f, value ? "ON" : "OFF", nullptr);
    }
}

void drawSliderRow(NVGcontext* vg, const PanelRect& p, int index, const char* label,
                   const char* valueText, float ratio, int font) {
    float ry = p.startY + index * (p.rowH + p.rowGap);
    ratio = std::clamp(ratio, 0.0f, 1.0f);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.contentX, ry, p.contentW, p.rowH, 8.0f * p.scale);
    nvgFillColor(vg, nvgRGBA(28, 34, 45, 225));
    nvgFill(vg);

    float tx, ty, tw, th;
    getSliderTrack(p, ry, tx, ty, tw, th);

    // Track belakang
    nvgBeginPath(vg);
    nvgRoundedRect(vg, tx, ty, tw, th, th * 0.5f);
    nvgFillColor(vg, nvgRGBA(51, 65, 85, 240));
    nvgFill(vg);

    // Fill aktif
    nvgBeginPath(vg);
    nvgRoundedRect(vg, tx, ty, tw * ratio, th, th * 0.5f);
    nvgFillColor(vg, nvgRGBA(59, 130, 246, 255));
    nvgFill(vg);

    // Knob
    float kx = tx + tw * ratio;
    float ky = ty + th * 0.5f;
    nvgBeginPath(vg);
    nvgCircle(vg, kx, ky, 10.0f * p.scale);
    nvgFillColor(vg, nvgRGBA(240, 246, 255, 255));
    nvgFill(vg);

    if (font >= 0) {
        nvgFontFaceId(vg, font);
        nvgFontSize(vg, 15.0f * p.scale);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(232, 238, 248, 255));
        nvgText(vg, p.contentX + 14.0f * p.scale, ry + p.rowH * 0.36f, label, nullptr);

        nvgFontSize(vg, 13.0f * p.scale);
        nvgFillColor(vg, nvgRGBA(148, 163, 184, 255));
        nvgText(vg, p.contentX + 14.0f * p.scale, ry + p.rowH * 0.74f, valueText, nullptr);
    }
}
} // namespace

void initDefaultMenu(MenuState& state) {
    state.visible = true;
    state.activeTab = 0;

    state.skillDelay = false;
    state.itemDelay = false;
    state.noCastTime = false;
    state.walkthrough = false;
    state.noSkillMotion = false;
    state.movementSpeed = 1.0f;

    state.lastWarpId = -1;

    state.multiAttack = 1;
    state.multiSkill = 1;

    state.uiScale = 1.0f;
    state.panelAlpha = 0.92f;

    state.panelW = 580.0f;
    state.panelH = 435.0f;
    state.panelX = 110.0f;
    state.panelY = 100.0f;

    state.btnW = 110.0f;
    state.btnH = 46.0f;
    state.btnX = 40.0f;
    state.btnY = 40.0f;

    state.draggingBtn = false;
    state.btnMoved = false;
    state.draggingPanel = false;
    state.activeSlider = -1;
}

void onTouchEvent(MenuState& state, int action, float x, float y) {
    clampButton(state);
    PanelRect p = computePanelRect(state);

    if (action == 0) { // DOWN
        state.draggingBtn = false;
        state.btnMoved = false;
        state.draggingPanel = false;
        state.activeSlider = -1;

        if (hitRect(x, y, state.btnX, state.btnY, state.btnW, state.btnH)) {
            state.draggingBtn = true;
            state.btnDownX = x;
            state.btnDownY = y;
            state.btnOffsetX = x - state.btnX;
            state.btnOffsetY = y - state.btnY;
            return;
        }

        if (!state.visible) return;

        // Drag header panel
        if (hitRect(x, y, p.x, p.y, p.w, p.headerH)) {
            state.draggingPanel = true;
            state.panelOffsetX = x - p.x;
            state.panelOffsetY = y - p.y;
            return;
        }

        // Tabs: Main, Warp, Misc, Info
        for (int i = 0; i < kTabCount; ++i) {
            float tx = p.contentX + i * (p.tabW + p.tabGap);
            if (hitRect(x, y, tx, p.tabY, p.tabW, p.tabH)) {
                state.activeTab = i;
                return;
            }
        }

        if (state.activeTab == 0) { // Main
            float r0 = p.startY + 0 * (p.rowH + p.rowGap);
            float r1 = p.startY + 1 * (p.rowH + p.rowGap);
            float r2 = p.startY + 2 * (p.rowH + p.rowGap);
            float r3 = p.startY + 3 * (p.rowH + p.rowGap);
            float r4 = p.startY + 4 * (p.rowH + p.rowGap);
            float r5 = p.startY + 5 * (p.rowH + p.rowGap);
            

            if (hitRect(x, y, p.contentX, r0, p.contentW, p.rowH)) state.skillDelay = !state.skillDelay;
            else if (hitRect(x, y, p.contentX, r1, p.contentW, p.rowH)) state.itemDelay = !state.itemDelay;
            else if (hitRect(x, y, p.contentX, r2, p.contentW, p.rowH)) state.walkthrough = !state.walkthrough;
            else if (hitRect(x, y, p.contentX, r3, p.contentW, p.rowH)) state.noSkillMotion = !state.noSkillMotion;
            else if (hitRect(x, y, p.contentX, r4, p.contentW, p.rowH)) {
                float tx, ty, tw, th;
                getSliderTrack(p, r4, tx, ty, tw, th);
                state.activeSlider = 0;
                applySliderValue(state, 0, x, tx, tw);
            }
        } else if (state.activeTab == 1) { // Warp (note di index 0, button di index 1 & 2)
            float r1 = p.startY + 1 * (p.rowH + p.rowGap);
            float r2 = p.startY + 2 * (p.rowH + p.rowGap);

            if (hitRect(x, y, p.contentX, r1, p.contentW, p.rowH)) {
                state.lastWarpId = 0;
                LOGI("WARP CALL: Wind Ark (Use Item Teleport First)");
            } else if (hitRect(x, y, p.contentX, r2, p.contentW, p.rowH)) {
                state.lastWarpId = 1;
                LOGI("WARP CALL: Wind Ark Boss (Use Item Teleport First)");
            }
        } else if (state.activeTab == 2) { // Misc
            float r0 = p.startY + 0 * (p.rowH + p.rowGap);
            float r1 = p.startY + 1 * (p.rowH + p.rowGap);

            if (hitRect(x, y, p.contentX, r0, p.contentW, p.rowH)) {
                float tx, ty, tw, th;
                getSliderTrack(p, r0, tx, ty, tw, th);
                state.activeSlider = 1;
                applySliderValue(state, 1, x, tx, tw);
            } else if (hitRect(x, y, p.contentX, r1, p.contentW, p.rowH)) {
                float tx, ty, tw, th;
                getSliderTrack(p, r1, tx, ty, tw, th);
                state.activeSlider = 2;
                applySliderValue(state, 2, x, tx, tw);
            }
        } else if (state.activeTab == 3) { // Info
            float r0 = p.startY + 0 * (p.rowH + p.rowGap);
            float r1 = p.startY + 1 * (p.rowH + p.rowGap);

            if (hitRect(x, y, p.contentX, r0, p.contentW, p.rowH)) {
                float tx, ty, tw, th;
                getSliderTrack(p, r0, tx, ty, tw, th);
                state.activeSlider = 3;
                applySliderValue(state, 3, x, tx, tw);
            } else if (hitRect(x, y, p.contentX, r1, p.contentW, p.rowH)) {
                float tx, ty, tw, th;
                getSliderTrack(p, r1, tx, ty, tw, th);
                state.activeSlider = 4;
                applySliderValue(state, 4, x, tx, tw);
            }
        }
    } else if (action == 1) { // MOVE
        if (state.draggingBtn) {
            float dist = std::hypot(x - state.btnDownX, y - state.btnDownY);
            if (dist >= kDragThreshold) state.btnMoved = true;
            if (state.btnMoved) {
                state.btnX = x - state.btnOffsetX;
                state.btnY = y - state.btnOffsetY;
                clampButton(state);
            }
        } else if (state.activeSlider != -1) {
            float rowY = p.startY;
            if (state.activeSlider == 0) rowY = p.startY + 5 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 1) rowY = p.startY + 0 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 2) rowY = p.startY + 1 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 3) rowY = p.startY + 0 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 4) rowY = p.startY + 1 * (p.rowH + p.rowGap);

            float tx, ty, tw, th;
            getSliderTrack(p, rowY, tx, ty, tw, th);
            applySliderValue(state, state.activeSlider, x, tx, tw);
        } else if (state.draggingPanel) {
            state.panelX = x - state.panelOffsetX;
            state.panelY = y - state.panelOffsetY;
            PanelRect np = computePanelRect(state);
            state.panelX = np.x;
            state.panelY = np.y;
        }
    } else { // UP / CANCEL
        if (state.draggingBtn && !state.btnMoved) {
            state.visible = !state.visible;
        }
        state.draggingBtn = false;
        state.btnMoved = false;
        state.draggingPanel = false;
        state.activeSlider = -1;
    }
}

void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font) {
    state.screenW = screenW;
    state.screenH = screenH;
    clampButton(state);

    float alpha = std::clamp(state.panelAlpha, 0.35f, 1.0f);
    unsigned char panelA = static_cast<unsigned char>(alpha * 255.0f);

    // Tombol floating HIDE / MENU (bisa di-drag)
    nvgBeginPath(vg);
    nvgRoundedRect(vg, state.btnX, state.btnY, state.btnW, state.btnH, 8.0f);
    nvgFillColor(vg, state.draggingBtn ? nvgRGBA(59, 130, 246, 235) : nvgRGBA(24, 29, 38, 225));
    nvgFill(vg);

    if (font >= 0) {
        nvgFontFaceId(vg, font);
        nvgFontSize(vg, 18.0f);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(235, 240, 248, 255));
        nvgText(vg, state.btnX + state.btnW * 0.5f, state.btnY + state.btnH * 0.5f,
                state.visible ? "HIDE" : "MENU", nullptr);
    }

    if (!state.visible) return;

    PanelRect p = computePanelRect(state);

    // Panel utama
    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.x, p.y, p.w, p.h, 12.0f * p.scale);
    nvgFillColor(vg, nvgRGBA(16, 20, 28, panelA));
    nvgFill(vg);

    // Header
    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.x, p.y, p.w, p.headerH, 12.0f * p.scale);
    nvgFillColor(vg, nvgRGBA(28, 35, 48, panelA));
    nvgFill(vg);

    if (font >= 0) {
        nvgFontFaceId(vg, font);
        nvgFontSize(vg, 18.0f * p.scale);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(235, 240, 248, 255));
        nvgText(vg, p.x + 14.0f * p.scale, p.y + p.headerH * 0.5f, "IRUNA NANOVG MOD", nullptr);
    }

    // Tabs: Main, Warp, Misc, Info
    const char* tabs[kTabCount] = {"Main", "Warp", "Misc", "Info"};
    for (int i = 0; i < kTabCount; ++i) {
        float tx = p.contentX + i * (p.tabW + p.tabGap);
        bool active = (state.activeTab == i);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, tx, p.tabY, p.tabW, p.tabH, 7.0f * p.scale);
        nvgFillColor(vg, active ? nvgRGBA(59, 130, 246, 255) : nvgRGBA(38, 45, 58, 235));
        nvgFill(vg);

        if (font >= 0) {
            nvgFontSize(vg, 15.0f * p.scale);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGBA(240, 245, 252, 255));
            nvgText(vg, tx + p.tabW * 0.5f, p.tabY + p.tabH * 0.5f, tabs[i], nullptr);
        }
    }

    if (state.activeTab == 0) { // 1. Main
        drawToggleRow(vg, p, 0, "Skill Delay", state.skillDelay, font);
drawToggleRow(vg, p, 1, "Item Delay", state.itemDelay, font);
drawToggleRow(vg, p, 2, "No Cast Time", state.noCastTime, font);
drawToggleRow(vg, p, 3, "Walkthrough", state.walkthrough, font);
drawToggleRow(vg, p, 4, "No Skill Motion", state.noSkillMotion, font);

char speedVal[32];
std::snprintf(speedVal, sizeof(speedVal), "%.1f / 10.0", state.movementSpeed);
drawSliderRow(vg, p, 5, "Movement Speed", speedVal, state.movementSpeed / 10.0f, font);
    } else if (state.activeTab == 1) { // 2. Warp
        // Note
        float r0 = p.startY + 0 * (p.rowH + p.rowGap);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, p.contentX, r0, p.contentW, p.rowH * 0.85f, 8.0f * p.scale);
        nvgFillColor(vg, nvgRGBA(120, 53, 15, 210));
        nvgFill(vg);

        if (font >= 0) {
            nvgFontFaceId(vg, font);
            nvgFontSize(vg, 15.0f * p.scale);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGBA(254, 243, 199, 255));
            nvgText(vg, p.contentX + 14.0f * p.scale, r0 + p.rowH * 0.425f,
                    "Note: Use Item Teleport First", nullptr);
        }

        const char* warps[2] = {"Wind Ark", "Wind Ark Boss"};
        for (int i = 0; i < 2; ++i) {
            float ry = p.startY + (i + 1) * (p.rowH + p.rowGap);
            bool selected = (state.lastWarpId == i);

            nvgBeginPath(vg);
            nvgRoundedRect(vg, p.contentX, ry, p.contentW, p.rowH, 8.0f * p.scale);
            nvgFillColor(vg, selected ? nvgRGBA(37, 99, 235, 240) : nvgRGBA(28, 34, 45, 230));
            nvgFill(vg);

            if (font >= 0) {
                nvgFontSize(vg, 16.0f * p.scale);
                nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, nvgRGBA(235, 240, 248, 255));
                nvgText(vg, p.contentX + 14.0f * p.scale, ry + p.rowH * 0.5f, warps[i], nullptr);

                nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, nvgRGBA(147, 197, 253, 255));
                nvgText(vg, p.contentX + p.contentW - 14.0f * p.scale, ry + p.rowH * 0.5f,
                        selected ? "CALLED" : "CALL", nullptr);
            }
        }
    } else if (state.activeTab == 2) { // 3. Misc
        char atkVal[32];
        std::snprintf(atkVal, sizeof(atkVal), "%d / 100", state.multiAttack);
        drawSliderRow(vg, p, 0, "Multi Attack", atkVal,
                      static_cast<float>(state.multiAttack - 1) / 99.0f, font);

        char sklVal[32];
        std::snprintf(sklVal, sizeof(sklVal), "%d / 10", state.multiSkill);
        drawSliderRow(vg, p, 1, "Multi Skill", sklVal,
                      static_cast<float>(state.multiSkill - 1) / 9.0f, font);
    } else { // 4. Info
        char alphaVal[32];
        std::snprintf(alphaVal, sizeof(alphaVal), "%.0f%%", state.panelAlpha * 100.0f);
        drawSliderRow(vg, p, 0, "Transparency", alphaVal,
                      (state.panelAlpha - 0.35f) / 0.65f, font);

        char scaleVal[32];
        std::snprintf(scaleVal, sizeof(scaleVal), "%.0f%%", state.uiScale * 100.0f);
        drawSliderRow(vg, p, 1, "Tab & Menu Size", scaleVal,
                      (state.uiScale - 0.75f) / 0.75f, font);
    }
}
