#include "menu.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace {
struct PanelLayout {
    float x, y, w, h;
    float titleH;
    float tabY, tabH, tabW, tabGap;
    float contentX, contentW;
    float startY, rowH, rowGap;
};

float g_downX = 0.0f;
float g_downY = 0.0f;

int64_t currentEpochMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

void formatExpiryText(int64_t expiresAtMs, char* out, size_t outLen) {
    if (!out || outLen == 0) return;
    if (expiresAtMs <= 0 || expiresAtMs >= 4000000000000LL) {
        std::snprintf(out, outLen, "Expires: Permanent / Unlimited");
        return;
    }

    time_t sec = static_cast<time_t>(expiresAtMs / 1000LL) + (7 * 3600); // WIB (UTC+7)
    struct tm tmBuf{};
#if defined(_WIN32)
    gmtime_s(&tmBuf, &sec);
#else
    gmtime_r(&sec, &tmBuf);
#endif

    int64_t nowMs = currentEpochMs();
    if (nowMs >= expiresAtMs) {
        std::snprintf(out, outLen, "Expires: %04d-%02d-%02d %02d:%02d WIB (EXPIRED)",
                      tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
                      tmBuf.tm_hour, tmBuf.tm_min);
    } else {
        std::snprintf(out, outLen, "Expires: %04d-%02d-%02d %02d:%02d WIB",
                      tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
                      tmBuf.tm_hour, tmBuf.tm_min);
    }
}

bool hitRect(float px, float py, float rx, float ry, float rw, float rh) {
    return px >= rx && px <= rx + rw && py >= ry && py <= ry + rh;
}

bool hitRectPad(float px, float py, float rx, float ry, float rw, float rh, float pad) {
    return hitRect(px, py, rx - pad, ry - pad, rw + pad * 2.0f, rh + pad * 2.0f);
}

PanelLayout calcLayout(const MenuState& state) {
    const float scale = (std::isfinite(state.uiScale) && state.uiScale >= 0.5f && state.uiScale <= 2.0f)
                            ? state.uiScale
                            : 1.0f;
    const float baseW = (std::isfinite(state.panelW) && state.panelW >= 240.0f) ? state.panelW : 540.0f;
    const float baseH = (std::isfinite(state.panelH) && state.panelH >= 240.0f) ? state.panelH : 685.0f;
    PanelLayout p{};
    p.x = std::isfinite(state.panelX) ? state.panelX : 240.0f;
    p.y = std::isfinite(state.panelY) ? state.panelY : 80.0f;
    p.w = baseW * scale;
    p.h = baseH * scale;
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

void getLoginRects(const PanelLayout& p, float& boxX, float& boxY, float& boxW,
                   float& fieldY, float& fieldH,
                   float& btnY, float& btnH,
                   float& delX, float& delW,
                   float& loginX, float& loginW) {
    boxX = p.contentX;
    boxY = p.y + p.titleH + 18.0f;
    boxW = p.contentW;
    fieldY = boxY + 56.0f;
    fieldH = 44.0f;
    btnY = fieldY + fieldH + 14.0f;
    btnH = 46.0f;
    float gap = 10.0f;

    delW = (boxW - gap) * 0.32f;
    loginW = boxW - gap - delW;
    delX = boxX;
    loginX = boxX + delW + gap;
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
        state.multiAttack = 1 + static_cast<int>(t * 9.0f + 0.5f);
    } else if (sliderId == 2) {
        state.multiSkill = 1 + static_cast<int>(t * 4.0f + 0.5f);
    } else if (sliderId == 3) {
        state.menuAlpha = 0.35f + t * 0.65f;
    } else if (sliderId == 4) {
        state.uiScale = 0.80f + t * 0.45f;
    } else if (sliderId == 5) {
        state.howManyMonsterInBoss = 1 + static_cast<int>(t * 9.0f + 0.5f);
    }
}

void drawText(NVGcontext* vg, int font, float x, float y, float size, NVGcolor col, int align, const char* text) {
    if (!vg || !text) return;
    if (font >= 0) {
        nvgFontFaceId(vg, font);
    }
    float safeSize = (size > 1.0f && size < 256.0f) ? size : 14.0f;
    nvgFontSize(vg, safeSize);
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
    float boxX, boxY, boxW, fieldY, fieldH, btnY, btnH, delX, delW, loginX, loginW;
    getLoginRects(p, boxX, boxY, boxW, fieldY, fieldH, btnY, btnH, delX, delW, loginX, loginW);

    drawText(vg, font, boxX, boxY + 12.0f, 18.0f,
             nvgRGBA(238, 244, 255, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "LOGIN REQUIRED");
    drawText(vg, font, boxX, boxY + 36.0f, 13.0f,
             state.authError ? nvgRGBA(240, 92, 92, 255) : nvgRGBA(162, 176, 198, 255),
             NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, state.authStatus);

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
             state.keyLen > 0 ? masked : "Tap untuk buka keyboard...");

    // CLR
    nvgBeginPath(vg);
    nvgRoundedRect(vg, delX, btnY, delW, btnH, 6.0f);
    nvgFillColor(vg, nvgRGBA(120, 56, 56, 255));
    nvgFill(vg);
    drawText(vg, font, delX + delW * 0.5f, btnY + btnH * 0.5f + 1.0f, 14.0f,
             nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, "CLR");

    // LOGIN
    nvgBeginPath(vg);
    nvgRoundedRect(vg, loginX, btnY, loginW, btnH, 6.0f);
    nvgFillColor(vg, state.authChecking ? nvgRGBA(68, 92, 128, 255) : nvgRGBA(24, 158, 92, 255));
    nvgFill(vg);
    drawText(vg, font, loginX + loginW * 0.5f, btnY + btnH * 0.5f + 1.0f, 14.0f,
             nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE,
             state.authChecking ? "CHECKING..." : "LOGIN");
}

void formatSelectedMobLabel(const MenuState& state, char* out, size_t outLen) {
    if (!out || outLen == 0) return;
    int cnt = std::min(state.detectedMobCount, 8);
    int idx = state.selectedMobIdx;
    if (cnt > 0 && idx >= 0 && idx < cnt && state.detectedMobLabels[idx][0] != '\0') {
        std::snprintf(out, outLen, "%s (%d/%d)", state.detectedMobLabels[idx], idx + 1, cnt);
        return;
    }
    if (state.selectedMobSpecies > 0) {
        std::snprintf(out, outLen, "Mob #%d (%d/%d)",
                      static_cast<int>(state.selectedMobSpecies),
                      idx + 1,
                      std::max(1, cnt));
        return;
    }
    std::snprintf(out, outLen, "Mob: None (%d)", state.detectedMobCount);
}
} // namespace

void setMenuKeyInput(MenuState& state, const char* key) {
    std::snprintf(state.keyInput, sizeof(state.keyInput), "%s", key ? key : "");
    state.keyLen = static_cast<int>(std::strlen(state.keyInput));
}

bool verifyMenuLogin(MenuState& state) {
    if (state.keyLen <= 0) {
        state.loggedIn = false;
        state.authError = true;
        std::snprintf(state.authStatus, sizeof(state.authStatus), "Key tidak boleh kosong");
        return false;
    }
    if (state.authChecking) {
        return false;
    }
    state.requestKeyboard = false;
    state.requestOnlineVerify = true;
    state.authChecking = true;
    state.authError = false;
    std::snprintf(state.authStatus, sizeof(state.authStatus), "Memverifikasi key ke server...");
    return false;
}

void setMenuAuthResult(MenuState& state, bool ok, const char* message, int64_t expiresAtMs) {
    state.requestOnlineVerify = false;
    state.authChecking = false;

    if (ok && expiresAtMs > 0) {
        state.loggedIn = true;
        state.authError = false;
        state.authExpiresAtMs = expiresAtMs;
        state.requestKeyboard = false;
        state.requestClearSavedAuth = false;
        std::snprintf(state.authStatus, sizeof(state.authStatus), "%s",
                      (message && message[0]) ? message : "Authenticated");
        setMenuKeyInput(state, "");
        return;
    }

    state.loggedIn = false;
    state.authError = true;
    state.authExpiresAtMs = 0;
    state.requestClearSavedAuth = true;
    std::snprintf(state.authStatus, sizeof(state.authStatus), "%s",
                  (message && message[0]) ? message : "Key tidak valid / expired");
}

bool checkMenuAuthExpiry(MenuState& state, int64_t nowMs) {
    if (!state.loggedIn) return false;
    if (state.authExpiresAtMs > 0 && nowMs >= state.authExpiresAtMs) {
        state.loggedIn = false;
        state.authError = true;
        state.authExpiresAtMs = 0;
        state.requestClearSavedAuth = true;
        std::snprintf(state.authStatus, sizeof(state.authStatus), "Key sudah expired, silakan login ulang");
        return true;
    }
    return false;
}

void initDefaultMenu(MenuState& state) {
    state.visible = true;
    state.minimized = false;
    state.activeTab = 0;

    state.loggedIn = false;
    state.requestKeyboard = false;
    state.requestOnlineVerify = false;
    state.requestClearSavedAuth = false;
    state.authChecking = false;
    state.authExpiresAtMs = 0;
    setMenuKeyInput(state, "");
    std::snprintf(state.authStatus, sizeof(state.authStatus), "Masukkan key untuk masuk");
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
    state.bossLoop = false;
    state.monsterPullEnabled = false;
    state.howManyMonsterInBoss = 1;
    state.mobScannerEnabled = true;
    state.detectedMobCount = 0;
    for (int i = 0; i < 8; ++i) {
        state.detectedMobSpecies[i] = 0;
        state.detectedMobLabels[i][0] = '\0';
    }
    state.selectedMobIdx = 0;
    state.selectedMobSpecies = -1;
    state.mobProbeEnabled = false;
    state.mobProbeSeq = 0;
    state.mobTwoStepX = 0.0f;
    state.mobTwoStepY = 0.0f;
    state.mobTwoStepZ = 0.0f;
    state.mobTwoStepYaw = 0.0f;
    state.mobTwoStepValid = false;
    std::snprintf(state.mobProbeStatus, sizeof(state.mobProbeStatus), "Probe Idle");
    state.menuAlpha = 0.92f;
    state.uiScale = 1.0f;

    state.panelX = 240.0f;
    state.panelY = 80.0f;
    state.panelW = 540.0f;
    state.panelH = 685.0f;

    state.hideBtnX = 60.0f;
    state.hideBtnY = 140.0f;
    state.hideBtnW = 124.0f;
    state.hideBtnH = 54.0f;

    state.dragTarget = 0;
    state.movedDuringDrag = false;
    state.activeSlider = -1;
    g_downX = 0.0f;
    g_downY = 0.0f;
}

void onTouchEvent(MenuState& state, int action, float x, float y) {
    PanelLayout p = calcLayout(state);
    const float s = (state.uiScale > 0.25f) ? state.uiScale : 1.0f;
    const float hidePad = 18.0f * s;
    const float titlePad = 10.0f * s;
    const float rowPad = 6.0f * s;
    const float dragSlop = 14.0f * s;

    if (action == 0) { // DOWN
        state.dragTarget = 0;
        state.movedDuringDrag = false;
        state.activeSlider = -1;
        g_downX = x;
        g_downY = y;

        if (hitRectPad(x, y, state.hideBtnX, state.hideBtnY, state.hideBtnW, state.hideBtnH, hidePad)) {
            state.dragTarget = 2;
            state.dragOffsetX = x - state.hideBtnX;
            state.dragOffsetY = y - state.hideBtnY;
            return;
        }

        if (!state.visible) return;

        if (hitRectPad(x, y, p.x, p.y, p.w, p.titleH, titlePad)) {
            state.dragTarget = 1;
            state.dragOffsetX = x - state.panelX;
            state.dragOffsetY = y - state.panelY;
            return;
        }

        if (state.minimized) return;

        if (!state.loggedIn) {
            float boxX, boxY, boxW, fieldY, fieldH, btnY, btnH, delX, delW, loginX, loginW;
            getLoginRects(p, boxX, boxY, boxW, fieldY, fieldH, btnY, btnH, delX, delW, loginX, loginW);

            if (hitRectPad(x, y, boxX, fieldY, boxW, fieldH, 10.0f * s)) {
                if (!state.authChecking) {
                    state.requestKeyboard = true;
                }
                return;
            }
            if (hitRectPad(x, y, delX, btnY, delW, btnH, 10.0f * s)) {
                if (!state.authChecking) {
                    setMenuKeyInput(state, "");
                    state.authError = false;
                    std::snprintf(state.authStatus, sizeof(state.authStatus), "Input cleared");
                }
                return;
            }
            if (hitRectPad(x, y, loginX, btnY, loginW, btnH, 10.0f * s)) {
                verifyMenuLogin(state);
                return;
            }
            return;
        }

        for (int t = 0; t < 4; ++t) {
            float tx = p.contentX + t * (p.tabW + p.tabGap);
            if (hitRectPad(x, y, tx, p.tabY, p.tabW, p.tabH, rowPad)) {
                state.activeTab = t;
                return;
            }
        }

        if (state.activeTab == 0) {
            for (int i = 0; i < 6; ++i) {
                float ry = p.startY + i * (p.rowH + p.rowGap);
                if (!hitRectPad(x, y, p.contentX, ry, p.contentW, p.rowH, rowPad)) continue;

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
            if (hitRectPad(x, y, p.contentX, r0, halfW, p.rowH, rowPad)) {
                state.selectedWarp = 0;
            } else if (hitRectPad(x, y, p.contentX + halfW + 10.0f, r0, halfW, p.rowH, rowPad)) {
                state.selectedWarp = 1;
            } else if (hitRectPad(x, y, p.contentX, r1, p.contentW, p.rowH, rowPad)) {
                state.lastWarpId = state.selectedWarp;
                std::snprintf(state.warpStatus, sizeof(state.warpStatus),
                              state.selectedWarp == 0 ? "Queued Wind Ark" : "Queued Wind Ark Boss");
            }
        } else if (state.activeTab == 2) {
            for (int i = 0; i < 6; ++i) {
                float ry = p.startY + i * (p.rowH + p.rowGap);
                if (!hitRectPad(x, y, p.contentX, ry, p.contentW, p.rowH, rowPad)) continue;
                if (i == 4) {
                    state.bossLoop = !state.bossLoop;
                    break;
                }
                int sliderId = (i < 4) ? (i + 1) : 5;
                float tx, ty, tw, th;
                getSliderTrack(p, ry, tx, ty, tw, th);
                state.activeSlider = sliderId;
                applySliderValue(state, sliderId, x, tx, tw);
                break;
            }

            // Baris 6: Mob Scanner toggle + Next Monster selector
            float rScan = p.startY + 6 * (p.rowH + p.rowGap);
            float halfW = (p.contentW - 10.0f) * 0.5f;
            if (hitRectPad(x, y, p.contentX, rScan, halfW, p.rowH, rowPad)) {
                state.mobScannerEnabled = !state.mobScannerEnabled;
            } else if (hitRectPad(x, y, p.contentX + halfW + 10.0f, rScan, halfW, p.rowH, rowPad)) {
                int cnt = std::min(state.detectedMobCount, 8);
                if (cnt > 0) {
                    state.selectedMobIdx = (state.selectedMobIdx + 1) % cnt;
                    state.selectedMobSpecies = state.detectedMobSpecies[state.selectedMobIdx];
                } else {
                    state.selectedMobIdx = 0;
                    state.selectedMobSpecies = -1;
                }
            }

            // Baris 7: Dedicated Monster Pull toggle (default OFF; picking ID alone does NOT pull)
            float rPull = p.startY + 7 * (p.rowH + p.rowGap);
            if (hitRectPad(x, y, p.contentX, rPull, p.contentW, p.rowH, rowPad)) {
                state.monsterPullEnabled = !state.monsterPullEnabled;
            }

            // Baris 8: Safe Probe 2-Step toggle / trigger
            float rProbe = p.startY + 8 * (p.rowH + p.rowGap);
            if (hitRectPad(x, y, p.contentX, rProbe, p.contentW, p.rowH, rowPad)) {
                state.mobProbeEnabled = !state.mobProbeEnabled;
                if (state.mobProbeEnabled) {
                    state.mobProbeSeq += 1;
                    char lbl[48]{};
                    formatSelectedMobLabel(state, lbl, sizeof(lbl));
                    std::snprintf(state.mobProbeStatus, sizeof(state.mobProbeStatus),
                                  "Probe ON (%s)", lbl);
                } else {
                    std::snprintf(state.mobProbeStatus, sizeof(state.mobProbeStatus), "Probe OFF");
                }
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
            if (std::fabs(x - g_downX) > dragSlop || std::fabs(y - g_downY) > dragSlop) {
                state.movedDuringDrag = true;
            }
        } else if (state.activeSlider != -1 && state.loggedIn) {
            float rowY = p.startY;
            if (state.activeSlider == 0) rowY = p.startY + 5 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 1) rowY = p.startY + 0 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 2) rowY = p.startY + 1 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 3) rowY = p.startY + 2 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 4) rowY = p.startY + 3 * (p.rowH + p.rowGap);
            else if (state.activeSlider == 5) rowY = p.startY + 5 * (p.rowH + p.rowGap);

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
    if (!vg) return;

    state.keyInput[sizeof(state.keyInput) - 1] = '\0';
    state.authStatus[sizeof(state.authStatus) - 1] = '\0';
    state.warpStatus[sizeof(state.warpStatus) - 1] = '\0';

    if (!std::isfinite(state.menuAlpha)) state.menuAlpha = 0.92f;
    if (!std::isfinite(state.uiScale) || state.uiScale < 0.5f || state.uiScale > 2.0f) state.uiScale = 1.0f;
    if (!std::isfinite(state.movementSpeed)) state.movementSpeed = 1.0f;
    if (!std::isfinite(state.hideBtnX)) state.hideBtnX = 60.0f;
    if (!std::isfinite(state.hideBtnY)) state.hideBtnY = 140.0f;
    if (state.activeTab < 0 || state.activeTab > 3) state.activeTab = 0;

    checkMenuAuthExpiry(state, currentEpochMs());

    float rawBtnW = std::isfinite(state.hideBtnW) ? state.hideBtnW : 124.0f;
    float rawBtnH = std::isfinite(state.hideBtnH) ? state.hideBtnH : 54.0f;
    float btnW = std::max(124.0f, rawBtnW);
    float btnH = std::max(54.0f, rawBtnH);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, state.hideBtnX, state.hideBtnY, btnW, btnH, 6.0f);
    nvgFillColor(vg, nvgRGBA(28, 33, 43, 235));
    nvgFill(vg);
    drawText(vg, font, state.hideBtnX + btnW * 0.5f, state.hideBtnY + btnH * 0.5f + 1.0f,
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
             nvgRGBA(235, 242, 255, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "Enshii Mod");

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

        drawText(vg, font, p.contentX, r1 + p.rowH + 20.0f, 12.5f,
                 nvgRGBA(236, 198, 102, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE,
                 "*Use Item Teleport First/Just Guild Tele");

        drawText(vg, font, p.contentX, r1 + p.rowH + 42.0f, 14.0f,
                 nvgRGBA(185, 198, 218, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, state.warpStatus);
    } else if (state.activeTab == 2) {
        char atkTxt[32], sklTxt[32], alpTxt[32], sclTxt[32];
        std::snprintf(atkTxt, sizeof(atkTxt), "%dx (1-10)", state.multiAttack);
        std::snprintf(sklTxt, sizeof(sklTxt), "%dx (hook max 5)", state.multiSkill);
        std::snprintf(alpTxt, sizeof(alpTxt), "%d%%", static_cast<int>(state.menuAlpha * 100.0f));
        std::snprintf(sclTxt, sizeof(sclTxt), "%.2f", state.uiScale);

        drawSliderRow(vg, p, 0, "Multi Attack", atkTxt, (state.multiAttack - 1) / 9.0f, font);
        drawSliderRow(vg, p, 1, "Multi Skill", sklTxt, (state.multiSkill - 1) / 4.0f, font);
        drawSliderRow(vg, p, 2, "Menu Alpha", alpTxt, (state.menuAlpha - 0.35f) / 0.65f, font);
        char mobTxt[32];
        std::snprintf(mobTxt, sizeof(mobTxt), "%d (1-10)", state.howManyMonsterInBoss);

        drawSliderRow(vg, p, 3, "UI Scale", sclTxt, (state.uiScale - 0.80f) / 0.45f, font);
        drawToggleRow(vg, p, 4, "Boss Loop", state.bossLoop, font);
        drawSliderRow(vg, p, 5, "How Many Monster In Boss", mobTxt, (state.howManyMonsterInBoss - 1) / 9.0f, font);

        float rScan = p.startY + 6 * (p.rowH + p.rowGap);
        float halfW = (p.contentW - 10.0f) * 0.5f;

        nvgBeginPath(vg);
        nvgRoundedRect(vg, p.contentX, rScan, halfW, p.rowH, 6.0f);
        nvgFillColor(vg, state.mobScannerEnabled ? nvgRGBA(24, 158, 92, 235) : nvgRGBA(52, 60, 74, 235));
        nvgFill(vg);
        drawText(vg, font, p.contentX + halfW * 0.5f, rScan + p.rowH * 0.5f + 1.0f, 13.0f,
                 nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE,
                 state.mobScannerEnabled ? "Mob Scan: ON" : "Mob Scan: OFF");

        char pickTxt[64];
        formatSelectedMobLabel(state, pickTxt, sizeof(pickTxt));
        nvgBeginPath(vg);
        nvgRoundedRect(vg, p.contentX + halfW + 10.0f, rScan, halfW, p.rowH, 6.0f);
        nvgFillColor(vg, nvgRGBA(44, 126, 238, 235));
        nvgFill(vg);
        drawText(vg, font, p.contentX + halfW + 10.0f + halfW * 0.5f, rScan + p.rowH * 0.5f + 1.0f, 12.5f,
                 nvgRGBA(255, 255, 255, 255), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, pickTxt);

        float rPull = p.startY + 7 * (p.rowH + p.rowGap);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, p.contentX, rPull, p.contentW, p.rowH, 6.0f);
        nvgFillColor(vg, state.monsterPullEnabled ? nvgRGBA(24, 158, 92, 235) : nvgRGBA(36, 42, 54, 220));
        nvgFill(vg);
        drawText(vg, font, p.contentX + 14.0f, rPull + p.rowH * 0.5f + 1.0f, 14.0f,
                 nvgRGBA(255, 255, 255, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "Monster Pull (Manual)");
        drawText(vg, font, p.contentX + p.contentW - 14.0f, rPull + p.rowH * 0.5f + 1.0f, 13.0f,
                 state.monsterPullEnabled ? nvgRGBA(140, 245, 180, 255) : nvgRGBA(190, 200, 215, 255),
                 NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE, state.monsterPullEnabled ? "ON" : "OFF");

        float rProbe = p.startY + 8 * (p.rowH + p.rowGap);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, p.contentX, rProbe, p.contentW, p.rowH, 6.0f);
        nvgFillColor(vg, state.mobProbeEnabled ? nvgRGBA(214, 142, 34, 240) : nvgRGBA(36, 42, 54, 220));
        nvgFill(vg);
        char probeLbl[96];
        if (state.mobTwoStepValid) {
            std::snprintf(probeLbl, sizeof(probeLbl), "%s | 2Step(%.1f,%.1f)",
                          state.mobProbeStatus, state.mobTwoStepX, state.mobTwoStepZ);
        } else {
            std::snprintf(probeLbl, sizeof(probeLbl), "%s | 2Step(n/a)", state.mobProbeStatus);
        }
        drawText(vg, font, p.contentX + 14.0f, rProbe + p.rowH * 0.5f + 1.0f, 13.0f,
                 nvgRGBA(255, 255, 255, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, probeLbl);
    } else {
        char expTxt[96];
        formatExpiryText(state.authExpiresAtMs, expTxt, sizeof(expTxt));

        drawText(vg, font, p.contentX, p.startY + 12.0f, 15.0f,
                 nvgRGBA(232, 238, 248, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "Target: com.asobimo.iruna_en (arm64-v8a)");
        drawText(vg, font, p.contentX, p.startY + 42.0f, 14.0f,
                 nvgRGBA(175, 189, 210, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, "Renderer: NanoVG GLES3 + DobbyHook");
        drawText(vg, font, p.contentX, p.startY + 72.0f, 14.0f,
                 nvgRGBA(120, 224, 165, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, state.authStatus);
        drawText(vg, font, p.contentX, p.startY + 102.0f, 14.0f,
                 nvgRGBA(236, 198, 102, 255), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, expTxt);
    }
}
