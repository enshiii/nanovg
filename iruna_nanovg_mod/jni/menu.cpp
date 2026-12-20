#include "menu.h"
#include "nanovg.h"
#include <cstdio>

namespace {
void fillRoundRect(NVGcontext* vg, float x, float y, float w, float h, float r, NVGcolor c) {
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, w, h, r);
    nvgFillColor(vg, c);
    nvgFill(vg);
}

bool hitRect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}
} // namespace

void initDefaultMenu(MenuState& state) {
    state.features = {
        {"No Cast Time", false},
        {"No Skill Delay", false},
        {"Walk Through Wall", false},
    };
    state.warps = {
        {"Sofya City", -12.5f, 0.0f, 84.2f},
        {"El Scaro", 210.0f, 4.0f, -55.8f},
        {"Dunkel", -98.3f, -2.0f, 140.1f},
    };
}

void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int fontId) {
    // Tombol floating kecil untuk buka/tutup menu
    fillRoundRect(vg, 20.0f, 20.0f, 92.0f, 38.0f, 8.0f, nvgRGBA(30, 36, 48, 235));
    if (fontId != -1) {
        nvgFontFaceId(vg, fontId);
        nvgFontSize(vg, 14.0f);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBA(240, 246, 255, 255));
        nvgText(vg, 66.0f, 39.0f, state.open ? "HIDE" : "MENU", nullptr);
    }

    if (!state.open) return;

    // Panel utama gelap
    fillRoundRect(vg, state.x, state.y, state.w, state.h, 12.0f, nvgRGBA(16, 20, 28, 242));

    // Header (area drag)
    fillRoundRect(vg, state.x, state.y, state.w, 42.0f, 12.0f, nvgRGBA(28, 35, 49, 255));

    if (fontId != -1) {
        nvgFontFaceId(vg, fontId);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFontSize(vg, 16.0f);
        nvgFillColor(vg, nvgRGBA(245, 248, 255, 255));
        nvgText(vg, state.x + 16.0f, state.y + 21.0f, "IRUNA NANOVG MOD", nullptr);
    }

    // Tab bar
    const char* tabs[3] = {"Main", "Warp", "Info"};
    float tabW = (state.w - 24.0f) / 3.0f;
    float tabY = state.y + 50.0f;
    for (int i = 0; i < 3; ++i) {
        float tx = state.x + 12.0f + i * tabW;
        bool active = (state.activeTab == i);
        fillRoundRect(vg, tx, tabY, tabW - 6.0f, 30.0f, 6.0f,
                      active ? nvgRGBA(64, 130, 255, 255) : nvgRGBA(36, 44, 58, 255));
        if (fontId != -1) {
            nvgFontSize(vg, 13.0f);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGBA(255, 255, 255, 255));
            nvgText(vg, tx + (tabW - 6.0f) * 0.5f, tabY + 15.0f, tabs[i], nullptr);
        }
    }

    float contentY = state.y + 92.0f;
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);

    if (state.activeTab == 0) {
        for (size_t i = 0; i < state.features.size(); ++i) {
            float rowY = contentY + i * 48.0f;
            fillRoundRect(vg, state.x + 12.0f, rowY, state.w - 24.0f, 40.0f, 8.0f,
                          nvgRGBA(25, 31, 42, 255));
            if (fontId != -1) {
                nvgFontSize(vg, 14.0f);
                nvgFillColor(vg, nvgRGBA(225, 232, 244, 255));
                nvgText(vg, state.x + 22.0f, rowY + 20.0f, state.features[i].name.c_str(), nullptr);
            }
            bool on = state.features[i].enabled;
            fillRoundRect(vg, state.x + state.w - 86.0f, rowY + 8.0f, 62.0f, 24.0f, 12.0f,
                          on ? nvgRGBA(46, 204, 113, 255) : nvgRGBA(90, 100, 116, 255));
            if (fontId != -1) {
                nvgFontSize(vg, 12.0f);
                nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, nvgRGBA(15, 20, 25, 255));
                nvgText(vg, state.x + state.w - 55.0f, rowY + 20.0f, on ? "ON" : "OFF", nullptr);
                nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            }
        }
    } else if (state.activeTab == 1) {
        for (size_t i = 0; i < state.warps.size(); ++i) {
            float rowY = contentY + i * 48.0f;
            fillRoundRect(vg, state.x + 12.0f, rowY, state.w - 24.0f, 40.0f, 8.0f,
                          nvgRGBA(25, 31, 42, 255));
            if (fontId != -1) {
                char buf[128];
                std::snprintf(buf, sizeof(buf), "%s (%.1f, %.1f)",
                              state.warps[i].label.c_str(), state.warps[i].x, state.warps[i].z);
                nvgFontSize(vg, 13.0f);
                nvgFillColor(vg, nvgRGBA(225, 232, 244, 255));
                nvgText(vg, state.x + 22.0f, rowY + 20.0f, buf, nullptr);
            }
        }
    } else {
        if (fontId != -1) {
            nvgFontSize(vg, 14.0f);
            nvgFillColor(vg, nvgRGBA(190, 205, 225, 255));
            nvgText(vg, state.x + 18.0f, contentY + 18.0f, state.statusText.c_str(), nullptr);
        }
    }

    (void)screenW;
    (void)screenH;
}

void onTouchEvent(MenuState& state, int action, float tx, float ty) {
    // action: 0 = DOWN, 1 = MOVE, 2 = UP
    if (action == 0) {
        if (hitRect(tx, ty, 20.0f, 20.0f, 92.0f, 38.0f)) {
            state.open = !state.open;
            return;
        }
        if (!state.open) return;

        if (hitRect(tx, ty, state.x, state.y, state.w, 42.0f)) {
            state.dragging = true;
            state.dragOffsetX = tx - state.x;
            state.dragOffsetY = ty - state.y;
            return;
        }

        // Tab hit-test
        float tabW = (state.w - 24.0f) / 3.0f;
        float tabY = state.y + 50.0f;
        for (int i = 0; i < 3; ++i) {
            if (hitRect(tx, ty, state.x + 12.0f + i * tabW, tabY, tabW - 6.0f, 30.0f)) {
                state.activeTab = i;
                return;
            }
        }

        // Item hit-test
        float contentY = state.y + 92.0f;
        if (state.activeTab == 0) {
            for (size_t i = 0; i < state.features.size(); ++i) {
                float rowY = contentY + i * 48.0f;
                if (hitRect(tx, ty, state.x + 12.0f, rowY, state.w - 24.0f, 40.0f)) {
                    state.features[i].enabled = !state.features[i].enabled;
                    state.statusText = "Toggle: " + state.features[i].name;
                    return;
                }
            }
        } else if (state.activeTab == 1) {
            for (size_t i = 0; i < state.warps.size(); ++i) {
                float rowY = contentY + i * 48.0f;
                if (hitRect(tx, ty, state.x + 12.0f, rowY, state.w - 24.0f, 40.0f)) {
                    state.statusText = "Warp selected: " + state.warps[i].label;
                    return;
                }
            }
        }
    } else if (action == 1 && state.dragging) {
        state.x = tx - state.dragOffsetX;
        state.y = ty - state.dragOffsetY;
    } else if (action == 2) {
        state.dragging = false;
    }
}
