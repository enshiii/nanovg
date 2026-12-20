#pragma once

struct MenuState {
    bool visible = true;
    int activeTab = 0; // 0: Main, 1: Warp, 2: Misc, 3: Info

    // Toggle fitur Main
    bool noCastTime = false;
    bool noSkillDelay = false;
    bool walkThroughWall = false;

    // Toggle fitur Misc
    bool autoLoot = false;
    bool fastRespawn = false;

    // Skala ukuran panel & tab menu
    float uiScale = 1.0f;

    // Posisi panel utama
    float panelX = 110.0f;
    float panelY = 120.0f;
    float panelW = 560.0f;
    float panelH = 340.0f;

    // Posisi tombol floating HIDE/MENU (bisa di-drag)
    float btnX = 40.0f;
    float btnY = 40.0f;
    float btnW = 110.0f;
    float btnH = 46.0f;

    // Status drag tombol & panel
    bool draggingBtn = false;
    bool btnMoved = false;
    float btnDownX = 0.0f;
    float btnDownY = 0.0f;
    float btnOffsetX = 0.0f;
    float btnOffsetY = 0.0f;

    bool draggingPanel = false;
    float panelOffsetX = 0.0f;
    float panelOffsetY = 0.0f;

    // Cache ukuran layar terakhir untuk clamp & hit-test
    float screenW = 1280.0f;
    float screenH = 720.0f;
};

struct NVGcontext;

void initDefaultMenu(MenuState& state);
void onTouchEvent(MenuState& state, int action, float x, float y);
void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font);
