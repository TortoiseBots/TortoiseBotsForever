// The decisions of `.bot hire raid` without the core: the command grammar (presets and role/class
// compositions), the seat plan, the upfront quote, the party-to-raid conversion and the batch's pause/stop
// rules. The roster itself is runtime/HireRaidPolicy.h. The live half (TbHireProvision.cpp: HireRaid and
// StepRaidJobs) gathers the facts and does the hires. Unit-tested by tools/test_hire_raid_hire.cpp.
#pragma once

#include "runtime/HireRaidPolicy.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace hire
{

// ---- the command: `.bot hire raid <preset|composition> [tier] [level=<n>]` ----

struct HireRaidParse
{
    bool ok = false;
    HireRaidRequest request;
    std::string errorCode;   // usage | bad-composition
    std::string message;     // player-facing, carries the usage line
};

inline std::string RaidPresetNames(std::vector<HireRaidPreset> const& presets)
{
    std::string names;
    for (HireRaidPreset const& preset : presets)
        if (!preset.name.empty())
            names += (names.empty() ? "" : ", ") + preset.name;
    return names;
}

inline std::string RaidUsage(std::vector<HireRaidPreset> const& presets)
{
    std::string text = "Usage: .bot hire raid <preset|composition> [tier] [level=<1-60>], for example "
        ".bot hire raid mc, .bot hire raid 3t 10h 26d t3.";
    std::string const names = RaidPresetNames(presets);
    if (!names.empty())
        text += " Presets: " + names + ".";
    return text;
}

// A named preset expands into its composition (a later token, such as a tier word, follows and overrides
// the preset's); otherwise the words are the composition grammar of runtime/HireRaidPolicy.h.
inline HireRaidParse ParseHireRaidCommand(std::string_view args, std::string const& presetText)
{
    HireRaidParse out;
    std::vector<HireRaidPreset> presets;
    if (!ParseHireRaidPresets(presetText, presets) || presets.empty())
        ParseHireRaidPresets(kHireRaidPresetsDefault, presets);

    std::vector<std::string> tokens = HireRaidWords(HireRaidLower(HireRaidTrim(std::string(args))));
    if (tokens.empty())
    {
        out.errorCode = "usage";
        out.message = RaidUsage(presets);
        return out;
    }
    ExpandHireRaidPreset(presets, tokens);
    std::string error;
    if (!ParseHireRaidSpec(tokens, out.request, error))
    {
        out.errorCode = "bad-composition";
        out.message = error + " " + RaidUsage(presets);
        return out;
    }
    out.ok = true;
    return out;
}

// ---- seats ----

struct RaidSeatFacts
{
    uint32_t configMax = 0;      // AiPlayerbot.HireMaxBotsPerPlayer (clamped to 39 at load)
    uint32_t owned = 0;          // live plus mustering hires of this player
    uint32_t groupMembers = 1;   // the player included; 1 without a group
    uint32_t mustering = 0;      // this player's hires that are not in the group yet
};

struct RaidSeatPlan
{
    bool ok = true;
    uint32_t maxCompanions = 0;
    uint32_t room = 0;           // how many the plan may hire now
    std::string code;            // cap | raid-full
    std::string message;
};

// A raid holds the player and 39 companions. The companion cap and the free seats both bound the plan; a
// player with no free seat is refused before anything is made.
inline RaidSeatPlan DecideRaidSeats(RaidSeatFacts const& facts)
{
    RaidSeatPlan out;
    out.maxCompanions = facts.configMax > kHireRaidMaxCompanions ? kHireRaidMaxCompanions : facts.configMax;
    if (facts.owned >= out.maxCompanions)
    {
        out.ok = false;
        out.code = "cap";
        out.message = "You already command the maximum number of companions (" + std::to_string(facts.owned) +
            " of " + std::to_string(out.maxCompanions) + "). Nothing was hired.";
        return out;
    }
    uint32_t const seats = kHireRaidMaxCompanions + 1;
    uint32_t const taken = facts.groupMembers + facts.mustering;
    if (taken >= seats)
    {
        out.ok = false;
        out.code = "raid-full";
        out.message = "Your raid has no free seats (" + std::to_string(taken) + " of " + std::to_string(seats) +
            " taken). Nothing was hired.";
        return out;
    }
    uint32_t const byCap = out.maxCompanions - facts.owned;
    uint32_t const bySeats = seats - taken;
    out.room = byCap < bySeats ? byCap : bySeats;
    return out;
}

// ---- the upfront quote ----

struct RaidHireQuote
{
    uint64_t total = 0;          // copper the whole plan costs
    uint32_t affordable = 0;     // the leading slots the player's money covers
};

// feeAt(i) is what the i-th slot costs from the hire order the plan starts at. A player who cannot pay the
// whole plan is refused before any of it is created, so a raid is never hired in part for lack of money.
template <typename FeeAt>
inline RaidHireQuote QuoteRaidHire(uint32_t planned, uint64_t money, FeeAt feeAt)
{
    RaidHireQuote quote;
    uint64_t running = 0;
    for (uint32_t index = 0; index < planned; ++index)
    {
        uint64_t const fee = static_cast<uint64_t>(feeAt(index));
        quote.total += fee;
        if (quote.affordable == index && running + fee <= money)
        {
            running += fee;
            ++quote.affordable;
        }
    }
    return quote;
}

// ---- the party-to-raid conversion ----

enum class RaidConvertStep : uint8_t
{
    None,     // fits a party, already a raid, or no group yet (the join makes and converts it)
    Convert,  // the party must become a raid now
    Refused   // it cannot, and nothing may be hired
};

struct RaidConvertFacts
{
    bool raidSized = false;          // members + mustering + the plan outgrow a party
    bool hasGroup = false;
    bool isRaid = false;
    bool raidsEnabled = false;       // TortoiseBots.Raid.Enable
    bool isLeader = true;
    bool partyInInstance = false;    // a member stands in a five-player instance
    bool convertBlocked = false;     // a commander binding or a running dungeon run would end
};

struct RaidConvertDecision
{
    RaidConvertStep step = RaidConvertStep::None;
    std::string code;                // raids-off | not-leader | party-in-instance | busy-group
    std::string message;
};

inline RaidConvertDecision DecideRaidConversion(RaidConvertFacts const& facts)
{
    RaidConvertDecision out;
    if (!facts.raidSized || facts.isRaid)
        return out;
    if (!facts.raidsEnabled)
    {
        out.step = RaidConvertStep::Refused;
        out.code = "raids-off";
        out.message = "Raid groups are off on this server (TortoiseBots.Raid.Enable = 0), so the party cannot "
            "hold a raid of companions. Nothing was hired.";
        return out;
    }
    if (facts.partyInInstance)
    {
        out.step = RaidConvertStep::Refused;
        out.code = "party-in-instance";
        out.message = "You or a member of the party are inside a five-player instance: a raid group gets no credit for "
            "its quests, so the party was left as it is. Leave the instance first. Nothing was hired.";
        return out;
    }
    if (!facts.hasGroup)
        return out;   // the party forms as the first companions join, and the join path converts it
    if (!facts.isLeader)
    {
        out.step = RaidConvertStep::Refused;
        out.code = "not-leader";
        out.message = "Only the party leader can turn the party into a raid. Nothing was hired.";
        return out;
    }
    if (facts.convertBlocked)
    {
        out.step = RaidConvertStep::Refused;
        out.code = "busy-group";
        out.message = "The party has a commander binding or a running dungeon run, and a raid would end it. "
            "Nothing was hired.";
        return out;
    }
    out.step = RaidConvertStep::Convert;
    return out;
}

// ---- the batch ----

enum class RaidJobStep : uint8_t
{
    Hire,  // in the world, in the group it started with: hire the next slot
    Wait,  // loading or teleporting far: hold the batch
    Stop   // gone from the world or out of the group: end the batch
};

struct RaidJobStepDecision
{
    RaidJobStep step = RaidJobStep::Hire;
    std::string message;   // why it stopped, player-facing
};

inline RaidJobStepDecision DecideRaidJobStep(bool found, bool liveSession, bool inWorld, bool teleportingFar,
    bool hadGroup, bool hasGroup)
{
    RaidJobStepDecision out;
    if (!found || !liveSession)
    {
        out.step = RaidJobStep::Stop;
        out.message = "you left the world.";
        return out;
    }
    if (!inWorld || teleportingFar)
    {
        out.step = RaidJobStep::Wait;
        return out;
    }
    if (hadGroup && !hasGroup)
    {
        out.step = RaidJobStep::Stop;
        out.message = "you left the group.";
        return out;
    }
    return out;
}

// ---- a slot's single-hire selection ----

// The druid's role decides its feral row; the shaman tank is the enhancement (tank) row, as `.bot hire
// shaman tank` picks it. Any other slot keeps the role default (-1).
inline int RaidSlotSpecIndex(uint8_t classId, uint8_t role)
{
    if (classId == kHireClassDruid)
        return role == kHireRoleTank ? 0 : (role == kHireRoleHealer ? 1 : 3);
    if (classId == kHireClassShaman && role == kHireRoleTank)
        return 3;
    return -1;
}

// The shaman tank is experimental and needs the taunt: refused before the first hire when the switch is off
// or the player is below level 10, so a roster cannot stop halfway on it.
inline std::string RaidShamanTankRefusal(std::vector<HireRaidSlot> const& roster, uint32_t hirerLevel,
    bool shamanTankEnabled)
{
    for (HireRaidSlot const& slot : roster)
    {
        if (slot.classId != kHireClassShaman || slot.role != kHireRoleTank)
            continue;
        if (!shamanTankEnabled)
            return "The experimental shaman tank is turned off on this server. Nothing was hired.";
        if (hirerLevel < 10)
            return "Enhancement (Tank) needs level 10 (Earthshaker Slam taunt). Level up and hire again. Nothing was hired.";
    }
    return std::string();
}

struct RaidRoleCounts
{
    uint32_t tanks = 0;
    uint32_t healers = 0;
    uint32_t dps = 0;
};

inline RaidRoleCounts CountRaidRoles(std::vector<HireRaidSlot> const& roster)
{
    RaidRoleCounts counts;
    for (HireRaidSlot const& slot : roster)
    {
        if (slot.role == kHireRoleTank)
            ++counts.tanks;
        else if (slot.role == kHireRoleHealer)
            ++counts.healers;
        else
            ++counts.dps;
    }
    return counts;
}

} // namespace hire
} // namespace TortoiseBots
