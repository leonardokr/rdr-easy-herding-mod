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
 * 1) A cow carrying a unique blip icon among >= 3 blipped active cows (BLIP_HERD_MAIN).
 * 2) The designated main squad first member (preferredSquadLeader).
 * 3) Any alive main-squad member.
 * 4) The active cow closest to referencePos (player position).
 */
inline uint32_t selectHerdLeader(
    const std::vector<HerdCowSample>& cows,
    uint32_t preferredSquadLeader,
    const Vec3& referencePos)
{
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
