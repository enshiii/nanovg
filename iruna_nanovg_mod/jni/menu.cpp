#include "menu.h"
#include "nanovg.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
constexpr float kDragThreshold = 12.0f;

struct PanelRect {
    float x, y, w, h;
    float headerH;
    float tabY, tabH, tabGap, tabW;
};

PanelRect computePanelRect(const MenuState& s) {
    float scale = std::clamp(s.uiScale, 0.7f, 1.6f);
    PanelRect r{};
    r.w = s.panelW * scale;
    r.h = s.panelH * scale;
    r.x = std::clamp(s.panelX, 8.0f, std::max(8.0f, s.screenW - r.w - 8.0f));
    r.y = std::clamp(s.panelY, 8.0f, std::max(8.0f, s.screenH - r.h - 8.0f));
    r.headerH = 44.0f * scale;
    r.tabY = r.y + r.headerH + 10.0f * scale;
    r.tabH = 36.0f * scale;
    r.tabGap = 10.0f * scale;
    r.tabW = (r.w - 32.0f * scale - r.tabGap * 2.0f) / 3.0f;
    return r;
}

bool hitRect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}

void clampButton(MenuState& s) {
    s.btnX = std::clamp(s.btnX, 8.0f, std::max(8.0f, s.screenW - s.btnW - 8.0f));
    s.btnY = std::clamp(s.btnY, 8.0f, std::max(8.0f, s.screenH - s.btnH - 8.0f));
}
} // namespace

void initDefaultMenu(MenuState& state) {
    state.visible = true;
    state.activeTab = 0;
    state.noCastTime = false;
    state.noSkillDelay = false;
    state.walkThroughWall = false;
    state.uiScale = 1.0f; // Ubah ke 0.85f (lebih kecil) atau 1.2f (lebih besar)
    state.panelW = 540.0f;
    state.panelH = 340.0f;
    state.panelX = 110.0f;
    state.panelY = 120.0f;
    state.btnW = 110.0f;
    state.btnH = 46.0f;
    state.btnX = 40.0f;
    state.btnY = 40.0f;
    state.draggingBtn = false;
    state.btnMoved = false;
    state.draggingPanel = false;
}

void onTouchEvent(MenuState& state, int action, float x, float y) {
    clampButton(state);
    PanelRect p = computePanelRect(state);

    if (action == 0) { // DOWN
        state.draggingBtn = false;
        state.btnMoved = false;
        state.draggingPanel = false;

        if (hitRect(x, y, state.btnX, state.btnY, state.btnW, state.btnH)) {
            state.draggingBtn = true;
            state.btnDownX = x;
            state.btnDownY = y;
            state.btnOffsetX = x - state.btnX;
            state.btnOffsetY = y - state.btnY;
            return;
        }

        if (state.visible) {
            // Drag header panel
            if (hitRect(x, y, p.x, p.y, p.w, p.headerH)) {
                state.draggingPanel = true;
                state.panelOffsetX = x - p.x;
                state.panelOffsetY = y - p.y;
                return;
            }

            // Tab buttons
            for (int i = 0; i < 3; ++i) {
                float tx = p.x + 16.0f * state.uiScale + i * (p.tabW + p.tabGap);
                if (hitRect(x, y, tx, p.tabY, p.tabW, p.tabH)) {
                    state.activeTab = i;
                    return;
                }
            }

            // Row controls sesuai tab aktif
            float scale = std::clamp(state.uiScale, 0.7f, 1.6f);
            float rowX = p.x + 16.0f * scale;
            float rowW = p.w - 32.0f * scale;
            float rowH = 54.0f * scale;
            float startY = p.tabY + p.tabH + 16.0f * scale;

            if (state.activeTab == 0) {
                if (hitRect(x, y, rowX, startY + 0 * (rowH + 10.0f * scale), rowW, rowH)) {
                    state.noCastTime = !state.noCastTime;
                } else if (hitRect(x, y, rowX, startY + 1 * (rowH + 10.0f * scale), rowW, rowH)) {
                    state.noSkillDelay = !state.noSkillDelay;
                } else if (hitRect(x, y, rowX, startY + 2 * (rowH + 10.0f * scale), rowW, rowH)) {
                    state.walkThroughWall = !state.walkThroughWall;
                }
            } else if (state.activeTab == 2) {
                // Kontrol skala ukuran menu di tab Info: [-] dan [+]
                float btnSize = 44.0f * scale;
                float minusX = rowX + rowW - btnSize * 2.0f - 12.0f * scale;
                float plusX = rowX + rowW - btnSize;
                if (hitRect(x, y, minusX, startY, btnSize, btnSize)) {
                    state.uiScale = std::max(0.75f, state.uiScale - 0.1f);
                } else if (hitRect(x, y, plusX, startY, btnSize, btnSize)) {
                    state.uiScale = std::min(1.5f, state.uiScale + 0.1f);
                }
            }
        }
    } else if (action == 1) { // MOVE
        if (state.draggingBtn) {
            float dist = std::hypot(x - state.btnDownX, y - state.btnDownY);
            if (dist >= kDragThreshold) {
                state.btnMoved = true;
            }
            if (state.btnMoved) {
                state.btnX = x - state.btnOffsetX;
                state.btnY = y - state.btnOffsetY;
                clampButton(state);
            }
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
    }
}

void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font) {
    state.screenW = screenW;
    state.screenH = screenH;
    clampButton(state);

    float scale = std::clamp(state.uiScale, 0.7f, 1.6f);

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
    nvgRoundedRect(vg, p.x, p.y, p.w, p.h, 12.0f * scale);
    nvgFillColor(vg, nvgRGBA(16, 20, 28, 235));
    nvgFill(vg);

    // Header
    nvgBeginPath(vg);
    nvgRoundedRect(vg, p.x, p.y, p.w, p.headerH, 12.0f * scale);
    nvgFillColor(vg, nvgRGBA(28, 35, 48, 245));
    nvgFill(vg);

    if (font >= 0) {
        nvgFontFaceId(vg, font);
        nvgFontSize(vg, 19.0f * scale);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(235, 240, 248, 255));
        nvgText(vg, p.x + 16.0f * scale, p.y + p.headerH * 0.5f, "IRUNA NANOVG MOD", nullptr);
    }

    // Tabs
    const char* tabs[3] = {"Main", "Warp", "Info"};
    for (int i = 0; i < 3; ++i) {
        float tx = p.x + 16.0f * scale + i * (p.tabW + p.tabGap);
        bool active = (state.activeTab == i);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, tx, p.tabY, p.tabW, p.tabH, 7.0f * scale);
        nvgFillColor(vg, active ? nvgRGBA(59, 130, 246, 255) : nvgRGBA(38, 45, 58, 235));
        nvgFill(vg);

        if (font >= 0) {
            nvgFontSize(vg, 17.0f * scale);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGBA(240, 245, 252, 255));
            nvgText(vg, tx + p.tabW * 0.5f, p.tabY + p.tabH * 0.5f, tabs[i], nullptr);
        }
    }

    float rowX = p.x + 16.0f * scale;
    float rowW = p.w - 32.0f * scale;
    float rowH = 54.0f * scale;
    float startY = p.tabY + p.tabH + 16.0f * scale;

    if (state.activeTab == 0) {
        const char* labels[3] = {"No Cast Time", "No Skill Delay", "Walk Through Wall"};
        bool states[3] = {state.noCastTime, state.noSkillDelay, state.walkThroughWall};

        for (int i = 0; i < 3; ++i) {
            float ry = startY + i * (rowH + 10.0f * scale);
            nvgBeginPath(vg);
            nvgRoundedRect(vg, rowX, ry, rowW, rowH, 8.0f * scale);
            nvgFillColor(vg, nvgRGBA(28, 34, 45, 230));
            nvgFill(vg);

            float pillW = 74.0f * scale;
            float pillH = 30.0f * scale;
            float pillX = rowX + rowW - pillW - 14.0f * scale;
            float pillY = ry + (rowH - pillH) * 0.5f;

            nvgBeginPath(vg);
            nvgRoundedRect(vg, pillX, pillY, pillW, pillH, 15.0f * scale);
            nvgFillColor(vg, states[i] ? nvgRGBA(34, 197, 94, 240) : nvgRGBA(71, 85, 105, 220));
            nvgFill(vg);

            if (font >= 0) {
                nvgFontSize(vg, 17.0f * scale);
                nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, nvgRGBA(230, 236, 245, 255));
                nvgText(vg, rowX + 14.0f * scale, ry + rowH * 0.5f, labels[i], nullptr);

                nvgFontSize(vg, 14.0f * scale);
                nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, nvgRGBA(255, 255, 255, 255));
                nvgText(vg, pillX + pillW * 0.5f, pillY + pillH * 0.5f, states[i] ? "ON" : "OFF", nullptr);
            }
        }
    } else if (state.activeTab == 1) {
        const char* warps[3] = {
            "Sofya City (-12.5, 84.2)",
            "El Scaro (210.0, -55.8)",
            "Dunkel (-98.3, 140.1)"
        };
        for (int i = 0; i < 3; ++i) {
            float ry = startY + i * (rowH + 10.0f * scale);
            nvgBeginPath(vg);
            nvgRoundedRect(vg, rowX, ry, rowW, rowH, 8.0f * scale);
            nvgFillColor(vg, nvgRGBA(28, 34, 45, 230));
            nvgFill(vg);

            if (font >= 0) {
                nvgFontSize(vg, 17.0f * scale);
                nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, nvgRGBA(230, 236, 245, 255));
                nvgText(vg, rowX + 14.0f * scale, ry + rowH * 0.5f, warps[i], nullptr);
            }
        }
    } else {
        // Tab Info: kontrol ukuran menu langsung di layar
        nvgBeginPath(vg);
        nvgRoundedRect(vg, rowX, startY, rowW, rowH, 8.0f * scale);
        nvgFillColor(vg, nvgRGBA(28, 34, 45, 230));
        nvgFill(vg);

        float btnSize = 44.0f * scale;
        float minusX = rowX + rowW - btnSize * 2.0f - 12.0f * scale;
        float plusX = rowX + rowW - btnSize;
        float by = startY + (rowH - btnSize) * 0.5f;

        nvgBeginPath(vg);
        nvgRoundedRect(vg, minusX, by, btnSize, btnSize, 7.0f * scale);
        nvgFillColor(vg, nvgRGBA(51, 65, 85, 240));
        nvgFill(vg);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, plusX, by, btnSize, btnSize, 7.0f * scale);
        nvgFillColor(vg, nvgRGBA(59, 130, 246, 240));
        nvgFill(vg);

        char scaleText[64];
        std::snprintf(scaleText, sizeof(scaleText), "Menu Scale: %.0f%%", state.uiScale * 100.0f);

        if (font >= 0) {
            nvgFontSize(vg, 17.0f * scale);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGBA(230, 236, 245, 255));
            nvgText(vg, rowX + 14.0f * scale, startY + rowH * 0.5f, scaleText, nullptr);

            nvgFontSize(vg, 20.0f * scale);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGBA(255, 255, 255, 255));
            nvgText(vg, minusX + btnSize * 0.5f, by + btnSize * 0.5f, "-", nullptr);
            nvgText(vg, plusX + btnSize * 0.5f, by + btnSize * 0.5f, "+", nullptr);
        }
    }
}
