#pragma once

#include <cstdint>

// Which bot a host bot is, for the engine's pool-membership question (`RandomBotFacade::IsRandomBot`,
// `BotManager::IsRandomBot`). The legacy engine treats a pool bot specially: it triages its quest log, hands finished
// quests in at one instead of five, buys a vendor weapon upgrade, refuses grey and war-effort quests, and earns
// `AiPlayerbot.XPRate` times a kill's experience. A hire, an owner's alt, a console `.tb login` and a free bot that is
// not the pool's keep the normal rules.
//
// Pure functions, unit-tested in tools/test_pool_bot_identity_policy.cpp. The host fills the flags from its own table
// (forever/src/TbBotMgr.h: IsBot, IsPoolBot, IsOwnedBot, IsFreeBot, MasterOf) and the hire ledger.

namespace TortoiseBots
{
struct BotIdentityFlags
{
    bool bot = false;        // a BotMgr entry: a character this module runs
    bool pool = false;       // logged in by the pool scheduler (BotMgr::IsPoolBot)
    bool owned = false;      // an owner's alt, `.bot add` (BotMgr::IsOwnedBot)
    bool free = false;       // free mode, no master (BotMgr::IsFreeBot)
    bool master = false;     // a master binding (BotMgr::MasterOf is not empty)
    bool hired = false;      // a hired companion (HireLifecycle::IsHired)
};

// The engine's answer to "is this a random bot": a host bot the pool scheduler logged in. A hire cannot carry the flag
// (its login is not the pool's), and neither can an owned alt or a free bot the pool did not start.
inline bool EngineAnswersPoolBot(BotIdentityFlags const& flags)
{
    return flags.bot && flags.pool;
}

// A free, masterless pool bot, never a hire or an alt (also when the alt plays on its own): the identity the
// opt-in pool-bot economy settings apply to (AiPlayerbot.XPRate, BotLootRateUncommon/BotLootRateRare).
inline bool MasterlessPoolBot(BotIdentityFlags const& flags)
{
    return EngineAnswersPoolBot(flags) && flags.free && !flags.owned && !flags.master && !flags.hired;
}

// Whether a kill's experience takes `AiPlayerbot.XPRate`: a masterless pool bot, and nothing at the default of 1.0.
// The legacy action adds `xpgain * (XPRate - 1)` to the kill's amount.
inline bool PoolXpMultiplierApplies(BotIdentityFlags const& flags, float rate)
{
    return MasterlessPoolBot(flags) && rate > 1.0f;
}

// The amount after the multiplier, with the legacy action's integer truncation. Rate 1 or below changes nothing.
inline std::uint32_t BoostedKillXp(std::uint32_t amount, float rate)
{
    if (rate <= 1.0f)
        return amount;
    double const total = double(amount) * double(rate);
    return total >= double(UINT32_MAX) ? UINT32_MAX : std::uint32_t(total);
}
}
