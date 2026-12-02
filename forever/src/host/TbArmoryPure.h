// The core-free half of `.bot armory` (forever/src/host/TbArmory.cpp): which
// bots the snapshot covers and how one row is shaped. The set is the claimed
// roster (claimed guild bots, then the caller's own autonomous alts in the
// guild) followed by the caller's party bots, de-duplicated by guid. A bot
// that is not in the world still gets a row from the core's character cache,
// without live stats or an equipment strip.
// No core or legacy-engine includes; tested standalone by
// forever/tools/test_armory_offline.cpp.
#pragma once

#include "host/TbAddonArmoryPure.h"

#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace armory
{

// One bot the snapshot can list: identity from the live Player when it is in
// the world, else from the core's character cache. `online` is false for a
// cached bot even when the claimed roster also knows it.
struct ArmoryCandidate
{
    std::uint32_t guidLow = 0;
    std::string name;
    std::uint32_t classId = 0;
    std::uint32_t level = 0;
    bool online = false;
    bool inGroup = false;
};

// Claimed roster first, then party bots, de-duplicated by guid. A guid keeps
// its first place; an online entry replaces a cached one, so the live row and
// gear win over the cache.
inline std::vector<ArmoryCandidate> ArmorySet(std::vector<ArmoryCandidate> const& claimed,
    std::vector<ArmoryCandidate> const& party)
{
    std::vector<ArmoryCandidate> rows;
    auto merge = [&rows](ArmoryCandidate const& candidate)
    {
        if (!candidate.guidLow)
            return;
        for (ArmoryCandidate& row : rows)
            if (row.guidLow == candidate.guidLow)
            {
                if (!row.online && candidate.online)
                    row = candidate;
                return;
            }
        rows.push_back(candidate);
    };
    for (ArmoryCandidate const& candidate : claimed)
        merge(candidate);
    for (ArmoryCandidate const& candidate : party)
        merge(candidate);
    return rows;
}

// The wire row and the equipment strip to send after it. `equipment` stays
// empty for an offline bot: only a live Player has gear to read.
struct ArmoryRowPlan
{
    RowWire row;
    std::vector<std::string> equipment;
};

// Identity always comes from the candidate; the live row (role, spec, stats,
// resists, hit and defense goals) and the gear strip only when the bot is in
// the world.
inline ArmoryRowPlan PlanRow(ArmoryCandidate const& candidate, RowWire const& live,
    std::vector<std::string> const& equipment)
{
    ArmoryRowPlan plan;
    plan.row.name = candidate.name;
    plan.row.classId = candidate.classId;
    plan.row.level = candidate.level;
    plan.row.online = candidate.online;
    plan.row.inGroup = candidate.inGroup;
    if (!candidate.online)
        return plan;
    plan.row = live;
    plan.row.name = candidate.name;
    plan.row.classId = candidate.classId;
    plan.row.level = candidate.level;
    plan.row.online = true;
    plan.row.inGroup = candidate.inGroup;
    plan.equipment = equipment;
    return plan;
}

} // namespace armory
} // namespace TortoiseBots
