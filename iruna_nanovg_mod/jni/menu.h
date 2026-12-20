#pragma once

struct MenuState {
    bool visible = true;
    int activeTab = 0; // 0: Main, 1: Warp, 2: Misc, 3: Info

    // 1. Main
    bool skillDelay = false;
    bool itemDelay = false;
    bool noCastTime = false;
    bool walkthrough = false;
    bool noSkillMotion = false;
    float movementSpeed = 1.0f; // 0.0f - 10.0f

    // 2. Warp (status klik terakhir untuk memudahkan hook/log)
    int lastWarpId = -1; // 0: Wind Ark, 1: Wind Ark Boss

    // 3. Misc
    int multiAttack = 1; // 1 - 100
    int multiSkill = 1;  // 1 - 10

    // 4. Info
    float uiScale = 1.0f;    // Ukuran tab & panel menu (0.75 - 1.50)
    float panelAlpha = 0.92f; // Transparansi panel (0.35 - 1.00)

    // Posisi panel utama
    float panelX = 110.0f;
    float panelY = 100.0f;
    float panelW = 580.0f;
    float panelH = 435.0f;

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

    // Status drag slider aktif
    int activeSlider = -1; // 0: moveSpeed, 1: multiAttack, 2: multiSkill, 3: alpha, 4: scale

    // Cache ukuran layar terakhir untuk clamp & hit-test
    float screenW = 1280.0f;
    float screenH = 720.0f;
};

struct NVGcontext;

void initDefaultMenu(MenuState& state);
void onTouchEvent(MenuState& state, int action, float x, float y);
void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font);
