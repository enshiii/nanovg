#pragma once

#include "nanovg.h"

struct MenuState {
    bool visible = true;
    bool minimized = false;
    int activeTab = 0; // 0: Main, 1: Warp, 2: Misc, 3: Info

    // Auth / Login Gate
    bool loggedIn = false;
    bool requestKeyboard = false;
    char keyInput[64] = "";
    int keyLen = 0;
    char authStatus[96] = "Masukkan key untuk masuk";
    bool authError = false;
    bool requestSaveConfig = false;
    bool requestLoadConfig = false;
    char configStatus[64] = "CFG Ready";

    // 1. Main
    bool skillDelay = false;
    bool itemDelay = false;
    bool noCastTime = false;
    bool walkthrough = false;
    bool noSkillMotion = false;
    float movementSpeed = 1.0f; // 0.0f - 10.0f

    // 2. Warp
    int selectedWarp = 0; // 0: Wind Ark, 1: Wind Ark Boss
    int lastWarpId = -1;
    char warpStatus[64] = "Ready";

    // 3. Misc
    int multiAttack = 1; // 1 - 100
    int multiSkill = 1;  // 1 - 5 (clamped in hook)
    bool bossLoop = false;
    float menuAlpha = 0.92f;
    float uiScale = 1.0f;

    // Layout & Drag State
    float panelX = 240.0f;
    float panelY = 80.0f;
    float panelW = 540.0f;
    float panelH = 505.0f;

    float hideBtnX = 60.0f;
    float hideBtnY = 140.0f;
    float hideBtnW = 110.0f;
    float hideBtnH = 44.0f;

    int dragTarget = 0; // 0: none, 1: panel, 2: hideBtn
    float dragOffsetX = 0.0f;
    float dragOffsetY = 0.0f;
    bool movedDuringDrag = false;
    int activeSlider = -1; // 0: moveSpeed, 1: multiAtk, 2: multiSkl, 3: alpha, 4: scale
};

void initDefaultMenu(MenuState& state);
void setMenuKeyInput(MenuState& state, const char* key);
bool verifyMenuLogin(MenuState& state);
void onTouchEvent(MenuState& state, int action, float x, float y);
void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font);
