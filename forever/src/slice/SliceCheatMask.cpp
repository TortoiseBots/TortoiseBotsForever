// The configured cheat words as BotCheatMask bits. The word list and bit order
// live in the core-free policy so tools/test_cheat_mask_policy.cpp checks them;
// the static asserts keep the policy's order equal to the enum the AI reads.
#include "playerbot/playerbot.h"
#include "playerbot/strategy/actions/CheatAction.h"
#include "runtime/policy/infra/CheatMaskPolicy.h"

#include <string>
#include <vector>

static_assert(uint32(TortoiseBots::cheatmask::kTaxi) == uint32(BotCheatMask::taxi), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kGold) == uint32(BotCheatMask::gold), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kHealth) == uint32(BotCheatMask::health), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kMana) == uint32(BotCheatMask::mana), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kPower) == uint32(BotCheatMask::power), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kItem) == uint32(BotCheatMask::item), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kCooldown) == uint32(BotCheatMask::cooldown), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kRepair) == uint32(BotCheatMask::repair), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kMovespeed) == uint32(BotCheatMask::movespeed), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kAttackSpeed) == uint32(BotCheatMask::attackspeed), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kBreath) == uint32(BotCheatMask::breath), "cheat word order");
static_assert(uint32(TortoiseBots::cheatmask::kQuest) == uint32(BotCheatMask::quest), "cheat word order");

BotCheatMask ai::CheatAction::GetCheatMask(std::string cheat)
{
    std::vector<std::string> unknown;
    uint32 const mask = TortoiseBots::cheatmask::ParseCheatMask(cheat, &unknown);
    for (std::string const& word : unknown)
        sLog.outError("TortoiseBots: AiPlayerbot.BotCheats/RndBotCheats: unknown cheat word '%s' ignored", word.c_str());
    return BotCheatMask(mask);
}
