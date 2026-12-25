#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>
#include <pthread.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include <chrono>
#include <utility>
#include <atomic>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <android/log.h>

#include "nanovg.h"
#define NANOVG_GLES3_IMPLEMENTATION
#include "nanovg_gl.h"
#include "menu.h"
#include "font_data.h"
#include "dobby.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "IRUNA_NVG", __VA_ARGS__)

#ifndef READONLY_AREA_PROBE_MODE
#define READONLY_AREA_PROBE_MODE 1
#endif

#ifndef BOSS_LOOP_REENTRY_ENABLED
#define BOSS_LOOP_REENTRY_ENABLED 1
#endif

#ifndef WARP_AUDIT_PROBE_MODE
#define WARP_AUDIT_PROBE_MODE 1
#endif

#ifndef NPC_BUTTON_PROBE_MODE
#define NPC_BUTTON_PROBE_MODE 0
#endif

#ifndef MOB_SCANNER_SAFE_PROBE_MODE
#define MOB_SCANNER_SAFE_PROBE_MODE 1
#endif

// 0 = audit only (default aman), 1 = shadow-compare (catat diff saja), 2 = uji override 1x per panggilan (tanpa repeat)
#ifndef SKILL_UUID_EXPERIMENT_MODE
#define SKILL_UUID_EXPERIMENT_MODE 0
#endif

// 0 = audit only, 1 = throttled/gated write m_nextPosition (0x14C) ke depan karakter
#ifndef MONSTER_PULL_EXPERIMENT_MODE
#define MONSTER_PULL_EXPERIMENT_MODE 1
#endif

namespace {
constexpr const char* kTargetLibName = "libil2cpp.so";

constexpr uintptr_t PLAYER_IS_FLY_OFFSET = 0xC0;
constexpr uintptr_t PLAYER_GM_SPEED_OFFSET = 0x268;

constexpr uintptr_t PLAYER_MOVE_POINT_OFFSET       = 0xF8;   // Vector3
constexpr uintptr_t PLAYER_NEXT_POS_OFFSET         = 0x258;  // Vector3
constexpr uintptr_t PLAYER_PREV_WALK_POS_OFFSET    = 0x2AC;  // Vector3
constexpr uintptr_t OBJ3D_WIN_POS_OFFSET           = 0x60;   // Vector3
constexpr uintptr_t OBJ3D_ROTATION_OFFSET          = 0x6C;   // Vector3 (yaw = .y)

constexpr uintptr_t kRvaMonsterMgrGetInstance      = 0x231BBE0;
constexpr uintptr_t kRvaMonsterMgrUpdateData       = 0x2320B58;
constexpr uintptr_t kRvaMonsterMgrFindByUuid       = 0x2321E40;
constexpr uintptr_t kRvaMonsterMgrUpdatePos        = 0x2322004;
constexpr uintptr_t kRvaMonsterGetHP               = 0x231EF04;
constexpr uintptr_t kRvaMonsterGetUUID             = 0x231EF1C;
constexpr uintptr_t kRvaMonsterGetLv               = 0x231EF3C;
constexpr uintptr_t kRvaMonsterGetSpecies          = 0x231EF5C;
constexpr uintptr_t kRvaMonsterGetKeyName          = 0x231F0C4;
constexpr uintptr_t PLAYER_TARGET_MONSTER_OFFSET   = 0x70;
constexpr uintptr_t MONSTER_UUID_OFFSET            = 0x124;
constexpr uintptr_t MONSTER_SPECIES_OFFSET         = 0x128;
constexpr uintptr_t MONSTER_HP_OFFSET              = 0x138;
constexpr uintptr_t MONSTER_NEXT_POS_OFFSET        = 0x14C;
constexpr float     kTwoStepDistanceUnits          = 2.0f;   // 2 langkah (tuning via logcat)

constexpr int32_t TARGET_WARP8_AREA_ID = 80000;
constexpr int32_t TARGET_WARP8_X       = 5000;
constexpr int32_t TARGET_WARP8_Z       = 5000;

constexpr int32_t TARGET_WARP9_AREA_ID = 80010;
constexpr int32_t TARGET_WARP9_X       = 5000;
constexpr int32_t TARGET_WARP9_Z       = 5000;

constexpr uint64_t BOSS_LOOP_DELAY_MS         = 1500ULL;
constexpr uint64_t BOSS_LOOP_COOLDOWN_MS      = 2500ULL;
constexpr uint64_t BOSS_LOOP_REENTRY_DELAY_MS = 2000ULL;
constexpr uint64_t TRANSIT_SETTLE_WINDOW_MS   = 2500ULL;
constexpr uint64_t BOSS_LOOP_REENTRY_GAP_MS   = 3000ULL;
constexpr int32_t  BOSS_LOOP_REENTRY_WARP_X   = 5000;
constexpr int32_t  BOSS_LOOP_REENTRY_WARP_Z   = 5000;
constexpr uint64_t REENTRY_SETTLE_AFTER_AREA_MS = 1500ULL;
constexpr uint64_t CHANGE_AREA_INFLIGHT_TTL_MS  = 8000ULL;
constexpr int      BOSS_LOOP_MAX_REENTRY_ATTEMPTS = 0;

constexpr uintptr_t kRvaPlayerGetInstance         = 0x2352374;
constexpr uintptr_t kRvaPlayerMove                = 0x234B420;
constexpr uintptr_t kRvaSetWarp                   = 0x2ABAA6C;
constexpr uintptr_t kRvaMonsterToAttack           = 0x221A16C;
constexpr uintptr_t kRvaSkillUse                  = 0x221A1E4;
constexpr uintptr_t kRvaPlayerSkillUse            = 0x22DF714;
constexpr uintptr_t kRvaUseNativeSkillPrep        = 0x22DF744;
constexpr uintptr_t kRvaSetTargetUuid             = 0x23CD3EC;

constexpr uintptr_t kRvaSetItemDelay              = 0x2347FF8;
constexpr uintptr_t kRvaGetDelayTime              = 0x268A238;
constexpr uintptr_t kRvaCalcDelayTime             = 0x268B1AC;
constexpr uintptr_t kRvaCommonCalcSkillDelayTime  = 0x268B304;
constexpr uintptr_t kRvaGetSkillMotion            = 0x26AA2FC;
constexpr uintptr_t kRvaGetCastTime               = 0x2688A90;
constexpr uintptr_t kRvaPlayerIsCasting           = 0x2350BE0;
constexpr uintptr_t kRvaPlayerUpdateCasting       = 0x233D0D0;
constexpr uintptr_t kRvaBarMgrGetBarDraw          = 0x24EDDD0;
constexpr uintptr_t kRvaPlayerResetSkillDelay     = 0x234FCF8;
constexpr uintptr_t kRvaPlayerResetSkillCast      = 0x23507E0;
constexpr uintptr_t kRvaPlayerGetDelayBarDraw    = 0x233AAE4;

constexpr uintptr_t kRvaMonsterDeadPush           = 0x2567514;
constexpr uintptr_t kRvaBattleLogMonsterDead      = 0x24F3B68;
constexpr uintptr_t kRvaDebugDrawMonsterDead      = 0x24F3B48;
constexpr uintptr_t kRvaSetExceptionalMapDrawPos  = 0x26F9E94;

constexpr uintptr_t kRvaAreaMgrGetAreaID          = 0x2AAAC2C;
constexpr uintptr_t kRvaAreaMgrGetPartyRetAreaID  = 0x2AB3884;
constexpr uintptr_t kRvaPartyAreaInfoGetAreaID    = 0x2AD6118;
constexpr uintptr_t kRvaIslandAreaMgrGetAreaID    = 0x23C9550;

constexpr uintptr_t kRvaWarpProcess               = 0x2ABB040;

constexpr uintptr_t kRvaClientOnlyChangeArea      = 0x2297BDC;
constexpr uintptr_t kRvaRecieveChangeArea         = 0x2214D2C;
constexpr uintptr_t kRvaRecieveForceChangeArea    = 0x2215434;
constexpr uintptr_t kRvaClientSocketChangeArea    = 0x221B06C;
constexpr uintptr_t kRvaPlayerMoveWarp            = 0x234E2A4;
constexpr uintptr_t kRvaPlayerCheckWarp           = 0x234DBD4;
constexpr uintptr_t kRvaGetWarpBeforePosition     = 0x26AA6B4;
constexpr uintptr_t kRvaReturnToSavePoint         = 0x2AB33C8;
constexpr uintptr_t kRvaAreaMgrGetAreaName        = 0x2AB29CC;
constexpr uintptr_t kRvaAreaMgrIsBattleField      = 0x2AB2CCC;
constexpr uintptr_t kRvaChangeAreaPacketImport    = 0x2241D68;
constexpr uintptr_t kRvaClientOnlyPacketImport    = 0x22439D8;
// === RVA Audit Hooks (log-only, rate-limited) ===
constexpr uintptr_t kRvaAudit_RecvMonsterFromAttack = 0x21FC9E8;
constexpr uintptr_t kRvaAudit_RecvSkillUse = 0x21FB214;
constexpr uintptr_t kRvaAudit_RecvHpMpChange = 0x221693C;
constexpr uintptr_t kRvaAudit_ClientSocketSetError = 0x2219388;
constexpr uintptr_t kRvaAudit_CheckSkillCondition = 0x2340C5C;
constexpr uintptr_t kRvaAudit_ShowSkillFailedLog = 0x2344260;
constexpr uintptr_t kRvaAudit_CalcSkillRange = 0x233F44C;
constexpr uintptr_t kRvaAudit_BattleLogAddDealDmg = 0x24F3178;


NVGcontext* g_vg = nullptr;
int g_font = -1;
bool g_inited = false;
MenuState g_menu;
pthread_mutex_t g_menuMutex = PTHREAD_MUTEX_INITIALIZER;
std::atomic<bool> g_loggedIn{false};
std::atomic<bool> g_monsterPullEnabled{false};
std::atomic<bool> g_skillHookPassthrough{true};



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

std::atomic<uintptr_t> g_lastClientSocketInst{0};
std::atomic<int32_t>   g_lastChangeAreaId{-1};
std::atomic<int32_t>   g_lastChangeAreaX{0};
std::atomic<int32_t>   g_lastChangeAreaZ{0};
std::atomic<uintptr_t> g_lastBossChangeAreaInst{0};
std::atomic<int32_t>   g_lastBossChangeAreaId{-1};
std::atomic<int32_t>   g_lastBossChangeAreaX{0};
std::atomic<int32_t>   g_lastBossChangeAreaZ{0};
std::atomic<bool>      g_hasBossChangeAreaCoords{false};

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

static bool isReadableFile(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

static int loadUiFontWithFallback(NVGcontext* vg) {
    if (!vg) return -1;

    if (kUiFontTtfLen > 16) {
        int h = nvgCreateFontMem(vg, "ui",
                                 const_cast<unsigned char*>(kUiFontTtf),
                                 static_cast<int>(kUiFontTtfLen), 0);
        LOGI("nvgCreateFontMem handle=%d len=%u", h, kUiFontTtfLen);
        if (h >= 0) return h;
    }

    static constexpr std::array<const char*, 7> kFontPaths = {
        "/system/fonts/Roboto-Regular.ttf",
        "/system/fonts/NotoSans-Regular.ttf",
        "/system/fonts/DroidSans.ttf",
        "/system/fonts/RobotoStatic-Regular.ttf",
        "/system/fonts/NotoSansCJK-Regular.ttc",
        "/system/fonts/RobotoCondensed-Regular.ttf",
        "/product/fonts/Roboto-Regular.ttf",
    };

    for (const char* path : kFontPaths) {
        if (!isReadableFile(path)) continue;
        int h = nvgCreateFont(vg, "ui", path);
        LOGI("nvgCreateFont fallback path=%s handle=%d", path, h);
        if (h >= 0) return h;
    }

    LOGI("loadUiFontWithFallback gagal (semua font tidak tersedia)");
    return -1;
}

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
std::atomic<uint64_t> g_lastSkillUseMs{0};
std::atomic<uint64_t> g_skillStuckWarnMs{0};
std::atomic<int32_t> g_lastSkillTargetUuid{0};
std::atomic<int8_t> g_lastSkillTargetKind{0};
std::atomic<int> g_expOverrideCount{0};
constexpr int kMaxExpOverridesPerSession = 6;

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
std::atomic<int> g_monsterDrawHits{0};
std::atomic<int> g_howManyMonsterInBoss{1};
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
void* (*orig_MonsterMgr_getInstance)() = nullptr;
void (*orig_MonsterMgr_updateMonsterData)(void* instance, int32_t uuid, int32_t species, int32_t intx, int32_t intz, int32_t monopoly) = nullptr;
using MonsterMgr_findByUuid_fn = void* (*)(void* instance, int32_t uuid);
extern MonsterMgr_findByUuid_fn orig_MonsterMgr_findMonsterByUuid;


struct DetectedMobEntry {
    int32_t species;
    int32_t lastUuid;
    int32_t lastX;
    int32_t lastZ;
    int32_t seenCount;
    uint64_t lastSeenMs;
    int32_t level;
    char label[48];
};
constexpr int kMaxDetectedMobs = 64;
DetectedMobEntry g_detectedMobs[kMaxDetectedMobs]{};
std::atomic<int> g_detectedMobCount{0};
std::atomic<int32_t> g_selectedMobSpecies{-1};
std::atomic<int32_t> g_lastMobScanAreaId{-1};
std::atomic<bool> g_mobScannerEnabled{true};
std::atomic<uintptr_t> g_lastMonsterMgrInst{0};
std::atomic<uintptr_t> g_libIl2cppBase{0};
std::atomic<bool> g_playerInstanceReady{false};
std::atomic<uint64_t> g_playerReadyAtMs{0};
std::atomic<bool> g_mobHooksInstalled{false};
std::atomic<bool> g_pendingMobProbeLog{false};
std::atomic<int> g_pendingMobProbeSeq{0};
pthread_mutex_t g_mobScanMutex = PTHREAD_MUTEX_INITIALIZER;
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
int (*orig_Player_getDelayBarDraw)(void* instance) = nullptr;

void (*orig_MonsterDeadPush)(void* instance) = nullptr;
void (*orig_BattleLogMonsterDead)(void* instance) = nullptr;
void (*orig_DebugDrawMonsterDead)(void* instance) = nullptr;
void (*orig_SetExceptionalMapDrawPos)(void* instance, int32_t areaID) = nullptr;

int32_t (*orig_AreaMgr_getAreaID)(void* instance) = nullptr;
int32_t (*orig_PartyAreaInfo_getAreaID)(void* instance) = nullptr;
int32_t (*orig_AreaMgr_getPartyRetAreaID)(void* instance) = nullptr;
int32_t (*orig_IslandAreaMgr_getAreaID)(void* instance) = nullptr;

void (*orig_WarpProcess)(void* instance) = nullptr;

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

struct MenuLock {
    MenuLock() { pthread_mutex_lock(&g_menuMutex); }
    ~MenuLock() { pthread_mutex_unlock(&g_menuMutex); }
};

bool isLoggedInAtomic() {
    return g_loggedIn.load(std::memory_order_acquire);
}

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
    // Android arm64 user-space VA range guard (prevents tagged/corrupted pointers like 0x41b4f6c4)
    if (addr < 0x10000ULL || addr > 0x00007FFFFFFFFFFFULL || (addr & 0x7ULL) != 0) {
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

static inline void mark_player_instance_ready(uintptr_t addr) {
    g_lastPlayerInstance.store(addr, std::memory_order_release);
    bool expected = false;
    if (g_playerInstanceReady.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        uint64_t t = nowMonotonicMs();
        g_playerReadyAtMs.store(t, std::memory_order_release);
        LOGI("Player instance ready at %llu ms (addr=0x%llx) -> mob features gated for +5000ms",
             static_cast<unsigned long long>(t), static_cast<unsigned long long>(addr));
    }
}

using Il2CppStrFn = void* (*)(void* instance);
using Il2CppIntFn = int32_t (*)(void* instance);
using MonsterMgr_updatePos_fn = void (*)(void* instance, void* monster, float x, float y, float z);

Il2CppStrFn orig_Monster_getKeyName = nullptr;
Il2CppIntFn orig_Monster_getLv = nullptr;
Il2CppIntFn orig_Monster_getSpecies = nullptr;
Il2CppIntFn orig_Monster_getUUID = nullptr;
Il2CppIntFn orig_Monster_getHP = nullptr;
MonsterMgr_updatePos_fn orig_MonsterMgr_updateMonsterPos = nullptr;

static bool read_il2cpp_string_to_utf8(void* strObj, char* outBuf, size_t outSize) {
#if defined(__aarch64__)
    if (!outBuf || outSize == 0) return false;
    outBuf[0] = '\0';
    uintptr_t addr = 0;
    if (!is_valid_ptr(strObj, addr)) return false;
    int32_t len = *reinterpret_cast<const int32_t*>(addr + 0x10);
    if (len <= 0 || len > 128) return false;
    const uint16_t* chars = reinterpret_cast<const uint16_t*>(addr + 0x14);
    size_t w = 0;
    for (int32_t i = 0; i < len && w + 4 < outSize; ++i) {
        uint16_t c = chars[i];
        if (c == 0) break;
        if (c < 0x80) {
            outBuf[w++] = static_cast<char>(c);
        } else if (c < 0x800) {
            outBuf[w++] = static_cast<char>(0xC0 | (c >> 6));
            outBuf[w++] = static_cast<char>(0x80 | (c & 0x3F));
        } else {
            outBuf[w++] = static_cast<char>(0xE0 | (c >> 12));
            outBuf[w++] = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            outBuf[w++] = static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    outBuf[w] = '\0';
    return w > 0;
#else
    (void)strObj; (void)outBuf; (void)outSize;
    return false;
#endif
}

static void build_monster_label(void* monsterObj, int32_t fallbackSpecies, int32_t fallbackLv,
                                char* outLabel, size_t outSize) {
    if (!outLabel || outSize == 0) return;
    outLabel[0] = '\0';
    char nameBuf[40]{};
    int32_t lv = fallbackLv;

#if defined(__aarch64__)
    uintptr_t mAddr = 0;
    if (is_valid_ptr(monsterObj, mAddr)) {
        if (orig_Monster_getLv != nullptr) {
            int32_t v = orig_Monster_getLv(monsterObj);
            if (v > 0 && v <= 999) lv = v;
        }
        if (orig_Monster_getKeyName != nullptr) {
            void* strObj = orig_Monster_getKeyName(monsterObj);
            read_il2cpp_string_to_utf8(strObj, nameBuf, sizeof(nameBuf));
        }
    }
#else
    (void)monsterObj;
#endif

    if (nameBuf[0] != '\0' && lv > 0) {
        std::snprintf(outLabel, outSize, "%s Lv.%d", nameBuf, lv);
    } else if (nameBuf[0] != '\0') {
        std::snprintf(outLabel, outSize, "%s", nameBuf);
    } else if (fallbackSpecies > 0 && lv > 0) {
        std::snprintf(outLabel, outSize, "ID:%d Lv.%d", fallbackSpecies, lv);
    } else if (fallbackSpecies > 0) {
        std::snprintf(outLabel, outSize, "ID:%d", fallbackSpecies);
    }
}


void sync_player_fields(void* instance) {
    uintptr_t addr = 0;
    if (!is_valid_ptr(instance, addr)) return;
    mark_player_instance_ready(addr);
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

    if (!isLoggedInAtomic()) return;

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
            mark_player_instance_ready(addr);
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


static inline bool is_mob_feature_unlocked(uint64_t* outRemainMs = nullptr) {
    if (!g_playerInstanceReady.load(std::memory_order_acquire)) {
        if (outRemainMs) *outRemainMs = 5000ULL;
        return false;
    }
    uint64_t readyAt = g_playerReadyAtMs.load(std::memory_order_acquire);
    uint64_t now = nowMonotonicMs();
    if (readyAt == 0 || now < readyAt + 5000ULL) {
        if (outRemainMs) *outRemainMs = (readyAt == 0) ? 5000ULL : (readyAt + 5000ULL - now);
        return false;
    }
    if (outRemainMs) *outRemainMs = 0;
    return true;
}

void hook_MonsterMgr_updateMonsterData(void* instance, int32_t uuid, int32_t species, int32_t intx, int32_t intz, int32_t monopoly);

static void maybe_install_deferred_mob_hooks() {
#if MOB_SCANNER_SAFE_PROBE_MODE == 1 && defined(__aarch64__)
    if (g_mobHooksInstalled.load(std::memory_order_acquire)) return;
    if (!is_mob_feature_unlocked()) return;
    uintptr_t base = g_libIl2cppBase.load(std::memory_order_acquire);
    if (base == 0) return;
    bool expected = false;
    if (!g_mobHooksInstalled.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return;

    // Do NOT hook MonsterManager.getInstance (0x2320000) - short getter trampoline corrupts adjacent opcodes
    uintptr_t targetVa = base + kRvaMonsterMgrUpdateData;
    int retMonUpdate = DobbyHook(reinterpret_cast<void*>(targetVa),
                                 reinterpret_cast<void*>(hook_MonsterMgr_updateMonsterData),
                                 reinterpret_cast<void**>(reinterpret_cast<void*>(&orig_MonsterMgr_updateMonsterData)));
    LOGI("DobbyHook [MOB_SCAN DEFERRED +5s] MonsterManager.updateMonsterData va=0x%llx ret=%d orig=%p",
         static_cast<unsigned long long>(targetVa), retMonUpdate, orig_MonsterMgr_updateMonsterData);
#endif
}

static void reset_detected_mobs(int32_t newAreaId) {
    pthread_mutex_lock(&g_mobScanMutex);
    std::memset(g_detectedMobs, 0, sizeof(g_detectedMobs));
    g_detectedMobCount.store(0, std::memory_order_release);
    g_lastMobScanAreaId.store(newAreaId, std::memory_order_release);
    pthread_mutex_unlock(&g_mobScanMutex);
    LOGI("MOB_SCAN reset list for areaID=%d", newAreaId);
}

static inline float wrap_yaw_deg(float deg) {
    float w = std::fmod(deg, 360.0f);
    if (w < 0.0f) w += 360.0f;
    return w;
}

static bool compute_two_step_front_pos(float& outX, float& outY, float& outZ, float& outYawDeg, float stepUnits) {
    if (!is_mob_feature_unlocked()) return false;
    uintptr_t addr = g_lastPlayerInstance.load(std::memory_order_acquire);
    void* rawPlayer = reinterpret_cast<void*>(addr);
    uintptr_t validAddr = 0;
    if (!is_valid_ptr(rawPlayer, validAddr)) return false;

    float nextPos[3] = {0.0f, 0.0f, 0.0f};
    float movePt[3]  = {0.0f, 0.0f, 0.0f};
    float rot[3]     = {0.0f, 0.0f, 0.0f};
    std::memcpy(nextPos, reinterpret_cast<const void*>(validAddr + PLAYER_NEXT_POS_OFFSET), sizeof(nextPos));
    std::memcpy(movePt,  reinterpret_cast<const void*>(validAddr + PLAYER_MOVE_POINT_OFFSET), sizeof(movePt));
    std::memcpy(rot,     reinterpret_cast<const void*>(validAddr + OBJ3D_ROTATION_OFFSET), sizeof(rot));

    if (!std::isfinite(rot[1])) {
        return false;
    }

    bool useMovePt = (!std::isfinite(nextPos[0]) || !std::isfinite(nextPos[1]) || !std::isfinite(nextPos[2]) ||
                      (std::fabs(nextPos[0]) < 0.001f && std::fabs(nextPos[2]) < 0.001f));
    const float* posSrc = useMovePt ? movePt : nextPos;
    if (!std::isfinite(posSrc[0]) || !std::isfinite(posSrc[1]) || !std::isfinite(posSrc[2])) {
        return false;
    }

    float px = posSrc[0];
    float py = posSrc[1];
    float pz = posSrc[2];
    float yawDeg = wrap_yaw_deg(rot[1]);
    float yawRad = yawDeg * 0.017453292519943295f;

    outX = px + std::sinf(yawRad) * stepUnits;
    outY = py;
    outZ = pz + std::cosf(yawRad) * stepUnits;
    outYawDeg = yawDeg;
    return true;
}

static void record_uuid_candidate(int32_t uuid, int32_t species);
static void record_detected_mob(int32_t uuid, int32_t species, int32_t intx, int32_t intz, int32_t monopoly) {
    int32_t curArea = g_lastAreaMgrId.load(std::memory_order_acquire);
    if (curArea > 0 && curArea != g_lastMobScanAreaId.load(std::memory_order_acquire)) {
        reset_detected_mobs(curArea);
    }
    if (species <= 0) return;
    record_uuid_candidate(uuid, species);

    uint64_t now = nowMonotonicMs();
    bool isNew = false;
    int totalCount = 0;
    pthread_mutex_lock(&g_mobScanMutex);
    int n = g_detectedMobCount.load(std::memory_order_relaxed);
    int foundIdx = -1;
    for (int i = 0; i < n; ++i) {
        if (g_detectedMobs[i].species == species) {
            foundIdx = i;
            break;
        }
    }
    if (foundIdx >= 0) {
        g_detectedMobs[foundIdx].lastUuid = uuid;
        g_detectedMobs[foundIdx].lastX = intx;
        g_detectedMobs[foundIdx].lastZ = intz;
        g_detectedMobs[foundIdx].seenCount += 1;
        g_detectedMobs[foundIdx].lastSeenMs = now;
        totalCount = n;
    } else if (n < kMaxDetectedMobs) {
        g_detectedMobs[n].species = species;
        g_detectedMobs[n].lastUuid = uuid;
        g_detectedMobs[n].lastX = intx;
        g_detectedMobs[n].lastZ = intz;
        g_detectedMobs[n].seenCount = 1;
        g_detectedMobs[n].lastSeenMs = now;
        g_detectedMobCount.store(n + 1, std::memory_order_release);
        totalCount = n + 1;
        isNew = true;
    } else {
        totalCount = n;
    }
    pthread_mutex_unlock(&g_mobScanMutex);

    uintptr_t mgrAddr = g_lastMonsterMgrInst.load(std::memory_order_acquire);
    uintptr_t validMgr = 0;
    if (uuid != 0 && orig_MonsterMgr_findMonsterByUuid != nullptr &&
        is_valid_ptr(reinterpret_cast<void*>(mgrAddr), validMgr)) {
        void* mObj = orig_MonsterMgr_findMonsterByUuid(reinterpret_cast<void*>(validMgr), uuid);
        uintptr_t mAddr = 0;
        if (is_valid_ptr(mObj, mAddr)) {
            char lbl[48]{};
            int32_t lv = (orig_Monster_getLv != nullptr) ? orig_Monster_getLv(mObj) : 0;
            build_monster_label(mObj, species, lv, lbl, sizeof(lbl));
            if (lbl[0] != '\0') {
                pthread_mutex_lock(&g_mobScanMutex);
                int nCur = g_detectedMobCount.load(std::memory_order_acquire);
                for (int i = 0; i < nCur; ++i) {
                    if (g_detectedMobs[i].species == species) {
                        if (lv > 0) g_detectedMobs[i].level = lv;
                        std::snprintf(g_detectedMobs[i].label, sizeof(g_detectedMobs[i].label), "%s", lbl);
                        break;
                    }
                }
                pthread_mutex_unlock(&g_mobScanMutex);
            }
        }
    }

    if (isNew) {
        bool playerReady = g_playerInstanceReady.load(std::memory_order_acquire);
        LOGI("MOB_SCAN NEW area=%d species=%d uuid=%d mobXZ=(%d,%d) mono=%d total=%d playerReady=%d (2step deferred)",
             curArea, species, uuid, intx, intz, monopoly, totalCount, playerReady ? 1 : 0);
    }
}

void* hook_MonsterMgr_getInstance() {
    void* inst = orig_MonsterMgr_getInstance ? orig_MonsterMgr_getInstance() : nullptr;
    uintptr_t addr = 0;
    if (is_valid_ptr(inst, addr)) {
        g_lastMonsterMgrInst.store(addr, std::memory_order_release);
    }
    return inst;
}

void hook_MonsterMgr_updateMonsterData(void* instance, int32_t uuid, int32_t species, int32_t intx, int32_t intz, int32_t monopoly) {
    static std::atomic<uint64_t> rawHits{0};
    static std::atomic<uint64_t> lastRawLogMs{0};
    uint64_t hitSeq = rawHits.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    uint64_t prevLog = lastRawLogMs.load(std::memory_order_relaxed);

    uint64_t remainMs = 0;
    bool unlocked = is_mob_feature_unlocked(&remainMs);
    bool scanEn = g_mobScannerEnabled.load(std::memory_order_acquire);
    bool loggedIn = isLoggedInAtomic();

    if (hitSeq <= 3) {
        lastRawLogMs.store(now, std::memory_order_relaxed);
        LOGI("MOB_SCAN RAW #%llu inst=%p uuid=%d sp=%d pos=(%d,%d) mono=%d area=%d unlk=%d(%llums) scan=%d login=%d",
             static_cast<unsigned long long>(hitSeq), instance, uuid, species, intx, intz, monopoly,
             g_lastAreaMgrId.load(std::memory_order_acquire),
             unlocked ? 1 : 0, static_cast<unsigned long long>(remainMs),
             scanEn ? 1 : 0, loggedIn ? 1 : 0);
    }

    if (unlocked) {
        uintptr_t addr = 0;
        if (is_valid_ptr(instance, addr)) {
            g_lastMonsterMgrInst.store(addr, std::memory_order_release);
        }
        if (scanEn && loggedIn) {
            if (species > 0) {
                record_detected_mob(uuid, species, intx, intz, monopoly);
            }
        }
    }
    if (orig_MonsterMgr_updateMonsterData) {
        orig_MonsterMgr_updateMonsterData(instance, uuid, species, intx, intz, monopoly);
    }
}

int32_t hook_AreaMgr_getAreaID(void* instance) {
    int32_t areaId = orig_AreaMgr_getAreaID ? orig_AreaMgr_getAreaID(instance) : -1;
    int32_t prev = g_lastAreaMgrId.exchange(areaId, std::memory_order_acq_rel);
    if (areaId != prev) {
        uint64_t now = nowMonotonicMs();
        g_lastAreaChangeMs.store(now, std::memory_order_release);
        reset_detected_mobs(areaId);
        int32_t pendingArea = g_pendingReentryAreaId.load(std::memory_order_acquire);
        if (pendingArea > 0 && areaId == pendingArea) {
            g_changeAreaInFlight.store(false, std::memory_order_release);
            g_pendingReentryAreaId.store(-1, std::memory_order_release);
            g_bossWarpDirectQueued.store(false, std::memory_order_release);
        }
        int32_t bossArea = g_lastBossAreaId.load(std::memory_order_acquire);
        int32_t candTransit = g_candidateTransitAreaId.load(std::memory_order_acquire);
        bool inExit = g_inExitTransition.load(std::memory_order_acquire);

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

        int32_t curCand = g_candidateTransitAreaId.load(std::memory_order_acquire);
        if (areaId > 0 && areaId != curCand && (bossArea <= 0 || areaId != bossArea) &&
            !g_inExitTransition.load(std::memory_order_acquire)) {
            g_lastEntryAreaId.store(areaId, std::memory_order_release);
        }

        bool defeated = g_bossDefeatCount.load(std::memory_order_acquire) > 0;
        bool loopOn = g_bossLoopEnabled.load(std::memory_order_acquire) && isLoggedInAtomic();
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
    if (!isLoggedInAtomic() || !g_bossLoopEnabled.load(std::memory_order_acquire)) return;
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
    if (!isLoggedInAtomic() || !g_bossLoopEnabled.load(std::memory_order_acquire)) return;

    int count = g_bossDefeatCount.fetch_add(1, std::memory_order_acq_rel) + 1;
    int32_t curArea = g_lastAreaMgrId.load(std::memory_order_acquire);
    if (curArea > 0) {
        g_lastBossAreaId.store(curArea, std::memory_order_release);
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

    int targetMobs = g_howManyMonsterInBoss.load(std::memory_order_acquire);
    if (targetMobs < 1) targetMobs = 1;
    if (targetMobs > 10) targetMobs = 10;
    int hits = g_monsterDrawHits.fetch_add(1, std::memory_order_acq_rel) + 1;
    LOGI("BossLoop MonsterDead hit %d/%d in area=%d", hits, targetMobs, curArea);
    if (hits < targetMobs) {
        return;
    }
    g_monsterDrawHits.store(0, std::memory_order_release);

    bool expected = false;
    if (g_bossDeadPending.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        g_bossLoopTriggerTimeMs.store(now + 1000ULL, std::memory_order_release);
        g_bossLoopCooldownUntilMs.store(now + BOSS_LOOP_COOLDOWN_MS, std::memory_order_release);
        g_waitReturnLatch.store(false, std::memory_order_release);
        g_bossLoopReadyToReenter.store(true, std::memory_order_release);
        g_reentryPending.store(false, std::memory_order_release);
        g_bossWarpDirectQueued.store(true, std::memory_order_release);
        g_bossWarpDirectExecuteAtMs.store(now + 1000ULL, std::memory_order_release);
        LOGI("BossLoop reached %d/%d -> direct setWarp queued in 1000ms (area=%d)",
             hits, targetMobs, curArea);
    }
}

void hook_SetExceptionalMapDrawPos(void* instance, int32_t areaID) {
    LOGI("PROBE SetExceptionalAdjustMapDrawPosition inst=%p areaID=%d", instance, areaID);
    if (orig_SetExceptionalMapDrawPos) orig_SetExceptionalMapDrawPos(instance, areaID);
}

void hook_MonsterToAttack(void* instance, int monsterID, int skillID) {
    static thread_local bool inCall = false;
    if (orig_MonsterToAttack == nullptr) return;
    if (inCall || !isLoggedInAtomic()) {
        orig_MonsterToAttack(instance, monsterID, skillID);
        return;
    }
    int repeatCount = g_monsterAttackRepeat.load(std::memory_order_acquire);
    if (repeatCount < 1) repeatCount = 1;
    if (repeatCount > 10) repeatCount = 10;

    inCall = true;
    for (int i = 0; i < repeatCount; ++i) {
        orig_MonsterToAttack(instance, monsterID, skillID);
    }
    inCall = false;
}

void (*orig_Player_skillUse)(void* instance, int32_t targetUUID, int32_t targetKind, int32_t skillID, int32_t skillLv) = nullptr;
static void record_uuid_candidate(int32_t uuid, int32_t species);
static void mark_uuid_candidate_pulled(int32_t uuid, uint64_t nowMs);
extern std::atomic<uint64_t> g_lastSkillActivityMs;
extern std::atomic<int32_t> g_activeSkillTargetUuid;

void (*orig_UseNativeSkillPrep)(void* instance, int32_t targetUUID, int32_t targetKind, int32_t skillID, int32_t skillLv) = nullptr;
void (*orig_setTargetUuid)(void* instance, int32_t uuid) = nullptr;

void hook_Player_skillUse(void* instance, int32_t targetUUID, int32_t targetKind, int32_t skillID, int32_t skillLv) {
    if (targetKind == 1 && targetUUID != 0) {
        record_uuid_candidate(targetUUID, g_selectedMobSpecies.load(std::memory_order_acquire));
        g_activeSkillTargetUuid.store(targetUUID, std::memory_order_release);
        g_lastSkillActivityMs.store(nowMonotonicMs(), std::memory_order_release);
    }
    LOGI("SRC_SKILL_USE inst=%p uuid=%d kind=%d skill=%d lv=%d",
         instance, targetUUID, targetKind, skillID, skillLv);
    if (orig_Player_skillUse) orig_Player_skillUse(instance, targetUUID, targetKind, skillID, skillLv);
}

void hook_UseNativeSkillPrep(void* instance, int32_t targetUUID, int32_t targetKind, int32_t skillID, int32_t skillLv) {
    if (g_skillHookPassthrough.load(std::memory_order_acquire)) {
        if (orig_UseNativeSkillPrep) orig_UseNativeSkillPrep(instance, targetUUID, targetKind, skillID, skillLv);
        return;
    }

    if (targetKind == 1 && targetUUID != 0) {
        record_uuid_candidate(targetUUID, g_selectedMobSpecies.load(std::memory_order_acquire));
        g_activeSkillTargetUuid.store(targetUUID, std::memory_order_release);
        g_lastSkillActivityMs.store(nowMonotonicMs(), std::memory_order_release);
    }
    LOGI("SRC_SKILL_PREP inst=%p uuid=%d kind=%d skill=%d lv=%d",
         instance, targetUUID, targetKind, skillID, skillLv);
    if (orig_UseNativeSkillPrep) orig_UseNativeSkillPrep(instance, targetUUID, targetKind, skillID, skillLv);
}

void hook_setTargetUuid(void* instance, int32_t uuid) {
    if (uuid != 0) record_uuid_candidate(uuid, g_selectedMobSpecies.load(std::memory_order_acquire));
    LOGI("SRC_SET_TARGET inst=%p uuid=%d", instance, uuid);
    if (orig_setTargetUuid) orig_setTargetUuid(instance, uuid);
}

void hook_SkillUse(void* instance, int16_t skillID, int8_t skillLv, int32_t targetUUID, int8_t targetKind) {
    if (g_skillHookPassthrough.load(std::memory_order_acquire)) {
        if (orig_SkillUse) orig_SkillUse(instance, skillID, skillLv, targetUUID, targetKind);
        return;
    }

    static thread_local bool inCall = false;
    static std::atomic<uint64_t> auditSeq{0};
    static std::atomic<uint64_t> lastAuditLogMs{0};
    if (orig_SkillUse == nullptr) return;
    if (inCall || !isLoggedInAtomic()) {
        orig_SkillUse(instance, skillID, skillLv, targetUUID, targetKind);
        return;
    }
    int repeatCount = g_skillUseRepeat.load(std::memory_order_acquire);
    if (repeatCount < 1) repeatCount = 1;
    if (repeatCount > 5) repeatCount = 5;

    uint64_t now = nowMonotonicMs();
    uint64_t seq = auditSeq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t prevAudit = lastAuditLogMs.load(std::memory_order_relaxed);
    int32_t selectedSp = g_selectedMobSpecies.load(std::memory_order_acquire);
    if (targetKind == 1 && targetUUID != 0) {
        record_uuid_candidate(targetUUID, selectedSp);
        g_activeSkillTargetUuid.store(targetUUID, std::memory_order_release);
        g_lastSkillActivityMs.store(now, std::memory_order_release);
    }
    int32_t prevTargetUuid = g_lastSkillTargetUuid.exchange(targetUUID, std::memory_order_acq_rel);
    int8_t prevTargetKind = g_lastSkillTargetKind.exchange(targetKind, std::memory_order_acq_rel);
    int32_t scannedUuid = 0;
    int32_t scannedX = 0;
    int32_t scannedZ = 0;
    if (selectedSp > 0) {
        pthread_mutex_lock(&g_mobScanMutex);
        int n = g_detectedMobCount.load(std::memory_order_acquire);
        for (int i = 0; i < n; ++i) {
            if (g_detectedMobs[i].species == selectedSp) {
                scannedUuid = g_detectedMobs[i].lastUuid;
                scannedX = g_detectedMobs[i].lastX;
                scannedZ = g_detectedMobs[i].lastZ;
                break;
            }
        }
        pthread_mutex_unlock(&g_mobScanMutex);
    }

    uintptr_t instAddr = 0;
    int32_t instField10 = 0;
    int32_t instField14 = 0;
    if (is_valid_ptr(instance, instAddr)) {
        instField10 = *reinterpret_cast<const int32_t*>(instAddr + 0x10);
        instField14 = *reinterpret_cast<const int32_t*>(instAddr + 0x14);
    }

    if (seq <= 30 || (now - prevAudit) >= 350ULL) {
        lastAuditLogMs.store(now, std::memory_order_relaxed);
        int32_t deltaUuid = targetUUID - prevTargetUuid;
        LOGI("SKILL_AUDIT #%llu inst=%p skillID=%d lv=%d targetUUID=%d(prev=%d,d=%d) targetKind=%d(prev=%d) repeat=%d area=%d selSp=%d scanUUID=%d scanXZ=(%d,%d) f10=%d f14=%d expMode=%d",
             static_cast<unsigned long long>(seq),
             instance,
             static_cast<int>(skillID),
             static_cast<int>(skillLv),
             targetUUID, prevTargetUuid, deltaUuid,
             static_cast<int>(targetKind), static_cast<int>(prevTargetKind),
             repeatCount,
             g_lastAreaMgrId.load(std::memory_order_acquire),
             selectedSp,
             scannedUuid, scannedX, scannedZ,
             instField10, instField14,
             SKILL_UUID_EXPERIMENT_MODE);
    }

    int32_t effectiveTargetUUID = targetUUID;
    int effectiveRepeat = repeatCount;
#if SKILL_UUID_EXPERIMENT_MODE == 1
    bool matchedAnyScan = false;
    pthread_mutex_lock(&g_mobScanMutex);
    int scanN = g_detectedMobCount.load(std::memory_order_acquire);
    for (int i = 0; i < scanN; ++i) {
        if (g_detectedMobs[i].lastUuid == targetUUID) {
            matchedAnyScan = true;
            break;
        }
    }
    pthread_mutex_unlock(&g_mobScanMutex);
    if (seq <= 40 || (now - prevAudit) >= 350ULL) {
        LOGI("SKILL_EXP_SHADOW #%llu matchScan=%d targetUUID=%d scanUUID=%d",
             static_cast<unsigned long long>(seq), matchedAnyScan ? 1 : 0, targetUUID, scannedUuid);
    }
#elif SKILL_UUID_EXPERIMENT_MODE == 2
    if (scannedUuid != 0 && targetKind == 1) {
        int expUsed = g_expOverrideCount.load(std::memory_order_acquire);
        if (expUsed < kMaxExpOverridesPerSession) {
            int nextExp = g_expOverrideCount.fetch_add(1, std::memory_order_acq_rel) + 1;
            effectiveTargetUUID = scannedUuid;
            effectiveRepeat = 1;
            LOGI("SKILL_EXP_OVERRIDE #%d/%d origUUID=%d -> scanUUID=%d skillID=%d",
                 nextExp, kMaxExpOverridesPerSession, targetUUID, effectiveTargetUUID, static_cast<int>(skillID));
        }
    }
#endif

    uint64_t prevSkillMs = g_lastSkillUseMs.exchange(now, std::memory_order_acq_rel);
    if (prevSkillMs > 0 && (now - prevSkillMs) < 35ULL && repeatCount == 1) {
        uint64_t lastWarn = g_skillStuckWarnMs.load(std::memory_order_acquire);
        if (lastWarn == 0 || (now - lastWarn) >= 1000ULL) {
            g_skillStuckWarnMs.store(now, std::memory_order_release);
            LOGI("ANTI_STUCK SkillUse rapid-refire delta=%llu ms skillID=%d area=%d",
                 static_cast<unsigned long long>(now - prevSkillMs),
                 static_cast<int>(skillID),
                 g_lastAreaMgrId.load(std::memory_order_acquire));
        }
    }

    inCall = true;
    for (int i = 0; i < effectiveRepeat; ++i) {
        orig_SkillUse(instance, skillID, skillLv, effectiveTargetUUID, targetKind);
    }
    inCall = false;
}

void hook_setItemDelay(void* instance, int type) {
    bool itemDelayOn = false;
    {
        MenuLock lock;
        itemDelayOn = g_menu.loggedIn && g_menu.itemDelay;
    }
    if (itemDelayOn) {
        return;
    }
    if (orig_setItemDelay != nullptr) {
        orig_setItemDelay(instance, type);
    }
}

float hook_getDelayTime(void* instance) {
    static std::atomic<uint64_t> delayLogs{0};
    static std::atomic<bool> prevMotionState{false};
    bool skillDelayOn = false;
    bool curMotion = false;
    {
        MenuLock lock;
        skillDelayOn = g_menu.loggedIn && g_menu.skillDelay;
        curMotion = g_menu.loggedIn && g_menu.noSkillMotion;
    }
    bool prevMotion = prevMotionState.exchange(curMotion, std::memory_order_acq_rel);
    if (skillDelayOn) {
        uint64_t n = delayLogs.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n <= 25 || curMotion != prevMotion) {
            if (n <= 60) {
                LOGI("DELAY_RET_SKIP getDelayTime #%llu inst=%p -> 0.0f (orig skipped) motion=%d",
                     static_cast<unsigned long long>(n), instance, curMotion ? 1 : 0);
            }
        }
        return 0.0f;
    }
    return (orig_getDelayTime != nullptr) ? orig_getDelayTime(instance) : 0.0f;
}

float hook_CalcDelayTime(void* instance) {
    static std::atomic<int> hitLogs{0};
    bool skillDelayOn = false;
    bool curMotion = false;
    {
        MenuLock lock;
        skillDelayOn = g_menu.loggedIn && g_menu.skillDelay;
        curMotion = g_menu.loggedIn && g_menu.noSkillMotion;
    }
    if (skillDelayOn) {
        int n = hitLogs.fetch_add(1, std::memory_order_relaxed);
        if (n < 12) {
            LOGI("DELAY_RET_SKIP CalcDelayTime #%d inst=%p -> 0.0f (orig skipped) motion=%d",
                 n + 1, instance, curMotion ? 1 : 0);
        }
        return 0.0f;
    }
    return (orig_CalcDelayTime != nullptr) ? orig_CalcDelayTime(instance) : 0.0f;
}

float hook_CommonCalcSkillDelayTime(void* instance) {
    static std::atomic<int> hitLogs{0};
    bool skillDelayOn = false;
    bool curMotion = false;
    {
        MenuLock lock;
        skillDelayOn = g_menu.loggedIn && g_menu.skillDelay;
        curMotion = g_menu.loggedIn && g_menu.noSkillMotion;
    }
    if (skillDelayOn) {
        int n = hitLogs.fetch_add(1, std::memory_order_relaxed);
        if (n < 12) {
            LOGI("DELAY_RET_SKIP CommonCalcSkillDelayTime #%d inst=%p -> 0.0f (orig skipped) motion=%d",
                 n + 1, instance, curMotion ? 1 : 0);
        }
        return 0.0f;
    }
    return (orig_CommonCalcSkillDelayTime != nullptr) ? orig_CommonCalcSkillDelayTime(instance) : 0.0f;
}

int hook_getSkillMotion(void* instance, int skillID) {
    static std::atomic<int> motionLogs{0};
    int origVal = (orig_getSkillMotion != nullptr) ? orig_getSkillMotion(instance, skillID) : 0;
    bool noMotion = false;
    bool skillDelayOn = false;
    {
        MenuLock lock;
        noMotion = g_menu.loggedIn && g_menu.noSkillMotion;
        skillDelayOn = g_menu.loggedIn && g_menu.skillDelay;
    }
    if (noMotion) {
        int n = motionLogs.fetch_add(1, std::memory_order_relaxed);
        if (n < 12) {
            LOGI("MOTION_AUDIT getSkillMotion inst=%p skillID=%d orig=%d -> 0 skillDelay=%d",
                 instance, skillID, origVal, skillDelayOn ? 1 : 0);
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

    bool active = false;
    {
        MenuLock lock;
        active = g_menu.loggedIn && g_menu.noCastTime;
    }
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
    bool noCast = isLoggedInAtomic() && g_menu.noCastTime;
    if (n <= 12 || (now - prev) >= 400ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_UI_AUDIT Player.IsCasting seq=%llu inst=%p -> %d noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance, val ? 1 : 0,
             noCast ? 1 : 0,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    return val;
}

void hook_Player_UpdateCasting(void* instance) {
    static std::atomic<uint64_t> seq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    uint64_t n = seq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    bool noCast = isLoggedInAtomic() && g_menu.noCastTime;
    if (n <= 12 || (now - lastLogMs.load(std::memory_order_relaxed)) >= 500ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_UI_AUDIT Player.UpdateCasting seq=%llu inst=%p noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance,
             noCast ? 1 : 0,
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
    bool skillDelayOn = isLoggedInAtomic() && g_menu.skillDelay;
    bool noCast = isLoggedInAtomic() && g_menu.noCastTime;
    if (n <= 15 || (now - lastLogMs.load(std::memory_order_relaxed)) >= 400ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_RESET_AUDIT Player.ResetSkillDelay seq=%llu inst=%p skillDelay=%d noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance,
             skillDelayOn ? 1 : 0, noCast ? 1 : 0,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    if (orig_Player_ResetSkillDelay) orig_Player_ResetSkillDelay(instance);
}

void hook_Player_ResetSkillCast(void* instance) {
    static std::atomic<uint64_t> seq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    uint64_t n = seq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    bool skillDelayOn = isLoggedInAtomic() && g_menu.skillDelay;
    bool noCast = isLoggedInAtomic() && g_menu.noCastTime;
    if (n <= 15 || (now - lastLogMs.load(std::memory_order_relaxed)) >= 400ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("CAST_RESET_AUDIT Player.ResetSkillCast seq=%llu inst=%p skillDelay=%d noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance,
             skillDelayOn ? 1 : 0, noCast ? 1 : 0,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    if (orig_Player_ResetSkillCast) orig_Player_ResetSkillCast(instance);
}

int hook_Player_getDelayBarDraw(void* instance) {
    static std::atomic<uint64_t> seq{0};
    static std::atomic<uint64_t> lastLogMs{0};
    int val = orig_Player_getDelayBarDraw ? orig_Player_getDelayBarDraw(instance) : 0;
    uint64_t n = seq.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t now = nowMonotonicMs();
    bool skillDelayOn = isLoggedInAtomic() && g_menu.skillDelay;
    bool noCast = isLoggedInAtomic() && g_menu.noCastTime;
    if (n <= 15 || (now - lastLogMs.load(std::memory_order_relaxed)) >= 800ULL) {
        lastLogMs.store(now, std::memory_order_relaxed);
        LOGI("DELAY_BAR_AUDIT Player.getDelayBarDraw #%llu inst=%p val=%d skillDelay=%d noCast=%d area=%d",
             static_cast<unsigned long long>(n), instance, val,
             skillDelayOn ? 1 : 0, noCast ? 1 : 0,
             g_lastAreaMgrId.load(std::memory_order_acquire));
    }
    return val;
}


template <typename T>
static auto sync_menu_pull_impl(const T& m, int) -> decltype(m.monsterPullEnabled, void()) {
    g_monsterPullEnabled.store(m.monsterPullEnabled, std::memory_order_release);
}
template <typename T>
static void sync_menu_pull_impl(const T&, long) {}

void syncWarpRequestFromMenu() {
    sync_menu_pull_impl(g_menu, 0);
    int currentWarp = -1;
    bool loggedIn = false;
    {
        MenuLock lock;
        loggedIn = g_menu.loggedIn;
        currentWarp = g_menu.lastWarpId;
    }
    if (!loggedIn) return;
    int prevSeen = g_lastSeenWarpId.load(std::memory_order_acquire);
    if (currentWarp != -1 && currentWarp != prevSeen) {
        g_lastSeenWarpId.store(currentWarp, std::memory_order_release);
        g_pendingWarpId.store(currentWarp, std::memory_order_release);
    }
}

void enqueue_client_socket_change_area(int32_t areaID, int32_t warpX, int32_t warpZ);
void flushQueuedChangeAreaOnMainThread();

MonsterMgr_findByUuid_fn orig_MonsterMgr_findMonsterByUuid = nullptr;

static void audit_monster_object_readonly(int32_t selectedSpecies, int32_t scannedUuid) {
#if defined(__aarch64__)
    static uint64_t lastAuditMs = 0;
    static int32_t lastLoggedUuid = 0;
    static int32_t lastLoggedSpecies = 0;
    uint64_t now = nowMonotonicMs();
    if (lastAuditMs > 0 && (now - lastAuditMs) < 1200ULL) return;

    uintptr_t mgrAddr = g_lastMonsterMgrInst.load(std::memory_order_acquire);
    void* mgrInst = reinterpret_cast<void*>(mgrAddr);
    uintptr_t validMgr = 0;
    bool hasMgr = is_valid_ptr(mgrInst, validMgr);

    void* monsterObj = nullptr;
    const char* srcTag = "none";

    if (hasMgr && orig_MonsterMgr_findMonsterByUuid != nullptr && scannedUuid != 0) {
        monsterObj = orig_MonsterMgr_findMonsterByUuid(reinterpret_cast<void*>(validMgr), scannedUuid);
        uintptr_t mAddr = 0;
        if (is_valid_ptr(monsterObj, mAddr)) {
            srcTag = "findByUuid";
        } else {
            monsterObj = nullptr;
        }
    }

    if (monsterObj == nullptr) {
        uintptr_t pAddr = 0;
        if (is_valid_ptr(reinterpret_cast<void*>(g_lastPlayerInstance.load(std::memory_order_acquire)), pAddr)) {
            void* tm = *reinterpret_cast<void* const*>(pAddr + PLAYER_TARGET_MONSTER_OFFSET);
            uintptr_t mAddr = 0;
            if (is_valid_ptr(tm, mAddr)) {
                monsterObj = tm;
                srcTag = "player+0x70";
            }
        }
    }

    uintptr_t mAddr = 0;
    if (!is_valid_ptr(monsterObj, mAddr)) return;

    int32_t mUuid = *reinterpret_cast<const int32_t*>(mAddr + MONSTER_UUID_OFFSET);
    int32_t mSpecies = *reinterpret_cast<const int32_t*>(mAddr + MONSTER_SPECIES_OFFSET);
    int32_t mHp = *reinterpret_cast<const int32_t*>(mAddr + MONSTER_HP_OFFSET);
    float nextPos[3] = {0.0f, 0.0f, 0.0f};
    std::memcpy(nextPos, reinterpret_cast<const void*>(mAddr + MONSTER_NEXT_POS_OFFSET), sizeof(nextPos));

    bool posFinite = std::isfinite(nextPos[0]) && std::isfinite(nextPos[1]) && std::isfinite(nextPos[2]);
    if (!posFinite) return;

    if (mUuid == lastLoggedUuid && mSpecies == lastLoggedSpecies && (now - lastAuditMs) < 5000ULL) {
        return;
    }

    lastAuditMs = now;
    lastLoggedUuid = mUuid;
    lastLoggedSpecies = mSpecies;

    char mLabel[48]{};
    int32_t mLv = (orig_Monster_getLv != nullptr) ? orig_Monster_getLv(monsterObj) : 0;
    build_monster_label(monsterObj, mSpecies, mLv, mLabel, sizeof(mLabel));
    if (mLabel[0] != '\0') {
        pthread_mutex_lock(&g_mobScanMutex);
        int nCur = g_detectedMobCount.load(std::memory_order_acquire);
        for (int i = 0; i < nCur; ++i) {
            if (g_detectedMobs[i].species == mSpecies) {
                if (mLv > 0) g_detectedMobs[i].level = mLv;
                std::snprintf(g_detectedMobs[i].label, sizeof(g_detectedMobs[i].label), "%s", mLabel);
                break;
            }
        }
        pthread_mutex_unlock(&g_mobScanMutex);
    }
    LOGI("MONSTER_OBJ_AUDIT src=%s mgr=0x%llx obj=0x%llx selSp=%d scanUUID=%d mUUID=%d mSp=%d mHP=%d label=%s nextPos=(%.2f,%.2f,%.2f)",
         srcTag,
         static_cast<unsigned long long>(validMgr),
         static_cast<unsigned long long>(mAddr),
         selectedSpecies, scannedUuid, mUuid, mSpecies, mHp,
         mLabel[0] ? mLabel : "-",
         nextPos[0], nextPos[1], nextPos[2]);
#else
    (void)selectedSpecies;
    (void)scannedUuid;
#endif
}

std::atomic<uint64_t> g_lastMonsterPullMs{0};
std::atomic<int> g_monsterPullWriteCount{0};
std::atomic<uint64_t> g_lastSkillActivityMs{0};
std::atomic<int32_t> g_activeSkillTargetUuid{0};
constexpr uint64_t kPullPauseAfterSkillMs = 600ULL;
constexpr int kMaxMonsterPullWritesPerSession = 50000;
constexpr uint64_t kMonsterPullCooldownMs = 180ULL;

constexpr int kUuidCandidateCap = 32;
struct UuidCandidateEntry {
    int32_t uuid;
    int32_t species;
    uint64_t lastSeenMs;
    uint64_t lastPulledMs;
};
UuidCandidateEntry g_uuidPool[kUuidCandidateCap]{};
std::atomic<int> g_uuidPoolWriteIdx{0};
pthread_mutex_t g_uuidPoolMutex = PTHREAD_MUTEX_INITIALIZER;

static void record_uuid_candidate(int32_t uuid, int32_t species = -1) {
    if (uuid == 0) return;
    uint64_t now = nowMonotonicMs();
    pthread_mutex_lock(&g_uuidPoolMutex);
    int found = -1;
    for (int i = 0; i < kUuidCandidateCap; ++i) {
        if (g_uuidPool[i].uuid == uuid) {
            found = i;
            break;
        }
    }
    if (found >= 0) {
        g_uuidPool[found].lastSeenMs = now;
        if (species > 0) g_uuidPool[found].species = species;
    } else {
        int idx = g_uuidPoolWriteIdx.fetch_add(1, std::memory_order_acq_rel) % kUuidCandidateCap;
        g_uuidPool[idx] = UuidCandidateEntry{uuid, species, now, 0};
    }
    pthread_mutex_unlock(&g_uuidPoolMutex);
}

static void mark_uuid_candidate_pulled(int32_t uuid, uint64_t nowMs) {
    if (uuid == 0) return;
    pthread_mutex_lock(&g_uuidPoolMutex);
    for (int i = 0; i < kUuidCandidateCap; ++i) {
        if (g_uuidPool[i].uuid == uuid) {
            g_uuidPool[i].lastPulledMs = nowMs;
            break;
        }
    }
    pthread_mutex_unlock(&g_uuidPoolMutex);
}

static void maybe_pull_monster_next_pos_readonly_gated(int32_t selectedSpecies, int32_t scannedUuid,
                                                        float tx, float ty, float tz, bool okPos) {
#if MONSTER_PULL_EXPERIMENT_MODE == 1 && defined(__aarch64__)
    if (!okPos || selectedSpecies <= 0) return;
    if (!std::isfinite(tx) || !std::isfinite(ty) || !std::isfinite(tz)) return;

    uint64_t now = nowMonotonicMs();
    uint64_t lastSkillMs = g_lastSkillActivityMs.load(std::memory_order_acquire);
    if (lastSkillMs > 0 && (now - lastSkillMs) < kPullPauseAfterSkillMs) return;

    uint64_t lastPull = g_lastMonsterPullMs.load(std::memory_order_acquire);
    if (lastPull > 0 && (now - lastPull) < kMonsterPullCooldownMs) return;

    uintptr_t mgrAddr = g_lastMonsterMgrInst.load(std::memory_order_acquire);
    uintptr_t validMgr = 0;
    if (!is_valid_ptr(reinterpret_cast<void*>(mgrAddr), validMgr)) return;
    if (orig_MonsterMgr_findMonsterByUuid == nullptr) return;

    // Collect ALL unique UUID candidates matching selectedSpecies from pool + activeTarget + scannedUuid
    int32_t candidates[kUuidCandidateCap + 2]{};
    int candCount = 0;
    auto pushUnique = [&](int32_t u) {
        if (u == 0) return;
        for (int k = 0; k < candCount; ++k) {
            if (candidates[k] == u) return;
        }
        if (candCount < kUuidCandidateCap + 2) {
            candidates[candCount++] = u;
        }
    };

    int32_t activeTarget = g_activeSkillTargetUuid.load(std::memory_order_acquire);
    pushUnique(activeTarget);
    pushUnique(scannedUuid);

    pthread_mutex_lock(&g_uuidPoolMutex);
    for (int i = 0; i < kUuidCandidateCap; ++i) {
        if (g_uuidPool[i].uuid != 0 &&
            (g_uuidPool[i].species == selectedSpecies || g_uuidPool[i].species <= 0)) {
            pushUnique(g_uuidPool[i].uuid);
        }
    }
    pthread_mutex_unlock(&g_uuidPoolMutex);

    if (!g_monsterPullEnabled.load(std::memory_order_acquire)) return;
    if (candCount == 0) return;

    static uint64_t lastSinglePullMs = 0;
    if (lastSinglePullMs != 0 && (now - lastSinglePullMs) < 350ULL) return;
    int pulledThisTick = 0;
    for (int c = 0; c < candCount && pulledThisTick < 1; ++c) {
        int32_t candUuid = candidates[c];
        void* monsterObj = orig_MonsterMgr_findMonsterByUuid(reinterpret_cast<void*>(validMgr), candUuid);
        uintptr_t mAddr = 0;
        if (!is_valid_ptr(monsterObj, mAddr)) continue;

        int32_t mUuid = *reinterpret_cast<const int32_t*>(mAddr + MONSTER_UUID_OFFSET);
        int32_t mSpecies = *reinterpret_cast<const int32_t*>(mAddr + MONSTER_SPECIES_OFFSET);
        int32_t mHp = *reinterpret_cast<const int32_t*>(mAddr + MONSTER_HP_OFFSET);
        if (mUuid == 0 || mUuid != candUuid || mSpecies != selectedSpecies || mHp <= 0) continue;

        float beforePos[3] = {0.0f, 0.0f, 0.0f};
        std::memcpy(beforePos, reinterpret_cast<const void*>(mAddr + MONSTER_NEXT_POS_OFFSET), sizeof(beforePos));
        if (!std::isfinite(beforePos[0]) || !std::isfinite(beforePos[1]) || !std::isfinite(beforePos[2])) continue;

        float dx = tx - beforePos[0];
        float dz = tz - beforePos[2];
        if ((dx * dx + dz * dz) < (0.20f * 0.20f)) continue;

        (void)ty;
        float safeY = std::isfinite(beforePos[1]) ? beforePos[1] : ty;
        float targetPos[3] = {tx, safeY, tz};
        std::memcpy(reinterpret_cast<void*>(mAddr + MONSTER_NEXT_POS_OFFSET), targetPos, sizeof(targetPos));
        if (orig_MonsterMgr_updateMonsterPos != nullptr) {
            orig_MonsterMgr_updateMonsterPos(reinterpret_cast<void*>(validMgr), monsterObj, tx, safeY, tz);
        }

        mark_uuid_candidate_pulled(candUuid, now);
        ++pulledThisTick;
        int nextUsed = g_monsterPullWriteCount.fetch_add(1, std::memory_order_acq_rel) + 1;
        if (nextUsed <= 40 || (nextUsed % 25) == 0) {
            LOGI("MONSTER_PULL_ALL #%d src=pool[%d/%d] obj=0x%llx sp=%d uuid=%d hp=%d before=(%.2f,%.2f,%.2f) -> after=(%.2f,%.2f,%.2f)",
                 nextUsed, c, candCount,
                 static_cast<unsigned long long>(mAddr),
                 mSpecies, mUuid, mHp,
                 beforePos[0], beforePos[1], beforePos[2],
                 targetPos[0], targetPos[1], targetPos[2]);
        }
    }

    if (pulledThisTick > 0) {
        lastSinglePullMs = now;
        g_lastMonsterPullMs.store(now, std::memory_order_release);
    }
#else
    (void)selectedSpecies;
    (void)scannedUuid;
    (void)tx;
    (void)ty;
    (void)tz;
    (void)okPos;
#endif
}

void syncMenuStateToGame() {
    MenuState snap{};
    {
        MenuLock lock;
        snap = g_menu;
    }
    g_loggedIn.store(snap.loggedIn, std::memory_order_release);
    g_monsterPullEnabled.store(snap.monsterPullEnabled, std::memory_order_release);

    if (!snap.loggedIn) {
        g_playerIsFly.store(false, std::memory_order_release);
        g_gmSpeedOverrideEnabled.store(false, std::memory_order_release);
        g_monsterAttackRepeat.store(1, std::memory_order_release);
        g_skillUseRepeat.store(1, std::memory_order_release);
        g_bossLoopEnabled.store(false, std::memory_order_release);
        g_pendingWarpId.store(-1, std::memory_order_release);
        return;
    }

    if (snap.walkthrough != g_prevWalkthrough) {
        g_prevWalkthrough = snap.walkthrough;
        g_playerIsFly.store(snap.walkthrough, std::memory_order_release);
        void* player = resolve_player_instance();
        if (player != nullptr) apply_player_is_fly(player, snap.walkthrough);
    }
    if (snap.movementSpeed != g_prevMoveSpeed) {
        g_prevMoveSpeed = snap.movementSpeed;
        g_playerGmSpeed.store(snap.movementSpeed, std::memory_order_release);
        g_gmSpeedOverrideEnabled.store(snap.movementSpeed > 1.0f, std::memory_order_release);
        void* player = resolve_player_instance();
        if (player != nullptr) apply_player_gm_speed(player, snap.movementSpeed);
    }
    if (snap.multiAttack != g_prevMultiAttack) {
        g_prevMultiAttack = snap.multiAttack;
        int v = snap.multiAttack < 1 ? 1 : (snap.multiAttack > 10 ? 10 : snap.multiAttack);
        g_monsterAttackRepeat.store(v, std::memory_order_release);
    }
    static bool prevNoSkillMotion = false;
    if (snap.noSkillMotion != prevNoSkillMotion) {
        prevNoSkillMotion = snap.noSkillMotion;
        LOGI("MENU noSkillMotion=%d skillDelay=%d noCast=%d",
             snap.noSkillMotion ? 1 : 0,
             snap.skillDelay ? 1 : 0,
             snap.noCastTime ? 1 : 0);
    }
    if (snap.multiSkill != g_prevMultiSkill) {
        g_prevMultiSkill = snap.multiSkill;
        int v = snap.multiSkill < 1 ? 1 : (snap.multiSkill > 5 ? 5 : snap.multiSkill);
        g_skillUseRepeat.store(v, std::memory_order_release);
    }
    maybe_install_deferred_mob_hooks();
    uint64_t remainMobMs = 0;
    bool mobUnlocked = is_mob_feature_unlocked(&remainMobMs);
    g_mobScannerEnabled.store(mobUnlocked && snap.mobScannerEnabled, std::memory_order_release);
    {
        int localSpecies[8] = {0};
        char localLabels[8][48]{};
        int cnt = 0;
        int copyN = 0;
        if (mobUnlocked) {
            pthread_mutex_lock(&g_mobScanMutex);
            cnt = g_detectedMobCount.load(std::memory_order_acquire);
            copyN = cnt < 8 ? cnt : 8;
            for (int i = 0; i < copyN; ++i) {
                localSpecies[i] = g_detectedMobs[i].species;
                if (g_detectedMobs[i].label[0] != '\0') {
                    std::snprintf(localLabels[i], sizeof(localLabels[i]), "%s", g_detectedMobs[i].label);
                } else {
                    std::snprintf(localLabels[i], sizeof(localLabels[i]), "ID:%d", localSpecies[i]);
                }
            }
            pthread_mutex_unlock(&g_mobScanMutex);
        }

        int idx = snap.selectedMobIdx;
        if (idx < 0 || idx >= copyN) idx = 0;
        int32_t pickedSpecies = (copyN > 0) ? localSpecies[idx] : -1;
        int32_t prevPickedSp = g_selectedMobSpecies.exchange(pickedSpecies, std::memory_order_acq_rel);
        if (prevPickedSp != pickedSpecies && pickedSpecies > 0) {
            g_monsterPullWriteCount.store(0, std::memory_order_release);
            g_lastMonsterPullMs.store(0, std::memory_order_release);
        }

        int32_t mobX = 0, mobZ = 0, mobUuid = 0;
        bool hasMobCoords = false;
        if (mobUnlocked && pickedSpecies > 0) {
            pthread_mutex_lock(&g_mobScanMutex);
            int curN = g_detectedMobCount.load(std::memory_order_acquire);
            for (int i = 0; i < curN; ++i) {
                if (g_detectedMobs[i].species == pickedSpecies) {
                    mobX = g_detectedMobs[i].lastX;
                    mobZ = g_detectedMobs[i].lastZ;
                    mobUuid = g_detectedMobs[i].lastUuid;
                    hasMobCoords = true;
                    break;
                }
            }
            pthread_mutex_unlock(&g_mobScanMutex);
        }

        if (mobUnlocked && pickedSpecies > 0 && mobUuid != 0 &&
            g_detectedMobCount.load(std::memory_order_acquire) > 0 &&
            localLabels[idx][0] == 'I' && localLabels[idx][1] == 'D' && localLabels[idx][2] == ':') {
            uintptr_t mgrAddr = g_lastMonsterMgrInst.load(std::memory_order_acquire);
            uintptr_t validMgr = 0;
            if (orig_MonsterMgr_findMonsterByUuid != nullptr &&
                is_valid_ptr(reinterpret_cast<void*>(mgrAddr), validMgr)) {
                void* mObj = orig_MonsterMgr_findMonsterByUuid(reinterpret_cast<void*>(validMgr), mobUuid);
                uintptr_t mAddr = 0;
                if (is_valid_ptr(mObj, mAddr)) {
                    char lbl[48]{};
                    int32_t lv = (orig_Monster_getLv != nullptr) ? orig_Monster_getLv(mObj) : 0;
                    build_monster_label(mObj, pickedSpecies, lv, lbl, sizeof(lbl));
                    if (lbl[0] != '\0') {
                        std::snprintf(localLabels[idx], sizeof(localLabels[idx]), "%s", lbl);
                        pthread_mutex_lock(&g_mobScanMutex);
                        int nCur = g_detectedMobCount.load(std::memory_order_acquire);
                        for (int i = 0; i < nCur; ++i) {
                            if (g_detectedMobs[i].species == pickedSpecies) {
                                if (lv > 0) g_detectedMobs[i].level = lv;
                                std::snprintf(g_detectedMobs[i].label, sizeof(g_detectedMobs[i].label), "%s", lbl);
                                break;
                            }
                        }
                        pthread_mutex_unlock(&g_mobScanMutex);
                    }
                }
            }
        }

        float tx = 0.0f, ty = 0.0f, tz = 0.0f, yaw = 0.0f;
        bool okPos = false;
        static int lastLoggedProbeSeq = -1;
        static bool pendingProbeAfterPlayer = false;
        static int pendingProbeSeq = 0;
        static int32_t pendingProbeSpecies = -1;

        if (snap.mobProbeEnabled && snap.mobProbeSeq != lastLoggedProbeSeq) {
            pendingProbeAfterPlayer = true;
            pendingProbeSeq = snap.mobProbeSeq;
            pendingProbeSpecies = pickedSpecies;
        }

        bool shouldLogProbe = false;
        if (mobUnlocked) {
            okPos = compute_two_step_front_pos(tx, ty, tz, yaw, 1.2f);
            if (pickedSpecies > 0) {
                maybe_pull_monster_next_pos_readonly_gated(pickedSpecies, mobUuid, tx, ty, tz, okPos);
            }
            static int32_t lastCalibArea = -1;
            static int32_t lastCalibSpecies = -1;
            int32_t curAreaCalib = g_lastAreaMgrId.load(std::memory_order_acquire);
            if (hasMobCoords && pickedSpecies > 0 &&
                (curAreaCalib != lastCalibArea || pickedSpecies != lastCalibSpecies)) {
                lastCalibArea = curAreaCalib;
                lastCalibSpecies = pickedSpecies;
                float px = 0.0f, py = 0.0f, pz = 0.0f;
                int posSrcTag = 0;
                bool hasPlayerPos = false;
                uintptr_t pAddr = 0;
                if (is_valid_ptr(reinterpret_cast<void*>(g_lastPlayerInstance.load(std::memory_order_acquire)), pAddr)) {
                    float np[3] = {0.0f, 0.0f, 0.0f};
                    float mp[3] = {0.0f, 0.0f, 0.0f};
                    std::memcpy(np, reinterpret_cast<const void*>(pAddr + PLAYER_NEXT_POS_OFFSET), sizeof(np));
                    std::memcpy(mp, reinterpret_cast<const void*>(pAddr + PLAYER_MOVE_POINT_OFFSET), sizeof(mp));
                    bool npZero = (!std::isfinite(np[0]) || !std::isfinite(np[1]) || !std::isfinite(np[2]) ||
                                   (std::fabs(np[0]) < 0.001f && std::fabs(np[2]) < 0.001f));
                    if (!npZero) {
                        px = np[0]; py = np[1]; pz = np[2];
                        posSrcTag = 258;
                        hasPlayerPos = true;
                    } else if (std::isfinite(mp[0]) && std::isfinite(mp[1]) && std::isfinite(mp[2])) {
                        px = mp[0]; py = mp[1]; pz = mp[2];
                        posSrcTag = 0xF8;
                        hasPlayerPos = true;
                    }
                }
                float ratioX = (hasPlayerPos && std::fabs(px) > 0.01f) ? (static_cast<float>(mobX) / px) : 0.0f;
                float ratioZ = (hasPlayerPos && std::fabs(pz) > 0.01f) ? (static_cast<float>(mobZ) / pz) : 0.0f;
                float yawWrapped = wrap_yaw_deg(yaw);
                LOGI("MOB_CALIB area=%d species=%d uuid=%d mobXZ=(%d,%d) playerPos(0x%X)=(%.2f,%.2f,%.2f) okP=%d ratioXZ=(%.3f,%.3f) yaw=%.1f",
                     curAreaCalib, static_cast<int>(pickedSpecies), static_cast<int>(mobUuid),
                     mobX, mobZ, posSrcTag, px, py, pz, hasPlayerPos ? 1 : 0, ratioX, ratioZ, yawWrapped);
            }
            if (pendingProbeAfterPlayer) {
                lastLoggedProbeSeq = pendingProbeSeq;
                pendingProbeAfterPlayer = false;
                shouldLogProbe = true;
            }
        }

        {
            MenuLock lock;
            g_menu.detectedMobCount = cnt;
            for (int i = 0; i < 8; ++i) {
                g_menu.detectedMobSpecies[i] = (i < copyN) ? localSpecies[i] : 0;
                if (i < copyN) {
                    std::snprintf(g_menu.detectedMobLabels[i], sizeof(g_menu.detectedMobLabels[i]), "%s", localLabels[i]);
                } else {
                    g_menu.detectedMobLabels[i][0] = '\0';
                }
            }
            g_menu.selectedMobIdx = (copyN > 0) ? idx : 0;
            g_menu.selectedMobSpecies = pickedSpecies;
            g_menu.mobTwoStepValid = okPos;
            g_menu.mobTwoStepX = tx;
            g_menu.mobTwoStepY = ty;
            g_menu.mobTwoStepZ = tz;
            g_menu.mobTwoStepYaw = yaw;
            if (!mobUnlocked) {
                if (!g_playerInstanceReady.load(std::memory_order_acquire)) {
                    std::snprintf(g_menu.mobProbeStatus, sizeof(g_menu.mobProbeStatus),
                                  "Pending Player...");
                } else {
                    std::snprintf(g_menu.mobProbeStatus, sizeof(g_menu.mobProbeStatus),
                                  "Pending +%.1fs...", static_cast<double>(remainMobMs) / 1000.0);
                }
            } else if (shouldLogProbe) {
                int32_t logSpecies = (pickedSpecies > 0) ? pickedSpecies : pendingProbeSpecies;
                LOGI("MOB_PROBE_2STEP seq=%d area=%d species=%d ok=%d pos=(%.2f,%.2f,%.2f) yaw=%.1f (AFTER PLAYER +5s)",
                     lastLoggedProbeSeq,
                     g_lastAreaMgrId.load(std::memory_order_acquire),
                     static_cast<int>(logSpecies),
                     okPos ? 1 : 0, tx, ty, tz, yaw);
                uintptr_t pAddr = 0;
                if (is_valid_ptr(reinterpret_cast<void*>(g_lastPlayerInstance.load(std::memory_order_acquire)), pAddr)) {
                    float movePt[3]  = {0.0f, 0.0f, 0.0f};
                    float nextPos[3] = {0.0f, 0.0f, 0.0f};
                    float prevPos[3] = {0.0f, 0.0f, 0.0f};
                    float winPos[3]  = {0.0f, 0.0f, 0.0f};
                    std::memcpy(movePt,  reinterpret_cast<const void*>(pAddr + PLAYER_MOVE_POINT_OFFSET), sizeof(movePt));
                    std::memcpy(nextPos, reinterpret_cast<const void*>(pAddr + PLAYER_NEXT_POS_OFFSET), sizeof(nextPos));
                    std::memcpy(prevPos, reinterpret_cast<const void*>(pAddr + PLAYER_PREV_WALK_POS_OFFSET), sizeof(prevPos));
                    std::memcpy(winPos,  reinterpret_cast<const void*>(pAddr + OBJ3D_WIN_POS_OFFSET), sizeof(winPos));
                    LOGI("MOB_POS_OFFSETS seq=%d F8=(%.2f,%.2f,%.2f) 258=(%.2f,%.2f,%.2f) 2AC=(%.2f,%.2f,%.2f) 60=(%.2f,%.2f,%.2f)",
                         lastLoggedProbeSeq,
                         movePt[0], movePt[1], movePt[2],
                         nextPos[0], nextPos[1], nextPos[2],
                         prevPos[0], prevPos[1], prevPos[2],
                         winPos[0], winPos[1], winPos[2]);
                }
                LOGI("MOB_2STEP_PROBE_ONLY seq=%d area=%d species=%d target=(%.2f,%.2f) yaw=%.1f (0xF8 autowrite disabled)",
                     lastLoggedProbeSeq,
                     g_lastAreaMgrId.load(std::memory_order_acquire),
                     static_cast<int>(logSpecies),
                     tx, tz, yaw);
                std::snprintf(g_menu.mobProbeStatus, sizeof(g_menu.mobProbeStatus),
                              "Logged #%d (ID=%d)", lastLoggedProbeSeq, static_cast<int>(logSpecies));
            }
        }
    }

    if (snap.bossLoop != g_prevBossLoop) {
        g_prevBossLoop = snap.bossLoop;
        g_bossLoopEnabled.store(snap.bossLoop, std::memory_order_release);
        if (!snap.bossLoop) {
            g_bossDeadPending.store(false, std::memory_order_release);
            g_waitReturnLatch.store(false, std::memory_order_release);
            g_reentryPending.store(false, std::memory_order_release);
            g_inExitTransition.store(false, std::memory_order_release);
            g_candidateTransitAreaId.store(-1, std::memory_order_release);
            g_exitedViaTransit.store(false, std::memory_order_release);
            g_bossLoopReadyToReenter.store(false, std::memory_order_release);
            g_bossDefeatCount.store(0, std::memory_order_release);
            g_monsterDrawHits.store(0, std::memory_order_release);
            g_reentryCount.store(0, std::memory_order_release);
            g_changeAreaInFlight.store(false, std::memory_order_release);
            g_pendingReentryAreaId.store(-1, std::memory_order_release);
        }
        LOGI("BossLoop %s (reentry_cfg=%d, mode=%d)",
             snap.bossLoop ? "ON" : "OFF",
             BOSS_LOOP_REENTRY_ENABLED,
             READONLY_AREA_PROBE_MODE);
    }
    int targetMobs = snap.howManyMonsterInBoss < 1 ? 1 : (snap.howManyMonsterInBoss > 10 ? 10 : snap.howManyMonsterInBoss);
    g_howManyMonsterInBoss.store(targetMobs, std::memory_order_release);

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
                (lastDirect == 0 || (now - lastDirect) >= 1000ULL)) {
                int32_t areaId = g_bossWarpStoreAreaId.load(std::memory_order_acquire);
                int32_t wx = g_bossWarpStoreX.load(std::memory_order_acquire);
                int32_t wz = g_bossWarpStoreZ.load(std::memory_order_acquire);
                uintptr_t wInst = g_bossWarpStoreInst.load(std::memory_order_acquire);
                uintptr_t validAddr = 0;
                if (areaId > 0 && is_valid_ptr(reinterpret_cast<void*>(wInst), validAddr) && orig_setWarp != nullptr) {
                    g_bossWarpDirectLastMs.store(now, std::memory_order_release);
                    int dCount = g_bossWarpDirectCount.fetch_add(1, std::memory_order_acq_rel) + 1;
                    g_changeAreaInFlight.store(false, std::memory_order_release);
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
    g_font = loadUiFontWithFallback(g_vg);
    {
        MenuLock lock;
        initDefaultMenu(g_menu);
        g_loggedIn.store(g_menu.loggedIn, std::memory_order_release);
        g_prevWalkthrough = !g_menu.walkthrough;
        g_prevMoveSpeed = -1.0f;
        g_prevMultiAttack = -1;
        g_prevMultiSkill = -1;
        g_prevBossLoop = !g_menu.bossLoop;
    }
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
                {
                    MenuLock lock;
                    renderMenu(g_vg, g_menu, static_cast<float>(w), static_cast<float>(h), g_font);
                    g_loggedIn.store(g_menu.loggedIn, std::memory_order_release);
                }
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

namespace rva_audit {
struct AuditSlot {
    const char* tag;
    uintptr_t rva;
    void* orig = nullptr;
    std::atomic<uint64_t> count{0};
    std::atomic<int64_t> last_ms{0};
};

static int64_t now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

template <size_t Idx>
static void audit_entry(void* a0, void* a1, void* a2, void* a3);

static AuditSlot g_slots[] = {
    {"RecvMonsterFromAttack", kRvaAudit_RecvMonsterFromAttack},
    {"RecvSkillUse", kRvaAudit_RecvSkillUse},
    {"RecvHpMpChange", kRvaAudit_RecvHpMpChange},
    {"ClientSocketSetError", kRvaAudit_ClientSocketSetError},
    {"ShowSkillFailedLog", kRvaAudit_ShowSkillFailedLog},
    {"BattleLogAddDealDmg", kRvaAudit_BattleLogAddDealDmg},
    {"ExecuteSkillInRange",   0x233F648},
    {"PlayerSkillUse",        0x22DF714},
};

template <size_t Idx>
static void audit_entry(void* a0, void* a1, void* a2, void* a3) {
    auto& s = g_slots[Idx];
    uint64_t n = s.count.fetch_add(1, std::memory_order_relaxed) + 1;
    int64_t t = now_ms();
    int64_t prev = s.last_ms.load(std::memory_order_relaxed);
    if (n <= 5 || (t - prev) >= 500) {
        s.last_ms.store(t, std::memory_order_relaxed);
        uintptr_t a3_val = 0;
        int has_a3_val = 0;
        if (Idx == 4 && a3 != nullptr) {
            uintptr_t addr = reinterpret_cast<uintptr_t>(a3);
            if ((addr & 0x3) == 0 && addr > 0x10000) {
                a3_val = static_cast<uintptr_t>(*reinterpret_cast<int32_t*>(a3));
                has_a3_val = 1;
            }
        }
        if (Idx == 1 && a2 != nullptr) {
            uintptr_t paddr = reinterpret_cast<uintptr_t>(a2);
            if (paddr > 0x10000) {
                int8_t res = *reinterpret_cast<const int8_t*>(paddr + 0x10);
                __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
                    "[RecvSkillUse pkt+0x10 result=%d]", static_cast<int>(res));
            }
        }
        if (has_a3_val) {
            __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
                "[%s #%llu] a0=%p a1=%p a2=%p a3=%p *a3=%d",
                s.tag, (unsigned long long)n, a0, a1, a2, a3, static_cast<int32_t>(a3_val));
        } else {
            __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
                "[%s #%llu] a0=%p a1=%p a2=%p a3=%p",
                s.tag, (unsigned long long)n, a0, a1, a2, a3);
        }
    }
    using Fn = void(*)(void*, void*, void*, void*);
    if (s.orig) {
        reinterpret_cast<Fn>(s.orig)(a0, a1, a2, a3);
    }
}


namespace {
using CalcSkillRangeFn = int (*)(void* instance, void* skl, int targetSize);
static CalcSkillRangeFn orig_CalcSkillRange = nullptr;
static std::atomic<uint64_t> g_calcRangeCalls{0};
static std::atomic<int64_t> g_calcRangeLastLogMs{0};


using CheckSkillUseConditionFn = bool (*)(void* instance, void* skl, int t, int* itemRequiredForSkill);
static CheckSkillUseConditionFn orig_CheckSkillUseCondition = nullptr;
static std::atomic<uint64_t> g_condCalls{0};
static std::atomic<int64_t> g_condLastLogMs{0};

static bool hook_CheckSkillUseCondition(void* instance, void* skl, int t, int* itemRequiredForSkill) {
    bool ret = orig_CheckSkillUseCondition ? orig_CheckSkillUseCondition(instance, skl, t, itemRequiredForSkill) : false;
    int reqItem = (itemRequiredForSkill != nullptr) ? *itemRequiredForSkill : -1;
    bool pullOn = g_monsterPullEnabled.load(std::memory_order_acquire);

    uint64_t n = g_condCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    int64_t now = now_ms();
    int64_t prev = g_condLastLogMs.load(std::memory_order_relaxed);
    if (n <= 10 || !ret || (now - prev) >= 500) {
        g_condLastLogMs.store(now, std::memory_order_relaxed);
        __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
            "[CheckSkillUseCondition #%llu] ret=%d pull=%d skl=%p t=%d reqItem=%d",
            static_cast<unsigned long long>(n), ret ? 1 : 0, pullOn ? 1 : 0, skl, t, reqItem);
    }
    return ret;
}

using CheckIsSkillUseableMsgFn = bool (*)(void* instance, int skillID, int skillLv);
static CheckIsSkillUseableMsgFn orig_CheckIsSkillUseableMsg = nullptr;
static std::atomic<uint64_t> g_useMsgCalls{0};
static std::atomic<int64_t> g_useMsgLastLogMs{0};

static bool hook_CheckIsSkillUseableMsg(void* instance, int skillID, int skillLv) {
    bool ret = orig_CheckIsSkillUseableMsg ? orig_CheckIsSkillUseableMsg(instance, skillID, skillLv) : false;
    bool pullOn = g_monsterPullEnabled.load(std::memory_order_acquire);

    uint64_t n = g_useMsgCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    int64_t now = now_ms();
    int64_t prev = g_useMsgLastLogMs.load(std::memory_order_relaxed);
    if (n <= 10 || !ret || (now - prev) >= 500) {
        g_useMsgLastLogMs.store(now, std::memory_order_relaxed);
        __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
            "[CheckIsSkillUseableMsg #%llu] ret=%d pull=%d skillID=0x%x(%d) lv=%d",
            static_cast<unsigned long long>(n), ret ? 1 : 0, pullOn ? 1 : 0,
            static_cast<unsigned int>(skillID), skillID, skillLv);
    }
    return ret;
}


// Removed failing TxSkillUse (0x221A1E4) DobbyHook (ret=-1)
// Exact dump.cs signature for 0x221A628:
// public void SkillUseWithData(short skillID, sbyte skillLv, int targetUUID, sbyte targetKind, int data)
using SkillUseWithDataFn = void (*)(void* instance, int16_t skillID, int8_t skillLv, int32_t targetUUID, int8_t targetKind, int32_t data);
static SkillUseWithDataFn orig_SkillUseWithData = nullptr;
static std::atomic<uint64_t> g_suwdCalls{0};
static std::atomic<int64_t> g_suwdLastLogMs{0};

static void hook_SkillUseWithData(void* instance, int16_t skillID, int8_t skillLv, int32_t targetUUID, int8_t targetKind, int32_t data) {
    bool pullOn = g_monsterPullEnabled.load(std::memory_order_acquire);
    uint64_t n = g_suwdCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    int64_t now = now_ms();
    int64_t prev = g_suwdLastLogMs.load(std::memory_order_relaxed);
    if (n <= 20 || (now - prev) >= 250) {
        g_suwdLastLogMs.store(now, std::memory_order_relaxed);
        __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
            "[SkillUseWithData #%llu] pull=%d skillID=0x%x(%d) lv=%d uuid=0x%x(%d) kind=%d data=%d",
            static_cast<unsigned long long>(n), pullOn ? 1 : 0,
            static_cast<unsigned int>(static_cast<uint16_t>(skillID)), static_cast<int>(skillID),
            static_cast<int>(skillLv),
            static_cast<unsigned int>(targetUUID), static_cast<int>(targetUUID),
            static_cast<int>(targetKind), static_cast<int>(data));
    }
    if (orig_SkillUseWithData) orig_SkillUseWithData(instance, skillID, skillLv, targetUUID, targetKind, data);
}

// Exact dump.cs signature for 0x2344260:
// private void ShowSkillUseFailedLog(Skill skl, int itemRequiredForSkill)
using ShowSkillUseFailedLogFn = void (*)(void* instance, void* skl, int32_t itemRequiredForSkill);
static ShowSkillUseFailedLogFn orig_ShowSkillUseFailedLog = nullptr;
static std::atomic<uint64_t> g_failLogCalls{0};

static void hook_ShowSkillUseFailedLog(void* instance, void* skl, int32_t itemRequiredForSkill) {
    bool pullOn = g_monsterPullEnabled.load(std::memory_order_acquire);
    uint64_t n = g_failLogCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
        "[ShowSkillUseFailedLog #%llu] pull=%d skl=%p reqItem=%d",
        static_cast<unsigned long long>(n), pullOn ? 1 : 0, skl, static_cast<int>(itemRequiredForSkill));
    if (orig_ShowSkillUseFailedLog) orig_ShowSkillUseFailedLog(instance, skl, itemRequiredForSkill);
}

static int hook_CalcSkillRange(void* instance, void* skl, int targetSize) {
    int baseRange = orig_CalcSkillRange ? orig_CalcSkillRange(instance, skl, targetSize) : 0;
    bool pullOn = g_monsterPullEnabled.load(std::memory_order_acquire);
    int outRange = baseRange;
    // Restored to pure passthrough (range boost did not fix skill failure)
    (void)pullOn;

    uint64_t n = g_calcRangeCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    int64_t t = now_ms();
    int64_t prev = g_calcRangeLastLogMs.load(std::memory_order_relaxed);
    if (n <= 5 || (t - prev) >= 500) {
        g_calcRangeLastLogMs.store(t, std::memory_order_relaxed);
        __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
            "[CalcSkillRange #%llu] a0=%p a1=%p a2=0x%x pull=%d base=%d out=%d",
            static_cast<unsigned long long>(n), instance, skl,
            static_cast<unsigned int>(targetSize), pullOn ? 1 : 0, baseRange, outRange);
    }
    return outRange;
}
} // namespace

template <size_t... Is>
static void install_impl(uintptr_t base, std::index_sequence<Is...>) {
    (void)std::initializer_list<int>{([&]() {
        auto& s = g_slots[Is];
        void* target = reinterpret_cast<void*>(base + s.rva);
        int ret = DobbyHook(target,
            reinterpret_cast<void*>(&audit_entry<Is>), &s.orig);
        __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
            "hook %s rva=0x%llx ret=%d orig=%p",
            s.tag, (unsigned long long)s.rva, ret, s.orig);
    }(), 0)...};
}

static void install(uintptr_t base) {
    install_impl(base, std::make_index_sequence<sizeof(g_slots)/sizeof(g_slots[0])>{});
    uintptr_t calcVa = base + kRvaAudit_CalcSkillRange;
    int retCalc = DobbyHook(reinterpret_cast<void*>(calcVa),
                            reinterpret_cast<void*>(hook_CalcSkillRange),
                            reinterpret_cast<void**>(reinterpret_cast<void*>(&orig_CalcSkillRange)));
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
        "DobbyHook CalcSkillRange va=0x%llx ret=%d orig=%p",
        static_cast<unsigned long long>(calcVa), retCalc, orig_CalcSkillRange);

    uintptr_t condVa = base + kRvaAudit_CheckSkillCondition;
    int retCond = DobbyHook(reinterpret_cast<void*>(condVa),
                            reinterpret_cast<void*>(hook_CheckSkillUseCondition),
                            reinterpret_cast<void**>(reinterpret_cast<void*>(&orig_CheckSkillUseCondition)));
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
        "DobbyHook CheckSkillUseCondition va=0x%llx ret=%d orig=%p",
        static_cast<unsigned long long>(condVa), retCond, orig_CheckSkillUseCondition);

    uintptr_t useMsgVa = base + 0x234211C;
    int retUseMsg = DobbyHook(reinterpret_cast<void*>(useMsgVa),
                              reinterpret_cast<void*>(hook_CheckIsSkillUseableMsg),
                              reinterpret_cast<void**>(reinterpret_cast<void*>(&orig_CheckIsSkillUseableMsg)));
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
        "DobbyHook CheckIsSkillUseableMsg va=0x%llx ret=%d orig=%p",
        static_cast<unsigned long long>(useMsgVa), retUseMsg, orig_CheckIsSkillUseableMsg);

    uintptr_t suwdVa = base + 0x221A628;
    int retSuwd = DobbyHook(reinterpret_cast<void*>(suwdVa),
                            reinterpret_cast<void*>(hook_SkillUseWithData),
                            reinterpret_cast<void**>(reinterpret_cast<void*>(&orig_SkillUseWithData)));
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
        "DobbyHook SkillUseWithData va=0x%llx ret=%d orig=%p",
        static_cast<unsigned long long>(suwdVa), retSuwd, orig_SkillUseWithData);

    uintptr_t failLogVa = base + 0x2344260;
    int retFailLog = DobbyHook(reinterpret_cast<void*>(failLogVa),
                               reinterpret_cast<void*>(hook_ShowSkillUseFailedLog),
                               reinterpret_cast<void**>(reinterpret_cast<void*>(&orig_ShowSkillUseFailedLog)));
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT",
        "DobbyHook ShowSkillUseFailedLog va=0x%llx ret=%d orig=%p",
        static_cast<unsigned long long>(failLogVa), retFailLog, orig_ShowSkillUseFailedLog);

}
} // namespace rva_audit

void* gameHookThread(void*) {
    while (!isLibraryLoaded(kTargetLibName)) {
        sleep(1);
    }
    uintptr_t base = getLibBase(kTargetLibName);
    g_libIl2cppBase.store(base, std::memory_order_release);
    LOGI("libil2cpp base=%p", reinterpret_cast<void*>(base));

#if defined(__aarch64__)
    if (base) {
        orig_MonsterMgr_findMonsterByUuid =
            reinterpret_cast<MonsterMgr_findByUuid_fn>(base + kRvaMonsterMgrFindByUuid);
        orig_MonsterMgr_updateMonsterPos =
            reinterpret_cast<MonsterMgr_updatePos_fn>(base + kRvaMonsterMgrUpdatePos);
        orig_Monster_getKeyName =
            reinterpret_cast<Il2CppStrFn>(base + kRvaMonsterGetKeyName);
        orig_Monster_getLv =
            reinterpret_cast<Il2CppIntFn>(base + kRvaMonsterGetLv);
        orig_Monster_getSpecies =
            reinterpret_cast<Il2CppIntFn>(base + kRvaMonsterGetSpecies);
        orig_Monster_getUUID =
            reinterpret_cast<Il2CppIntFn>(base + kRvaMonsterGetUUID);
        orig_Monster_getHP =
            reinterpret_cast<Il2CppIntFn>(base + kRvaMonsterGetHP);
        LOGI("Resolved MonsterManager.findMonsterByUUID va=0x%llx getKeyName=0x%llx getLv=0x%llx",
             static_cast<unsigned long long>(base + kRvaMonsterMgrFindByUuid),
             static_cast<unsigned long long>(base + kRvaMonsterGetKeyName),
             static_cast<unsigned long long>(base + kRvaMonsterGetLv));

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

        int retPSkill = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerSkillUse),
                                  reinterpret_cast<void*>(hook_Player_skillUse),
                                  reinterpret_cast<void**>(&orig_Player_skillUse));
        LOGI("DobbyHook Player.skillUse ret=%d", retPSkill);

        int retSkillPrep = DobbyHook(reinterpret_cast<void*>(base + kRvaUseNativeSkillPrep),
                                     reinterpret_cast<void*>(hook_UseNativeSkillPrep),
                                     reinterpret_cast<void**>(&orig_UseNativeSkillPrep));
        LOGI("DobbyHook UseNativeSkillPreparation ret=%d", retSkillPrep);

        int retSetTarget = DobbyHook(reinterpret_cast<void*>(base + kRvaSetTargetUuid),
                                     reinterpret_cast<void*>(hook_setTargetUuid),
                                     reinterpret_cast<void**>(&orig_setTargetUuid));
        LOGI("DobbyHook setTargetUuid ret=%d", retSetTarget);

        int retItemDelay = DobbyHook(reinterpret_cast<void*>(base + kRvaSetItemDelay),
                                     reinterpret_cast<void*>(hook_setItemDelay),
                                     reinterpret_cast<void**>(&orig_setItemDelay));
        LOGI("DobbyHook setItemDelay ret=%d", retItemDelay);

        int retDelayTime = DobbyHook(reinterpret_cast<void*>(base + kRvaGetDelayTime),
                                     reinterpret_cast<void*>(hook_getDelayTime),
                                     reinterpret_cast<void**>(&orig_getDelayTime));
        LOGI("DobbyHook SkillManager.getDelayTime ret=%d", retDelayTime);

        int retCalcDelay = DobbyHook(reinterpret_cast<void*>(base + kRvaCalcDelayTime),
                                     reinterpret_cast<void*>(hook_CalcDelayTime),
                                     reinterpret_cast<void**>(&orig_CalcDelayTime));
        LOGI("DobbyHook CalcDelayTime ret=%d", retCalcDelay);

        int retCommonDelay = DobbyHook(reinterpret_cast<void*>(base + kRvaCommonCalcSkillDelayTime),
                                       reinterpret_cast<void*>(hook_CommonCalcSkillDelayTime),
                                       reinterpret_cast<void**>(&orig_CommonCalcSkillDelayTime));
        LOGI("DobbyHook CommonCalculateSkillDelayTime ret=%d", retCommonDelay);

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

        int retDelayBar = DobbyHook(reinterpret_cast<void*>(base + kRvaPlayerGetDelayBarDraw),
                                    reinterpret_cast<void*>(hook_Player_getDelayBarDraw),
                                    reinterpret_cast<void**>(&orig_Player_getDelayBarDraw));
        LOGI("DobbyHook Player.getDelayBarDraw ret=%d", retDelayBar);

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
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT", "skipping ResolveMonsterTarget (0x233FCE0) hook for crash isolation");
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT", "SKILL_HOOK_PASSTHROUGH=%d", g_skillHookPassthrough.load(std::memory_order_acquire) ? 1 : 0);
    __android_log_print(ANDROID_LOG_INFO, "IRUNA_AUDIT", "BASIC_ATTACK_AUDIT_READY (multi_attack_untouched)");
    rva_audit::install(base);
        LOGI("DobbyHook [WARP_AUDIT] ClientOnlyChangeAreaPacket.Import ret=%d", retOnlyPktImp);
#else
        LOGI("WARP_AUDIT_PROBE_MODE=0 (disabled)");
#endif
    }
#endif
#if MOB_SCANNER_SAFE_PROBE_MODE == 1
        LOGI("MOB_SCANNER_SAFE_PROBE_MODE=1 (updateMonsterData deferred until Player +5000ms; getInstance unhooked)");
#else
        LOGI("MOB_SCANNER_SAFE_PROBE_MODE=0 (disabled)");
#endif
    LOGI("Game hooks done");
    return nullptr;
}


} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_example_mod_TouchBridge_nativeOnTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    LOGI("touch action=%d x=%.1f y=%.1f", action, x, y);
    {
        MenuLock lock;
        onTouchEvent(g_menu, action, x, y);
        g_loggedIn.store(g_menu.loggedIn, std::memory_order_release);
    }
    syncWarpRequestFromMenu();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_example_mod_TouchBridge_nativeConsumeKeyboardRequest(JNIEnv*, jclass) {
    MenuLock lock;
    bool req = g_menu.requestKeyboard;
    g_menu.requestKeyboard = false;
    return req ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_example_mod_TouchBridge_nativeSetKeyInput(JNIEnv* env, jclass, jstring keyObj) {
    std::string keyStr;
    if (env && keyObj) {
        const char* chars = env->GetStringUTFChars(keyObj, nullptr);
        if (chars) {
            keyStr.assign(chars);
            env->ReleaseStringUTFChars(keyObj, chars);
        }
    }
    MenuLock lock;
    setMenuKeyInput(g_menu, keyStr.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_example_mod_TouchBridge_nativeSubmitLogin(JNIEnv*, jclass) {
    MenuLock lock;
    return verifyMenuLogin(g_menu) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_example_mod_TouchBridge_nativeConsumeOnlineVerifyRequest(JNIEnv*, jclass) {
    MenuLock lock;
    if (!g_menu.requestOnlineVerify) {
        return JNI_FALSE;
    }
    g_menu.requestOnlineVerify = false;
    return JNI_TRUE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_example_mod_TouchBridge_nativeGetKeyInput(JNIEnv* env, jclass) {
    std::string keyStr;
    {
        MenuLock lock;
        keyStr.assign(g_menu.keyInput);
    }
    return env ? env->NewStringUTF(keyStr.c_str()) : nullptr;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_example_mod_TouchBridge_nativeConsumeClearSavedAuth(JNIEnv*, jclass) {
    MenuLock lock;
    if (!g_menu.requestClearSavedAuth) {
        return JNI_FALSE;
    }
    g_menu.requestClearSavedAuth = false;
    return JNI_TRUE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_example_mod_TouchBridge_nativeSetAuthResult(
    JNIEnv* env,
    jclass,
    jboolean ok,
    jstring message,
    jlong expiresAtMs
) {
    std::string msg;
    if (env && message) {
        const char* chars = env->GetStringUTFChars(message, nullptr);
        if (chars) {
            msg.assign(chars);
            env->ReleaseStringUTFChars(message, chars);
        }
    }
    MenuLock lock;
    setMenuAuthResult(g_menu, ok == JNI_TRUE, msg.c_str(), static_cast<int64_t>(expiresAtMs));
    g_loggedIn.store(g_menu.loggedIn, std::memory_order_release);
}

extern "C" JNIEXPORT void JNICALL
Java_com_example_mod_TouchBridge_nativeMarkAuthChecking(JNIEnv*, jclass, jboolean checking) {
    MenuLock lock;
    g_menu.authChecking = (checking == JNI_TRUE);
    if (g_menu.authChecking) {
        g_menu.authError = false;
        std::snprintf(g_menu.authStatus, sizeof(g_menu.authStatus), "Memverifikasi key ke server...");
    }
}

__attribute__((constructor))
static void onLibraryLoad() {
    pthread_t tEgl;
    pthread_create(&tEgl, nullptr, eglHookThread, nullptr);

    pthread_t tGame;
    pthread_create(&tGame, nullptr, gameHookThread, nullptr);
}
