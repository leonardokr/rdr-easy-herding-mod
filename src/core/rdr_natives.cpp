#include "core/rdr_natives.hpp"
#include "herding/herd_eval.hpp"

#include <windows.h>
#include <atomic>
#include <cctype>
#include <cstring>

namespace {

constexpr size_t kThrOffThreadId = 0x08;
constexpr size_t kThrOffState    = 0x14;
constexpr size_t kActorTableCap  = 128;
constexpr size_t kMaxSquads      = 64;
constexpr size_t kBlipTableCap   = 256;
constexpr size_t kGohVtableNameSlotOffset = 0x1D0;

struct alignas(16) ScrNativeCallContext {
    uint64_t* retPtr = nullptr;
    uint32_t  argCount = 0;
    uint32_t  pad0 = 0;
    uint64_t* argsPtr = nullptr;
    int32_t   dataCount = 0;
    int32_t   pad1 = 0;
    void*     origVecs[4] = {};
    float     bufferVecs[4][4] = {};
};

struct TextSection {
    const uint8_t* start = nullptr;
    size_t size = 0;
};

struct RawSquadBuf {
    uint32_t handle = 0;
    char name[48] = {};
};

using ScrThreadUpdateFn = uint32_t (*)(void* self, uint32_t opsToExecute);

ScrThreadUpdateFn g_origScrThreadUpdate = nullptr;
RdrNatives::TickCallback g_tickCb = nullptr;
void* g_tickUserData = nullptr;
std::atomic<bool> g_inTick{ false };
std::atomic<uint64_t> g_lastTickMs{ 0 };

uint32_t hookedScrThreadUpdate(void* self, uint32_t opsToExecute) {
    uint32_t res = g_origScrThreadUpdate ? g_origScrThreadUpdate(self, opsToExecute) : 0;

    if (g_tickCb) {
        uint64_t now = GetTickCount64();
        uint64_t prev = g_lastTickMs.load(std::memory_order_relaxed);
        if (now - prev >= 200) {
            bool expected = false;
            if (g_inTick.compare_exchange_strong(expected, true, std::memory_order_acquire)) {
                g_lastTickMs.store(now, std::memory_order_relaxed);
                g_tickCb(g_tickUserData);
                g_inTick.store(false, std::memory_order_release);
            }
        }
    }
    return res;
}

TextSection getModuleSection(HMODULE hMod, const char* sectionName) {
    TextSection res;
    if (!hMod || !sectionName) return res;
    auto* base = reinterpret_cast<const uint8_t*>(hMod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return res;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return res;

    size_t nameLen = std::strlen(sectionName);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s) {
        if (std::strncmp(reinterpret_cast<const char*>(sec[s].Name), sectionName, 8) == 0 &&
            (nameLen >= 8 || sec[s].Name[nameLen] == '\0')) {
            res.start = base + sec[s].VirtualAddress;
            res.size = sec[s].Misc.VirtualSize;
            return res;
        }
    }
    return res;
}

uintptr_t resolveRipRel32(const uint8_t* dispPtr) {
    int32_t disp = 0;
    std::memcpy(&disp, dispPtr, sizeof(disp));
    uintptr_t nextRip = reinterpret_cast<uintptr_t>(dispPtr + 4);
    return static_cast<uintptr_t>(static_cast<intptr_t>(nextRip) + disp);
}

uint32_t joaatLower(const char* str) {
    uint32_t h = 0;
    for (size_t i = 0; str[i] != '\0'; ++i) {
        unsigned char c = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(str[i])));
        h += c;
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

uintptr_t findSmThreads(const TextSection& text) {
    if (!text.start || text.size < 32) return 0;
    for (size_t i = 0; i + 17 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x8B && p[1] == 0xD6 &&
            p[2] == 0x48 && p[3] == 0x8B && p[4] == 0x05 &&
            p[9] == 0x48 && p[10] == 0x8B && p[11] == 0x0C && p[12] == 0x03 &&
            p[13] == 0x4C && p[14] == 0x89 && p[15] == 0x79 && p[16] == 0x38) {
            return resolveRipRel32(p + 5);
        }
    }
    return 0;
}

void findActorTable(const TextSection& text, uintptr_t& outGohTable, uintptr_t& outActorTable) {
    if (!text.start || text.size < 80) return;
    for (size_t i = 0; i + 64 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x05 &&
            p[7] == 0x0F && p[8] == 0xB7 && p[9] == 0xD1 &&
            p[10] == 0x48 && p[11] == 0x03 && p[12] == 0xD2 &&
            p[13] == 0xC1 && p[14] == 0xE9 && p[15] == 0x10 &&
            p[16] == 0x66 && p[17] == 0x39 && p[18] == 0x4C && p[19] == 0xD0 && p[20] == 0x08 &&
            p[27] == 0x48 && p[28] == 0x8B && p[29] == 0x04 && p[30] == 0xD0 &&
            p[31] == 0x0F && p[32] == 0xB6 && p[33] == 0x48 && p[34] == 0x2C &&
            p[35] == 0x80 && p[36] == 0xF9 && p[37] == 0x0F &&
            p[49] == 0x8B && p[50] == 0x88 && p[51] == 0xB0 && p[52] == 0x00 &&
            p[55] == 0x4C && p[56] == 0x8B && p[57] == 0x05) {
            outGohTable = resolveRipRel32(p + 3);
            outActorTable = resolveRipRel32(p + 58);
            return;
        }
    }
}

void findActorEnumTable(const TextSection& text, uintptr_t& outTable, uintptr_t& outCount) {
    if (!text.start || text.size < 40) return;
    for (size_t i = 0; i + 35 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x0F && p[1] == 0xB7 && p[2] == 0x15 &&
            p[7] == 0x3B && p[8] == 0xC2 && p[9] == 0x7D && p[10] == 0x24 &&
            p[11] == 0x8B && p[12] == 0xD0 &&
            p[13] == 0x48 && p[14] == 0x8B && p[15] == 0x05 &&
            p[20] == 0x48 && p[21] == 0x8B && p[22] == 0x0C && p[23] == 0xD0 &&
            p[24] == 0x48 && p[25] == 0x85 && p[26] == 0xC9 &&
            p[29] == 0x48 && p[30] == 0x8B && p[31] == 0x01 &&
            p[32] == 0xFF && p[33] == 0x50 && p[34] == 0x78) {
            outCount = resolveRipRel32(p + 3);
            outTable = resolveRipRel32(p + 16);
            return;
        }
    }
}

uintptr_t findGohClassVtable(const TextSection& text, const TextSection& rdata, const char* className) {
    if (!text.start || !rdata.start || !className || rdata.size < 16) return 0;
    size_t nameLen = std::strlen(className) + 1;

    uintptr_t strAddr = 0;
    for (size_t i = 0; i + nameLen <= rdata.size; ++i) {
        if (std::memcmp(rdata.start + i, className, nameLen) == 0) {
            strAddr = reinterpret_cast<uintptr_t>(rdata.start + i);
            break;
        }
    }
    if (!strAddr) return 0;

    uintptr_t fnAddr = 0;
    for (size_t i = 0; i + 8 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x05 && p[7] == 0xC3) {
            if (resolveRipRel32(p + 3) == strAddr) {
                fnAddr = reinterpret_cast<uintptr_t>(p);
                break;
            }
        }
    }
    if (!fnAddr) return 0;

    for (size_t i = kGohVtableNameSlotOffset; i + 8 <= rdata.size; i += 8) {
        uintptr_t val = 0;
        std::memcpy(&val, rdata.start + i, sizeof(val));
        if (val == fnAddr) {
            return reinterpret_cast<uintptr_t>(rdata.start + i - kGohVtableNameSlotOffset);
        }
    }
    return 0;
}

uintptr_t findNativeHandlerByHash(const TextSection& text, uint32_t hash) {
    if (!text.start || text.size < 18) return 0;
    uint8_t b0 = static_cast<uint8_t>(hash & 0xFFu);
    uint8_t b1 = static_cast<uint8_t>((hash >> 8) & 0xFFu);
    uint8_t b2 = static_cast<uint8_t>((hash >> 16) & 0xFFu);
    uint8_t b3 = static_cast<uint8_t>((hash >> 24) & 0xFFu);

    for (size_t i = 0; i + 17 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x4C && p[1] == 0x8D && p[2] == 0x05 &&
            p[7] == 0xBA && p[8] == b0 && p[9] == b1 && p[10] == b2 && p[11] == b3 &&
            p[12] == 0xE8) {
            return resolveRipRel32(p + 3);
        }
    }
    return 0;
}

inline uint64_t packFloat(float f) {
    uint32_t bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    return static_cast<uint64_t>(bits);
}

inline float unpackFloat(uint64_t v) {
    uint32_t bits = static_cast<uint32_t>(v & 0xFFFFFFFFu);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

bool safeInvokeNative(
    void (*fn)(void*),
    uint64_t* args,
    uint32_t argCount,
    uint64_t* retBuf,
    ScrNativeCallContext* outCtx)
{
    if (!fn) return false;
    __try {
        ScrNativeCallContext ctx{};
        ctx.retPtr = retBuf;
        ctx.argCount = argCount;
        ctx.argsPtr = args;
        ctx.dataCount = 0;
        fn(&ctx);
        if (outCtx) {
            *outCtx = ctx;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool safeReadEnumTableHeader(
    uintptr_t enumTableAddr,
    uintptr_t enumCountAddr,
    uintptr_t& outTablePtr,
    uint16_t& outCount)
{
    outTablePtr = 0;
    outCount = 0;
    __try {
        if (!enumTableAddr || !enumCountAddr) return false;
        outTablePtr = *reinterpret_cast<const uintptr_t*>(enumTableAddr);
        outCount = *reinterpret_cast<const uint16_t*>(enumCountAddr);
        return (outTablePtr >= 0x10000 && outCount > 0 && outCount <= 4096);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool safeBuildCattleEnumCache(
    uintptr_t enumTableAddr,
    uintptr_t enumCountAddr,
    uint8_t* outFlags,
    size_t maxBuf,
    uintptr_t& outTablePtr,
    size_t& outCount,
    size_t& outCattleCount)
{
    outTablePtr = 0;
    outCount = 0;
    outCattleCount = 0;
    __try {
        if (!enumTableAddr || !enumCountAddr) return false;
        uintptr_t tbl = *reinterpret_cast<const uintptr_t*>(enumTableAddr);
        uint16_t cnt = *reinterpret_cast<const uint16_t*>(enumCountAddr);
        if (tbl < 0x10000 || cnt == 0 || cnt > maxBuf) return false;

        size_t cattleCnt = 0;
        for (uint16_t i = 0; i < cnt; ++i) {
            outFlags[i] = 0;
            uintptr_t enumObj = *reinterpret_cast<const uintptr_t*>(tbl + static_cast<size_t>(i) * 8);
            if (enumObj < 0x10000) continue;
            uintptr_t nameHolder = *reinterpret_cast<const uintptr_t*>(enumObj + 0x18);
            if (nameHolder < 0x10000) continue;
            const char* key = *reinterpret_cast<const char* const*>(nameHolder + 0x10);
            if (reinterpret_cast<uintptr_t>(key) < 0x10000 || key[0] == '\0') continue;
            if (HerdEval::isCattleEnumKey(key)) {
                outFlags[i] = 1;
                cattleCnt++;
            }
        }
        outTablePtr = tbl;
        outCount = cnt;
        outCattleCount = cattleCnt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

size_t safeEnumerateLiveCattle(
    uintptr_t actorTableAddr,
    const uint8_t* cattleFlags,
    size_t enumCount,
    RawCattleActor* outArr,
    size_t maxOut)
{
    size_t found = 0;
    __try {
        if (!actorTableAddr || !cattleFlags || enumCount == 0) return 0;
        uintptr_t tbl = *reinterpret_cast<const uintptr_t*>(actorTableAddr);
        if (tbl < 0x10000) return 0;
        uintptr_t sentinel = *reinterpret_cast<const uintptr_t*>(tbl);

        for (size_t i = 1; i < kActorTableCap && found < maxOut; ++i) {
            uintptr_t actorPtr = *reinterpret_cast<const uintptr_t*>(tbl + i * 16);
            if (actorPtr < 0x10000 || actorPtr == sentinel) continue;

            int32_t aenum = *reinterpret_cast<const int32_t*>(actorPtr + 0x108);
            if (aenum < 0 || static_cast<size_t>(aenum) >= enumCount) continue;
            if (cattleFlags[aenum] == 0) continue;

            uint32_t handle = *reinterpret_cast<const uint32_t*>(actorPtr + 0x188);
            if (handle == 0) continue;

            outArr[found].handle = handle;
            outArr[found].actorEnum = aenum;
            found++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return found;
    }
    return found;
}

size_t safeEnumerateSquads(
    uintptr_t gohTableAddr,
    uintptr_t gohSquadVtable,
    RawSquadBuf* outArr,
    size_t maxOut)
{
    size_t found = 0;
    __try {
        if (!gohTableAddr || !gohSquadVtable || !outArr || maxOut == 0) return 0;
        uintptr_t tbl = *reinterpret_cast<const uintptr_t*>(gohTableAddr);
        if (tbl < 0x10000) return 0;

        uint32_t cap = *reinterpret_cast<const uint32_t*>(tbl - 0x30);
        if (cap == 0 || cap > 16384) {
            cap = 6032;
        }

        for (uint32_t i = 0; i < cap && found < maxOut; ++i) {
            uintptr_t obj = *reinterpret_cast<const uintptr_t*>(tbl + static_cast<size_t>(i) * 16);
            if (obj < 0x10000) continue;
            if (*reinterpret_cast<const uintptr_t*>(obj) != gohSquadVtable) continue;

            uint32_t handle = *reinterpret_cast<const uint32_t*>(obj + 0x18);
            if (handle == 0) continue;

            outArr[found].handle = handle;
            const char* namePtr = reinterpret_cast<const char*>(obj + 0x34);
            size_t len = 0;
            while (len < sizeof(outArr[found].name) - 1) {
                char c = namePtr[len];
                if (c < 0x20 || c > 0x7E) break;
                outArr[found].name[len++] = c;
            }
            outArr[found].name[len] = '\0';
            found++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return found;
    }
    return found;
}

size_t safeEnumerateActiveBlips(
    uintptr_t blipTableAddr,
    RawBlipInfo* outArr,
    size_t maxOut)
{
    size_t found = 0;
    __try {
        if (!blipTableAddr || !outArr || maxOut == 0) return 0;
        uintptr_t tbl = *reinterpret_cast<const uintptr_t*>(blipTableAddr);
        if (tbl < 0x10000) return 0;

        for (size_t i = 0; i < kBlipTableCap && found < maxOut; ++i) {
            uintptr_t entry = tbl + i * 16;
            uintptr_t blip = *reinterpret_cast<const uintptr_t*>(entry);
            uint16_t gen = *reinterpret_cast<const uint16_t*>(entry + 8);
            uint16_t freeFlag = *reinterpret_cast<const uint16_t*>(entry + 10);
            if (blip < 0x10000 || freeFlag != 0) continue;

            uint16_t blipSlot = *reinterpret_cast<const uint16_t*>(blip + 0x14);
            uint16_t blipGen = *reinterpret_cast<const uint16_t*>(blip + 0x16);
            if (blipSlot != static_cast<uint16_t>(i) || blipGen != gen) continue;

            uint8_t flags = *reinterpret_cast<const uint8_t*>(blip + 0x5B);
            if ((flags & 0x05u) != 0x05u) continue;

            int32_t iconId = *reinterpret_cast<const int32_t*>(blip + 0x3C);
            float bx = *reinterpret_cast<const float*>(blip + 0x00);
            float by = *reinterpret_cast<const float*>(blip + 0x04);
            float bz = -(*reinterpret_cast<const float*>(blip + 0x08));

            if (!(bx > -9000.0f && bx < 9000.0f && by > -500.0f && by < 2000.0f && bz > -9000.0f && bz < 9000.0f)) {
                continue;
            }
            if (bx == 0.0f && by == 0.0f && bz == 0.0f) continue;

            outArr[found].iconId = iconId;
            outArr[found].pos = { bx, by, bz };
            found++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return found;
    }
    return found;
}

uintptr_t extractBlipTableFromIsBlipValid(uintptr_t fnAddr) {
    if (fnAddr < 0x10000) return 0;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(fnAddr);
    if (p[9] == 0x48 && p[10] == 0x8B && p[11] == 0x05) {
        return resolveRipRel32(p + 12);
    }
    return 0;
}

uintptr_t* safeFindScrThreadUpdateSlot(uintptr_t smThreadsAddr) {
    __try {
        if (!smThreadsAddr) return nullptr;
        uintptr_t arrPtr = *reinterpret_cast<const uintptr_t*>(smThreadsAddr);
        uint16_t arrCnt = *reinterpret_cast<const uint16_t*>(smThreadsAddr + 8);
        if (arrPtr < 0x10000 || arrCnt == 0 || arrCnt > 1024) return nullptr;

        const uintptr_t* threads = reinterpret_cast<const uintptr_t*>(arrPtr);
        for (uint16_t i = 0; i < arrCnt; ++i) {
            uintptr_t thr = threads[i];
            if (thr < 0x10000) continue;
            uint32_t tid = *reinterpret_cast<const uint32_t*>(thr + kThrOffThreadId);
            uint32_t state = *reinterpret_cast<const uint32_t*>(thr + kThrOffState);
            if (tid == 0 || state == 2) continue;

            uintptr_t* vtable = *reinterpret_cast<uintptr_t* const*>(thr);
            if (reinterpret_cast<uintptr_t>(vtable) < 0x10000) continue;
            if (vtable[3] >= 0x10000) {
                return &vtable[3];
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
    return nullptr;
}

}

bool RdrNatives::init() {
    HMODULE hMain = GetModuleHandleW(nullptr);
    TextSection text = getModuleSection(hMain, ".text");
    TextSection rdata = getModuleSection(hMain, ".rdata");
    if (!text.start || text.size == 0) return false;

    m_smThreadsAddr = findSmThreads(text);
    findActorTable(text, m_gohTableAddr, m_actorTableAddr);
    findActorEnumTable(text, m_actorEnumTableAddr, m_actorEnumCountAddr);
    m_gohSquadVtable = findGohClassVtable(text, rdata, "gohSquadHandler");

    auto resolve = [&](const char* name) -> NativeHandler {
        return reinterpret_cast<NativeHandler>(findNativeHandlerByHash(text, joaatLower(name)));
    };

    m_fnGetPlayerActor = resolve("GET_PLAYER_ACTOR");
    m_fnIsActorValid = resolve("IS_ACTOR_VALID");
    m_fnIsActorAlive = resolve("IS_ACTOR_ALIVE");
    m_fnIsGamePaused = resolve("IS_GAME_PAUSED");
    m_fnGetPosition = resolve("GET_POSITION");
    m_fnGetHeading = resolve("GET_HEADING");
    m_fnSetActorHeading = resolve("SET_ACTOR_HEADING");
    m_fnGetBlipOnActor = resolve("GET_BLIP_ON_ACTOR");
    m_fnIsBlipValid = resolve("IS_BLIP_VALID");
    m_fnGetBlipIcon = resolve("GET_BLIP_ICON");
    m_fnSquadIsValid = resolve("SQUAD_IS_VALID");
    m_fnSquadGetSize = resolve("SQUAD_GET_SIZE");
    m_fnSquadGetActorByIndex = resolve("SQUAD_GET_ACTOR_BY_INDEX");
    m_fnSetActorInvulnerability = resolve("SET_ACTOR_INVULNERABILITY");
    m_fnGetActorMaxHealth = resolve("GET_ACTOR_MAX_HEALTH");
    m_fnSetActorHealth = resolve("SET_ACTOR_HEALTH");
    m_fnSetActorStamina = resolve("SET_ACTOR_STAMINA");
    m_fnSetActorAllowWeaponReactions = resolve("SET_ACTOR_ALLOW_WEAPON_REACTIONS");
    m_fnTaskClear = resolve("TASK_CLEAR");
    m_fnTaskGoNearActor = resolve("TASK_GO_NEAR_ACTOR");
    m_fnTaskGoNearCoord = resolve("TASK_GO_NEAR_COORD");
    m_fnTaskFollowActor = resolve("TASK_FOLLOW_ACTOR");
    m_fnTeleportActor = resolve("TELEPORT_ACTOR");
    m_fnFindGroundIntersection = resolve("FIND_GROUND_INTERSECTION");

    m_blipTableAddr = extractBlipTableFromIsBlipValid(reinterpret_cast<uintptr_t>(m_fnIsBlipValid));

    if (!m_smThreadsAddr || !m_actorTableAddr || !m_actorEnumTableAddr || !m_actorEnumCountAddr ||
        !m_fnGetPlayerActor || !m_fnGetPosition || !m_fnIsActorValid || !m_fnIsActorAlive) {
        return false;
    }

    m_initialized = true;
    return true;
}

bool RdrNatives::refreshEnumCacheIfNeeded() {
    if (!m_initialized) return false;

    uintptr_t liveTbl = 0;
    uint16_t liveCnt = 0;
    if (!safeReadEnumTableHeader(m_actorEnumTableAddr, m_actorEnumCountAddr, liveTbl, liveCnt)) {
        return false;
    }

    if (liveTbl == m_cachedEnumTablePtr &&
        static_cast<size_t>(liveCnt) == m_enumIsCattle.size() &&
        m_cachedCattleEnumCount > 0) {
        return false;
    }

    std::vector<uint8_t> tmp(4096, 0);
    uintptr_t builtTbl = 0;
    size_t cnt = 0;
    size_t cattleCnt = 0;
    if (!safeBuildCattleEnumCache(
            m_actorEnumTableAddr,
            m_actorEnumCountAddr,
            tmp.data(),
            tmp.size(),
            builtTbl,
            cnt,
            cattleCnt) || cnt == 0) {
        return false;
    }

    tmp.resize(cnt);
    m_enumIsCattle = std::move(tmp);
    m_cachedEnumTablePtr = builtTbl;
    m_cachedCattleEnumCount = cattleCnt;
    return true;
}

bool RdrNatives::installTickHook(TickCallback cb, void* userData) {
    if (m_hooked) return true;
    if (!m_initialized) return false;

    refreshEnumCacheIfNeeded();

    uintptr_t* slot = safeFindScrThreadUpdateSlot(m_smThreadsAddr);
    if (!slot) return false;

    DWORD oldProt = 0;
    if (!VirtualProtect(slot, sizeof(uintptr_t), PAGE_READWRITE, &oldProt)) {
        return false;
    }

    m_hookedVtableSlot = slot;
    m_origUpdatePtr = *slot;
    g_origScrThreadUpdate = reinterpret_cast<ScrThreadUpdateFn>(m_origUpdatePtr);
    g_tickCb = cb;
    g_tickUserData = userData;

    *slot = reinterpret_cast<uintptr_t>(&hookedScrThreadUpdate);
    VirtualProtect(slot, sizeof(uintptr_t), oldProt, &oldProt);

    m_hooked = true;
    return true;
}

void RdrNatives::uninstallTickHook() {
    if (!m_hooked || !m_hookedVtableSlot) return;

    g_tickCb = nullptr;
    g_tickUserData = nullptr;

    DWORD oldProt = 0;
    if (VirtualProtect(m_hookedVtableSlot, sizeof(uintptr_t), PAGE_READWRITE, &oldProt)) {
        *m_hookedVtableSlot = m_origUpdatePtr;
        VirtualProtect(m_hookedVtableSlot, sizeof(uintptr_t), oldProt, &oldProt);
    }

    m_hooked = false;
    m_hookedVtableSlot = nullptr;
}

void RdrNatives::enumerateLiveCattle(std::vector<RawCattleActor>& out) const {
    out.clear();
    if (!m_initialized || m_enumIsCattle.empty()) return;

    RawCattleActor buf[kActorTableCap];
    size_t n = safeEnumerateLiveCattle(m_actorTableAddr, m_enumIsCattle.data(), m_enumIsCattle.size(), buf, kActorTableCap);
    out.assign(buf, buf + n);
}

void RdrNatives::enumerateSquads(std::vector<RawSquadInfo>& out) const {
    out.clear();
    if (!m_initialized || !m_gohTableAddr || !m_gohSquadVtable) return;

    RawSquadBuf buf[kMaxSquads];
    size_t n = safeEnumerateSquads(m_gohTableAddr, m_gohSquadVtable, buf, kMaxSquads);
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        RawSquadInfo info;
        info.handle = buf[i].handle;
        info.name = buf[i].name;
        out.push_back(std::move(info));
    }
}

void RdrNatives::enumerateActiveBlips(std::vector<RawBlipInfo>& out) const {
    out.clear();
    if (!m_initialized || !m_blipTableAddr) return;

    RawBlipInfo buf[kBlipTableCap];
    size_t n = safeEnumerateActiveBlips(m_blipTableAddr, buf, kBlipTableCap);
    out.assign(buf, buf + n);
}

uint32_t RdrNatives::getPlayerActor(int32_t slot) const {
    uint64_t args[1] = { static_cast<uint64_t>(static_cast<uint32_t>(slot)) };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnGetPlayerActor, args, 1, ret, nullptr)) return 0;
    return static_cast<uint32_t>(ret[0]);
}

bool RdrNatives::isActorValid(uint32_t actor) const {
    if (actor == 0 || !m_fnIsActorValid) return false;
    uint64_t args[1] = { actor };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnIsActorValid, args, 1, ret, nullptr)) return false;
    return static_cast<uint32_t>(ret[0]) != 0;
}

bool RdrNatives::isActorAlive(uint32_t actor) const {
    if (actor == 0 || !m_fnIsActorAlive) return false;
    uint64_t args[1] = { actor };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnIsActorAlive, args, 1, ret, nullptr)) return false;
    return static_cast<uint32_t>(ret[0]) != 0;
}

bool RdrNatives::isGamePaused() const {
    if (!m_fnIsGamePaused) return false;
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnIsGamePaused, nullptr, 0, ret, nullptr)) return false;
    return static_cast<uint32_t>(ret[0]) != 0;
}

bool RdrNatives::getPosition(uint32_t actor, Vec3& outPos) const {
    if (actor == 0 || !m_fnGetPosition) return false;
    float dummy[4] = {};
    uint64_t args[2] = { actor, reinterpret_cast<uintptr_t>(dummy) };
    uint64_t ret[3] = {};
    ScrNativeCallContext ctx{};
    if (!safeInvokeNative(m_fnGetPosition, args, 2, ret, &ctx)) return false;
    if (ctx.dataCount > 0) {
        outPos.x = ctx.bufferVecs[0][0];
        outPos.y = ctx.bufferVecs[0][1];
        outPos.z = ctx.bufferVecs[0][2];
        return (outPos.x > -9999.0f && outPos.x < 9999.0f && outPos.z > -9999.0f && outPos.z < 9999.0f);
    }
    return false;
}

float RdrNatives::getHeading(uint32_t actor) const {
    if (actor == 0 || !m_fnGetHeading) return 0.0f;
    uint64_t args[1] = { actor };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnGetHeading, args, 1, ret, nullptr)) return 0.0f;
    return unpackFloat(ret[0]);
}

void RdrNatives::setActorHeading(uint32_t actor, float headingDeg) const {
    if (actor == 0 || !m_fnSetActorHeading) return;
    uint64_t args[2] = { actor, packFloat(headingDeg) };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnSetActorHeading, args, 2, ret, nullptr);
}

uint32_t RdrNatives::getBlipOnActor(uint32_t actor) const {
    if (actor == 0 || !m_fnGetBlipOnActor) return 0;
    uint64_t args[1] = { actor };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnGetBlipOnActor, args, 1, ret, nullptr)) return 0;
    return static_cast<uint32_t>(ret[0]);
}

bool RdrNatives::isBlipValid(uint32_t blip) const {
    if (blip == 0 || !m_fnIsBlipValid) return false;
    uint64_t args[1] = { blip };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnIsBlipValid, args, 1, ret, nullptr)) return false;
    return static_cast<uint32_t>(ret[0]) != 0;
}

int32_t RdrNatives::getBlipIcon(uint32_t blip) const {
    if (blip == 0 || !m_fnGetBlipIcon) return -1;
    uint64_t args[1] = { blip };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnGetBlipIcon, args, 1, ret, nullptr)) return -1;
    return static_cast<int32_t>(static_cast<uint32_t>(ret[0]));
}

bool RdrNatives::squadIsValid(uint32_t squad) const {
    if (squad == 0 || !m_fnSquadIsValid) return false;
    uint64_t args[1] = { squad };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnSquadIsValid, args, 1, ret, nullptr)) return false;
    return static_cast<uint32_t>(ret[0]) != 0;
}

int32_t RdrNatives::squadGetSize(uint32_t squad) const {
    if (squad == 0 || !m_fnSquadGetSize) return 0;
    uint64_t args[1] = { squad };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnSquadGetSize, args, 1, ret, nullptr)) return 0;
    return static_cast<int32_t>(static_cast<uint32_t>(ret[0]));
}

uint32_t RdrNatives::squadGetActorByIndex(uint32_t squad, int32_t index) const {
    if (squad == 0 || index < 0 || !m_fnSquadGetActorByIndex) return 0;
    uint64_t args[2] = { squad, static_cast<uint64_t>(static_cast<uint32_t>(index)) };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnSquadGetActorByIndex, args, 2, ret, nullptr)) return 0;
    return static_cast<uint32_t>(ret[0]);
}

void RdrNatives::setActorInvulnerability(uint32_t actor, bool invulnerable) const {
    if (actor == 0 || !m_fnSetActorInvulnerability) return;
    uint64_t args[2] = { actor, invulnerable ? 1ULL : 0ULL };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnSetActorInvulnerability, args, 2, ret, nullptr);
}

float RdrNatives::getActorMaxHealth(uint32_t actor) const {
    if (actor == 0 || !m_fnGetActorMaxHealth) return 0.0f;
    uint64_t args[1] = { actor };
    uint64_t ret[3] = {};
    if (!safeInvokeNative(m_fnGetActorMaxHealth, args, 1, ret, nullptr)) return 0.0f;
    return unpackFloat(ret[0]);
}

void RdrNatives::setActorHealth(uint32_t actor, float health) const {
    if (actor == 0 || !m_fnSetActorHealth) return;
    uint64_t args[2] = { actor, packFloat(health) };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnSetActorHealth, args, 2, ret, nullptr);
}

void RdrNatives::setActorStamina(uint32_t actor, float stamina) const {
    if (actor == 0 || !m_fnSetActorStamina) return;
    uint64_t args[2] = { actor, packFloat(stamina) };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnSetActorStamina, args, 2, ret, nullptr);
}

void RdrNatives::setActorAllowWeaponReactions(uint32_t actor, bool allow) const {
    if (actor == 0 || !m_fnSetActorAllowWeaponReactions) return;
    uint64_t args[2] = { actor, allow ? 1ULL : 0ULL };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnSetActorAllowWeaponReactions, args, 2, ret, nullptr);
}

void RdrNatives::taskClear(uint32_t actor) const {
    if (actor == 0 || !m_fnTaskClear) return;
    uint64_t args[1] = { actor };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnTaskClear, args, 1, ret, nullptr);
}

void RdrNatives::taskGoNearActor(uint32_t actor, uint32_t targetActor, float dist, int32_t moveType) const {
    if (actor == 0 || targetActor == 0 || !m_fnTaskGoNearActor) return;
    uint64_t args[4] = {
        actor,
        targetActor,
        packFloat(dist),
        static_cast<uint64_t>(static_cast<uint32_t>(moveType))
    };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnTaskGoNearActor, args, 4, ret, nullptr);
}

void RdrNatives::taskGoNearCoord(uint32_t actor, const Vec3& targetPos, float stopDist, int32_t moveType) const {
    if (actor == 0 || !m_fnTaskGoNearCoord) return;
    float posBuf[4] = { targetPos.x, targetPos.y, targetPos.z, 0.0f };
    uint64_t args[4] = {
        actor,
        reinterpret_cast<uintptr_t>(posBuf),
        packFloat(stopDist),
        static_cast<uint64_t>(static_cast<uint32_t>(moveType))
    };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnTaskGoNearCoord, args, 4, ret, nullptr);
}

void RdrNatives::taskFollowActor(uint32_t actor, uint32_t targetActor) const {
    if (actor == 0 || targetActor == 0 || !m_fnTaskFollowActor) return;
    uint64_t args[2] = { actor, targetActor };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnTaskFollowActor, args, 2, ret, nullptr);
}

void RdrNatives::teleportActor(uint32_t actor, const Vec3& pos, bool snapGround) const {
    if (actor == 0 || !m_fnTeleportActor) return;
    float posBuf[4] = { pos.x, pos.y, pos.z, 0.0f };
    uint64_t args[5] = {
        actor,
        reinterpret_cast<uintptr_t>(posBuf),
        snapGround ? 1ULL : 0ULL,
        1ULL,
        1ULL
    };
    uint64_t ret[3] = {};
    safeInvokeNative(m_fnTeleportActor, args, 5, ret, nullptr);
}

bool RdrNatives::findGroundIntersection(const Vec3& startPos, float searchDist, Vec3& outGroundPos) const {
    if (!m_fnFindGroundIntersection) return false;
    float inBuf[4] = { startPos.x, startPos.y, startPos.z, 0.0f };
    float hitBuf[4] = {};
    float normBuf[4] = {};
    uint64_t args[4] = {
        reinterpret_cast<uintptr_t>(inBuf),
        packFloat(searchDist),
        reinterpret_cast<uintptr_t>(hitBuf),
        reinterpret_cast<uintptr_t>(normBuf)
    };
    uint64_t ret[3] = {};
    ScrNativeCallContext ctx{};
    if (!safeInvokeNative(m_fnFindGroundIntersection, args, 4, ret, &ctx)) return false;
    if (static_cast<uint32_t>(ret[0]) == 0 || ctx.dataCount < 2) return false;
    outGroundPos.x = ctx.bufferVecs[1][0];
    outGroundPos.y = ctx.bufferVecs[1][1];
    outGroundPos.z = ctx.bufferVecs[1][2];
    return true;
}
