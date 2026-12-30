#include "herding/herd_manager.hpp"
#include "herding/herd_eval.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

namespace {

constexpr uint64_t kTaskCooldownMs = 1200;
constexpr uint64_t kLeaderGuideCooldownMs = 800;
constexpr uint64_t kTeleportCooldownMs = 2400;
constexpr float kDegToRad = 0.0174532925f;

}

HerdManager::HerdManager(RdrNatives& natives, const ModConfig& initialCfg, HMODULE hModule)
    : m_natives(natives), m_hModule(hModule), m_cfg(initialCfg) {}

void HerdManager::updateSettings(const ModConfig& cfg) {
    {
        std::lock_guard<std::mutex> lock(m_cfgMutex);
        m_cfg = cfg;
    }
    ConfigUtil::saveRuntimeSettings(m_hModule, cfg);
}

void HerdManager::requestRegroupNow() {
    m_regroupRequested.store(true, std::memory_order_release);
}

void HerdManager::requestCleanup() {
    m_cleanupRequested.store(true, std::memory_order_release);
}

HerdSnapshot HerdManager::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_snapMutex);
    return m_snapshot;
}

void HerdManager::clearTrackedInvulnerability() {
    for (uint32_t h : m_invulnActors) {
        if (m_natives.isActorValid(h)) {
            m_natives.setActorInvulnerability(h, false);
        }
    }
    m_invulnActors.clear();
}

void HerdManager::applyRegroupTeleport(
    uint32_t cowHandle,
    uint32_t leaderHandle,
    const Vec3& leaderPos,
    float leaderHeading,
    float fwdX,
    float fwdZ,
    int slotIdx)
{
    Vec3 target = HerdEval::computeRegroupSlot(leaderPos, fwdX, fwdZ, slotIdx);
    Vec3 probeStart{ target.x, leaderPos.y + 8.0f, target.z };
    Vec3 groundPos{};
    if (m_natives.findGroundIntersection(probeStart, 24.0f, groundPos)) {
        target.y = groundPos.y + 0.15f;
    } else {
        target.y = leaderPos.y + 0.25f;
    }

    m_natives.taskClear(cowHandle);
    m_natives.teleportActor(cowHandle, target, true);
    m_natives.setActorHeading(cowHandle, leaderHeading);
    m_natives.taskGoNearActor(cowHandle, leaderHandle, 4.0f, 2);
}

void HerdManager::onGameThreadTick() {
    if (m_cleanupRequested.exchange(false, std::memory_order_acq_rel)) {
        clearTrackedInvulnerability();
        return;
    }

    m_natives.refreshEnumCacheIfNeeded();

    ModConfig cfg;
    {
        std::lock_guard<std::mutex> lock(m_cfgMutex);
        cfg = m_cfg;
    }

    HerdSnapshot snap{};
    snap.gamePaused = m_natives.isGamePaused();
    snap.lastRegroupToastMs = m_lastRegroupToastMs;

    if (!cfg.enabled || snap.gamePaused) {
        std::lock_guard<std::mutex> lock(m_snapMutex);
        m_snapshot.gamePaused = snap.gamePaused;
        return;
    }

    uint32_t playerActor = m_natives.getPlayerActor(0);
    Vec3 playerPos{};
    bool hasPlayerPos = (playerActor != 0 && m_natives.getPosition(playerActor, playerPos));

    std::vector<RawCattleActor> rawCattle;
    m_natives.enumerateLiveCattle(rawCattle);
    if (rawCattle.empty()) {
        if (!m_invulnActors.empty()) {
            clearTrackedInvulnerability();
        }
        m_hasPrevLeaderPos = false;
        m_prevLeaderHandle = 0;
        std::lock_guard<std::mutex> lock(m_snapMutex);
        m_snapshot = snap;
        return;
    }

    std::unordered_set<uint32_t> liveCattleSet;
    liveCattleSet.reserve(rawCattle.size());
    for (const auto& c : rawCattle) {
        liveCattleSet.insert(c.handle);
    }

    std::vector<RawSquadInfo> squads;
    m_natives.enumerateSquads(squads);

    std::unordered_set<uint32_t> mainSquadCows;
    std::unordered_set<uint32_t> stragglerCows;
    std::unordered_set<uint32_t> goalCows;
    uint32_t preferredSquadLeader = 0;
    bool hasHerdSquads = false;

    for (const auto& sq : squads) {
        if (!m_natives.squadIsValid(sq.handle)) continue;
        int32_t sz = m_natives.squadGetSize(sq.handle);
        if (sz <= 0 || sz > 64) continue;

        HerdSquadRole role = HerdEval::classifySquadName(sq.name);
        std::vector<uint32_t> squadCattle;
        for (int32_t i = 0; i < sz; ++i) {
            uint32_t act = m_natives.squadGetActorByIndex(sq.handle, i);
            if (act != 0 && liveCattleSet.count(act) > 0) {
                squadCattle.push_back(act);
            }
        }
        if (squadCattle.empty()) continue;

        if (role == HerdSquadRole::Goal) {
            hasHerdSquads = true;
            for (uint32_t h : squadCattle) goalCows.insert(h);
        } else if (role == HerdSquadRole::Straggler || role == HerdSquadRole::Returning) {
            hasHerdSquads = true;
            for (uint32_t h : squadCattle) stragglerCows.insert(h);
        } else if (role == HerdSquadRole::MainHerd || squadCattle.size() >= 2) {
            hasHerdSquads = true;
            for (uint32_t h : squadCattle) {
                mainSquadCows.insert(h);
                if (preferredSquadLeader == 0 && m_natives.isActorAlive(h)) {
                    preferredSquadLeader = h;
                }
            }
        }
    }

    std::vector<HerdCowSample> herdCows;
    herdCows.reserve(rawCattle.size());
    int blippedCount = 0;

    for (const auto& c : rawCattle) {
        if (!m_natives.isActorValid(c.handle) || !m_natives.isActorAlive(c.handle)) continue;

        bool inMain = mainSquadCows.count(c.handle) > 0;
        bool inStragg = stragglerCows.count(c.handle) > 0;
        bool inGoal = goalCows.count(c.handle) > 0;

        uint32_t blip = m_natives.getBlipOnActor(c.handle);
        int32_t blipIcon = -1;
        if (blip != 0 && m_natives.isBlipValid(blip)) {
            blipIcon = m_natives.getBlipIcon(blip);
            blippedCount++;
        }

        if (!hasHerdSquads && blipIcon < 0) continue;
        if (hasHerdSquads && !inMain && !inStragg && !inGoal && blipIcon < 0) continue;

        Vec3 pos{};
        if (!m_natives.getPosition(c.handle, pos)) continue;

        HerdCowSample sample{};
        sample.handle = c.handle;
        sample.inMainSquad = inMain;
        sample.isStraggler = inStragg || HerdEval::isHerdStragglerBlipIcon(blipIcon);
        sample.isDelivered = inGoal;
        sample.blipIcon = blipIcon;
        sample.pos = pos;
        herdCows.push_back(sample);
    }

    bool herdActive = hasHerdSquads ? (!herdCows.empty()) : (blippedCount >= 3);
    if (!herdActive) {
        if (!m_invulnActors.empty()) {
            clearTrackedInvulnerability();
        }
        m_hasPrevLeaderPos = false;
        m_prevLeaderHandle = 0;
        std::lock_guard<std::mutex> lock(m_snapMutex);
        m_snapshot = snap;
        return;
    }

    uint64_t nowMs = GetTickCount64();

    for (const auto& c : herdCows) {
        if (cfg.immortalHerd) {
            m_natives.setActorInvulnerability(c.handle, true);
            m_invulnActors.insert(c.handle);
            float maxHp = m_natives.getActorMaxHealth(c.handle);
            if (maxHp > 1.0f) {
                m_natives.setActorHealth(c.handle, maxHp);
            }
            m_natives.setActorStamina(c.handle, 100.0f);
        } else if (m_invulnActors.count(c.handle) > 0) {
            m_natives.setActorInvulnerability(c.handle, false);
            m_invulnActors.erase(c.handle);
        }

        if (cfg.preventStampede) {
            m_natives.setActorAllowWeaponReactions(c.handle, false);
        }
    }

    uint32_t leaderHandle = HerdEval::selectHerdLeader(herdCows, preferredSquadLeader, playerPos);
    Vec3 leaderPos{};
    bool hasLeader = false;
    for (const auto& c : herdCows) {
        if (c.handle == leaderHandle) {
            leaderPos = c.pos;
            hasLeader = true;
            break;
        }
    }

    float leaderHeading = hasLeader ? m_natives.getHeading(leaderHandle) : 0.0f;
    float leaderDistMeters = (hasLeader && hasPlayerPos) ? HerdEval::horizontalDistance(playerPos, leaderPos) : 0.0f;

    bool hasObjective = false;
    bool objectiveIsWaypoint = false;
    Vec3 objectivePos{};
    float objectiveDistMeters = 0.0f;

    if (hasLeader) {
        std::vector<RawBlipInfo> activeBlips;
        m_natives.enumerateActiveBlips(activeBlips);
        hasObjective = HerdEval::selectObjectiveTarget(activeBlips, leaderPos, objectivePos, objectiveIsWaypoint);
        if (hasObjective) {
            objectiveDistMeters = HerdEval::horizontalDistance(leaderPos, objectivePos);
        }

        if (m_hasPrevLeaderPos && m_prevLeaderHandle == leaderHandle) {
            float dx = leaderPos.x - m_prevLeaderPos.x;
            float dz = leaderPos.z - m_prevLeaderPos.z;
            float moved = std::sqrt(dx * dx + dz * dz);
            if (moved >= 0.40f) {
                m_leaderFwdX = dx / moved;
                m_leaderFwdZ = dz / moved;
                m_prevLeaderPos = leaderPos;
            }
        } else if (hasObjective && objectiveDistMeters >= 1.0f) {
            m_leaderFwdX = (objectivePos.x - leaderPos.x) / objectiveDistMeters;
            m_leaderFwdZ = (objectivePos.z - leaderPos.z) / objectiveDistMeters;
            m_prevLeaderHandle = leaderHandle;
            m_prevLeaderPos = leaderPos;
            m_hasPrevLeaderPos = true;
        } else {
            float rad = leaderHeading * kDegToRad;
            m_leaderFwdX = -std::sin(rad);
            m_leaderFwdZ = -std::cos(rad);
            m_prevLeaderHandle = leaderHandle;
            m_prevLeaderPos = leaderPos;
            m_hasPrevLeaderPos = true;
        }

        if (cfg.guideToObjective && hasObjective && hasPlayerPos) {
            int32_t moveType = HerdEval::selectLeaderObjectiveMoveType(leaderDistMeters, objectiveDistMeters);
            if (moveType > 0 && (nowMs - m_lastLeaderGuideMs >= kLeaderGuideCooldownMs)) {
                m_natives.taskGoNearCoord(leaderHandle, objectivePos, 3.0f, moveType);
                m_lastLeaderGuideMs = nowMs;
            }
        }
    }

    bool doManualRegroup = m_regroupRequested.exchange(false, std::memory_order_acq_rel);
    int regroupSlot = 0;
    float maxSpread = 0.0f;
    int activeCnt = 0;
    int deliveredCnt = 0;
    int stragglerCnt = 0;

    for (const auto& c : herdCows) {
        if (c.isDelivered) {
            deliveredCnt++;
            continue;
        }
        activeCnt++;
        if (c.isStraggler) {
            stragglerCnt++;
        }

        if (!hasLeader || c.handle == leaderHandle) continue;

        float dist = HerdEval::horizontalDistance(c.pos, leaderPos);
        if (dist > maxSpread) {
            maxSpread = dist;
        }

        if (doManualRegroup) {
            applyRegroupTeleport(
                c.handle,
                leaderHandle,
                leaderPos,
                leaderHeading,
                m_leaderFwdX,
                m_leaderFwdZ,
                regroupSlot++);
            m_lastTeleportMs[c.handle] = nowMs;
            m_lastTaskMs[c.handle] = nowMs;
            continue;
        }

        CowAssistAction action = HerdEval::decideCowAction(
            c.isDelivered,
            false,
            c.isStraggler,
            dist,
            cfg.followRadiusMeters,
            cfg.teleportPullMeters,
            cfg.keepHerdTight,
            cfg.preventStampede);

        if (action == CowAssistAction::RegroupTeleport) {
            uint64_t lastTp = m_lastTeleportMs[c.handle];
            if (nowMs - lastTp >= kTeleportCooldownMs) {
                applyRegroupTeleport(
                    c.handle,
                    leaderHandle,
                    leaderPos,
                    leaderHeading,
                    m_leaderFwdX,
                    m_leaderFwdZ,
                    regroupSlot++);
                m_lastTeleportMs[c.handle] = nowMs;
                m_lastTaskMs[c.handle] = nowMs;
            }
        } else if (action == CowAssistAction::GuideRun || action == CowAssistAction::GuideTrot) {
            uint64_t lastTask = m_lastTaskMs[c.handle];
            if (nowMs - lastTask >= kTaskCooldownMs) {
                int32_t moveType = (action == CowAssistAction::GuideRun) ? 3 : 2;
                float targetDist = c.isStraggler ? 3.5f : 4.5f;
                if (c.isStraggler) {
                    m_natives.taskClear(c.handle);
                }
                m_natives.taskGoNearActor(c.handle, leaderHandle, targetDist, moveType);
                m_lastTaskMs[c.handle] = nowMs;
            }
        }
    }

    if (doManualRegroup && hasLeader) {
        m_lastRegroupToastMs = nowMs;
    }

    snap.herdActive = true;
    snap.hasObjective = hasObjective;
    snap.objectiveIsWaypoint = objectiveIsWaypoint;
    snap.totalCattle = static_cast<int>(herdCows.size());
    snap.activeCattle = activeCnt;
    snap.deliveredCattle = deliveredCnt;
    snap.stragglerCount = stragglerCnt;
    snap.maxSpreadMeters = maxSpread;
    snap.leaderHandle = leaderHandle;
    snap.leaderDistMeters = leaderDistMeters;
    snap.objectiveDistMeters = objectiveDistMeters;
    snap.lastRegroupToastMs = m_lastRegroupToastMs;

    std::lock_guard<std::mutex> lock(m_snapMutex);
    m_snapshot = snap;
}
