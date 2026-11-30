// The shared field kit for hires and owned bots: class reagents, a healing potion, a mana potion for mana users, food
// and drink, First Aid bandages, one thrown weapon for rogues and warriors, and the dark rune for mana users at 45+.
// `.bot maintenance` also stocks the class-consumable lines (weapon oils by class and spec, sharpening stones and
// weightstones, the rogue poisons); a hire's kit does not. The catalog and the bounded targets are
// runtime/policy/fieldkit/FieldKitPolicy.h; this file is the world work. Used by the hire provisioner (a fresh
// companion arrives with the kit), the hourly hire sweep and `.bot maintenance`, so there is one top-up path, not three.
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

// Food and drink live in the automatic food service (one ladder and one stale-tier clean-up).
std::uint32_t StockRations(Player* bot);

// The reply line for a hire restock or a maintenance pass.
std::string Describe(Summary const& summary);

} // namespace fieldkit
} // namespace TortoiseBots
