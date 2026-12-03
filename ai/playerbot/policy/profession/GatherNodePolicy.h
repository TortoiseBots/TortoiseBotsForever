#pragma once

// W7: Pure gather node policy (lock skill vs bot skill, readiness, range, bags, tool, danger).
// Core-free so forever/tools/test_w7_professions.cpp tests it standalone.

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace TortoiseBots
{
namespace prof
{

enum class GatherDifficulty : std::uint8_t
{
    Impossible = 0,
    Orange = 1,
    Yellow = 2,
    Green = 3,
    Grey = 4
};

// A unit ten levels below the bot is grey: it neither aggroes nor is it a fight the gather has to wait for.
inline bool IsGreyForBot(std::uint32_t botLevel, std::uint32_t unitLevel)
{
    return unitLevel + 10 <= botLevel;
}

struct GatherThreatFacts
{
    bool hostile = false;
    bool alive = true;
    bool inCombat = false;
    bool targetsBot = false;
    bool wouldAggro = false;
    bool elite = false;
    std::uint32_t unitLevel = 0;
    std::uint32_t botLevel = 0;
};

// Only a unit already on the bot, or one that would pull it, is a reason to leave a node: a fight
// between other units nearby (or a grey mob) does not block the gather. A low elite still hits hard.
inline bool IsGatherThreat(GatherThreatFacts const& f)
{
    if (!f.hostile || !f.alive)
        return false;
    if (!f.elite && IsGreyForBot(f.botLevel, f.unitLevel))
        return false;
    if (f.targetsBot)
        return true;
    return !f.inCombat && f.wouldAggro;
}

struct GatherNodeFacts
{
    bool exists = false;
    bool spawned = false;
    bool ready = false;
    std::uint32_t lockSkillId = 0;
    std::uint32_t reqSkill = 0;
    std::uint32_t botSkill = 0;
    bool hasSkill = false;
    std::uint32_t freeBagSlots = 0;
    bool hasRequiredTool = true;
    bool dangerNearby = false;
    float distanceYd = 0.0f;
    float maxDistanceYd = 150.0f;
    bool sameZone = true;
};

struct GatherDecision
{
    bool allow = false;
    char const* code = "ok";
    GatherDifficulty difficulty = GatherDifficulty::Impossible;
};

inline GatherDifficulty ClassifyGatherDifficulty(std::uint32_t botSkill, std::uint32_t reqSkill)
{
    if (botSkill < reqSkill)
        return GatherDifficulty::Impossible;
    std::uint32_t const delta = botSkill - reqSkill;
    if (delta < 25)
        return GatherDifficulty::Orange;
    if (delta < 50)
        return GatherDifficulty::Yellow;
    if (delta < 100)
        return GatherDifficulty::Green;
    return GatherDifficulty::Grey;
}

inline GatherDecision EvaluateGatherNode(GatherNodeFacts const& f)
{
    if (!f.exists || !f.spawned)
        return { false, "not-found", GatherDifficulty::Impossible };
    if (!f.ready)
        return { false, "looted", GatherDifficulty::Impossible };
    if (!f.sameZone)
        return { false, "zone", GatherDifficulty::Impossible };
    if (f.distanceYd > f.maxDistanceYd)
        return { false, "range", GatherDifficulty::Impossible };
    if (f.lockSkillId != 0 && !f.hasSkill)
        return { false, "no-prof", GatherDifficulty::Impossible };
    if (f.lockSkillId != 0 && f.botSkill < f.reqSkill)
        return { false, "skill", GatherDifficulty::Impossible };
    if (!f.hasRequiredTool)
        return { false, "tool", GatherDifficulty::Impossible };
    if (f.freeBagSlots == 0)
        return { false, "bags", GatherDifficulty::Impossible };
    if (f.dangerNearby)
        return { false, "danger", GatherDifficulty::Impossible };

    return { true, "ok", ClassifyGatherDifficulty(f.botSkill, f.reqSkill) };
}

struct GatherCandidateInput
{
    std::uint32_t id = 0;
    float distanceYd = 0.0f;
    GatherNodeFacts facts;
};

struct GatherSelectionResult
{
    bool found = false;
    std::uint32_t chosenId = 0;
    char const* skipCode = "not-found";
    std::uint32_t dangerChecksRun = 0;
};

template <typename DangerFn>
inline GatherSelectionResult SelectBestGatherNode(std::vector<GatherCandidateInput> const& candidates, DangerFn&& isDangerNearby)
{
    GatherSelectionResult res;
    float bestDist = 1e9f;
    float nearestAnyDist = 1e9f;
    for (GatherCandidateInput const& c : candidates)
    {
        GatherNodeFacts f = c.facts;
        f.dangerNearby = false;
        GatherDecision const dec = EvaluateGatherNode(f);
        if (dec.allow)
        {
            if (c.distanceYd < bestDist)
            {
                bestDist = c.distanceYd;
                res.found = true;
                res.chosenId = c.id;
                res.skipCode = "ok";
            }
        }
        else if (c.distanceYd < nearestAnyDist)
        {
            nearestAnyDist = c.distanceYd;
            res.skipCode = dec.code;
        }
    }
    if (res.found)
    {
        ++res.dangerChecksRun;
        if (isDangerNearby(res.chosenId))
        {
            res.found = false;
            res.chosenId = 0;
            res.skipCode = "danger";
        }
    }
    return res;
}

enum class GatherPhase : std::uint8_t
{
    Idle = 0,
    Walking = 1,
    Casting = 2,
    Looting = 3,
    Done = 4,
    Failed = 5
};

struct GatherErrandFacts
{
    GatherPhase phase = GatherPhase::Idle;
    bool inWorld = false;
    bool alive = false;
    bool inCombat = false;
    bool nodeExists = false;
    bool nodeReady = false;
    bool inInteractRange = false;
    bool isMoving = false;
    bool isCasting = false;
    bool lootAvailable = false;
    bool lootAttempted = false;
    std::uint32_t itemsGained = 0;
    // The core can store a node's loot straight into the bags without a loot window the errand sees,
    // so a bag rise since the cast started also proves the gather.
    std::uint32_t bagItemsGained = 0;
    std::uint32_t phaseElapsedMs = 0;
    // A refused cast is retried after the core's answer (moving, combat, out of range), not waited out.
    bool castRetryDue = false;
    bool castRetryPending = false;
    // The fight is not the errand's time: its own timers only run out of combat, the fight has its own bound.
    std::uint32_t combatElapsedMs = 0;
    std::uint32_t walkTimeoutMs = 20000;
    std::uint32_t castTimeoutMs = 10000;
    std::uint32_t lootTimeoutMs = 3000;
    std::uint32_t combatTimeoutMs = 30000;
};

enum class GatherErrandAction : std::uint8_t
{
    None = 0,
    MoveToNode = 1,
    CastGather = 2,
    Wait = 3,
    LootNode = 4,
    FinishOk = 5,
    FinishFail = 6
};

struct GatherErrandStep
{
    GatherPhase nextPhase = GatherPhase::Idle;
    GatherErrandAction action = GatherErrandAction::None;
    char const* stateLabel = "";
    char const* failCode = "";
};

inline GatherErrandStep StepGatherErrand(GatherErrandFacts const& f)
{
    if (!f.inWorld)
        return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:not-in-world", "not-in-world" };
    if (!f.alive)
        return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:dead", "dead" };

    // A node the bot already opened is looted before the tick looks at a fight: the window closes otherwise.
    if (f.phase == GatherPhase::Casting)
    {
        if (f.lootAvailable)
            return { GatherPhase::Looting, GatherErrandAction::LootNode, "pending:looting", "" };
        if (f.bagItemsGained > 0)
            return { GatherPhase::Done, GatherErrandAction::FinishOk, "ok", "" };
    }

    // Fight first, gather after: a mob that pulled the bot is not a reason to drop the node. The bot's
    // combat brain owns the fight; the errand waits it out and only gives up on a fight that never ends.
    if (f.inCombat)
    {
        if (f.combatElapsedMs >= f.combatTimeoutMs)
            return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:danger", "danger" };
        return { f.phase, GatherErrandAction::Wait, "pending:combat", "" };
    }

    switch (f.phase)
    {
        case GatherPhase::Walking:
            if (!f.nodeExists || !f.nodeReady)
                return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:node-gone", "node-gone" };
            if (f.inInteractRange)
                return { GatherPhase::Casting, GatherErrandAction::CastGather, "pending:casting", "" };
            if (f.phaseElapsedMs >= f.walkTimeoutMs)
                return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:timeout", "timeout" };
            return {
                GatherPhase::Walking,
                f.isMoving ? GatherErrandAction::Wait : GatherErrandAction::MoveToNode,
                "pending:walking",
                ""
            };

        case GatherPhase::Casting:
            if (!f.nodeExists)
                return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:node-gone", "node-gone" };
            if (f.phaseElapsedMs >= f.castTimeoutMs)
                return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:timeout", "timeout" };
            if (f.castRetryDue && f.nodeReady)
                return { GatherPhase::Casting, GatherErrandAction::CastGather, "pending:casting", "" };
            if (!f.isCasting && f.phaseElapsedMs >= 1500 && !f.castRetryPending)
                return {
                    GatherPhase::Failed,
                    GatherErrandAction::FinishFail,
                    f.nodeReady ? "fail:timeout" : "fail:node-gone",
                    f.nodeReady ? "timeout" : "node-gone"
                };
            return { GatherPhase::Casting, GatherErrandAction::Wait, "pending:casting", "" };

        case GatherPhase::Looting:
            if (f.itemsGained > 0 || f.bagItemsGained > 0)
                return { GatherPhase::Done, GatherErrandAction::FinishOk, "ok", "" };
            if (f.lootAttempted)
                return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:no-loot", "no-loot" };
            if (f.lootAvailable)
                return { GatherPhase::Looting, GatherErrandAction::LootNode, "pending:looting", "" };
            if (!f.nodeExists)
                return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:node-gone", "node-gone" };
            if (f.phaseElapsedMs >= f.lootTimeoutMs)
                return { GatherPhase::Failed, GatherErrandAction::FinishFail, "fail:timeout", "timeout" };
            return { GatherPhase::Looting, GatherErrandAction::Wait, "pending:looting", "" };

        default:
            return { f.phase, GatherErrandAction::None, "", "" };
    }
}

class GatherErrandRegistry
{
public:
    void SetActive(std::uint64_t botGuid, GatherPhase phase) { _phaseByBot[botGuid] = phase; }
    bool HasActive(std::uint64_t botGuid) const
    {
        auto it = _phaseByBot.find(botGuid);
        return it != _phaseByBot.end() && it->second != GatherPhase::Idle && it->second != GatherPhase::Done && it->second != GatherPhase::Failed;
    }
    void Clear(std::uint64_t botGuid) { _phaseByBot.erase(botGuid); }

private:
    std::unordered_map<std::uint64_t, GatherPhase> _phaseByBot;
};

// What the bags gained between two snapshots (entry -> count): the proof a gather worked when the core stored the loot itself
// before the errand could read the loot window. Returns the first entry that rose and the total rise.
struct BagGain
{
    std::uint32_t itemId = 0;
    std::uint32_t gained = 0;
};

inline BagGain BagGainSince(std::unordered_map<std::uint32_t, std::uint32_t> const& before,
    std::unordered_map<std::uint32_t, std::uint32_t> const& after)
{
    BagGain g;
    for (auto const& [entry, count] : after)
    {
        auto it = before.find(entry);
        std::uint32_t const was = it == before.end() ? 0 : it->second;
        if (count > was)
        {
            if (g.itemId == 0 || entry < g.itemId)
                g.itemId = entry;
            g.gained += count - was;
        }
    }
    return g;
}

} // namespace prof
} // namespace TortoiseBots
