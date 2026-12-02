// Eligibility and chance policy of the bot-only green/blue drop boost (AiPlayerbot.BotLootRateUncommon /
// BotLootRateRare). Pure: no core type, so tools/test_loot_boost_policy.cpp covers the rules without a build.
//
// The host loot path (host/TbLootBoost.h) rolls the creature's own table this many extra times and keeps only
// uncommon/rare items, so a rate above 1 means the same multiplier whatever the server's Rate.Drop.Item.* is:
// the core's own roll already applies that rate, and the extra chance is (rate - 1) times the same roll.
#pragma once

#include <cstdint>

#include "../../../runtime/PoolBotIdentityPolicy.h"

namespace tbhost
{
namespace lootboost
{
// Item quality ids of the two boosted drops (ITEM_QUALITY_UNCOMMON / ITEM_QUALITY_RARE).
constexpr uint32_t kUncommonQuality = 2;
constexpr uint32_t kRareQuality = 3;

// A config typo must not make every kill roll the table hundreds of times; the shipped keys are 1.0 (off).
constexpr uint32_t kMaxWholeExtraRolls = 10;

struct Settings
{
    float uncommonRate = 1.0f;
    float rareRate = 1.0f;
};

inline bool AnyBoost(Settings const& settings)
{
    return settings.uncommonRate > 1.0f || settings.rareRate > 1.0f;
}

// Only a masterless pool bot's own personal kill: a real player, a hire and an owned alt keep the server rates,
// and a corpse the core rolled for a group (the round-robin owner is set) is the group's, not the bot's.
inline bool Eligible(TortoiseBots::BotIdentityFlags const& bot, bool personalLoot, bool groupRoll,
    bool creatureAlive, uint32_t lootId, Settings const& settings)
{
    return TortoiseBots::MasterlessPoolBot(bot) && personalLoot && !groupRoll && !creatureAlive &&
        lootId != 0 && AnyBoost(settings);
}

// Expected extra drops = (rate - 1) normal rolls: `whole` full rolls of the table plus one more kept with
// probability `fraction` per item.
struct ExtraRolls
{
    uint32_t whole = 0;
    float fraction = 0.0f;
};

inline ExtraRolls RollsFor(float rate)
{
    if (!(rate > 1.0f))
        return ExtraRolls();

    float extra = rate - 1.0f;
    if (extra > float(kMaxWholeExtraRolls))
        extra = float(kMaxWholeExtraRolls);

    ExtraRolls rolls;
    rolls.whole = uint32_t(extra);
    rolls.fraction = extra - float(rolls.whole);
    return rolls;
}

// Quest-only drops (needs_quest), quest starters and quest-class items belong to the quest system. An item the bot
// already holds at its unique limit would only be an unlootable slot.
inline bool ItemEligible(uint32_t quality, bool questClass, bool startsQuest, bool needsQuest,
    uint32_t maxCount, uint32_t heldCount)
{
    if (quality != kUncommonQuality && quality != kRareQuality)
        return false;
    if (questClass || startsQuest || needsQuest)
        return false;
    if (maxCount > 0 && heldCount >= maxCount)
        return false;
    return true;
}
}
}
