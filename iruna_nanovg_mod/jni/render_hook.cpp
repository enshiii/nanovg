#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>
#include <pthread.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <time.h>
#include <atomic>
#include <cstdint>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <android/log.h>

#include "nanovg.h"
#define NANOVG_GLES3_IMPLEMENTATION
#include "nanovg_gl.h"
#include "menu.h"
#include "font_data.h"
#include "dobby.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "IRUNA_NVG", __VA_ARGS__)

// Fokus utama: 1 = AreaManager.getAreaID (0x28A84D4)
// Opsi cadangan (belum diaktifkan):
// 0 = OFF (aman)
// 2 = PartyOnlyAreaInfo.getAreaID (0x28BAD98)
// 3 = AreaManager.getPartyOnlyAreaRetAreaID (0x28B112C)
// 4 = IslandAreaManager.getAreaID (0x22029BC)
#ifndef READONLY_AREA_PROBE_MODE
#define READONLY_AREA_PROBE_MODE 1
#endif

// 0 = SAFE MODE (log-only, tidak memanggil call_set_warp otomatis)
// 1 = ARMED RE-ENTRY (memanggil call_set_warp ke lastBossAreaId setelah kembali ke retArea)
#ifndef BOSS_LOOP_REENTRY_ENABLED
#define BOSS_LOOP_REENTRY_ENABLED 1
#endif

// 0 = OFF
// 1 = LOG-ONLY warp/change-area audit probes (dari warp_audit.txt)
#ifndef WARP_AUDIT_PROBE_MODE
#define WARP_AUDIT_PROBE_MODE 1
#endif

// 0 = OFF
// 1 = Extra log-only probes for already-declared warp_audit RVAs + flush diagnostics
#ifndef NPC_BUTTON_PROBE_MODE
#define NPC_BUTTON_PROBE_MODE 0
#endif

namespace {
constexpr const char* kTargetLibName = "libil2cpp.so";

constexpr uintptr_t PLAYER_IS_FLY_OFFSET = 0xB4;
constexpr uintptr_t PLAYER_GM_SPEED_OFFSET = 0x258;

constexpr int32_t TARGET_WARP8_AREA_ID = 80000;
constexpr int32_t TARGET_WARP8_X       = 5000;
constexpr int32_t TARGET_WARP8_Z       = 5000;

constexpr int32_t TARGET_WARP9_AREA_ID = 80010;
constexpr int32_t TARGET_WARP9_X       = 5000;
constexpr int32_t TARGET_WARP9_Z       = 5000;

constexpr uint64_t BOSS_LOOP_DELAY_MS        = 1500ULL;
constexpr uint64_t BOSS_LOOP_COOLDOWN_MS     = 2500ULL;
constexpr uint64_t BOSS_LOOP_REENTRY_DELAY_MS = 2000ULL;
constexpr uint64_t TRANSIT_SETTLE_WINDOW_MS   = 2500ULL;
constexpr uint64_t BOSS_LOOP_REENTRY_GAP_MS   = 3000ULL;
constexpr int32_t  BOSS_LOOP_REENTRY_WARP_X  = 5000;
constexpr int32_t  BOSS_LOOP_REENTRY_WARP_Z  = 5000;
constexpr uint64_t REENTRY_SETTLE_AFTER_AREA_MS = 1500ULL;
constexpr uint64_t CHANGE_AREA_INFLIGHT_TTL_MS  = 8000ULL;
constexpr int      BOSS_LOOP_MAX_REENTRY_ATTEMPTS = 0; // 0 = unlimited

// RVA libil2cpp.so (arm64-v8a)
constexpr uintptr_t kRvaPlayerGetInstance         = 0x21B6B58;
constexpr uintptr_t kRvaPlayerMove                = 0x21CD930;
constexpr uintptr_t kRvaSetWarp                   = 0x28D42C4;
constexpr uintptr_t kRvaMonsterToAttack           = 0x208CB84;
constexpr uintptr_t kRvaSkillUse                  = 0x208CBFC;

constexpr uintptr_t kRvaSetItemDelay              = 0x21AC938; // Player$$setItemDelay
constexpr uintptr_t kRvaGetDelayTime              = 0x24950F4; // SkillManager$$getDelayTime
constexpr uintptr_t kRvaCalcDelayTime             = 0x2496068; // SkillManager$$CalcDelayTime
constexpr uintptr_t kRvaCommonCalcSkillDelayTime  = 0x24961C0; // SkillManager$$CommonCalculateSkillDelayTime
constexpr uintptr_t kRvaGetSkillMotion            = 0x24B5150; // SkillManager$$getSkillMotion
constexpr uintptr_t kRvaGetCastTime               = 0x249394C; // SkillManager$$getCastTime
constexpr uintptr_t kRvaPlayerIsCasting           = 0x21B53C4; // Player$$IsCasting
constexpr uintptr_t kRvaPlayerUpdateCasting       = 0x21A1A20; // Player$$UpdateCasting
constexpr uintptr_t kRvaBarMgrGetBarDraw          = 0x231567C; // BarManager$$getbarDraw
constexpr uintptr_t kRvaPlayerResetSkillDelay     = 0x21B44DC; // Player$$ResetSkillDelay
constexpr uintptr_t kRvaPlayerResetSkillCast      = 0x21B4FC4; // Player$$ResetSkillCast

// Probe RVA defeat / map draw (log-only)
constexpr uintptr_t kRvaMonsterDeadPush           = 0x2390514; // FromJNI.NativeMonsterManager$$MonsterDeadPush
constexpr uintptr_t kRvaBattleLogMonsterDead      = 0x231D254; // Graphic.DebugDraw.BattleLogManager$$MonsterDead
constexpr uintptr_t kRvaDebugDrawMonsterDead      = 0x231D234; // Graphic.DebugDraw$$MonsterDead
constexpr uintptr_t kRvaSetExceptionalMapDrawPos  = 0x25214A8; // Connection.ConnectionVar$$SetExceptionalAdjustMapDrawPosition

// Read-only Area ID probes (opsi 2-4 disiapkan untuk uji lanjutan bila perlu)
constexpr uintptr_t kRvaAreaMgrGetAreaID          = 0x28A84D4; // Area.AreaManager$$getAreaID
constexpr uintptr_t kRvaAreaMgrGetPartyRetAreaID  = 0x28B112C; // Area.AreaManager$$getPartyOnlyAreaRetAreaID
constexpr uintptr_t kRvaPartyAreaInfoGetAreaID    = 0x28BAD98; // Area.PartyOnlyAreaInfo$$getAreaID
constexpr uintptr_t kRvaIslandAreaMgrGetAreaID    = 0x22029BC; // Island.IslandAreaManager$$getAreaID

// Probe transisi aktif (log-only)
constexpr uintptr_t kRvaWarpProcess               = 0x28D4898; // ScriptManager$$WarpProcess

// Probe tambahan dari warp_audit.txt (log-only)
constexpr uintptr_t kRvaClientOnlyChangeArea      = 0x210DDF4; // NativeConnection$$clientOnlyChangeArea
constexpr uintptr_t kRvaRecieveChangeArea         = 0x20876C0; // ClientSocket$$RecieveChangeArea
constexpr uintptr_t kRvaRecieveForceChangeArea    = 0x2087DC8; // ClientSocket$$RecieveForceChangeArea
constexpr uintptr_t kRvaClientSocketChangeArea    = 0x208DA84; // ClientSocket$$ChangeArea
constexpr uintptr_t kRvaPlayerMoveWarp            = 0x21B2A94; // Player$$moveWarp
constexpr uintptr_t kRvaPlayerCheckWarp           = 0x21B23C4; // Player$$checkWarp
constexpr uintptr_t kRvaGetWarpBeforePosition     = 0x24B5508; // SkillManager$$getWarpBeforePosition
constexpr uintptr_t kRvaReturnToSavePoint         = 0x28B0C70; // AreaManager$$ReturnToSavePoint
constexpr uintptr_t kRvaAreaMgrGetAreaName        = 0x28B0274; // AreaManager$$getAreaName
constexpr uintptr_t kRvaAreaMgrIsBattleField      = 0x28B0574; // AreaManager$$isBattleField
constexpr uintptr_t kRvaChangeAreaPacketImport    = 0x20B3984; // ChangeAreaPacket$$Import
constexpr uintptr_t kRvaClientOnlyPacketImport    = 0x20B6120; // ClientOnlyChangeAreaPacket$$Import

NVGcontext* g_vg = nullptr;
int g_font = -1;
bool g_inited = false;
MenuState g_menu;

std::atomic<int> g_lastSeenWarpId{-1};
std::atomic<int> g_pendingWarpId{-1};

std::atomic<bool> g_playerIsFly{false};
std::atomic<float> g_playerGmSpeed{1.0f};
std::atomic<bool> g_gmSpeedOverrideEnabled{false};
std::atomic<uintptr_t> g_lastPlayerInstance{0};
std::atomic<uintptr_t> g_lastWarpInstance{0};
std::atomic<uintptr_t> g_lastBossWarpInstance{0};
std::atomic<int32_t> g_lastBossWarpAreaId{-1};
std::atomic<int32_t> g_lastBossWarpX{0};
std::atomic<int32_t> g_lastBossWarpZ{0};
std::atomic<bool> g_hasBossWarpCoords{false};
std::atomic<bool> g_warpJustExecuted{false};

// Captured ClientSocket.ChangeArea data (jalur utama masuk/keluar area boss)
std::atomic<uintptr_t> g_lastClientSocketInst{0};
std::atomic<int32_t>   g_lastChangeAreaId{-1};
std::atomic<int32_t>   g_lastChangeAreaX{0};
std::atomic<int32_t>   g_lastChangeAreaZ{0};
std::atomic<uintptr_t> g_lastBossChangeAreaInst{0};
std::atomic<int32_t>   g_lastBossChangeAreaId{-1};
std::atomic<int32_t>   g_lastBossChangeAreaX{0};
std::atomic<int32_t>   g_lastBossChangeAreaZ{0};
std::atomic<bool>      g_hasBossChangeAreaCoords{false};

// Dedicated store terpisah untuk boss terakhir (pola mirip hook_setWarp)
std::atomic<uintptr_t> g_bossWarpStoreInst{0};
std::atomic<int32_t>   g_bossWarpStoreAreaId{-1};
std::atomic<int32_t>   g_bossWarpStoreX{0};
std::atomic<int32_t>   g_bossWarpStoreZ{0};
std::atomic<bool>      g_bossWarpStoreValid{false};
std::atomic<bool>      g_bossWarpDirectQueued{false};
std::atomic<uint64_t>  g_bossWarpDirectExecuteAtMs{0};
std::atomic<int>       g_bossWarpDirectCount{0};
std::atomic<uint64_t>  g_bossWarpDirectLastMs{0};

struct ChangeAreaRecord {
    uintptr_t inst;
    int32_t areaId;
    int32_t x;
    int32_t z;
};
constexpr int kChangeAreaHistCap = 8;
ChangeAreaRecord g_caHist[kChangeAreaHistCap]{};
std::atomic<int> g_caHistIdx{0};

static void store_last_boss_warp_from_change_area(uintptr_t inst, int32_t areaId, int32_t x, int32_t z, const char* source) {
    uintptr_t warpInst = g_lastWarpInstance.load(std::memory_order_acquire);
    if (warpInst == 0) warpInst = inst;
    if (areaId <= 0 || warpInst == 0) return;
    g_bossWarpStoreInst.store(warpInst, std::memory_order_release);
    g_bossWarpStoreAreaId.store(areaId, std::memory_order_release);
    g_bossWarpStoreX.store(x, std::memory_order_release);
    g_bossWarpStoreZ.store(z, std::memory_order_release);
    g_bossWarpStoreValid.store(true, std::memory_order_release);
    LOGI("BossWarpStore updated (%s) areaID=%d (%d,%d) warpInst=0x%llx",
         source, areaId, x, z, static_cast<unsigned long long>(warpInst));
}

std::atomic<int32_t> g_lastAreaMgrId{-1};
std::atomic<int32_t> g_lastEntryAreaId{-1};
std::atomic<int32_t> g_lastBossAreaId{-1};
std::atomic<int32_t> g_candidateTransitAreaId{-1};
std::atomic<uint64_t> g_candidateTransitSinceMs{0};
std::atomic<int32_t> g_lastTransitAreaId{-1};
std::atomic<int32_t> g_lastReturnAreaId{-1};
std::atomic<bool> g_inExitTransition{false};
std::atomic<bool> g_exitedViaTransit{false};
std::atomic<bool> g_bossLoopReadyToReenter{false};
std::atomic<int32_t> g_lastPartyRetAreaId{-1};
std::atomic<int32_t> g_lastPartyInfoAreaId{-1};
std::atomic<int32_t> g_lastIslandAreaId{-1};

std::atomic<int> g_monsterAttackRepeat{1};
std::atomic<int> g_skillUseRepeat{1};

std::atomic<bool> g_bossLoopEnabled{false};
std::atomic<bool> g_bossDeadPending{false};
std::atomic<bool> g_waitReturnLatch{false};
std::atomic<bool> g_reentryPending{false};
std::atomic<uint64_t> g_bossLoopTriggerTimeMs{0};
std::atomic<uint64_t> g_bossLoopCooldownUntilMs{0};
std::atomic<uint64_t> g_reentryExecuteAtMs{0};
std::atomic<uint64_t> g_lastReentrySentMs{0};
std::atomic<int32_t> g_lastReentryTargetArea{0};
std::atomic<int> g_bossDefeatCount{0};
std::atomic<int> g_reentryCount{0};
std::atomic<bool> g_changeAreaInFlight{false};
std::atomic<uint64_t> g_changeAreaInFlightSinceMs{0};
std::atomic<uint64_t> g_lastAreaChangeMs{0};
std::atomic<int32_t> g_pendingReentryAreaId{-1};
std::atomic<bool> g_bossLoopDisableAfterCrashGuard{false};
std::atomic<bool> g_workerChangeAreaQueued{false};
std::atomic<int32_t> g_workerChangeAreaId{-1};
std::atomic<int32_t> g_workerChangeAreaX{0};
std::atomic<int32_t> g_workerChangeAreaZ{0};

bool g_prevWalkthrough = false;
float g_prevMoveSpeed = -1.0f;
int g_prevMultiAttack = -1;
int g_prevMultiSkill = -1;
bool g_prevBossLoop = false;

using eglSwapBuffers_fn = EGLBoolean (*)(EGLDisplay, EGLSurface);
eglSwapBuffers_fn orig_eglSwapBuffers = nullptr;

void* (*orig_Player_get_Instance)() = nullptr;
void (*orig_Player_Move)(void* instance) = nullptr;
void (*orig_setWarp)(void* instance, int areaID, int warpX, int warpZ) = nullptr;
void (*orig_MonsterToAttack)(void* instance, int monsterID, int skillID) = nullptr;
void (*orig_SkillUse)(void* instance, int16_t skillID, int8_t skillLv, int32_t targetUUID, int8_t targetKind) = nullptr;

void (*orig_setItemDelay)(void* instance, int type) = nullptr;
float (*orig_getDelayTime)(void* instance) = nullptr;
float (*orig_CalcDelayTime)(void* instance) = nullptr;
float (*orig_CommonCalcSkillDelayTime)(void* instance) = nullptr;
int (*orig_getSkillMotion)(void* instance, int skillID) = nullptr;
int (*orig_getCastTime)(void* instance, void* skill, int useSspd) = nullptr;
bool (*orig_Player_IsCasting)(void* instance) = nullptr;
void (*orig_Player_UpdateCasting)(void* instance) = nullptr;
int (*orig_BarMgr_getbarDraw)(void* instance) = nullptr;
void (*orig_Player_ResetSkillDelay)(void* instance) = nullptr;
void (*orig_Player_ResetSkillCast)(void* instance) = nullptr;

void (*orig_MonsterDeadPush)(void* instance) = nullptr;
void (*orig_BattleLogMonsterDead)(void* instance) = nullptr;
void (*orig_DebugDrawMonsterDead)(void* instance) = nullptr;
void (*orig_SetExceptionalMapDrawPos)(void* instance, int32_t areaID) = nullptr;

int32_t (*orig_AreaMgr_getAreaID)(void* instance) = nullptr;
int32_t (*orig_PartyAreaInfo_getAreaID)(void* instance) = nullptr;
int32_t (*orig_AreaMgr_getPartyRetAreaID)(void* instance) = nullptr;
int32_t (*orig_IslandAreaMgr_getAreaID)(void* instance) = nullptr;

void (*orig_WarpProcess)(void* instance) = nullptr;

// Original pointers untuk probe warp_audit.txt
void (*orig_ClientOnlyChangeArea)(void* instance, int32_t areaID, int32_t x, int32_t z) = nullptr;
void (*orig_RecieveChangeArea)(void* instance, void* packet) = nullptr;
void (*orig_RecieveForceChangeArea)(void* instance, void* packet) = nullptr;
void (*orig_ClientSocketChangeArea)(void* instance, int32_t areaID, int32_t x, int32_t z) = nullptr;
void (*orig_PlayerMoveWarp)(void* instance) = nullptr;
void (*orig_ReturnToSavePoint)(void* instance) = nullptr;
void (*orig_ChangeAreaPacketImport)(void* instance, void* stream) = nullptr;
void (*orig_ClientOnlyChangeAreaPacketImport)(void* instance, void* stream) = nullptr;
bool (*orig_PlayerCheckWarp)(void* instance) = nullptr;
void* (*orig_GetWarpBeforePosition)(void* instance) = nullptr;
void* (*orig_AreaMgr_getAreaName)(void* instance) = nullptr;
bool (*orig_AreaMgr_isBattleField)(void* instance) = nullptr;

uint64_t nowMonotonicMs() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
           static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

bool isLibraryLoaded(const char* name) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (std::fgets(line, sizeof(line), fp)) {
        if (std::strstr(line, name)) {
            found = true;
            break;
        }
    }
    std::fclose(fp);
    return found;
}

uintptr_t getLibBase(const char* name) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return 0;
    char line[512];
    uintptr_t base = 0;
    while (std::fgets(line, sizeof(line), fp)) {
        if (std::strstr(line, name)) {
            base = static_cast<uintptr_t>(std::strtoull(line, nullptr, 16));
            break;
        }
    }
    std::fclose(fp);
    return base;
}

bool is_valid_ptr(void* instance, uintptr_t& outAddr) {
#if defined(__aarch64__)
    if (instance == nullptr) return false;
    uintptr_t addr = reinterpret_cast<uintptr_t>(instance);
    if (addr < 0x10000ULL || addr >= 0x0000800000000000ULL || (addr & 0x7ULL) != 0) {
        return false;
    }
    outAddr = addr;
    return true;
#else
    (void)instance;
    (void)outAddr;
    return false;
#endif
}

bool apply_player_is_fly(void* instance, bool enable) {
    uintptr_t addr = 0;
    if (!is_valid_ptr(instance, addr)) return false;
    auto* isFlyPtr = reinterpret_cast<uint8_t*>(addr + PLAYER_IS_FLY_OFFSET);
    *isFlyPtr = enable ? 1 : 0;
    return true;
}

bool apply_player_gm_speed(void* instance, float speed) {
    uintptr_t addr = 0;
    if (!is_valid_ptr(instance, addr)) return false;
    auto* gmSpeedPtr = reinterpret_cast<float*>(addr + PLAYER_GM_SPEED_OFFSET);
    *gmSpeedPtr = speed;
    return true;
}

void* resolve_player_instance() {
#if defined(__aarch64__)
    if (orig_Player_get_Instance != nullptr) {
        void* player = orig_Player_get_Instance();
        uintptr_t addr = 0;
        if (is_valid_ptr(player, addr)) {
            g_lastPlayerInstance.store(addr, std::memory_order_release);
            return player;
        }
    }
    uintptr_t lastInst = g_lastPlayerInstance.load(std::memory_order_acquire);
    if (lastInst >= 0x10000ULL) {
        return reinterpret_cast<void*>(lastInst);
    }
#endif
    return nullptr;
}

void sync_player_fields(void* instance) {
    uintptr_t addr = 0;
    if (!is_valid_ptr(instance, addr)) return;
    uintptr_t prevPlayer = g_lastPlayerInstance.exchange(addr, std::memory_order_acq_rel);

    bool wasWarp = g_warpJustExecuted.exchange(false, std::memory_order_acq_rel);
    if (prevPlayer != addr && prevPlayer != 0) {
        static uint64_t lastSyncLogMs = 0;
        uint64_t nowSync = nowMonotonicMs();
        if ((nowSync - lastSyncLogMs) >= 1500ULL) {
            lastSyncLogMs = nowSync;
            LOGI("Player sync post-warp/change warp=%d prev=0x%llx cur=0x%llx",
                 wasWarp ? 1 : 0,
                 static_cast<unsigned long long>(prevPlayer),
                 static_cast<unsigned long long>(addr));
        }
    }

    if (g_playerIsFly.load(std::memory_order_acquire)) {
        apply_player_is_fly(instance, true);
    }
    if (g_gmSpeedOverrideEnabled.load(std::memory_order_acquire)) {
        apply_player_gm_speed(instance, g_playerGmSpeed.load(std::memory_order_acquire));
    }
}

void* hook_Player_get_Instance() {
    if (orig_Player_get_Instance != nullptr) {
        void* player = orig_Player_get_Instance();
        uintptr_t addr = 0;
        if (is_valid_ptr(player, addr)) {
            g_lastPlayerInstance.store(addr, std::memory_order_release);
        }
        return player;
    }
    return nullptr;
}

void hook_Player_Move(void* instance) {
    sync_player_fields(instance);
    if (orig_Player_Move != nullptr) {
        orig_Player_Move(instance);
    }
}

void hook_setWarp(void* instance, int areaID, int warpX, int warpZ) {
    uintptr_t addr = 0;
    bool valid = is_valid_ptr(instance, addr);
    if (valid) {
        g_lastWarpInstance.store(addr, std::memory_order_release);
    }
    int32_t bossArea = g_lastBossAreaId.load(std::memory_order_acquire);
    bool isBossWarp = (bossArea > 0 && areaID == bossArea);
    if (valid && isBossWarp) {
        g_lastBossWarpInstance.store(addr, std::memory_order_release);
        g_lastBossWarpAreaId.store(areaID, std::memory_order_release);
        g_lastBossWarpX.store(warpX, std::memory_order_release);
        g_lastBossWarpZ.store(warpZ, std::memory_order_release);
        g_hasBossWarpCoords.store(true, std::memory_order_release);

        g_bossWarpStoreInst.store(addr, std::memory_order_release);
        g_bossWarpStoreAreaId.store(areaID, std::memory_order_release);
        g_bossWarpStoreX.store(warpX, std::memory_order_release);
        g_bossWarpStoreZ.store(warpZ, std::memory_order_release);
        g_bossWarpStoreValid.store(true, std::memory_order_release);
    }
    LOGI("hook_setWarp valid=%d bossMatch=%d inst=0x%llx areaID=%d (%d,%d) bossArea=%d",
         valid ? 1 : 0, isBossWarp ? 1 : 0,
         static_cast<unsigned long long>(addr), areaID, warpX, warpZ, bossArea);
    if (orig_setWarp != nullptr) {
        orig_setWarp(instance, areaID, warpX, warpZ);
    }
}

bool call_set_warp(int32_t areaID, int32_t warpX, int32_t warpZ) {
#if defined(__aarch64__)
    if (orig_setWarp == nullptr) {
        LOGI("setWarp skipped: orig_setWarp is null");
        return false;
    }
    int32_t bossArea = g_lastBossAreaId.load(std::memory_order_acquire);
    uintptr_t warpInst = 0;
    if (bossArea > 0 && areaID == bossArea) {
        warpInst = g_lastBossWarpInstance.load(std::memory_order_acquire);
        if (warpInst == 0 && g_bossWarpStoreValid.load(std::memory_order_acquire) &&
            g_bossWarpStoreAreaId.load(std::memory_order_acquire) == areaID) {
            warpInst = g_bossWarpStoreInst.load(std::memory_order_acquire);
        }
        if (warpInst == 0) {
            LOGI("setWarp skipped: no captured boss warp instance for areaID=%d", areaID);
            return false;
        }
    } else {
        warpInst = g_lastWarpInstance.load(std::memory_order_acquire);
    }

    uintptr_t validAddr = 0;
    void* rawInst = reinterpret_cast<void*>(warpInst);
    if (!is_valid_ptr(rawInst, validAddr)) {
        LOGI("setWarp skipped: invalid instance=0x%llx areaID=%d",
             static_cast<unsigned long long>(warpInst), areaID);
        return false;
    }
    g_warpJustExecuted.store(true, std::memory_order_release);
    orig_setWarp(rawInst, areaID, warpX, warpZ);
    LOGI("setWarp called inst=0x%llx areaID=%d warpX=%d warpZ=%d",
         static_cast<unsigned long long>(validAddr),
         areaID, warpX, warpZ);
    return true;
#else
    (void)areaID;
    (void)warpX;
    (void)warpZ;
    return false;
#endif
}

bool call_client_socket_change_area(int32_t areaID, int32_t warpX, int32_t warpZ) {
#if defined(__aarch64__)
    if (orig_ClientSocketChangeArea == nullptr) {
        LOGI("ChangeArea skipped: orig_ClientSocketChangeArea is null");
        return false;
    }
    uint64_t now = nowMonotonicMs();
    if (g_changeAreaInFlight.load(std::memory_order_acquire)) {
        uint64_t since = g_changeAreaInFlightSinceMs.load(std::memory_order_acquire);
        if (since > 0 && (now - since) < CHANGE_AREA_INFLIGHT_TTL_MS) {
            LOGI("ChangeArea skipped: already in-flight areaID=%d", areaID);
            return false;
        }
    }
    int32_t bossArea = g_lastBossAreaId.load(std::memory_order_acquire);
    uintptr_t bossSockInst = g_lastBossChangeAreaInst.load(std::memory_order_acquire);
    uintptr_t lastSockInst = g_lastClientSocketInst.load(std::memory_order_acquire);
    uintptr_t sockInst = (bossArea > 0 && areaID == bossArea) ? bossSockInst : 0;
    if (sockInst == 0) {
        sockInst = lastSockInst;
    }
    uintptr_t validAddr = 0;
    void* rawInst = reinterpret_cast<void*>(sockInst);
    if (!is_valid_ptr(rawInst, validAddr)) {
        LOGI("ChangeArea skipped: invalid ClientSocket instance=0x%llx areaID=%d",
             static_cast<unsigned long long>(sockInst), areaID);
        return false;
    }
    uintptr_t innerTcpPtr = *reinterpret_cast<uintptr_t*>(validAddr + 0x10);
    uintptr_t playerAddr = 0;
    void* playerInst = resolve_player_instance();
    bool playerValid = is_valid_ptr(playerInst, playerAddr);
    LOGI("PRE_SEND_AUDIT areaID=%d (%d,%d) curArea=%d bossArea=%d sock=0x%llx bossSock=0x%llx lastSock=0x%llx [+0x10]=0x%llx player=0x%llx(v=%d)",
         areaID, warpX, warpZ,
         g_lastAreaMgrId.load(std::memory_order_acquire),
         bossArea,
         static_cast<unsigned long long>(validAddr),
         static_cast<unsigned long long>(bossSockInst),
         static_cast<unsigned long long>(lastSockInst),
         static_cast<unsigned long long>(innerTcpPtr),
         static_cast<unsigned long long>(playerAddr),
         playerValid ? 1 : 0);
    g_changeAreaInFlight.store(true, std::memory_order_release);
    g_changeAreaInFlightSinceMs.store(now, std::memory_order_release);
    g_pendingReentryAreaId.store(areaID, std::memory_order_release);
    g_warpJustExecuted.store(true, std::memory_order_release);
    orig_ClientSocketChangeArea(rawInst, areaID, warpX, warpZ);
    LOGI("ClientSocket.ChangeArea called inst=0x%llx areaID=%d (%d,%d)",
         static_cast<unsigned long long>(validAddr), areaID, warpX, warpZ);
    return true;
#else
    (void)areaID;
    (void)warpX;
    (void)warpZ;
    return false;
#endif
}

int32_t hook_AreaMgr_getAreaID(void* instance) {
    int32_t areaId = orig_AreaMgr_getAreaID ? orig_AreaMgr_getAreaID(instance) : -1;
    int32_t prev = g_lastAreaMgrId.exchange(areaId, std::memory_order_acq_rel);
    if (areaId != prev) {
        uint64_t now = nowMonotonicMs();
        g_lastAreaChangeMs.store(now, std::memory_order_release);
        int32_t pendingArea = g_pendingReentryAreaId.load(std::memory_order_acquire);
        if (pendingArea > 0 && areaId == pendingArea) {
            g_changeAreaInFlight.store(false, std::memory_order_release);
            g_pendingReentryAreaId.store(-1, std::memory_order_release);
            g_bossWarpDirectQueued.store(false, std::memory_order_release);
        }
        int32_t bossArea = g_lastBossAreaId.load(std::memory_order_acquire);
        int32_t candTransit = g_candidateTransitAreaId.load(std::memory_order_acquire);
        bool inExit = g_inExitTransition.load(std::memory_order_acquire);

        // Pelacakan transit dinamis (tanpa hardcode ID transit tertentu)
        if (bossArea > 0 && prev == bossArea && areaId > 0 && areaId != bossArea) {
            g_candidateTransitAreaId.store(areaId, std::memory_order_release);
            g_candidateTransitSinceMs.store(now, std::memory_order_release);
            g_inExitTransition.store(true, std::memory_order_release);
            g_exitedViaTransit.store(true, std::memory_order_release);
        } else if (bossArea > 0 && inExit && candTransit > 0 && prev == candTransit &&
                   areaId > 0 && areaId != bossArea && areaId != candTransit) {
            g_lastTransitAreaId.store(candTransit, std::memory_order_release);
            g_lastReturnAreaId.store(areaId, std::memory_order_release);
            g_candidateTransitAreaId.store(-1, std::memory_order_release);
            g_inExitTransition.store(false, std::memory_order_release);
            g_exitedViaTransit.store(false, std::memory_order_release);
        }

        // Catat area asal sebelum masuk ke area boss (bukan boss & bukan kandidat transit aktif)
        int32_t curCand = g_candidateTransitAreaId.load(std::memory_order_acquire);
        if (areaId > 0 && areaId != curCand && (bossArea <= 0 || areaId != bossArea) &&
            !g_inExitTransition.load(std::memory_order_acquire)) {
            g_lastEntryAreaId.store(areaId, std::memory_order_release);
        }

        bool defeated = g_bossDefeatCount.load(std::memory_order_acquire) > 0;
        bool loopOn = g_bossLoopEnabled.load(std::memory_order_acquire);
        bool exitedTransit = g_exitedViaTransit.load(std::memory_order_acquire);
        bool stillInExit = g_inExitTransition.load(std::memory_order_acquire);

        if (loopOn && defeated && bossArea > 0 && areaId > 0 && areaId != bossArea &&
            !stillInExit && !exitedTransit) {
            if (g_lastReturnAreaId.load(std::memory_order_acquire) <= 0) {
                g_lastReturnAreaId.store(areaId, std::memory_order_release);
            }
            g_bossLoopReadyToReenter.store(true, std::memory_order_release);
            g_waitReturnLatch.store(false, std::memory_order_release);
            g_reentryExecuteAtMs.store(now + BOSS_LOOP_REENTRY_DELAY_MS, std::memory_order_release);
            g_reentryPending.store(true, std::memory_order_release);
            LOGI("BossLoop normal map reached area=%d (boss=%d) -> re-entry queued in %llu ms",
                 areaId, bossArea, static_cast<unsigned long long>(BOSS_LOOP_REENTRY_DELAY_MS));
        }

        LOGI("AREA_PROBE AreaManager.getAreaID inst=%p %d -> %d (entry=%d boss=%d candT=%d transit=%d ret=%d inExit=%d)",
             instance, prev, areaId,
             g_lastEntryAreaId.load(std::memory_order_acquire),
             bossArea,
             g_candidateTransitAreaId.load(std::memory_order_acquire),
             g_lastTransitAreaId.load(std::memory_order_acquire),
             g_lastReturnAreaId.load(std::memory_order_acquire),
             stillInExit ? 1 : 0);
    }
    return areaId;
}

int32_t hook_PartyAreaInfo_getAreaID(void* instance) {
    int32_t areaId = orig_PartyAreaInfo_getAreaID ? orig_PartyAreaInfo_getAreaID(instance) : -1;
    int32_t prev = g_lastPartyInfoAreaId.exchange(areaId, std::memory_order_acq_rel);
    if (areaId != prev) {
        LOGI("AREA_PROBE PartyOnlyAreaInfo.getAreaID inst=%p %d -> %d", instance, prev, areaId);
    }
    return areaId;
}

int32_t hook_AreaMgr_getPartyRetAreaID(void* instance) {
    int32_t areaId = orig_AreaMgr_getPartyRetAreaID ? orig_AreaMgr_getPartyRetAreaID(instance) : -1;
    int32_t prev = g_lastPartyRetAreaId.exchange(areaId, std::memory_order_acq_rel);
    if (areaId != prev) {
        LOGI("AREA_PROBE AreaManager.getPartyOnlyAreaRetAreaID inst=%p %d -> %d", instance, prev, areaId);
    }
    return areaId;
}

int32_t hook_IslandAreaMgr_getAreaID(void* instance) {
    int32_t areaId = orig_IslandAreaMgr_getAreaID ? orig_IslandAreaMgr_getAreaID(instance) : -1;
    int32_t prev = g_lastIslandAreaId.exchange(areaId, std::memory_order_acq_rel);
    if (areaId != prev) {
        LOGI("AREA_PROBE IslandAreaManager.getAreaID inst=%p %d -> %d", instance, prev, areaId);
    }
    return areaId;
}

void hook_WarpProcess(void* instance) {
    LOGI("PROBE WarpProcess inst=%p areaMgr=%d",
         instance, g_lastAreaMgrId.load(std::memory_order_acquire));
    if (orig_WarpProcess) orig_WarpProcess(instance);
}

#if WARP_AUDIT_PROBE_MODE == 1
static inline bool read_pkt_i32(void* pkt, uintptr_t offset, int32_t& outVal) {
    uintptr_t addr = 0;
    if (!is_valid_ptr(pkt, addr)) return false;
    outVal = *reinterpret_cast<const int32_t*>(addr + offset);
    return true;
}

static void log_change_area_packet_fields(const char* tag, void* pkt) {
    uintptr_t addr = 0;
    if (!is_valid_ptr(pkt, addr)) {
        LOGI("WARP_AUDIT %s pkt=%p (invalid/null)", tag, pkt);
        return;
    }
    int32_t w0 = 0, w1 = 0, w2 = 0, w3 = 0, w4 = 0, w5 = 0;
    read_pkt_i32(pkt, 0x10, w0);
    read_pkt_i32(pkt, 0x14, w1);
    read_pkt_i32(pkt, 0x18, w2);
    read_pkt_i32(pkt, 0x1C, w3);
    read_pkt_i32(pkt, 0x20, w4);
    read_pkt_i32(pkt, 0x24, w5);
    LOGI("WARP_AUDIT %s pkt=0x%llx [+0x10..+0x24]=%d,%d,%d,%d,%d,%d",
         tag, static_cast<unsigned long long>(addr), w0, w1, w2, w3, w4, w5);
}

void hook_ClientOnlyChangeArea(void* instance, int32_t areaID, int32_t x, int32_t z) {
    LOGI("WARP_AUDIT NativeConnection.clientOnlyChangeArea inst=%p areaID=%d (%d,%d) curArea=%d",
         instance, areaID, x, z, g_lastAreaMgrId.load(std::memory_order_acquire));
    if (orig_ClientOnlyChangeArea) orig_ClientOnlyChangeArea(instance, areaID, x, z);
}

void hook_RecieveChangeArea(void* instance, void* packet) {
    LOGI("WARP_AUDIT ClientSocket.RecieveChangeArea inst=%p pkt=%p curArea=%d",
         instance, packet, g_lastAreaMgrId.load(std::memory_order_acquire));
    log_change_area_packet_fields("RecieveChangeArea", packet);
    if (orig_RecieveChangeArea) orig_RecieveChangeArea(instance, packet);
}

void hook_RecieveForceChangeArea(void* instance, void* packet) {
    LOGI("WARP_AUDIT ClientSocket.RecieveForceChangeArea inst=%p pkt=%p curArea=%d",
         instance, packet, g_lastAreaMgrId.load(std::memory_order_acquire));
    log_change_area_packet_fields("RecieveForceChangeArea", packet);
    if (orig_RecieveForceChangeArea) orig_RecieveForceChangeArea(instance, packet);
}

void hook_ClientSocketChangeArea(void* instance, int32_t areaID, int32_t x, int32_t z) {
    uintptr_t addr = 0;
    bool valid = is_valid_ptr(instance, addr);
    int32_t curArea = g_lastAreaMgrId.load(std::memory_order_acquire);
    int32_t bossArea = g_lastBossAreaId.load(std::memory_order_acquire);
    if (valid) {
        g_lastClientSocketInst.store(addr, std::memory_order_release);
        g_lastChangeAreaId.store(areaID, std::memory_order_release);
        g_lastChangeAreaX.store(x, std::memory_order_release);
        g_lastChangeAreaZ.store(z, std::memory_order_release);
        int idx = g_caHistIdx.fetch_add(1, std::memory_order_acq_rel);
        g_caHist[idx % kChangeAreaHistCap] = ChangeAreaRecord{addr, areaID, x, z};
    }
    bool isBossEntry = (bossArea > 0 && areaID == bossArea) ||
                       (areaID > 0 && areaID == g_lastChangeAreaId.load(std::memory_order_acquire) &&
                        curArea > 0 && curArea != areaID && bossArea <= 0);
    (void)isBossEntry;
    if (valid && bossArea > 0 && areaID == bossArea) {
        g_lastBossChangeAreaInst.store(addr, std::memory_order_release);
        g_lastBossChangeAreaId.store(areaID, std::memory_order_release);
        g_lastBossChangeAreaX.store(x, std::memory_order_release);
        g_lastBossChangeAreaZ.store(z, std::memory_order_release);
        g_hasBossChangeAreaCoords.store(true, std::memory_order_release);
        store_last_boss_warp_from_change_area(addr, areaID, x, z, "ChangeArea");
    }
    LOGI("WARP_AUDIT ClientSocket.ChangeArea valid=%d bossMatch=%d inst=0x%llx areaID=%d (%d,%d) curArea=%d",
         valid ? 1 : 0, (bossArea > 0 && areaID == bossArea) ? 1 : 0,
         static_cast<unsigned long long>(addr), areaID, x, z, curArea);
    if (orig_ClientSocketChangeArea) orig_ClientSocketChangeArea(instance, areaID, x, z);
}

void hook_PlayerMoveWarp(void* instance) {
    LOGI("WARP_AUDIT Player.moveWarp inst=%p curArea=%d",
         instance, g_lastAreaMgrId.load(std::memory_order_acquire));
    if (orig_PlayerMoveWarp) orig_PlayerMoveWarp(instance);
}

void hook_ReturnToSavePoint(void* instance) {
    LOGI("WARP_AUDIT AreaManager.ReturnToSavePoint inst=%p curArea=%d",
         instance, g_lastAreaMgrId.load(std::memory_order_acquire));
    if (orig_ReturnToSavePoint) orig_ReturnToSavePoint(instance);
}

void hook_ChangeAreaPacketImport(void* instance, void* stream) {
    if (orig_ChangeAreaPacketImport) orig_ChangeAreaPacketImport(instance, stream);
    log_change_area_packet_fields("ChangeAreaPacket.Import", instance);
}

void hook_ClientOnlyChangeAreaPacketImport(void* instance, void* stream) {
    if (orig_ClientOnlyChangeAreaPacketImport) orig_ClientOnlyChangeAreaPacketImport(instance, stream);
    log_change_area_packet_fields("ClientOnlyChangeAreaPacket.Import", instance);
}


#endif

void hook_MonsterDeadPush(void* instance) {
    LOGI("PROBE MonsterDeadPush inst=%p", instance);
    if (orig_MonsterDeadPush) orig_MonsterDeadPush(instance);
}

void hook_BattleLogMonsterDead(void* instance) {
    int32_t curArea = g_lastAreaMgrId.load(std::memory_order_acquire);
    LOGI("PROBE BattleLogManager.MonsterDead inst=%p areaMgr=%d", instance, curArea);
    if (orig_BattleLogMonsterDead) orig_BattleLogMonsterDead(instance);
    if (!g_bossLoopEnabled.load(std::memory_order_acquire)) return;
    if (curArea > 0) {
        g_lastBossAreaId.store(curArea, std::memory_order_release);
        int count = g_bossDefeatCount.fetch_add(1, std::memory_order_acq_rel) + 1;
        g_waitReturnLatch.store(true, std::memory_order_release);
        g_bossDeadPending.store(true, std::memory_order_release);
        uint64_t now = nowMonotonicMs();
        g_bossLoopTriggerTimeMs.store(now + BOSS_LOOP_DELAY_MS, std::memory_order_release);
        LOGI("BossLoop BattleLog defeat=#%d area=%d -> waiting normal map return", count, curArea);
    }
}

void hook_DebugDrawMonsterDead(void* instance) {
    if (orig_DebugDrawMonsterDead) orig_DebugDrawMonsterDead(instance);
    if (!g_bossLoopEnabled.load(std::memory_order_acquire)) return;

    int count = g_bossDefeatCount.fetch_add(1, std::memory_order_acq_rel) + 1;
    int32_t curArea = g_lastAreaMgrId.load(std::memory_order_acquire);
    if (curArea > 0) {
        g_lastBossAreaId.store(curArea, std::memory_order_release);
        // Jika masuk boss lewat ClientSocket.ChangeArea (tanpa setWarp), simpan datanya
        if (g_lastChangeAreaId.load(std::memory_order_acquire) == curArea) {
            uintptr_t lastSock = g_lastClientSocketInst.load(std::memory_order_acquire);
            if (lastSock != 0) {
                g_lastBossChangeAreaInst.store(lastSock, std::memory_order_release);
                g_lastBossChangeAreaId.store(curArea, std::memory_order_release);
                g_lastBossChangeAreaX.store(g_lastChangeAreaX.load(std::memory_order_acquire), std::memory_order_release);
                g_lastBossChangeAreaZ.store(g_lastChangeAreaZ.load(std::memory_order_acquire), std::memory_order_release);
                g_hasBossChangeAreaCoords.store(true, std::memory_order_release);
            }
        }
    }
    LOGI("PROBE DebugDraw.MonsterDead #%d inst=%p areaMgr=%d lastBossArea=%d",
         count, instance, curArea, g_lastBossAreaId.load(std::memory_order_acquire));
    uint64_t now = nowMonotonicMs();
    if (now < g_bossLoopCooldownUntilMs.load(std::memory_order_acquire)) return;

    if (curArea > 0) {
        int32_t sx = g_hasBossChangeAreaCoords.load(std::memory_order_acquire)
                         ? g_lastBossChangeAreaX.load(std::memory_order_acquire)
                         : g_lastChangeAreaX.load(std::memory_order_acquire);
        int32_t sz = g_hasBossChangeAreaCoords.load(std::memory_order_acquire)
                         ? g_lastBossChangeAreaZ.load(std::memory_order_acquire)
                         : g_lastChangeAreaZ.load(std::memory_order_acquire);
        int curIdx = g_caHistIdx.load(std::memory_order_acquire);
        uintptr_t histInst = g_lastClientSocketInst.load(std::memory_order_acquire);
        for (int back = 1; back <= kChangeAreaHistCap; ++back) {
            ChangeAreaRecord rec = g_caHist[(curIdx - back + kChangeAreaHistCap * 4) % kChangeAreaHistCap];
            if (rec.areaId == curArea && rec.inst != 0) {
                histInst = rec.inst;
                sx = rec.x;
                sz = rec.z;
                break;
            }
        }
        store_last_boss_warp_from_change_area(histInst, curArea, sx, sz, "MonsterDead");
    }

    bool expected = false;
    if (g_bossDeadPending.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        g_bossLoopTriggerTimeMs.store(now + BOSS_LOOP_DELAY_MS, std::memory_order_release);
        g_bossLoopCooldownUntilMs.store(now + BOSS_LOOP_COOLDOWN_MS, std::memory_order_release);
        g_waitReturnLatch.store(true, std::memory_order_release);
        g_bossLoopReadyToReenter.store(false, std::memory_order_release);
        g_reentryPending.store(false, std::memory_order_release);
        g_bossWarpDirectQueued.store(false, std::memory_order_release);
        LOGI("BossLoop defeat=#%d in boss area=%d -> latch armed, waiting normal map return before warp",
             count, curArea);
    }
}

void hook_SetExceptionalMapDrawPos(void* instance, int32_t areaID) {
    LOGI("PROBE SetExceptionalAdjustMapDrawPosition inst=%p areaID=%d", instance, areaID);
    if (orig_SetExceptionalMapDrawPos) orig_SetExceptionalMapDrawPos(instance, areaID);
}

void hook_MonsterToAttack(void* instance, int monsterID, int skillID) {
    static thread_local bool inCall = false;
    if (orig_MonsterToAttack == nullptr) return;
    if (inCall) {
        orig_MonsterToAttack(instance, monsterID, skillID);
        return;
    }
    int repeatCount = g_monsterAttackRepeat.load(std::memory_order_acquire);
    if (repeatCount < 1) repeatCount = 1;
    if (repeatCount > 100) repeatCount = 100;

    inCall = true;
    for (int i = 0; i < repeatCount; ++i) {
        orig_MonsterToAttack(instance, monsterID, skillID);
    }
    inCall = false;
}

void hook_SkillUse(void* instance, int16_t skillID, int8_t skillLv, int32_t targetUUID, int8_t targetKind) {
    static thread_local bool inCall = false;
    if (orig_SkillUse == nullptr) return;
    if (inCall) {
        orig_SkillUse(instance, skillID, skillLv, targetUUID, targetKind);
        return;
    }
    int repeatCount = g_skillUseRepeat.load(std::memory_order_acquire);
    if (repeatCount < 1) repeatCount = 1;
    if (repeatCount > 5) repeatCount = 5;

    inCall = true;
    for (int i = 0; i < repeatCount; ++i) {
        orig_SkillUse(instance, skillID, skillLv, targetUUID, targetKind);
    }
    inCall = false;
}

void hook_setItemDelay(void* instance, int type) {
    if (g_menu.itemDelay) {
        return;
    }
    if (orig_setItemDelay != nullptr) {
        orig_setItemDelay(instance, type);
    }
}

float hook_getDelayTime(void* instance) {
    static std::atomic<uint64_t> delayLogs{0};
    static std::atomic<bool> prevMotionState{false};
    bool curMotion = g_menu.noSkillMotion;
    bool prevMotion = prevMotionState.exchange(curMotion, std::memory_order_acq_rel);
    float origVal = (orig_getDelayTime != nullptr) ? orig_getDelayTime(instance) : 0.0f;
    if (g_menu.skillDelay) {
        uint64_t n = delayLogs.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n <= 15 || curMotion != prevMotion || origVal > 0.0f) {
            if (n <= 40) {
                LOGI("DELAY_AUDIT getDelayTime #%llu inst=%p orig=%.3f -> 0.0f motion=%d",
                     static_cast<unsigned long long>(n), instance, origVal, curMotion ? 1 : 0);
            }
        }
        return 0.0f;
    }
    return origVal;
}

float hook_CalcDelayTime(void* instance) {
    static std::atomic<int> hitLogs{0};
    float origVal = (orig_CalcDelayTime != nullptr) ? orig_CalcDelayTime(instance) : 0.0f;
    if (g_menu.skillDelay) {
        int n = hitLogs.fetch_add(1, std::memory_order_relaxed);
        if (n < 12) {
            LOGI("DELAY_AUDIT CalcDelayTime #%d inst=%p orig=%.3f -> 0.0f motion=%d",
                 n + 1, instance, origVal, g_menu.noSkillMotion ? 1 : 0);
        }
        return 0.0f;
    }
    return origVal;
}

float hook_CommonCalcSkillDelayTime(void* instance) {
    static std::atomic<int> hitLogs{0};
    float origVal = (orig_CommonCalcSkillDelayTime != nullptr) ? orig_CommonCalcSkillDelayTime(instance) : 0.0f;
    if (g_menu.skillDelay) {
        int n = hitLogs.fetch_add(1, std::memory_order_relaxed);
        if (n < 12) {
            LOGI("DELAY_AUDIT CommonCalcSkillDelayTime #%d inst=%p orig=%.3f -> 0.0f motion=%d",
                 n + 1, instance, origVal, g_menu.noSkillMotion ? 1 : 0);
        }
        return 0.0f;
    }
    return origVal;
}

int hook_getSkillMotion(void* instance, int skillID) {
    static std::atomic<int> motionLogs{0};
    int origVal = (orig_getSkillMotion != nullptr) ? orig_getSkillMotion(instance, skillID) : 0;
    if (g_menu.noSkillMotion) {
        int n = motionLogs.fetch_add(1, std::memory_order_relaxed);
        if (n < 12) {
            LOGI("MOTION_AUDIT getSkillMotion inst=%p skillID=%d orig=%d -> 0 skillDelay=%d",
                 instance, skillID, origVal, g_menu.skillDelay ? 1 : 0);
        }
        return 0;
    }
    return origVal;
}

int hook_getCastTime(void* instance, void* skill, int useSspd) {
    static std::atomic<uint64_t> callSeq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    uint64_t seq = callSeq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();

    uintptr_t skillAddr = 0;
    int32_t sId = -1, sLv = -1, sState = -1;
    if (is_valid_ptr(skill, skillAddr)) {
        sId = *reinterpret_cast<const int32_t*>(skillAddr + 0x10);
        sLv = *reinterpret_cast<const int32_t*>(skillAddr + 0x14);
        sState = *reinterpret_cast<const int32_t*>(skillAddr + 0x18);
    }

    int origVal = 0;
    bool hadOrig = (orig_getCastTime != nullptr);
    if (hadOrig) {
        origVal = orig_getCastTime(instance, skill, useSspd);
    }

    bool active = g_menu.noCastTime;
    int outVal = (active && origVal > 0) ? 0 : origVal;

    uint64_t prevLog = lastLogMs.load(std::memory_order_relaxed);
    if (seq <= 25 || (now - prevLog) >= 250ULL || (active && origVal > 0 && (now - prevLog) >= 100ULL)) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_AUDIT seq=%llu t=%llu noCast=%d origOk=%d inst=%p skill=%p(0x%llx) sFields=[%d,%d,%d] sspd=%d orig=%d -> %d area=%d",
             static_cast<unsigned long long>(seq),
             static_cast<unsigned long long>(now),
             active ? 1 : 0,
             hadOrig ? 1 : 0,
             instance,
             skill,
             static_cast<unsigned long long>(skillAddr),
             sId, sLv, sState,
             useSspd,
             origVal,
             outVal,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    return outVal;
}

bool hook_Player_IsCasting(void* instance) {
    static std::atomic<uint64_t> seq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    bool val = orig_Player_IsCasting ? orig_Player_IsCasting(instance) : false;
    uint64_t n = seq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    uint64_t prev = lastLogMs.load(std::memory_order_relaxed);
    if (n <= 12 || (now - prev) >= 400ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_UI_AUDIT Player.IsCasting seq=%llu inst=%p -> %d noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance, val ? 1 : 0,
             g_menu.noCastTime ? 1 : 0,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    return val;
}

void hook_Player_UpdateCasting(void* instance) {
    static std::atomic<uint64_t> seq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    uint64_t n = seq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    uint64_t prev = lastLogMs.load(std::memory_order_relaxed);
    if (n <= 12 || (now - prev) >= 500ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_UI_AUDIT Player.UpdateCasting seq=%llu inst=%p noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance,
             g_menu.noCastTime ? 1 : 0,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    if (orig_Player_UpdateCasting) orig_Player_UpdateCasting(instance);
}

int hook_BarMgr_getbarDraw(void* instance) {
    static std::atomic<uint64_t> seq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    static std::atomic<int> lastVal{-999999};
    int val = orig_BarMgr_getbarDraw ? orig_BarMgr_getbarDraw(instance) : 0;
    int prevVal = lastVal.exchange(val, std::memory_order_acq_rel);
    uint64_t n = seq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    uint64_t prev = lastLogMs.load(std::memory_order_relaxed);
    if (n <= 12 || val != prevVal || (now - prev) >= 600ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_UI_AUDIT BarManager.getbarDraw seq=%llu inst=%p val=%d (prev=%d) area=%d",
             static_cast<unsigned long long>(n), instance, val, prevVal,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    return val;
}

void hook_Player_ResetSkillDelay(void* instance) {
    static std::atomic<uint64_t> seq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    uint64_t n = seq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    if (n <= 15 || (now - lastLogMs.load(std::memory_order_relaxed)) >= 400ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_RESET_AUDIT Player.ResetSkillDelay seq=%llu inst=%p skillDelay=%d noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance,
             g_menu.skillDelay ? 1 : 0, g_menu.noCastTime ? 1 : 0,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    if (orig_Player_ResetSkillDelay) orig_Player_ResetSkillDelay(instance);
}

void hook_Player_ResetSkillCast(void* instance) {
    static std::atomic<uint64_t> seq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    uint64_t n = seq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    if (n <= 15 || (now - lastLogMs.load(std::memory_order_relaxed)) >= 400ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_RESET_AUDIT Player.ResetSkillCast seq=%llu inst=%p skillDelay=%d noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance,
             g_menu.skillDelay ? 1 : 0, g_menu.noCastTime ? 1 : 0,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    if (orig_Player_ResetSkillCast) orig_Player_ResetSkillCast(instance);
}

void syncWarpRequestFromMenu() {
    int currentWarp = g_menu.lastWarpId;
    int prevSeen = g_lastSeenWarpId.load(std::memory_order_acquire);
    if (currentWarp != -1 && currentWarp != prevSeen) {
        g_lastSeenWarpId.store(currentWarp, std::memory_order_release);
        g_pendingWarpId.store(currentWarp, std::memory_order_release);
    }
}

void enqueue_client_socket_change_area(int32_t areaID, int32_t warpX, int32_t warpZ);
void flushQueuedChangeAreaOnMainThread();

constexpr const char* kConfigPath =
    "/storage/emulated/0/Android/data/com.asobimo.iruna_en/files/enshii_mod.cfg";

inline int clamp_int_cfg(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float clamp_float_cfg(float v, float lo, float hi) {
    if (!(v == v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}

void ensure_parent_dirs(const char* path) {
    if (!path) return;
    char buf[512];
    std::snprintf(buf, sizeof(buf), "%s", path);
    for (char* p = buf + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buf, 0775);
            *p = '/';
        }
    }
}

bool saveMenuConfig(const MenuState& m, const char* path = kConfigPath) {
    ensure_parent_dirs(path);
    FILE* fp = std::fopen(path, "w");
    if (!fp) {
        LOGI("CFG save gagal buka %s", path);
        return false;
    }
    std::fprintf(fp, "skillDelay=%d\n", m.skillDelay ? 1 : 0);
    std::fprintf(fp, "itemDelay=%d\n", m.itemDelay ? 1 : 0);
    std::fprintf(fp, "noCastTime=%d\n", m.noCastTime ? 1 : 0);
    std::fprintf(fp, "walkthrough=%d\n", m.walkthrough ? 1 : 0);
    std::fprintf(fp, "noSkillMotion=%d\n", m.noSkillMotion ? 1 : 0);
    std::fprintf(fp, "movementSpeed=%.2f\n", m.movementSpeed);
    std::fprintf(fp, "multiAttack=%d\n", m.multiAttack);
    std::fprintf(fp, "multiSkill=%d\n", m.multiSkill);
    std::fprintf(fp, "bossLoop=%d\n", m.bossLoop ? 1 : 0);
    std::fprintf(fp, "menuAlpha=%.2f\n", m.menuAlpha);
    std::fprintf(fp, "uiScale=%.2f\n", m.uiScale);
    std::fprintf(fp, "panelX=%.1f\n", m.panelX);
    std::fprintf(fp, "panelY=%.1f\n", m.panelY);
    std::fprintf(fp, "selectedWarp=%d\n", m.selectedWarp);
    std::fclose(fp);
    LOGI("CFG tersimpan ke %s", path);
    return true;
}

bool loadMenuConfig(MenuState& m, const char* path = kConfigPath) {
    FILE* fp = std::fopen(path, "r");
    if (!fp) {
        LOGI("CFG tidak ditemukan di %s (pakai default)", path);
        return false;
    }
    char line[256];
    while (std::fgets(line, sizeof(line), fp)) {
        char key[64];
        char val[128];
        if (std::sscanf(line, " %63[^=]=%127s", key, val) != 2) continue;

        int iv = std::atoi(val);
        if (std::strcmp(key, "skillDelay") == 0) m.skillDelay = (iv != 0);
        else if (std::strcmp(key, "itemDelay") == 0) m.itemDelay = (iv != 0);
        else if (std::strcmp(key, "noCastTime") == 0) m.noCastTime = (iv != 0);
        else if (std::strcmp(key, "walkthrough") == 0) m.walkthrough = (iv != 0);
        else if (std::strcmp(key, "noSkillMotion") == 0) m.noSkillMotion = (iv != 0);
        else if (std::strcmp(key, "movementSpeed") == 0)
            m.movementSpeed = clamp_float_cfg(std::strtof(val, nullptr), 1.0f, 10.0f);
        else if (std::strcmp(key, "multiAttack") == 0)
            m.multiAttack = clamp_int_cfg(iv, 1, 100);
        else if (std::strcmp(key, "multiSkill") == 0)
            m.multiSkill = clamp_int_cfg(iv, 1, 5);
        else if (std::strcmp(key, "bossLoop") == 0) m.bossLoop = (iv != 0);
        else if (std::strcmp(key, "menuAlpha") == 0)
            m.menuAlpha = clamp_float_cfg(std::strtof(val, nullptr), 0.35f, 1.0f);
        else if (std::strcmp(key, "uiScale") == 0)
            m.uiScale = clamp_float_cfg(std::strtof(val, nullptr), 0.80f, 1.25f);
        else if (std::strcmp(key, "panelX") == 0)
            m.panelX = clamp_float_cfg(std::strtof(val, nullptr), -200.0f, 2400.0f);
        else if (std::strcmp(key, "panelY") == 0)
            m.panelY = clamp_float_cfg(std::strtof(val, nullptr), -200.0f, 1600.0f);
        else if (std::strcmp(key, "selectedWarp") == 0)
            m.selectedWarp = clamp_int_cfg(iv, 0, 1);
    }
    std::fclose(fp);
    LOGI("CFG dimuat dari %s", path);
    return true;
}

#if defined(__aarch64__)
struct Arm64NopPatch {
    uintptr_t rva;
    uintptr_t addr = 0;
    uint32_t origInsn = 0;
    bool captured = false;
    bool applied = false;
};

static Arm64NopPatch g_nopGetDelay{kRvaGetDelayTime};
static Arm64NopPatch g_nopCalcDelay{kRvaCalcDelayTime};
static Arm64NopPatch g_nopCommonDelay{kRvaCommonCalcSkillDelayTime};

static bool set_arm64_nop_patch(Arm64NopPatch& p, bool enable) {
    uintptr_t base = getLibBase(kTargetLibName);
    if (base == 0) return false;
    p.addr = base + p.rva;

    long pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize <= 0) pageSize = 4096;
    uintptr_t pageStart = p.addr & ~(static_cast<uintptr_t>(pageSize) - 1);
    size_t mapLen = static_cast<size_t>(pageSize);

    if (mprotect(reinterpret_cast<void*>(pageStart), mapLen,
                 PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGI("NOP_PATCH mprotect RWX failed rva=0x%llx err=%d",
             static_cast<unsigned long long>(p.rva), errno);
        return false;
    }

    auto* insnPtr = reinterpret_cast<uint32_t*>(p.addr);
    if (!p.captured) {
        p.origInsn = *insnPtr;
        p.captured = true;
    }

    if (enable && !p.applied) {
        *insnPtr = 0xD503201Fu; // ARM64 NOP
        __builtin___clear_cache(reinterpret_cast<char*>(pageStart),
                              reinterpret_cast<char*>(pageStart + mapLen));
        p.applied = true;
        LOGI("NOP_PATCH ON rva=0x%llx addr=0x%llx orig=0x%08x",
             static_cast<unsigned long long>(p.rva),
             static_cast<unsigned long long>(p.addr),
             p.origInsn);
    } else if (!enable && p.applied) {
        *insnPtr = p.origInsn;
        __builtin___clear_cache(reinterpret_cast<char*>(pageStart),
                              reinterpret_cast<char*>(pageStart + mapLen));
        p.applied = false;
        LOGI("NOP_PATCH OFF rva=0x%llx addr=0x%llx restored=0x%08x",
             static_cast<unsigned long long>(p.rva),
             static_cast<unsigned long long>(p.addr),
             p.origInsn);
    }

    mprotect(reinterpret_cast<void*>(pageStart), mapLen, PROT_READ | PROT_EXEC);
    return true;
}

static void syncSkillDelayNopToggle(bool enable) {
    static bool initialized = false;
    static bool prevEnable = false;
    if (!initialized || prevEnable != enable) {
        initialized = true;
        prevEnable = enable;
        // Isolasi: hanya NOP SkillManager$$getDelayTime (0x24950F4) sesuai pola libtool
        set_arm64_nop_patch(g_nopGetDelay, enable);
        LOGI("NOP_PATCH isolated to getDelayTime (0x%llx) enable=%d",
             static_cast<unsigned long long>(kRvaGetDelayTime), enable ? 1 : 0);
    }
}
#endif

void syncMenuStateToGame() {
#if defined(__aarch64__)
    syncSkillDelayNopToggle(g_menu.skillDelay);
#endif
    if (g_menu.walkthrough != g_prevWalkthrough) {
        g_prevWalkthrough = g_menu.walkthrough;
        g_playerIsFly.store(g_menu.walkthrough, std::memory_order_release);
        void* player = resolve_player_instance();
        if (player != nullptr) apply_player_is_fly(player, g_menu.walkthrough);
    }
    if (g_menu.movementSpeed != g_prevMoveSpeed) {
        g_prevMoveSpeed = g_menu.movementSpeed;
        g_playerGmSpeed.store(g_menu.movementSpeed, std::memory_order_release);
        g_gmSpeedOverrideEnabled.store(g_menu.movementSpeed > 1.0f, std::memory_order_release);
        void* player = resolve_player_instance();
        if (player != nullptr) apply_player_gm_speed(player, g_menu.movementSpeed);
    }
    if (g_menu.multiAttack != g_prevMultiAttack) {
        g_prevMultiAttack = g_menu.multiAttack;
        int v = g_menu.multiAttack < 1 ? 1 : (g_menu.multiAttack > 100 ? 100 : g_menu.multiAttack);
        g_monsterAttackRepeat.store(v, std::memory_order_release);
    }
    static bool prevNoSkillMotion = false;
    if (g_menu.noSkillMotion != prevNoSkillMotion) {
        prevNoSkillMotion = g_menu.noSkillMotion;
        LOGI("MENU noSkillMotion=%d skillDelay=%d noCast=%d",
             g_menu.noSkillMotion ? 1 : 0,
             g_menu.skillDelay ? 1 : 0,
             g_menu.noCastTime ? 1 : 0);
    }
    if (g_menu.multiSkill != g_prevMultiSkill) {
        g_prevMultiSkill = g_menu.multiSkill;
        int v = g_menu.multiSkill < 1 ? 1 : (g_menu.multiSkill > 5 ? 5 : g_menu.multiSkill);
        g_skillUseRepeat.store(v, std::memory_order_release);
    }
    if (g_menu.bossLoop != g_prevBossLoop) {
        g_prevBossLoop = g_menu.bossLoop;
        g_bossLoopEnabled.store(g_menu.bossLoop, std::memory_order_release);
        if (!g_menu.bossLoop) {
            g_bossDeadPending.store(false, std::memory_order_release);
            g_waitReturnLatch.store(false, std::memory_order_release);
            g_reentryPending.store(false, std::memory_order_release);
            g_inExitTransition.store(false, std::memory_order_release);
            g_candidateTransitAreaId.store(-1, std::memory_order_release);
            g_exitedViaTransit.store(false, std::memory_order_release);
            g_bossLoopReadyToReenter.store(false, std::memory_order_release);
            g_bossDefeatCount.store(0, std::memory_order_release);
            g_reentryCount.store(0, std::memory_order_release);
            g_changeAreaInFlight.store(false, std::memory_order_release);
            g_pendingReentryAreaId.store(-1, std::memory_order_release);
        }
        LOGI("BossLoop %s (reentry_cfg=%d, mode=%d)",
             g_menu.bossLoop ? "ON" : "OFF",
             BOSS_LOOP_REENTRY_ENABLED,
             READONLY_AREA_PROBE_MODE);
    }

    if (g_menu.requestSaveConfig) {
        g_menu.requestSaveConfig = false;
        bool ok = saveMenuConfig(g_menu);
        std::snprintf(g_menu.configStatus, sizeof(g_menu.configStatus),
                      ok ? "CFG Saved" : "CFG Save Failed");
    }
    if (g_menu.requestLoadConfig) {
        g_menu.requestLoadConfig = false;
        bool ok = loadMenuConfig(g_menu);
        g_prevWalkthrough = !g_menu.walkthrough;
        g_prevMoveSpeed = -1.0f;
        g_prevMultiAttack = -1;
        g_prevMultiSkill = -1;
        g_prevBossLoop = !g_menu.bossLoop;
        std::snprintf(g_menu.configStatus, sizeof(g_menu.configStatus),
                      ok ? "CFG Loaded" : "CFG Not Found");
    }

    static uint64_t lastCfgSaveMs = 0;
    uint64_t nowCfg = nowMonotonicMs();
    if (lastCfgSaveMs == 0) {
        lastCfgSaveMs = nowCfg;
    } else if ((nowCfg - lastCfgSaveMs) >= 15000ULL) {
        lastCfgSaveMs = nowCfg;
        saveMenuConfig(g_menu);
    }

    int warpId = g_pendingWarpId.exchange(-1, std::memory_order_acq_rel);
    if (warpId == 0) {
        call_set_warp(TARGET_WARP8_AREA_ID, TARGET_WARP8_X, TARGET_WARP8_Z);
    } else if (warpId == 1) {
        call_set_warp(TARGET_WARP9_AREA_ID, TARGET_WARP9_X, TARGET_WARP9_Z);
    }

    if (g_bossLoopEnabled.load(std::memory_order_acquire) &&
        g_bossWarpDirectQueued.load(std::memory_order_acquire)) {
        uint64_t now = nowMonotonicMs();
        if (now >= g_bossWarpDirectExecuteAtMs.load(std::memory_order_acquire)) {
            g_bossWarpDirectQueued.store(false, std::memory_order_release);
            uint64_t lastDirect = g_bossWarpDirectLastMs.load(std::memory_order_acquire);
            if (g_bossWarpStoreValid.load(std::memory_order_acquire) &&
                (lastDirect == 0 || (now - lastDirect) >= BOSS_LOOP_REENTRY_GAP_MS)) {
                int32_t areaId = g_bossWarpStoreAreaId.load(std::memory_order_acquire);
                int32_t wx = g_bossWarpStoreX.load(std::memory_order_acquire);
                int32_t wz = g_bossWarpStoreZ.load(std::memory_order_acquire);
                uintptr_t wInst = g_bossWarpStoreInst.load(std::memory_order_acquire);
                uintptr_t validAddr = 0;
                if (areaId > 0 && is_valid_ptr(reinterpret_cast<void*>(wInst), validAddr) && orig_setWarp != nullptr) {
                    g_bossWarpDirectLastMs.store(now, std::memory_order_release);
                    int dCount = g_bossWarpDirectCount.fetch_add(1, std::memory_order_acq_rel) + 1;
                    g_warpJustExecuted.store(true, std::memory_order_release);
                    orig_setWarp(reinterpret_cast<void*>(validAddr), areaId, wx, wz);
                    LOGI("BossWarpStore direct setWarp #%d inst=0x%llx areaID=%d (%d,%d)",
                         dCount, static_cast<unsigned long long>(validAddr), areaId, wx, wz);
                }
            }
        }
    }

    if (g_bossLoopEnabled.load(std::memory_order_acquire) &&
        g_bossDeadPending.load(std::memory_order_acquire)) {
        uint64_t now = nowMonotonicMs();
        uint64_t triggerAt = g_bossLoopTriggerTimeMs.load(std::memory_order_acquire);
        if (now >= triggerAt) {
            int32_t curArea = g_lastAreaMgrId.load(std::memory_order_acquire);
            int32_t bossArea = g_lastBossAreaId.load(std::memory_order_acquire);
            int32_t retArea = g_lastReturnAreaId.load(std::memory_order_acquire);
            int32_t candTransit = g_candidateTransitAreaId.load(std::memory_order_acquire);
            uint64_t candSince = g_candidateTransitSinceMs.load(std::memory_order_acquire);
            bool inExit = g_inExitTransition.load(std::memory_order_acquire);

            // Fallback untuk boss tanpa transit lanjutan setelah melewati window settle
            if (inExit && candTransit > 0 && curArea == candTransit &&
                candSince > 0 && (now - candSince) >= TRANSIT_SETTLE_WINDOW_MS) {
                g_lastReturnAreaId.store(candTransit, std::memory_order_release);
                retArea = candTransit;
                g_candidateTransitAreaId.store(-1, std::memory_order_release);
                g_inExitTransition.store(false, std::memory_order_release);
                g_exitedViaTransit.store(false, std::memory_order_release);
                g_bossLoopReadyToReenter.store(true, std::memory_order_release);
                inExit = false;
                LOGI("BossLoop no-transit fallback settled area=%d", curArea);
            }

            bool ready = g_bossLoopReadyToReenter.load(std::memory_order_acquire) &&
                         (curArea > 0) && (curArea != bossArea) && !inExit;
            g_bossDeadPending.store(false, std::memory_order_release);
            if (ready) {
                g_bossLoopReadyToReenter.store(false, std::memory_order_release);
                g_waitReturnLatch.store(false, std::memory_order_release);
                if (bossArea > 0 && (retArea <= 0 || curArea == retArea)) {
                    g_reentryExecuteAtMs.store(now + BOSS_LOOP_REENTRY_DELAY_MS, std::memory_order_release);
                    g_reentryPending.store(true, std::memory_order_release);
                    LOGI("BossLoop re-entry queued targetBoss=%d areaMgr=%d delay=%llu ms",
                         bossArea, curArea, static_cast<unsigned long long>(BOSS_LOOP_REENTRY_DELAY_MS));
                }
            } else if (bossArea > 0) {
                g_waitReturnLatch.store(true, std::memory_order_release);
                LOGI("BossLoop latch armed waiting return from transit cur=%d candT=%d boss=%d ret=%d",
                     curArea, candTransit, bossArea, retArea);
            }
            LOGI("BossLoop skip auto-warp (safe mode) ready=%d latch=%d inExit=%d areaMgr=%d entry=%d lastBossArea=%d retArea=%d",
                 ready ? 1 : 0,
                 g_waitReturnLatch.load(std::memory_order_acquire) ? 1 : 0,
                 inExit ? 1 : 0, curArea,
                 g_lastEntryAreaId.load(std::memory_order_acquire),
                 bossArea, retArea);
        }
    }

    if (g_bossLoopEnabled.load(std::memory_order_acquire) &&
        g_reentryPending.load(std::memory_order_acquire)) {
        uint64_t now = nowMonotonicMs();
        uint64_t lastAreaChange = g_lastAreaChangeMs.load(std::memory_order_acquire);
        bool settleOk = (lastAreaChange == 0) || ((now - lastAreaChange) >= REENTRY_SETTLE_AFTER_AREA_MS);
        if (now >= g_reentryExecuteAtMs.load(std::memory_order_acquire) && settleOk) {
            g_reentryPending.store(false, std::memory_order_release);
            int32_t curArea = g_lastAreaMgrId.load(std::memory_order_acquire);
            int32_t bossArea = g_lastBossAreaId.load(std::memory_order_acquire);
            int32_t retArea = g_lastReturnAreaId.load(std::memory_order_acquire);
            int32_t candTransit = g_candidateTransitAreaId.load(std::memory_order_acquire);
            bool inExit = g_inExitTransition.load(std::memory_order_acquire);
            int32_t targetBoss = bossArea;
            if (targetBoss <= 0 && g_bossWarpStoreValid.load(std::memory_order_acquire)) {
                targetBoss = g_bossWarpStoreAreaId.load(std::memory_order_acquire);
            }
            bool areaOk = (targetBoss > 0) && (curArea > 0) && (curArea != targetBoss) &&
                          !inExit && (curArea != candTransit) && (retArea <= 0 || curArea == retArea);
            if (bossArea <= 0 && targetBoss > 0) {
                bossArea = targetBoss;
            }
            bool hasBossChangeArea = g_hasBossChangeAreaCoords.load(std::memory_order_acquire) &&
                                     (g_lastBossChangeAreaId.load(std::memory_order_acquire) == bossArea);
            uintptr_t bossSockInst = g_lastBossChangeAreaInst.load(std::memory_order_acquire);
            int32_t warpX = hasBossChangeArea ? g_lastBossChangeAreaX.load(std::memory_order_acquire) : BOSS_LOOP_REENTRY_WARP_X;
            int32_t warpZ = hasBossChangeArea ? g_lastBossChangeAreaZ.load(std::memory_order_acquire) : BOSS_LOOP_REENTRY_WARP_Z;
#if BOSS_LOOP_REENTRY_ENABLED == 1
            uint64_t lastSent = g_lastReentrySentMs.load(std::memory_order_acquire);
            int32_t lastTarget = g_lastReentryTargetArea.load(std::memory_order_acquire);
            bool gapOk = (lastSent == 0) || (lastTarget != bossArea) || ((now - lastSent) >= BOSS_LOOP_REENTRY_GAP_MS);
            bool notInFlight = !g_changeAreaInFlight.load(std::memory_order_acquire);
            int curReentryCount = g_reentryCount.load(std::memory_order_acquire);
            bool underLimit = (BOSS_LOOP_MAX_REENTRY_ATTEMPTS <= 0) || (curReentryCount < BOSS_LOOP_MAX_REENTRY_ATTEMPTS);
            if (!hasBossChangeArea && g_bossWarpStoreValid.load(std::memory_order_acquire) &&
                g_bossWarpStoreAreaId.load(std::memory_order_acquire) == bossArea) {
                warpX = g_bossWarpStoreX.load(std::memory_order_acquire);
                warpZ = g_bossWarpStoreZ.load(std::memory_order_acquire);
                hasBossChangeArea = true;
            }
            bool storeMatchesBoss = g_bossWarpStoreValid.load(std::memory_order_acquire) &&
                                    (g_bossWarpStoreAreaId.load(std::memory_order_acquire) == bossArea);
            if (areaOk && gapOk && notInFlight && underLimit && (hasBossChangeArea || storeMatchesBoss)) {
                g_lastReentrySentMs.store(now, std::memory_order_release);
                g_lastReentryTargetArea.store(bossArea, std::memory_order_release);
                int rCount = g_reentryCount.fetch_add(1, std::memory_order_acq_rel) + 1;
                uintptr_t swInst = g_bossWarpStoreInst.load(std::memory_order_acquire);
                uintptr_t validWarpAddr = 0;
                bool canSetWarp = storeMatchesBoss && orig_setWarp != nullptr &&
                                  is_valid_ptr(reinterpret_cast<void*>(swInst), validWarpAddr);
                if (canSetWarp) {
                    int32_t sx = g_bossWarpStoreX.load(std::memory_order_acquire);
                    int32_t sz = g_bossWarpStoreZ.load(std::memory_order_acquire);
                    g_changeAreaInFlight.store(true, std::memory_order_release);
                    g_changeAreaInFlightSinceMs.store(now, std::memory_order_release);
                    g_pendingReentryAreaId.store(bossArea, std::memory_order_release);
                    g_warpJustExecuted.store(true, std::memory_order_release);
                    orig_setWarp(reinterpret_cast<void*>(validWarpAddr), bossArea, sx, sz);
                    LOGI("BossLoop RE-ENTRY #%d setWarp areaID=%d (%d,%d) inst=0x%llx from=%d",
                         rCount, bossArea, sx, sz, static_cast<unsigned long long>(validWarpAddr), curArea);
                } else {
                    LOGI("BossLoop RE-ENTRY skipped: setWarp unavailable or BossWarpStore invalid (store=%d inst=0x%llx)",
                         storeMatchesBoss ? 1 : 0, static_cast<unsigned long long>(swInst));
                }
            } else {
                LOGI("BossLoop RE-ENTRY aborted areaOk=%d gapOk=%d inflight=%d underLimit=%d(%d/%d) hasBossCA=%d inst=0x%llx cur=%d boss=%d ret=%d",
                     areaOk ? 1 : 0, gapOk ? 1 : 0, notInFlight ? 0 : 1,
                     underLimit ? 1 : 0, curReentryCount, BOSS_LOOP_MAX_REENTRY_ATTEMPTS,
                     hasBossChangeArea ? 1 : 0,
                     static_cast<unsigned long long>(bossSockInst), curArea, bossArea, retArea);
            }
#else
            LOGI("BossLoop RE-ENTRY dry-run (SAFE) areaOk=%d hasBossCA=%d inst=0x%llx ca=(%d,%d) cur=%d boss=%d ret=%d",
                 areaOk ? 1 : 0, hasBossChangeArea ? 1 : 0,
                 static_cast<unsigned long long>(bossSockInst), warpX, warpZ,
                 curArea, bossArea, retArea);
#endif
        }
    }
}

void ensureInit() {
    if (g_inited) return;
    g_vg = nvgCreateGLES3(NVG_ANTIALIAS | NVG_STENCIL_STROKES);
    if (!g_vg) {
        LOGI("nvgCreateGLES3 gagal");
        return;
    }
    if (kUiFontTtfLen > 16) {
        g_font = nvgCreateFontMem(g_vg, "ui",
                                  const_cast<unsigned char*>(kUiFontTtf),
                                  static_cast<int>(kUiFontTtfLen), 0);
        LOGI("nvgCreateFontMem handle=%d len=%u", g_font, kUiFontTtfLen);
    }
    initDefaultMenu(g_menu);
    loadMenuConfig(g_menu);
    g_prevWalkthrough = !g_menu.walkthrough;
    g_prevMoveSpeed = -1.0f;
    g_prevMultiAttack = -1;
    g_prevMultiSkill = -1;
    g_prevBossLoop = !g_menu.bossLoop;
    g_inited = true;
}

EGLBoolean hooked_eglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    if (eglGetCurrentContext() != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE) {
        EGLSurface drawSurf = eglGetCurrentSurface(EGL_DRAW);
        if (drawSurf == EGL_NO_SURFACE || drawSurf != surface) {
            return orig_eglSwapBuffers ? orig_eglSwapBuffers(dpy, surface) : EGL_FALSE;
        }

        EGLint w = 0, h = 0;
        eglQuerySurface(dpy, surface, EGL_WIDTH, &w);
        eglQuerySurface(dpy, surface, EGL_HEIGHT, &h);

        if (w > 100 && h > 100) {
            ensureInit();
            syncMenuStateToGame();
            flushQueuedChangeAreaOnMainThread();

            if (g_vg) {
                GLint prevViewport[4] = {0};
                GLint prevScissor[4] = {0};
                GLint prevProgram = 0;
                GLint prevArrayBuf = 0;
                GLint prevElemBuf = 0;
                GLint prevUnpackBuf = 0;
                GLint prevVao = 0;
                GLint prevActiveTex = 0;
                GLint prevTex2D = 0;
                GLint prevUnpackAlign = 4;
                GLint prevRowLen = 0, prevSkipRows = 0, prevSkipPixels = 0;
                GLint prevDrawFbo = 0, prevReadFbo = 0;
                GLint prevBlendSrcRgb = 0, prevBlendDstRgb = 0;
                GLint prevBlendSrcAlpha = 0, prevBlendDstAlpha = 0;
                GLint prevBlendEqRgb = 0, prevBlendEqAlpha = 0;
                GLint prevAttribEnabled[8] = {0};
                GLboolean prevColorMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};

                glGetIntegerv(GL_VIEWPORT, prevViewport);
                glGetIntegerv(GL_SCISSOR_BOX, prevScissor);
                glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
                glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuf);
                glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prevElemBuf);
                glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &prevUnpackBuf);
                glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
                glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex2D);
                glGetIntegerv(GL_UNPACK_ALIGNMENT, &prevUnpackAlign);
                glGetIntegerv(GL_UNPACK_ROW_LENGTH, &prevRowLen);
                glGetIntegerv(GL_UNPACK_SKIP_ROWS, &prevSkipRows);
                glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &prevSkipPixels);
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDrawFbo);
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFbo);
                glGetIntegerv(GL_BLEND_SRC_RGB, &prevBlendSrcRgb);
                glGetIntegerv(GL_BLEND_DST_RGB, &prevBlendDstRgb);
                glGetIntegerv(GL_BLEND_SRC_ALPHA, &prevBlendSrcAlpha);
                glGetIntegerv(GL_BLEND_DST_ALPHA, &prevBlendDstAlpha);
                glGetIntegerv(GL_BLEND_EQUATION_RGB, &prevBlendEqRgb);
                glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prevBlendEqAlpha);
                glGetBooleanv(GL_COLOR_WRITEMASK, prevColorMask);
                for (int i = 0; i < 8; ++i) {
                    glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &prevAttribEnabled[i]);
                }

                GLboolean blendOn = glIsEnabled(GL_BLEND);
                GLboolean scissorOn = glIsEnabled(GL_SCISSOR_TEST);
                GLboolean depthOn = glIsEnabled(GL_DEPTH_TEST);
                GLboolean cullOn = glIsEnabled(GL_CULL_FACE);
                GLboolean stencilOn = glIsEnabled(GL_STENCIL_TEST);

                glDisable(GL_DEPTH_TEST);
                glDisable(GL_CULL_FACE);
                glDisable(GL_SCISSOR_TEST);
                glEnable(GL_BLEND);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glViewport(0, 0, w, h);

                nvgBeginFrame(g_vg, static_cast<float>(w), static_cast<float>(h), 1.0f);
                renderMenu(g_vg, g_menu, static_cast<float>(w), static_cast<float>(h), g_font);
                nvgEndFrame(g_vg);

                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDrawFbo);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, prevReadFbo);
                glBindVertexArray(prevVao);
                glBindBuffer(GL_ARRAY_BUFFER, prevArrayBuf);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, prevElemBuf);
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, prevUnpackBuf);
                glUseProgram(prevProgram);

                for (int i = 0; i < 8; ++i) {
                    if (prevAttribEnabled[i]) glEnableVertexAttribArray(i);
                    else glDisableVertexAttribArray(i);
                }

                glActiveTexture(prevActiveTex);
                glBindTexture(GL_TEXTURE_2D, prevTex2D);
                glPixelStorei(GL_UNPACK_ALIGNMENT, prevUnpackAlign);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, prevRowLen);
                glPixelStorei(GL_UNPACK_SKIP_ROWS, prevSkipRows);
                glPixelStorei(GL_UNPACK_SKIP_PIXELS, prevSkipPixels);

                glBlendFuncSeparate(prevBlendSrcRgb, prevBlendDstRgb,
                                      prevBlendSrcAlpha, prevBlendDstAlpha);
                glBlendEquationSeparate(prevBlendEqRgb, prevBlendEqAlpha);

                glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
                glScissor(prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3]);
                glColorMask(prevColorMask[0], prevColorMask[1], prevColorMask[2], prevColorMask[3]);

                if (blendOn) glEnable(GL_BLEND); else glDisable(GL_BLEND);
                if (scissorOn) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
                if (depthOn) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
                if (cullOn) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
                if (stencilOn) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
            }
        }
    }
    return orig_eglSwapBuffers ? orig_eglSwapBuffers(dpy, surface) : EGL_FALSE;
}

void* eglHookThread(void*) {
    while (!isLibraryLoaded("libEGL.so")) {
        usleep(200000);
    }
    void* eglHandle = dlopen("libEGL.so", RTLD_LAZY);
    void* sym = eglHandle ? dlsym(eglHandle, "eglSwapBuffers")
                          : reinterpret_cast<void*>(eglSwapBuffers);
    if (sym) {
        int ret = DobbyHook(sym,
                            reinterpret_cast<void*>(hooked_eglSwapBuffers),
                            reinterpret_cast<void**>(&orig_eglSwapBuffers));
        LOGI("DobbyHook eglSwapBuffers ret=%d orig=%p", ret, orig_eglSwapBuffers);
    }
    return nullptr;
}

void enqueue_client_socket_change_area(int32_t areaID, int32_t warpX, int32_t warpZ) {
    g_workerChangeAreaId.store(areaID, std::memory_order_release);
    g_workerChangeAreaX.store(warpX, std::memory_order_release);
    g_workerChangeAreaZ.store(warpZ, std::memory_order_release);
    g_workerChangeAreaQueued.store(true, std::memory_order_release);
    LOGI("BossLoop queued ChangeArea for main/render thread areaID=%d (%d,%d)", areaID, warpX, warpZ);
}

void flushQueuedChangeAreaOnMainThread() {
    if (!g_workerChangeAreaQueued.load(std::memory_order_acquire)) return;
    uint64_t now = nowMonotonicMs();
    uint64_t lastAreaChange = g_lastAreaChangeMs.load(std::memory_order_acquire);
    if (lastAreaChange > 0 && (now - lastAreaChange) < 2500ULL) {
        static uint64_t lastSkipLog = 0;
        if (now - lastSkipLog >= 1000ULL) {
            lastSkipLog = now;
            LOGI("NPC_PROBE flush waiting settle delta=%llu ms areaID=%d",
                 static_cast<unsigned long long>(now - lastAreaChange),
                 g_workerChangeAreaId.load(std::memory_order_acquire));
        }
        return;
    }
    if (!g_workerChangeAreaQueued.exchange(false, std::memory_order_acq_rel)) return;
    int32_t areaID = g_workerChangeAreaId.load(std::memory_order_acquire);
    int32_t warpX = g_workerChangeAreaX.load(std::memory_order_acquire);
    int32_t warpZ = g_workerChangeAreaZ.load(std::memory_order_acquire);
    LOGI("MainThread executing ClientSocket.ChangeArea areaID=%d (%d,%d)", areaID, warpX, warpZ);
    call_client_socket_change_area(areaID, warpX, warpZ);
}

void* gameHookThread(void*) {
    while (!isLibraryLoaded(kTargetLibName)) {
        sleep(1);
    }
    uintptr_t base = getLibBase(kTargetLibName);
    LOGI("libil2cpp base=%p", reinterpret_cast<void*>(base));

#if defined(__aarch64__)
    if (base) {
        int retGetInst = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerGetInstance),
                                   reinterpret_cast<void*>(hook_Player_get_Instance),
                                   reinterpret_cast<void**>(&orig_Player_get_Instance));
        LOGI("DobbyHook Player_get_Instance ret=%d", retGetInst);

        int retMove = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerMove),
                                reinterpret_cast<void*>(hook_Player_Move),
                                reinterpret_cast<void**>(&orig_Player_Move));
        LOGI("DobbyHook Player_Move ret=%d", retMove);

        int retWarp = DobbyHook(reinterpret_cast<void*>(base + kRvaSetWarp),
                                reinterpret_cast<void*>(hook_setWarp),
                                reinterpret_cast<void**>(&orig_setWarp));
        LOGI("DobbyHook setWarp ret=%d", retWarp);

        int retAtk = DobbyHook(reinterpret_cast<void*>(base + kRvaMonsterToAttack),
                               reinterpret_cast<void*>(hook_MonsterToAttack),
                               reinterpret_cast<void**>(&orig_MonsterToAttack));
        LOGI("DobbyHook MonsterToAttack ret=%d", retAtk);

        int retSkl = DobbyHook(reinterpret_cast<void*>(base + kRvaSkillUse),
                               reinterpret_cast<void*>(hook_SkillUse),
                               reinterpret_cast<void**>(&orig_SkillUse));
        LOGI("DobbyHook SkillUse ret=%d", retSkl);

        int retItemDelay = DobbyHook(reinterpret_cast<void*>(base + kRvaSetItemDelay),
                                     reinterpret_cast<void*>(hook_setItemDelay),
                                     reinterpret_cast<void**>(&orig_setItemDelay));
        LOGI("DobbyHook setItemDelay ret=%d", retItemDelay);

        // NOP toggle mode: DobbyHook dilepas untuk 3 RVA delay agar bisa di-NOP/restore saat toggle ON/OFF
        LOGI("NOP_PATCH isolated mode active for getDelayTime (0x%llx)", static_cast<unsigned long long>(kRvaGetDelayTime));

        int retSkillMotion = DobbyHook(reinterpret_cast<void*>(base + kRvaGetSkillMotion),
                                       reinterpret_cast<void*>(hook_getSkillMotion),
                                       reinterpret_cast<void**>(&orig_getSkillMotion));
        LOGI("DobbyHook getSkillMotion ret=%d", retSkillMotion);

        int retCastTime = DobbyHook(reinterpret_cast<void*>(base + kRvaGetCastTime),
                                    reinterpret_cast<void*>(hook_getCastTime),
                                    reinterpret_cast<void**>(&orig_getCastTime));
        LOGI("DobbyHook getCastTime ret=%d", retCastTime);

        int retIsCasting = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerIsCasting),
                                     reinterpret_cast<void*>(hook_Player_IsCasting),
                                     reinterpret_cast<void**>(&orig_Player_IsCasting));
        LOGI("DobbyHook Player.IsCasting ret=%d", retIsCasting);

        int retUpdateCasting = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerUpdateCasting),
                                         reinterpret_cast<void*>(hook_Player_UpdateCasting),
                                         reinterpret_cast<void**>(&orig_Player_UpdateCasting));
        LOGI("DobbyHook Player.UpdateCasting ret=%d", retUpdateCasting);

        int retBarDraw = DobbyHook(reinterpret_cast<void*>(base + kRvaBarMgrGetBarDraw),
                                   reinterpret_cast<void*>(hook_BarMgr_getbarDraw),
                                   reinterpret_cast<void**>(&orig_BarMgr_getbarDraw));
        LOGI("DobbyHook BarManager.getbarDraw ret=%d", retBarDraw);

        int retResetDelay = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerResetSkillDelay),
                                      reinterpret_cast<void*>(hook_Player_ResetSkillDelay),
                                      reinterpret_cast<void**>(&orig_Player_ResetSkillDelay));
        LOGI("DobbyHook Player.ResetSkillDelay ret=%d", retResetDelay);

        int retResetCast = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerResetSkillCast),
                                     reinterpret_cast<void*>(hook_Player_ResetSkillCast),
                                     reinterpret_cast<void**>(&orig_Player_ResetSkillCast));
        LOGI("DobbyHook Player.ResetSkillCast ret=%d", retResetCast);

//         int retDeadPush = DobbyHook(reinterpret_cast<void*>(base + kRvaMonsterDeadPush),
//                                     reinterpret_cast<void*>(hook_MonsterDeadPush),
//                                     reinterpret_cast<void**>(&orig_MonsterDeadPush));
//         LOGI("DobbyHook MonsterDeadPush ret=%d", retDeadPush);

        int retBattleDead = DobbyHook(reinterpret_cast<void*>(base + kRvaBattleLogMonsterDead),
                                      reinterpret_cast<void*>(hook_BattleLogMonsterDead),
                                      reinterpret_cast<void**>(&orig_BattleLogMonsterDead));
        LOGI("DobbyHook BattleLogManager.MonsterDead ret=%d", retBattleDead);

        int retDrawDead = DobbyHook(reinterpret_cast<void*>(base + kRvaDebugDrawMonsterDead),
                                    reinterpret_cast<void*>(hook_DebugDrawMonsterDead),
                                    reinterpret_cast<void**>(&orig_DebugDrawMonsterDead));
        LOGI("DobbyHook DebugDraw.MonsterDead ret=%d", retDrawDead);

        int retMapDraw = DobbyHook(reinterpret_cast<void*>(base + kRvaSetExceptionalMapDrawPos),
                                   reinterpret_cast<void*>(hook_SetExceptionalMapDrawPos),
                                   reinterpret_cast<void**>(&orig_SetExceptionalMapDrawPos));
        LOGI("DobbyHook SetExceptionalAdjustMapDrawPosition ret=%d", retMapDraw);

#if READONLY_AREA_PROBE_MODE == 1
        int retAreaProbe = DobbyHook(reinterpret_cast<void*>(base + kRvaAreaMgrGetAreaID),
                                     reinterpret_cast<void*>(hook_AreaMgr_getAreaID),
                                     reinterpret_cast<void**>(&orig_AreaMgr_getAreaID));
        LOGI("DobbyHook [READONLY 1] AreaManager.getAreaID ret=%d", retAreaProbe);
#elif READONLY_AREA_PROBE_MODE == 2
        int retAreaProbe = DobbyHook(reinterpret_cast<void*>(base + kRvaPartyAreaInfoGetAreaID),
                                     reinterpret_cast<void*>(hook_PartyAreaInfo_getAreaID),
                                     reinterpret_cast<void**>(&orig_PartyAreaInfo_getAreaID));
        LOGI("DobbyHook [READONLY 2] PartyOnlyAreaInfo.getAreaID ret=%d", retAreaProbe);
#elif READONLY_AREA_PROBE_MODE == 3
        int retAreaProbe = DobbyHook(reinterpret_cast<void*>(base + kRvaAreaMgrGetPartyRetAreaID),
                                     reinterpret_cast<void*>(hook_AreaMgr_getPartyRetAreaID),
                                     reinterpret_cast<void**>(&orig_AreaMgr_getPartyRetAreaID));
        LOGI("DobbyHook [READONLY 3] AreaManager.getPartyOnlyAreaRetAreaID ret=%d", retAreaProbe);
#elif READONLY_AREA_PROBE_MODE == 4
        int retAreaProbe = DobbyHook(reinterpret_cast<void*>(base + kRvaIslandAreaMgrGetAreaID),
                                     reinterpret_cast<void*>(hook_IslandAreaMgr_getAreaID),
                                     reinterpret_cast<void**>(&orig_IslandAreaMgr_getAreaID));
        LOGI("DobbyHook [READONLY 4] IslandAreaManager.getAreaID ret=%d", retAreaProbe);
#else
        LOGI("READONLY_AREA_PROBE_MODE=0 (disabled)");
#endif

        int retWarpProc = DobbyHook(reinterpret_cast<void*>(base + kRvaWarpProcess),
                                    reinterpret_cast<void*>(hook_WarpProcess),
                                    reinterpret_cast<void**>(&orig_WarpProcess));
        LOGI("DobbyHook WarpProcess ret=%d", retWarpProc);

#if WARP_AUDIT_PROBE_MODE == 1
        int retClientOnly = DobbyHook(reinterpret_cast<void*>(base + kRvaClientOnlyChangeArea),
                                      reinterpret_cast<void*>(hook_ClientOnlyChangeArea),
                                      reinterpret_cast<void**>(&orig_ClientOnlyChangeArea));
        LOGI("DobbyHook [WARP_AUDIT] clientOnlyChangeArea ret=%d", retClientOnly);

        int retRecvArea = DobbyHook(reinterpret_cast<void*>(base + kRvaRecieveChangeArea),
                                    reinterpret_cast<void*>(hook_RecieveChangeArea),
                                    reinterpret_cast<void**>(&orig_RecieveChangeArea));
        LOGI("DobbyHook [WARP_AUDIT] RecieveChangeArea ret=%d", retRecvArea);

        int retRecvForce = DobbyHook(reinterpret_cast<void*>(base + kRvaRecieveForceChangeArea),
                                     reinterpret_cast<void*>(hook_RecieveForceChangeArea),
                                     reinterpret_cast<void**>(&orig_RecieveForceChangeArea));
        LOGI("DobbyHook [WARP_AUDIT] RecieveForceChangeArea ret=%d", retRecvForce);

        int retSockArea = DobbyHook(reinterpret_cast<void*>(base + kRvaClientSocketChangeArea),
                                    reinterpret_cast<void*>(hook_ClientSocketChangeArea),
                                    reinterpret_cast<void**>(&orig_ClientSocketChangeArea));
        LOGI("DobbyHook [WARP_AUDIT] ClientSocket.ChangeArea ret=%d", retSockArea);

        int retMoveWarp = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerMoveWarp),
                                    reinterpret_cast<void*>(hook_PlayerMoveWarp),
                                    reinterpret_cast<void**>(&orig_PlayerMoveWarp));
        LOGI("DobbyHook [WARP_AUDIT] Player.moveWarp ret=%d", retMoveWarp);

        int retSavePt = DobbyHook(reinterpret_cast<void*>(base + kRvaReturnToSavePoint),
                                  reinterpret_cast<void*>(hook_ReturnToSavePoint),
                                  reinterpret_cast<void**>(&orig_ReturnToSavePoint));
        LOGI("DobbyHook [WARP_AUDIT] ReturnToSavePoint ret=%d", retSavePt);

        int retPktImp = DobbyHook(reinterpret_cast<void*>(base + kRvaChangeAreaPacketImport),
                                  reinterpret_cast<void*>(hook_ChangeAreaPacketImport),
                                  reinterpret_cast<void**>(&orig_ChangeAreaPacketImport));
        LOGI("DobbyHook [WARP_AUDIT] ChangeAreaPacket.Import ret=%d", retPktImp);

        int retOnlyPktImp = DobbyHook(reinterpret_cast<void*>(base + kRvaClientOnlyPacketImport),
                                      reinterpret_cast<void*>(hook_ClientOnlyChangeAreaPacketImport),
                                      reinterpret_cast<void**>(&orig_ClientOnlyChangeAreaPacketImport));
        LOGI("DobbyHook [WARP_AUDIT] ClientOnlyChangeAreaPacket.Import ret=%d", retOnlyPktImp);

#else
        LOGI("WARP_AUDIT_PROBE_MODE=0 (disabled)");
#endif
    }
#endif
    LOGI("Game hooks done");
    return nullptr;
}
} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_example_mod_TouchBridge_nativeOnTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    LOGI("touch action=%d x=%.1f y=%.1f", action, x, y);
    onTouchEvent(g_menu, action, x, y);
    syncWarpRequestFromMenu();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_example_mod_TouchBridge_nativeConsumeKeyboardRequest(JNIEnv*, jclass) {
    bool req = g_menu.requestKeyboard;
    g_menu.requestKeyboard = false;
    return req ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_example_mod_TouchBridge_nativeSetKeyInput(JNIEnv* env, jclass, jstring keyObj) {
    if (!env || !keyObj) {
        setMenuKeyInput(g_menu, "");
        return;
    }
    const char* chars = env->GetStringUTFChars(keyObj, nullptr);
    if (!chars) return;
    setMenuKeyInput(g_menu, chars);
    env->ReleaseStringUTFChars(keyObj, chars);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_example_mod_TouchBridge_nativeSubmitLogin(JNIEnv*, jclass) {
    return verifyMenuLogin(g_menu) ? JNI_TRUE : JNI_FALSE;
}

__attribute__((constructor))
static void onLibraryLoad() {
    pthread_t tEgl;
    pthread_create(&tEgl, nullptr, eglHookThread, nullptr);

    pthread_t tGame;
    pthread_create(&tGame, nullptr, gameHookThread, nullptr);

// changeAreaWorkerThread disabled for safer main/render thread execution
}
