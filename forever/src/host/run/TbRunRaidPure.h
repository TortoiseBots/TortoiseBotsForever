// #351: whether a group may start a run at all, and whether it starts as a RAID run.
//
// A run was party-only: any raid group was refused before anything else looked at it. With AiPlayerbot.DungeonRunRaid on, a raid
// group may start a run of its own on a raid map (dungeon runs stay a party feature). This is the one decision, apart from the core so
// it runs without a server (forever/tools/test_run_raid_check.cpp): plain numbers in, a verdict out, no state. The order of the
// refusals is part of the contract: a battleground group, a raid while the knob is off, a group past the member bound, a raid on a
// map that is not a raid instance, a raid of two factions.
#pragma once

#include "runtime/RaidLayoutPolicy.h"

#include <cstdint>
#include <string>

namespace TortoiseBots
{
namespace run
{
namespace raidrun
{
// A run takes a full raid, the leader included; the core's own raid cap is the same number.
constexpr std::uint32_t kMaxRunMembers = 40;
static_assert(kMaxRunMembers == RaidLayout::kMaxMembers, "a run takes a full raid and no more");

enum class Refusal : std::uint8_t
{
    None,
    Bg,
    Raid,
    TooLarge,
    RaidMap,
    MixedFaction,
};

// What the start knows about the leader's group (all of it read from the world, nothing changed).
struct GroupObs
{
    bool knobOn = false;        // AiPlayerbot.DungeonRunRaid
    bool isRaid = false;        // Group::isRaidGroup()
    bool isBg = false;          // Group::isBGGroup()
    bool mapIsRaid = false;     // the plan's map is a raid instance (the DBC map entry)
    std::uint32_t members = 0;  // Group::GetMembersCount()
    bool mixedFaction = false;  // a member in the world whose team differs from the leader's
};

struct Verdict
{
    Refusal refusal = Refusal::None;
    bool raidRun = false;
    std::string detail;         // the refusal in words (empty when the run may start)
};

inline Verdict CheckGroupKind(GroupObs const& o, std::string const& leaderName, std::uint32_t planMap)
{
    Verdict v;
    if (o.isBg)
    {
        v.refusal = Refusal::Bg;
        v.detail = leaderName + " leads a battleground group: a run needs a party or a raid of its own";
        return v;
    }
    if (o.isRaid && !o.knobOn)
    {
        v.refusal = Refusal::Raid;
        v.detail = leaderName + " leads a raid group: a run needs a party (AiPlayerbot.DungeonRunRaid = 1 allows raid runs on a raid map)";
        return v;
    }
    if (o.members > kMaxRunMembers)
    {
        v.refusal = Refusal::TooLarge;
        v.detail = leaderName + "'s group has " + std::to_string(o.members) + " members: a run takes 40 at most";
        return v;
    }
    if (o.isRaid && !o.mapIsRaid)
    {
        v.refusal = Refusal::RaidMap;
        v.detail = leaderName + " leads a raid group and map " + std::to_string(planMap) +
            " is not a raid instance: a raid run is for raid maps only (a five-player dungeon gives a raid no quest credit)";
        return v;
    }
    if (o.isRaid && o.mixedFaction)
    {
        v.refusal = Refusal::MixedFaction;
        v.detail = leaderName + "'s raid has members of both factions: a run needs one faction";
        return v;
    }
    // A party is never a raid run: the party rules are the ones it had, mixed faction included.
    v.raidRun = o.isRaid;
    return v;
}
}
}
}
