// The shared field kit for hires and owned bots: class reagents, a healing potion, a mana potion for mana users, food
// and drink, First Aid bandages, one thrown weapon for rogues and warriors, the dark rune for mana users at 45+, and the
// named combat items (a rogue's Thistle Tea, an engineer's Sapper Charge, a tank's Stoneshield Potion, everyone's Free
// Action Potion). `.bot maintenance` also stocks the class-consumable lines (weapon oils by class and spec, sharpening
// stones and weightstones, the rogue poisons); a hire's kit does not. The catalog and the bounded targets are
// runtime/policy/fieldkit/FieldKitPolicy.h; this file is the world work. Used by the hire provisioner (a fresh
// companion arrives with the kit), the hourly hire sweep and `.bot maintenance`, so there is one top-up path, not three.
// TickTopUp gives the same combat items to a pool or free bot that no restock path reaches.
#pragma once

#include "runtime/policy/fieldkit/FieldKitPolicy.h"

#include <cstdint>
#include <string>

class Player;

namespace TortoiseBots
{
namespace fieldkit
{

struct Summary
{
    std::uint32_t itemsGranted = 0;
};

// Grants every missing slot of the plan (ration food and drink through the vendor ladder the automatic food service
// uses). Idempotent and bounded: a bot already at a slot's target is left alone.
Summary Stock(Player* bot);

// One step of the same plan, for `.bot maintenance`'s step order. Each returns the items granted.
std::uint32_t StockReagents(Player* bot);
std::uint32_t StockPotions(Player* bot);
std::uint32_t StockBandages(Player* bot);
std::uint32_t StockThrown(Player* bot);

// The class-consumable step (TB's AddConsumables): weapon oils for the casters by spec, sharpening stones and
// weightstones for warriors and paladins, the four rogue poison lines. Not part of a hire's kit.
std::uint32_t StockConsumables(Player* bot);

// The named combat items: a bounded count at the gate each row asks for (policy BuildCombatItems).
std::uint32_t StockCombatItems(Player* bot);

// The hourly top-up for a pool or free bot, which no restock path reaches: the combat items only, so a bot that never
// sees `.bot maintenance` or a hire sweep still carries the item its class kit fires. Inert for a bound or owned bot.
void TickTopUp(Player* bot);

// Food and drink live in the automatic food service (one ladder and one stale-tier clean-up).
std::uint32_t StockRations(Player* bot);

// The reply line for a hire restock or a maintenance pass.
std::string Describe(Summary const& summary);

} // namespace fieldkit
} // namespace TortoiseBots
