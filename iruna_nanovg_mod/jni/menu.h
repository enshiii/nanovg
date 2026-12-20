#pragma once
#include <string>
#include <vector>

struct NVGcontext;

struct ModFeature {
    std::string name;
    bool enabled = false;
};

struct WarpPreset {
    std::string label;
    float x;
    float y;
    float z;
};

struct MenuState {
    bool open = true;
    bool dragging = false;
    int activeTab = 0; // 0 = Main, 1 = Warp, 2 = Info

    float x = 60.0f;
    float y = 80.0f;
    float w = 420.0f;
    float h = 300.0f;

    float dragOffsetX = 0.0f;
    float dragOffsetY = 0.0f;

    std::vector<ModFeature> features;
    std::vector<WarpPreset> warps;
    std::string statusText = "Ready (arm64-v8a)";
};

void initDefaultMenu(MenuState& state);
void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int fontId);
void onTouchEvent(MenuState& state, int action, float tx, float ty);
