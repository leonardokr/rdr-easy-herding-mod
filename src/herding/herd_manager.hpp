#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "core/config.hpp"
#include "core/rdr_natives.hpp"

/**
 * Thread-safe snapshot of the active cattle herd shared between the game tick thread
 * and the GDI+ overlay thread.
 */
struct HerdSnapshot {
    bool herdActive = false;
    bool gamePaused = false;
    bool hasObjective = false;
    bool objectiveIsWaypoint = false;
    int totalCattle = 0;
    int activeCattle = 0;
    int deliveredCattle = 0;
    int stragglerCount = 0;
    float maxSpreadMeters = 0.0f;
    float leaderDistMeters = 0.0f;
    float objectiveDistMeters = 0.0f;
    uint32_t leaderHandle = 0;
    uint64_t lastRegroupToastMs = 0;
};

/**
 * Coordinates live cattle herd detection, leader tracking, anti-separation steering,
 * anti-stampede recall, and cow invulnerability on the RDR1 main game thread.
 */
class HerdManager {
public:
    HerdManager(RdrNatives& natives, const ModConfig& initialCfg, HMODULE hModule);

    /**
     * Executed at ~5 Hz on the RDR1 script thread via RdrNatives tick hook.
     */
    void onGameThreadTick();

    /**
     * Updates runtime toggles and persists them to RDR.EasyHerding.ini.
     */
    void updateSettings(const ModConfig& cfg);

    /**
     * Requests an immediate regroup of all active non-delivered cattle behind the herd leader.
     */
    void requestRegroupNow();

    /**
     * Restores invulnerability flags on tracked cattle when unloading.
     */
    void requestCleanup();

    HerdSnapshot getSnapshot() const;

private:
    void applyRegroupTeleport(
        uint32_t cowHandle,
        uint32_t leaderHandle,
        const Vec3& leaderPos,
        float leaderHeading,
        float fwdX,
        float fwdZ,
        int slotIdx);

    void clearTrackedInvulnerability();

    RdrNatives& m_natives;
    HMODULE m_hModule = nullptr;

    mutable std::mutex m_cfgMutex;
    ModConfig m_cfg;

    mutable std::mutex m_snapMutex;
    HerdSnapshot m_snapshot;

    std::atomic<bool> m_regroupRequested{ false };
    std::atomic<bool> m_cleanupRequested{ false };

    uint32_t m_prevLeaderHandle = 0;
    Vec3 m_prevLeaderPos{};
    bool m_hasPrevLeaderPos = false;
    float m_leaderFwdX = 0.0f;
    float m_leaderFwdZ = -1.0f;

    std::unordered_map<uint32_t, uint64_t> m_lastTaskMs;
    std::unordered_map<uint32_t, uint64_t> m_lastTeleportMs;
    std::unordered_set<uint32_t> m_invulnActors;
    uint64_t m_lastLeaderGuideMs = 0;
    uint64_t m_lastRegroupToastMs = 0;
};
