// Mounts for bots. A free pool bot is granted riding 75 at level 40 and 150 at
// 60, and learns one mount spell from its own race's normal (40) or epic (60)
// mounts, idempotently per tier: on login when already at the gate, and on the
// level-up itself while AiPlayerbot.LevelUpMounts is on. Hires and an owner's
// alts are not granted, and with the switch off nothing is granted.
//
// The purchase errand stays the fallback: a bot of level 40+ with gold pays the
// riding trainer for Apprentice/Journeyman Riding and buys its own race's
// vendor mount (epic from 60), then uses the mount item. The money is the
// bot's own. A bot that already owns a tier mount needs nothing.
//
// The pure level/tier decisions live in TbMountShopPure.h. The world work here
// reuses tbhost::town's trainer and vendor paths (TbHostTown.h), so a purchase
// takes the same checks and logs as a player-driven one.
#pragma once

#include "host/TbMountShopPure.h"

#include "ObjectGuid.h"

#include <cstdint>
#include <string>

class Creature;
class Player;

namespace tbhost
{
namespace mountshop
{

enum class Step : uint8_t
{
    None = 0,
    TrainRiding = 1,   // pay the riding trainer
    BuyMount = 2,      // pay the mount vendor
    UseItem = 3        // use a tier mount item the bot already carries
};

char const* StepToken(Step step);

struct Plan
{
    Step step = Step::None;
    ObjectGuid npc;              // trainer or vendor; empty for UseItem
    uint32_t vendorSlot = 0;
    uint32_t itemId = 0;
    uint32_t cost = 0;           // discounted copper for this step
    std::string reason;          // why this step, or why there is none
};

// The login / level-up grant described above. Idempotent and safe on every
// login and every level change. Returns the number of writes made (the riding
// skill plus the mount spells learned). No-op below 40, for a bot that is not
// a free pool bot, and while AiPlayerbot.LevelUpMounts is off.
uint32_t SyncMounts(Player* bot, char const* why);

// What the bot still needs: none, riding, or a mount.
Need NeedOf(Player* bot);

// The bot wants a mount it does not own, and its purse covers (80% of) the cheapest own-race mount of its tier (the
// same floor FindPlan uses). The travel chooser reads it to decide whether a mount-vendor walk is worth starting.
bool NeedsAffordableMount(Player* bot);

// The next step and the nearest NPC that can serve it within rangeYd (same map,
// zone and phase). A bot already carrying an unused tier mount gets UseItem with
// no NPC. `reason` names a refusal token when step is None.
Plan FindPlan(Player* bot, float rangeYd);

// Carries out `plan`. Returns false and sets `refusal` (a token) when the core,
// the trainer or the vendor refused. `spentCopper` is what left the bot's purse.
bool ExecutePlan(Player* bot, Plan const& plan, uint32_t* spentCopper = nullptr, std::string* refusal = nullptr);

} // namespace mountshop
} // namespace tbhost
