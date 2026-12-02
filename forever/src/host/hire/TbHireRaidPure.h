// The decisions of `.bot hire raid` without the core: preset aliases, the seat and cap rule, the roster cut,
// the one quote for the whole plan and every refusal that must happen before a character is created. The live
// half (TbHireRaid.cpp) gathers the facts, queues the job and hires the slots through Hire() a batch at a time.
// Unit-tested by forever/tools/test_hire_raid.cpp.
#pragma once

#include "host/hire/TbHireProvisionPure.h"
#include "runtime/HireRaidPolicy.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace hire
{

enum class RaidVerdict : uint8_t
{
    Ok,
    Failed,
    Disabled,
    NoPermission,
    RecruiterRequired,
    BadChoice,
    GroupFull,   // no free raid seat
    CapReached,  // the per-player companion limit
    Poor,
    TierLocked,
    NotLeader,
    TooMany,
    RaidsOff,
    PartyInInstance,
    Busy
};

struct RaidPlanInput
{
    HireRaidRequest request;
    HireRaidSpread spread;
    uint32_t availableClassMask = 0;
    HireRaidClassRules rules;

    bool realPlayer = true;
    bool enabled = true;
    bool accountAllowed = true;
    bool pvpAllowedNow = true;
    bool hireAnywhere = false;       // raid hiring is the command only (no recruiter page)
    bool jobAlreadyRunning = false;
    bool raidsEnabled = true;        // TortoiseBots.Raid.Enable
    bool hirerInFivePlayerInstance = false;

    uint32_t owned = 0;              // live plus mustering companions
    uint32_t maxCompanions = kHireRaidMaxCompanions;
    uint32_t groupMembers = 1;       // the hirer included; 1 with no group
    uint32_t mustering = 0;          // the hirer's pending hires that will take a seat
    bool groupIsParty = false;       // a non-raid group exists
    bool groupIsRaid = false;
    bool isLeader = false;

    bool tiersEnabled = false;
    uint32_t hireLevel = 0;          // ResolveHireLevel's answer, shared by the whole roster
    uint8_t highestUnlockedTier = 0;

    uint32_t money = 0;
    HireFeeConfig fee;
    int accountSecurity = 0;
    uint32_t freeMinSecurity = 0;
};

struct RaidPlan
{
    RaidVerdict verdict = RaidVerdict::Ok;
    std::string code;    // refusal code for the player and the add-on line
    std::string message; // plain player-facing text
    std::vector<HireRaidSlot> roster;
    uint32_t requested = 0;
    uint32_t planned = 0;
    uint32_t tanks = 0;
    uint32_t healers = 0;
    uint32_t dps = 0;
    uint8_t tier = 0;
    uint64_t quote = 0;
    bool capped = false;
    bool convertParty = false;
};

inline std::string RaidMoneyText(uint64_t copper)
{
    uint64_t const gold = copper / 10000;
    uint64_t const silver = (copper % 10000) / 100;
    uint64_t const rest = copper % 100;
    std::string text;
    if (gold)
        text += std::to_string(gold) + "g ";
    if (silver || gold)
        text += std::to_string(silver) + "s ";
    text += std::to_string(rest) + "c";
    return text;
}

// A written-out preset name to the shipped preset key. Applied only when the first token names no configured
// preset, so a custom `AiPlayerbot.HireRaidPresets` name always wins.
inline void NormalizeRaidPresetAlias(std::vector<std::string>& tokens)
{
    if (tokens.empty())
        return;
    auto join = [&tokens](char const* first, char const* second, char const* name)
    {
        if (tokens.size() >= 2 && tokens[0] == first && tokens[1] == second)
        {
            tokens[0] = name;
            tokens.erase(tokens.begin() + 1);
        }
    };
    join("molten", "core", "mc");
    join("blackwing", "lair", "bwl");
    join("zul", "gurub", "zg");
    join("ahn", "qiraj", "aq40");

    std::string& word = tokens[0];
    if (word == "zul'gurub" || word == "zulgurub")
        word = "zg";
    else if (word == "onyxia" || word == "ony")
        word = "onyxia";
    else if (word == "moltencore" || word == "molten" || word == "core")
        word = "mc";
    else if (word == "blackwinglair" || word == "blackwing" || word == "lair")
        word = "bwl";
    else if (word == "naxxramas" || word == "naxx")
        word = "naxx";
    else if (word == "ahn'qiraj" || word == "ahnqiraj" || word == "qiraj" || word == "aq")
        word = "aq40";
}

// The whole raid decision before anything is created. Refusals are ordered cheapest and most fundamental first;
// every refusal leaves the roster empty, so a failed plan can never become a partial hire. `planned` is cut to
// the smaller of the free raid seats and the companion limit; only a zero room refuses (GroupFull/CapReached).
inline RaidPlan PlanHireRaid(RaidPlanInput const& in)
{
    RaidPlan plan;
    auto refuse = [&plan](RaidVerdict verdict, char const* code, std::string message)
    {
        plan.verdict = verdict;
        plan.code = code;
        plan.message = std::move(message);
        plan.roster.clear();
        plan.planned = 0;
        return plan;
    };

    if (!in.realPlayer)
        return refuse(RaidVerdict::Failed, "failed", "You must be in-game to hire companions.");
    if (!in.enabled)
        return refuse(RaidVerdict::Disabled, "disabled", "Companion hiring is disabled on this server.");
    if (!in.accountAllowed)
        return refuse(RaidVerdict::NoPermission, "no-permission", "Your account may not hire companions.");
    if (!in.pvpAllowedNow)
        return refuse(RaidVerdict::Failed, "failed",
            "Hired companions are PvE-only and cannot join you in a battleground. Leave the queue to hire.");
    if (!in.hireAnywhere)
        return refuse(RaidVerdict::RecruiterRequired, "recruiter-required",
            "Raid hiring is a command only: set AiPlayerbot.HireAnywhere = 1 to use it.");
    if (in.jobAlreadyRunning)
        return refuse(RaidVerdict::Busy, "busy", "A raid hire is already running. Wait for its summary line.");

    for (HireRaidEntry const& entry : in.request.entries)
        plan.requested += entry.count;
    if (plan.requested == 0)
        return refuse(RaidVerdict::BadChoice, "bad-choice", "Nothing to hire.");
    if (plan.requested > kHireRaidMaxCompanions)
        return refuse(RaidVerdict::TooMany, "too-many",
            "A raid holds at most " + std::to_string(kHireRaidMaxCompanions) + " companions plus you; you asked for " +
                std::to_string(plan.requested) + ".");

    if (in.owned >= in.maxCompanions)
        return refuse(RaidVerdict::CapReached, "cap",
            "You already command the maximum number of companions (" + std::to_string(in.owned) + " of " +
                std::to_string(in.maxCompanions) + ").");

    // The raid holds the hirer and 39 companions. Members already in the group plus this master's hires still
    // mustering (they will take a seat when they join) are the taken seats.
    uint32_t const taken = in.groupMembers + in.mustering;
    uint32_t const freeSeats = taken >= kHireRaidMaxCompanions + 1 ? 0 : kHireRaidMaxCompanions + 1 - taken;
    if (freeSeats == 0)
        return refuse(RaidVerdict::GroupFull, "raid-full",
            "Your raid has no free seats (" + std::to_string(taken) + " of " +
                std::to_string(kHireRaidMaxCompanions + 1) + " taken).");

    plan.tier = EffectiveGearTier(in.tiersEnabled, in.hireLevel, in.request.tier);
    if (in.tiersEnabled && in.hireLevel == kHireGearHireLevel && plan.tier > 0 &&
        plan.tier > in.highestUnlockedTier)
        return refuse(RaidVerdict::TierLocked, "tier-locked",
            "That equipment is not unlocked yet. Your highest available tier is " +
                HireTierKitName(in.highestUnlockedTier) + " (tier " +
                std::to_string(in.highestUnlockedTier) + ").");

    uint32_t const room = std::min(in.maxCompanions - in.owned, freeSeats);
    std::string error;
    uint32_t requested = 0;
    if (!BuildHireRaidRoster(in.request, in.spread, in.availableClassMask, in.rules, room, plan.roster,
            requested, error, kHireRaidMaxCompanions))
        return refuse(RaidVerdict::BadChoice, "bad-choice", error);
    plan.planned = static_cast<uint32_t>(plan.roster.size());
    plan.capped = plan.planned < plan.requested;
    if (plan.planned == 0)
        return refuse(RaidVerdict::BadChoice, "bad-choice", "Nothing to hire.");

    // One quote for the whole roster: slot i pays the fee for the master's ownedBefore + i companion, exactly as
    // Hire() will charge it. A refusal here happens before the first character exists.
    uint64_t running = 0;
    uint32_t affordable = 0;
    for (uint32_t i = 0; i < plan.planned; ++i)
    {
        uint32_t const fee = ChargeableHireFee(
            QuoteHireFee(in.fee, in.owned + i, in.hireLevel, plan.tier), in.accountSecurity, in.freeMinSecurity);
        plan.quote += fee;
        if (running + fee <= in.money && affordable == i)
        {
            running += fee;
            ++affordable;
        }
    }
    if (plan.quote > in.money)
        return refuse(RaidVerdict::Poor, "poor",
            "A raid of " + std::to_string(plan.planned) + " companions costs " + RaidMoneyText(plan.quote) +
                "; you have " + RaidMoneyText(in.money) + " (enough for " + std::to_string(affordable) +
                "). Nothing was hired.");

    bool const overflowsParty = in.groupMembers + in.mustering + plan.planned > 5;
    plan.convertParty = in.groupIsParty && overflowsParty;
    bool const formsRaid = overflowsParty && !in.groupIsRaid;
    if ((in.groupIsRaid || formsRaid) && !in.raidsEnabled)
        return refuse(RaidVerdict::RaidsOff, "raids-off",
            "Raid groups are turned off (TortoiseBots.Raid.Enable = 0), so a raid and its roster cannot be filled.");
    if (formsRaid)
    {
        if (in.hirerInFivePlayerInstance)
            return refuse(RaidVerdict::PartyInInstance, "party-in-instance",
                "A member of the party is inside a five-player instance; leave it before hiring a raid. Nothing was hired.");
        if (plan.convertParty && !in.isLeader)
            return refuse(RaidVerdict::NotLeader, "not-leader",
                "Only the party leader can convert it to a raid. Nothing was hired.");
    }

    for (HireRaidSlot const& slot : plan.roster)
    {
        if (slot.role == kHireRoleTank)
            ++plan.tanks;
        else if (slot.role == kHireRoleHealer)
            ++plan.healers;
        else
            ++plan.dps;
    }
    return plan;
}

} // namespace hire
} // namespace TortoiseBots
