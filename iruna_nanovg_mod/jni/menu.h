#pragma once

struct MenuState {
    bool visible = true;
    int activeTab = 0; // 0: Main, 1: Warp, 2: Misc, 3: Info

    // Tab 0: Main
    bool skillDelay = false;
    bool itemDelay = false;
    bool walkthrough = false;
    bool noSkillMotion = false;
    float movementSpeed = 1.0f; // 0.5f .. 3.0f

    // Tab 1: Warp (button/caller)
    int lastWarpCallerId = 0; // 0: none, 1: Wind Ark, 2: Wind Ark Boss
    unsigned int warpTriggerSeq = 0;

    // Tab 2: Misc (sliders)
    float multiAttack = 1.0f; // 1.0f .. 10.0f
    float multiSkill = 1.0f;  // 1.0f .. 10.0f

    // Tab 3: Info (transparansi & ukuran tab/menu)
    float uiOpacity = 0.92f; // 0.35f .. 1.0f
    float uiScale = 1.0f;   // 0.75f .. 1.5f

    // Posisi panel utama
    float panelX = 110.0f;
    float panelY = 110.0f;
    float panelW = 580.0f;
    float panelH = 400.0f;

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

    // Status drag slider aktif (-1: none, 0: moveSpeed, 1: multiAttack, 2: multiSkill, 3: opacity, 4: scale)
    int activeSlider = -1;

    // Cache ukuran layar terakhir untuk clamp & hit-test
    float screenW = 1280.0f;
    float screenH = 720.0f;
};

struct NVGcontext;

void initDefaultMenu(MenuState& state);
void onTouchEvent(MenuState& state, int action, float x, float y);
void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font);
