#pragma once

// When the pool's strategy rotation must leave a bot's kit alone. The pool scheduler re-applies the
// RandomBot* lists every Min..MaxRandomBotChangeStrategyTime seconds (PlayerbotAIConfig); two situations
// keep the kit the group built instead:
//
//  - the bot is in a group with a real player's character, online or not. That party is the player's
//    and the dungeon finder's fill, not the pool's; the slot keeps the guid while the player is
//    offline, so an offline member's character account decides, and an account the module owns as bot
//    infrastructure does not count.
//  - the bot carries a forced role while grouped (dungeon-find fill, `.tb role`, the hire provisioner, a
//    shaman tank). PlayerbotAI::ResetStrategies applies it and stays the standing order until the bot
//    leaves the group.
//
// A solo bot, and a grouped bot with no forced role in an all-bot party, take the list as before.
//
// The rotation also needs an interval, and MinRandomBotChangeStrategyTime = 0 must switch it off: both
// are decided here, so the host only reads the clock and calls the engine.
//
// Pure policy: no core or engine headers; unit-tested standalone
// (tools/test_strategy_reapply_policy.cpp).

#include <cstdint>

namespace TortoiseBots
{

struct StrategyReapplyInputs
{
    std::uint8_t forcedRole = 0;          // PlayerbotAI::GetForcedRole()/the stored role; 0 = none
    bool inGroup = false;                 // the bot's Player::GetGroup() is set
    bool groupHasRealPlayer = false;      // a real player's character is in that group (implies inGroup)
};

// True when the timed rotation must skip this bot: it stands in a player's party, or it holds a
// forced role that its group still honours.
inline bool StrategyReapplyHoldsKit(StrategyReapplyInputs const& in)
{
    return in.groupHasRealPlayer || (in.forcedRole != 0 && in.inGroup);
}

// One group member slot as the group list and the character cache can describe it. `self` is the bot
// whose rotation is in question.
struct StrategyReapplyMember
{
    bool self = false;
    bool online = false;     // a live Player object resolved for the slot
    bool hasClient = false;  // online only: the session has a network transport (a headless bot does not)
    bool hasAccount = false; // offline only: the character cache knows the account
    bool botAccount = false; // offline only: the module owns that account as bot infrastructure
};

// True when the member is a real player's character. An online character is judged by its transport; an
// offline one has no session to ask, so its account decides: an account the module does not own belongs
// to a human. A slot the character cache cannot resolve is not counted, since its account is unknown.
inline bool StrategyReapplyMemberIsRealPlayer(StrategyReapplyMember const& m)
{
    if (m.self)
        return false;
    if (m.online)
        return m.hasClient;
    return m.hasAccount && !m.botAccount;
}

// The rotation's interval in seconds: a roll in [minSeconds, maxSeconds]. 0 = the rotation is off
// (MinRandomBotChangeStrategyTime = 0). A max below min means "min only", as in TB.
inline std::uint32_t StrategyReapplyIntervalSeconds(std::uint32_t minSeconds, std::uint32_t maxSeconds, std::uint32_t roll)
{
    if (minSeconds == 0)
        return 0;
    if (maxSeconds <= minSeconds)
        return minSeconds;
    std::uint64_t const span = std::uint64_t(maxSeconds) - minSeconds;
    return std::uint32_t(minSeconds + roll % (span + 1));
}

} // namespace TortoiseBots
