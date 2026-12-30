#pragma once

#include <cstdint>
#include <string>
#include <vector>

/**
 * 3D world-space coordinate in RDR1 (+X East, +Y Up, -Z North).
 */
struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

/**
 * Raw live cattle actor discovered in g_ActorTable[1..127].
 */
struct RawCattleActor {
    uint32_t handle = 0;
    int32_t actorEnum = -1;
};

/**
 * Live gohSquadHandler object discovered in g_GohTable.
 */
struct RawSquadInfo {
    uint32_t handle = 0;
    std::string name;
};

/**
 * Active minimap blip discovered in g_BlipTable with decoded world position.
 */
struct RawBlipInfo {
    int32_t iconId = -1;
    Vec3 pos{};
};

/**
 * Low-level RDR1 (PC x64) engine bridge resolving native script handlers via .text AOBs,
 * enumerating live cattle actors and gohSquadHandler objects, and invoking natives safely
 * on the main game script thread via a reversible scrThread::Update vtable hook.
 */
class RdrNatives {
public:
    using TickCallback = void (*)(void* userData);

    bool init();
    bool installTickHook(TickCallback cb, void* userData);
    void uninstallTickHook();

    bool isInitialized() const { return m_initialized; }
    bool isHooked() const { return m_hooked; }

    bool refreshEnumCacheIfNeeded();

    void enumerateLiveCattle(std::vector<RawCattleActor>& out) const;
    void enumerateSquads(std::vector<RawSquadInfo>& out) const;
    void enumerateActiveBlips(std::vector<RawBlipInfo>& out) const;

    uint32_t getPlayerActor(int32_t slot = 0) const;
    bool isActorValid(uint32_t actor) const;
    bool isActorAlive(uint32_t actor) const;
    bool isGamePaused() const;

    bool getPosition(uint32_t actor, Vec3& outPos) const;
    float getHeading(uint32_t actor) const;
    void setActorHeading(uint32_t actor, float headingDeg) const;

    uint32_t getBlipOnActor(uint32_t actor) const;
    bool isBlipValid(uint32_t blip) const;
    int32_t getBlipIcon(uint32_t blip) const;

    bool squadIsValid(uint32_t squad) const;
    int32_t squadGetSize(uint32_t squad) const;
    uint32_t squadGetActorByIndex(uint32_t squad, int32_t index) const;

    void setActorInvulnerability(uint32_t actor, bool invulnerable) const;
    float getActorMaxHealth(uint32_t actor) const;
    void setActorHealth(uint32_t actor, float health) const;
    void setActorStamina(uint32_t actor, float stamina) const;
    void setActorAllowWeaponReactions(uint32_t actor, bool allow) const;

    void taskClear(uint32_t actor) const;
    void taskGoNearActor(uint32_t actor, uint32_t targetActor, float dist, int32_t moveType) const;
    void taskGoNearCoord(uint32_t actor, const Vec3& targetPos, float stopDist, int32_t moveType) const;
    void taskFollowActor(uint32_t actor, uint32_t targetActor) const;
    void teleportActor(uint32_t actor, const Vec3& pos, bool snapGround = true) const;
    bool findGroundIntersection(const Vec3& startPos, float searchDist, Vec3& outGroundPos) const;

private:
    using NativeHandler = void (*)(void* ctx);

    bool m_initialized = false;
    bool m_hooked = false;

    uintptr_t m_smThreadsAddr = 0;
    uintptr_t m_gohTableAddr = 0;
    uintptr_t m_actorTableAddr = 0;
    uintptr_t m_actorEnumTableAddr = 0;
    uintptr_t m_actorEnumCountAddr = 0;
    uintptr_t m_gohSquadVtable = 0;
    uintptr_t m_blipTableAddr = 0;

    uintptr_t m_cachedEnumTablePtr = 0;
    size_t m_cachedCattleEnumCount = 0;
    std::vector<uint8_t> m_enumIsCattle;

    NativeHandler m_fnGetPlayerActor = nullptr;
    NativeHandler m_fnIsActorValid = nullptr;
    NativeHandler m_fnIsActorAlive = nullptr;
    NativeHandler m_fnIsGamePaused = nullptr;
    NativeHandler m_fnGetPosition = nullptr;
    NativeHandler m_fnGetHeading = nullptr;
    NativeHandler m_fnSetActorHeading = nullptr;
    NativeHandler m_fnGetBlipOnActor = nullptr;
    NativeHandler m_fnIsBlipValid = nullptr;
    NativeHandler m_fnGetBlipIcon = nullptr;
    NativeHandler m_fnSquadIsValid = nullptr;
    NativeHandler m_fnSquadGetSize = nullptr;
    NativeHandler m_fnSquadGetActorByIndex = nullptr;
    NativeHandler m_fnSetActorInvulnerability = nullptr;
    NativeHandler m_fnGetActorMaxHealth = nullptr;
    NativeHandler m_fnSetActorHealth = nullptr;
    NativeHandler m_fnSetActorStamina = nullptr;
    NativeHandler m_fnSetActorAllowWeaponReactions = nullptr;
    NativeHandler m_fnTaskClear = nullptr;
    NativeHandler m_fnTaskGoNearActor = nullptr;
    NativeHandler m_fnTaskGoNearCoord = nullptr;
    NativeHandler m_fnTaskFollowActor = nullptr;
    NativeHandler m_fnTeleportActor = nullptr;
    NativeHandler m_fnFindGroundIntersection = nullptr;

    uintptr_t* m_hookedVtableSlot = nullptr;
    uintptr_t m_origUpdatePtr = 0;
};
