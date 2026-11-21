#pragma once

// BG1 (BATTLEGROUNDS-SPEC.md, decision D4/D5): who may be queued for a battleground, and who must be taken out of a queue again.
// Pure and core-free: the host (forever/src/host/bg/TbBgQueue.cpp) turns the bot manager, the Player and the battleground
// manager into BgQueueFacts, and this header answers with one refusal code or None. The refusal names are what the log and the
// `bg queue` event carry (`why=`), so a refused bot says why instead of silently not queueing.
//
// The eligibility list is D4's, in the spec's order: online, alive, not in a battleground or queue already, not in LFG or a
// `.tb run`, no Deserter aura, in a bracket of that map, a free pool bot (a bound bot joins only through its human's group), not
// in combat, and the D9 caps not reached.

#include <cstdint>

namespace TortoiseBots
{
namespace bg
{

enum class BgRefusal : std::uint8_t
{
    None = 0,
    NotPool,        // not logged in by the pool scheduler
    Bound,          // has a master: only its human's group join takes it in
    Dead,
    InBattleground,
    InQueue,
    InLfg,
    InRun,
    Deserter,
    OutOfBracket,
    InCombat,
    MaxInstances,   // Bg.MaxInstancesWithBots reached by the instances already holding bots
    MaxBots,        // Bg.MaxBots reached by the bots already inside
};

inline char const* BgRefusalName(BgRefusal refusal)
{
    switch (refusal)
    {
        case BgRefusal::None: return "ok";
        case BgRefusal::NotPool: return "not-pool";
        case BgRefusal::Bound: return "bound";
        case BgRefusal::Dead: return "dead";
        case BgRefusal::InBattleground: return "in-battleground";
        case BgRefusal::InQueue: return "in-queue";
        case BgRefusal::InLfg: return "in-lfg";
        case BgRefusal::InRun: return "in-run";
        case BgRefusal::Deserter: return "deserter";
        case BgRefusal::OutOfBracket: return "out-of-bracket";
        case BgRefusal::InCombat: return "in-combat";
        case BgRefusal::MaxInstances: return "max-instances";
        case BgRefusal::MaxBots: return "max-bots";
    }
    return "unknown";
}

// The two D9 caps (config: Bg.MaxInstancesWithBots, Bg.MaxBots).
struct BgQueueCaps
{
    std::uint32_t instancesWithBots = 0;
    std::uint32_t maxInstances = 2;
    std::uint32_t botsInBattlegrounds = 0;
    std::uint32_t maxBots = 50;
};

struct BgQueueFacts
{
    bool pool = false;          // BotMgr::IsPoolBot
    bool free = false;          // BotMgr::IsFreeBot (no master)
    bool alive = true;
    bool inBattleground = false;
    bool inQueue = false;
    bool inLfg = false;
    bool inRun = false;
    bool deserter = false;
    bool inBracket = false;     // the map has a bracket row for the bot's level
    bool inCombat = false;
    BgQueueCaps caps;
};

// The first fact that refuses, in the spec's order. A free pool bot in the world with no other claim is None.
inline BgRefusal BgQueueRefusalOf(BgQueueFacts const& facts)
{
    if (!facts.pool)
        return BgRefusal::NotPool;
    if (!facts.free)
        return BgRefusal::Bound;
    if (!facts.alive)
        return BgRefusal::Dead;
    if (facts.inBattleground)
        return BgRefusal::InBattleground;
    if (facts.inQueue)
        return BgRefusal::InQueue;
    if (facts.inLfg)
        return BgRefusal::InLfg;
    if (facts.inRun)
        return BgRefusal::InRun;
    if (facts.deserter)
        return BgRefusal::Deserter;
    if (!facts.inBracket)
        return BgRefusal::OutOfBracket;
    if (facts.inCombat)
        return BgRefusal::InCombat;
    if (facts.caps.instancesWithBots >= facts.caps.maxInstances)
        return BgRefusal::MaxInstances;
    if (facts.caps.botsInBattlegrounds >= facts.caps.maxBots)
        return BgRefusal::MaxBots;
    return BgRefusal::None;
}

inline bool BgQueueEligible(BgQueueFacts const& facts)
{
    return BgQueueRefusalOf(facts) == BgRefusal::None;
}

// D5: a bot that became ineligible while it waited (it got a master, or a run took it) leaves the queue at the next check.
// Being dead outside is not a reason to leave a queue the core accepted: the bot is revived before the match starts.
inline bool BgMustLeaveQueue(BgQueueFacts const& facts)
{
    return !facts.free || facts.inRun || facts.inBattleground || !facts.pool;
}

} // namespace bg
} // namespace TortoiseBots
