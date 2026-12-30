#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/rdr_natives.hpp"

/**
 * Functional role of an RDR1 herding gohSquadHandler identified by squad name.
 */
enum class HerdSquadRole {
    Other,
    MainHerd,
    Straggler,
    Returning,
    Goal
};

/**
 * Action selected for an individual cow on a single herding assist tick.
 */
enum class CowAssistAction {
    None,
    GuideTrot,
    GuideRun,
    RegroupTeleport
};

/**
 * Candidate cow entry used by pure leader-selection logic.
 */
struct HerdCowSample {
    uint32_t handle = 0;
    bool inMainSquad = false;
    bool isStraggler = false;
    bool isDelivered = false;
    int32_t blipIcon = -1;
    Vec3 pos{};
};

/**
 * Pure, unit-testable math and policy helpers for RDR1 cattle herding assist.
 */
namespace HerdEval {

/**
 * Verified RDR1 BlipIcon enum IDs (string table index + 297).
 */
inline constexpr int32_t kBlipObjective         = 330;
inline constexpr int32_t kBlipObjectiveUp       = 331;
inline constexpr int32_t kBlipObjectiveDown     = 332;
inline constexpr int32_t kBlipCheckpointGeneric = 355;
inline constexpr int32_t kBlipMapDestination    = 384;
inline constexpr int32_t kBlipHerd              = 422;
inline constexpr int32_t kBlipHerdMain          = 423;
inline constexpr int32_t kBlipHerdStraggler     = 424;
inline constexpr int32_t kBlipHerdReturn        = 425;

inline bool isMissionObjectiveBlipIcon(int32_t iconId) {
    return iconId == kBlipObjective ||
           iconId == kBlipObjectiveUp ||
           iconId == kBlipObjectiveDown ||
           iconId == kBlipCheckpointGeneric;
}

inline bool isHerdStragglerBlipIcon(int32_t iconId) {
    return iconId == kBlipHerdStraggler || iconId == kBlipHerdReturn;
}

inline std::string toLowerAscii(const char* s) {
    std::string out;
    if (!s) return out;
    for (size_t i = 0; s[i] != '\0'; ++i) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(s[i]))));
    }
    return out;
}

/**
 * Returns true if an RDR1 actor enum key identifies a cattle species (cow, bull, steer, ox).
 */
inline bool isCattleEnumKey(const char* key) {
    std::string low = toLowerAscii(key);
    if (low.empty()) return false;
    return low.find("cow") != std::string::npos ||
           low.find("bull") != std::string::npos ||
           low.find("cattle") != std::string::npos ||
           low.find("steer") != std::string::npos;
}

/**
 * Classifies a gohSquadHandler name into a herding squad role.
 */
inline HerdSquadRole classifySquadName(const std::string& name) {
    std::string low = toLowerAscii(name.c_str());
    if (low.empty()) return HerdSquadRole::Other;
    if (low.find("straggl") != std::string::npos || low.find("stray") != std::string::npos) {
        return HerdSquadRole::Straggler;
    }
    if (low.find("return") != std::string::npos) {
        return HerdSquadRole::Returning;
    }
    if (low.find("goal") != std::string::npos || low.find("pen") != std::string::npos ||
        low.find("corral") != std::string::npos) {
        return HerdSquadRole::Goal;
    }
    if (low.find("cow") != std::string::npos || low.find("herd") != std::string::npos ||
        low.find("cattle") != std::string::npos || low.find("steer") != std::string::npos) {
        return HerdSquadRole::MainHerd;
    }
    return HerdSquadRole::Other;
}

/**
 * Computes horizontal ground-plane distance in meters (RDR1 uses +Y Up and XZ ground plane).
 */
inline float horizontalDistance(const Vec3& a, const Vec3& b) {
    float dx = a.x - b.x;
    float dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

/**
 * Selects the best herd leader among active non-delivered cows:
 * 1) Any active cow carrying the official BLIP_HERD_MAIN icon (423).
 * 2) A cow carrying a unique blip icon among >= 3 blipped active cows.
 * 3) The designated main squad first member (preferredSquadLeader).
 * 4) Any alive main-squad member.
 * 5) The active cow closest to referencePos (player position).
 */
inline uint32_t selectHerdLeader(
    const std::vector<HerdCowSample>& cows,
    uint32_t preferredSquadLeader,
    const Vec3& referencePos)
{
    for (const auto& c : cows) {
        if (!c.isDelivered && !c.isStraggler && c.blipIcon == kBlipHerdMain) {
            return c.handle;
        }
    }

    std::unordered_map<int32_t, int> iconCounts;
    int blippedActive = 0;
    for (const auto& c : cows) {
        if (c.isDelivered) continue;
        if (c.blipIcon >= 0) {
            iconCounts[c.blipIcon]++;
            blippedActive++;
        }
    }

    if (blippedActive >= 3 && iconCounts.size() >= 2) {
        uint32_t uniqueBlipCow = 0;
        int uniqueIconCandidates = 0;
        for (const auto& c : cows) {
            if (c.isDelivered || c.isStraggler || c.blipIcon < 0) continue;
            if (iconCounts[c.blipIcon] == 1) {
                uniqueBlipCow = c.handle;
                uniqueIconCandidates++;
            }
        }
        if (uniqueIconCandidates == 1 && uniqueBlipCow != 0) {
            return uniqueBlipCow;
        }
    }

    if (preferredSquadLeader != 0) {
        for (const auto& c : cows) {
            if (!c.isDelivered && c.handle == preferredSquadLeader) {
                return c.handle;
            }
        }
    }

    for (const auto& c : cows) {
        if (!c.isDelivered && c.inMainSquad) {
            return c.handle;
        }
    }

    uint32_t closest = 0;
    float bestDist = 1e9f;
    for (const auto& c : cows) {
        if (c.isDelivered) continue;
        float d = horizontalDistance(c.pos, referencePos);
        if (d < bestDist) {
            bestDist = d;
            closest = c.handle;
        }
    }
    return closest;
}

/**
 * Decides the steering/regroup action for a single cow relative to the herd leader.
 */
inline CowAssistAction decideCowAction(
    bool isDelivered,
    bool isLeader,
    bool isStraggler,
    float distToLeader,
    float followRadiusMeters,
    float teleportPullMeters,
    bool keepHerdTight,
    bool preventStampede)
{
    if (isDelivered || isLeader) {
        return CowAssistAction::None;
    }

    float safeFollow = std::clamp(followRadiusMeters, 5.0f, 30.0f);
    float safeTeleport = std::max(teleportPullMeters, safeFollow + 4.0f);

    if (isStraggler && preventStampede) {
        if (distToLeader >= safeFollow + 6.0f) {
            return CowAssistAction::RegroupTeleport;
        }
        if (distToLeader >= 5.0f) {
            return CowAssistAction::GuideRun;
        }
        return CowAssistAction::None;
    }

    if (!keepHerdTight) {
        return CowAssistAction::None;
    }

    if (distToLeader >= safeTeleport) {
        return CowAssistAction::RegroupTeleport;
    }
    if (distToLeader >= safeFollow + 5.0f) {
        return CowAssistAction::GuideRun;
    }
    if (distToLeader >= safeFollow) {
        return CowAssistAction::GuideTrot;
    }
    return CowAssistAction::None;
}

/**
 * Selects the best destination coordinate for guiding the herd leader:
 * Priority 1: closest active mission objective/checkpoint blip within [3.5m, 2500m].
 * Priority 2: closest player custom map waypoint (BLIP_SET_MAP_DESTINATION) within [3.5m, 2500m].
 */
inline bool selectObjectiveTarget(
    const std::vector<RawBlipInfo>& blips,
    const Vec3& leaderPos,
    Vec3& outTargetPos,
    bool& outIsWaypoint)
{
    outTargetPos = {};
    outIsWaypoint = false;

    bool foundMission = false;
    float bestMissionDist = 1e9f;
    Vec3 bestMissionPos{};

    bool foundWaypoint = false;
    float bestWaypointDist = 1e9f;
    Vec3 bestWaypointPos{};

    for (const auto& b : blips) {
        float d = horizontalDistance(leaderPos, b.pos);
        if (d < 3.5f || d > 2500.0f) continue;

        if (isMissionObjectiveBlipIcon(b.iconId)) {
            if (d < bestMissionDist) {
                bestMissionDist = d;
                bestMissionPos = b.pos;
                foundMission = true;
            }
        } else if (b.iconId == kBlipMapDestination) {
            if (d < bestWaypointDist) {
                bestWaypointDist = d;
                bestWaypointPos = b.pos;
                foundWaypoint = true;
            }
        }
    }

    if (foundMission) {
        outTargetPos = bestMissionPos;
        outIsWaypoint = false;
        return true;
    }
    if (foundWaypoint) {
        outTargetPos = bestWaypointPos;
        outIsWaypoint = true;
        return true;
    }
    return false;
}

/**
 * Picks a natural RDR1 moveType for steering the herd leader toward the objective based on
 * player proximity so the herd trots briskly when driven closely, walks calmly if the player
 * lags behind, and never runs off alone when the player is far away.
 * Returns 0 (no move command), 1 (walk), or 2 (trot).
 */
inline int32_t selectLeaderObjectiveMoveType(
    float playerToLeaderMeters,
    float leaderToObjectiveMeters)
{
    if (leaderToObjectiveMeters < 3.5f) return 0;
    if (playerToLeaderMeters > 35.0f) return 0;
    if (playerToLeaderMeters <= 16.0f) return 2;
    return 1;
}

/**
 * Computes a clean staggered formation slot behind the herd leader along its travel direction,
 * avoiding overlap between cows and keeping every cow inside the herd grouping radius.
 */
inline Vec3 computeRegroupSlot(
    const Vec3& leaderPos,
    float forwardDirX,
    float forwardDirZ,
    int slotIndex)
{
    float len = std::sqrt(forwardDirX * forwardDirX + forwardDirZ * forwardDirZ);
    float fx = (len > 0.001f) ? (forwardDirX / len) : 0.0f;
    float fz = (len > 0.001f) ? (forwardDirZ / len) : -1.0f;

    float rx = -fz;
    float rz = fx;

    int idx = std::max(0, slotIndex);
    int row = idx / 3;
    int col = idx % 3;
    float backDist = 3.8f + static_cast<float>(row) * 2.4f;
    float lateralOffsets[3] = { 0.0f, -2.5f, 2.5f };
    float sideDist = lateralOffsets[col] * (1.0f + 0.15f * static_cast<float>(row));

    Vec3 out;
    out.x = leaderPos.x - fx * backDist + rx * sideDist;
    out.y = leaderPos.y;
    out.z = leaderPos.z - fz * backDist + rz * sideDist;
    return out;
}

}
