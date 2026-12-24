#pragma once

#include <cstdint>
#include "nanovg.h"

struct MenuState {
    bool visible = true;
    bool minimized = false;
    int activeTab = 0; // 0: Main, 1: Warp, 2: Misc, 3: Info

    // Auth / Login Gate (Online Supabase + Auto-Login)
    bool loggedIn = false;
    bool requestKeyboard = false;
    bool requestOnlineVerify = false;     // Dibaca TouchBridge untuk trigger HTTP POST ke Supabase
    bool requestClearSavedAuth = false;   // Dibaca TouchBridge untuk hapus key tersimpan saat expired
    bool authChecking = false;            // Sedang menunggu balasan server
    int64_t authExpiresAtMs = 0;          // Waktu expired dari server (epoch ms)
    char keyInput[64] = "";
    int keyLen = 0;
    char authStatus[96] = "Masukkan key untuk masuk";
    bool authError = false;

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
    int multiAttack = 1; // 1 - 10
    int multiSkill = 1;  // 1 - 5 (clamped in hook)
    bool bossLoop = false;
    bool monsterPullEnabled = false;
    int howManyMonsterInBoss = 1; // 1 - 10
    bool mobScannerEnabled = true;
    int detectedMobCount = 0;
    int detectedMobSpecies[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    char detectedMobLabels[8][48] = {};
    int selectedMobIdx = 0;
    int32_t selectedMobSpecies = -1;
    bool mobProbeEnabled = false;
    int mobProbeSeq = 0;
    float mobTwoStepX = 0.0f;
    float mobTwoStepY = 0.0f;
    float mobTwoStepZ = 0.0f;
    float mobTwoStepYaw = 0.0f;
    bool mobTwoStepValid = false;
    char mobProbeStatus[64] = "Probe Idle";
    float menuAlpha = 0.92f;
    float uiScale = 1.0f;

    // Layout & Drag State
    float panelX = 240.0f;
    float panelY = 80.0f;
    float panelW = 540.0f;
    float panelH = 740.0f;

    float hideBtnX = 60.0f;
    float hideBtnY = 140.0f;
    float hideBtnW = 110.0f;
    float hideBtnH = 44.0f;

    int dragTarget = 0; // 0: none, 1: panel, 2: hideBtn
    float dragOffsetX = 0.0f;
    float dragOffsetY = 0.0f;
    bool movedDuringDrag = false;
    int activeSlider = -1; // 0: moveSpeed, 1: multiAtk, 2: multiSkl, 3: alpha, 4: scale, 5: howManyMonsterInBoss
};

void initDefaultMenu(MenuState& state);
void setMenuKeyInput(MenuState& state, const char* key);
bool verifyMenuLogin(MenuState& state);
void setMenuAuthResult(MenuState& state, bool ok, const char* message, int64_t expiresAtMs);
bool checkMenuAuthExpiry(MenuState& state, int64_t nowMs);
void onTouchEvent(MenuState& state, int action, float x, float y);
void renderMenu(NVGcontext* vg, MenuState& state, float screenW, float screenH, int font);
