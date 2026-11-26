// The `.bot goto` rule without the core: whether the caller may travel to one of its own bots, which refusal comes first, and the
// player-facing words of each refusal. No core header; tested standalone by forever/tools/test_player_goto.cpp. The host half reads
// the live objects in forever/src/host/player/TbPlayerCmd.cpp (HandleGoto); the teleport itself is h4::TeleportBotNextTo, so its
// map, instance and entry rules stay the one copy `.tb tele` and `.bot summon` already use.
#pragma once

#include "host/player/TbPlayerAuthPure.h"

#include <cstdint>
#include <string>

namespace TortoiseBots
{
namespace player
{
enum class GotoRefusal
{
    None,
    NotABot,
    NotYours,
    InRun,
    Disabled,
    InCombat,
    Dead,
    InFlight,
    Teleporting,
    Battleground,
    OnCooldown,
    Poor,
};

// The facts the host reads once per command. `ownership` is `Decide(caller, facts, Tier::Owner)`, the same owner rule `.bot summon`
// uses (the caller's Battle.net account owns the bot, or a GM). `hiredByCaller` widens that to a hire whose durable record names
// the caller as its master: a hire character lives on a module hire account, so the account test alone would never see it as the
// hirer's.
struct GotoFacts
{
    Verdict ownership = Verdict::NotYours;
    bool hiredByCaller = false;
    bool enabled = false;                    // AiPlayerbot.PlayerGotoOwnBot
    bool inCombat = false;                   // the caller
    bool dead = false;                       // the caller
    bool inFlight = false;                   // the caller rides a taxi
    bool teleporting = false;                // the caller is being teleported
    bool playerInBattleground = false;       // the caller stands in a battleground
    bool botInBattleground = false;          // the bot stands in a battleground
    std::uint32_t cooldownLeftS = 0;         // AiPlayerbot.PlayerGotoOwnBotCooldown left for this caller, 0 = ready
    std::uint32_t costCopper = 0;            // AiPlayerbot.PlayerGotoOwnBotCostCopper, 0 = free
    std::uint64_t money = 0;                 // the caller's money
};

// The first reason not to go, in the order the player is told: who the bot is to the caller, the switch, the caller's own state,
// the battleground rule, then the wait and the fee. The bot's state (dead, in combat, on a taxi, teleporting) is not decided here:
// the shared teleport refuses it with its own codes.
inline GotoRefusal DecideGoto(GotoFacts const& facts)
{
    if (facts.ownership == Verdict::NotABot)
        return GotoRefusal::NotABot;
    if (facts.ownership == Verdict::InRun)
        return GotoRefusal::InRun;
    bool const yours = facts.ownership == Verdict::Allowed || facts.hiredByCaller;
    if (!yours)
        return GotoRefusal::NotYours;
    if (!facts.enabled)
        return GotoRefusal::Disabled;
    if (facts.inCombat)
        return GotoRefusal::InCombat;
    if (facts.dead)
        return GotoRefusal::Dead;
    if (facts.inFlight)
        return GotoRefusal::InFlight;
    if (facts.teleporting)
        return GotoRefusal::Teleporting;
    if (facts.playerInBattleground || facts.botInBattleground)
        return GotoRefusal::Battleground;
    if (facts.cooldownLeftS != 0)
        return GotoRefusal::OnCooldown;
    if (facts.costCopper != 0 && facts.money < facts.costCopper)
        return GotoRefusal::Poor;
    return GotoRefusal::None;
}

inline char const* CodeOf(GotoRefusal refusal)
{
    switch (refusal)
    {
        case GotoRefusal::None:         return "";
        case GotoRefusal::NotABot:      return "not-a-bot";
        case GotoRefusal::NotYours:     return "not-yours";
        case GotoRefusal::InRun:        return "in-run";
        case GotoRefusal::Disabled:     return "disabled";
        case GotoRefusal::InCombat:     return "in-combat";
        case GotoRefusal::Dead:         return "dead";
        case GotoRefusal::InFlight:     return "in-flight";
        case GotoRefusal::Teleporting:  return "teleporting";
        case GotoRefusal::Battleground: return "battleground";
        case GotoRefusal::OnCooldown:   return "on-cooldown";
        case GotoRefusal::Poor:         return "poor";
    }
    return "";
}

inline std::string CopperText(std::uint64_t copper)
{
    return std::to_string(copper / 10000) + "g " + std::to_string((copper % 10000) / 100) + "s " +
           std::to_string(copper % 100) + "c";
}

inline std::string TextOf(GotoRefusal refusal, GotoFacts const& facts)
{
    switch (refusal)
    {
        case GotoRefusal::None:         return "";
        case GotoRefusal::NotABot:      return "that character is not a bot";
        case GotoRefusal::NotYours:     return "you can only go to your own bots";
        case GotoRefusal::InRun:        return "that bot is in a dungeon run; pause or stop the run first";
        case GotoRefusal::Disabled:     return "going to your own bots is off (AiPlayerbot.PlayerGotoOwnBot = 0)";
        case GotoRefusal::InCombat:     return "you are in combat; go when the fight ends";
        case GotoRefusal::Dead:         return "you must be alive to go to a bot";
        case GotoRefusal::InFlight:     return "you ride a taxi; go when you land";
        case GotoRefusal::Teleporting:  return "you are being teleported; go when you land";
        case GotoRefusal::Battleground: return "you cannot go to a bot in a battleground, or go from one";
        case GotoRefusal::OnCooldown:   return "you went to a bot moments ago; try again in " + std::to_string(facts.cooldownLeftS) + " s";
        case GotoRefusal::Poor:         return "you need " + CopperText(facts.costCopper) + " for the trip";
    }
    return "";
}
}
}
