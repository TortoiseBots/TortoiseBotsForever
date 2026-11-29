#pragma once

// The named combat items TortoiseBots' class and battleground kits fire, as plain numbers with no core include so both
// the action layer (ai/playerbot/policy/combat/NamedCombatItemPolicy.h) and the field kit that stocks them
// (runtime/policy/fieldkit/FieldKitPolicy.h) read one catalog: the item, its on-use spell and the aura it leaves, the
// gates the row itself asks for, and the battleground banner creature entries the own-banner scan looks for. Ids are
// server data checked against ForeverCore's ItemSparse.db2 / ItemEffect.db2.

#include <cstdint>

namespace TortoiseBots
{
namespace combatitems
{

inline constexpr std::uint32_t kThistleTeaItemId = 7676;
inline constexpr std::uint32_t kGoblinSapperChargeItemId = 10646;
inline constexpr std::uint32_t kStoneshieldPotionItemId = 13455;   // Greater Stoneshield Potion
inline constexpr std::uint32_t kFreeActionPotionItemId = 5634;
inline constexpr std::uint32_t kGoblinRocketBootsItemId = 7189;
inline constexpr std::uint32_t kAllianceBattleStandardItemId = 18606;
inline constexpr std::uint32_t kHordeBattleStandardItemId = 18607;

// The buff each potion leaves behind (a second drink would only throw the potion away) and the boots' speed increase;
// the boots' item effect carries a 5 min cooldown.
inline constexpr std::uint32_t kStoneshieldAuraSpellId = 17540;
inline constexpr std::uint32_t kFreeActionAuraSpellId = 6615;
inline constexpr std::uint32_t kGoblinRocketBootsSpellId = 8892;

// The banner each side plants. A banner of the bot's own team already standing near makes the item a waste.
inline constexpr std::uint32_t kAllianceBannerNpcEntry = 14465;
inline constexpr std::uint32_t kHordeBannerNpcEntry = 14466;

// Gates the row asks for, and the field kit stocks by: Thistle Tea is a rogue's at the cap, the Sapper Charge needs
// Engineering 205, and the potions' own required levels are 46 and 20 (ItemSparse.db2).
inline constexpr std::uint32_t kThistleTeaMinLevel = 60;
inline constexpr std::uint32_t kGoblinSapperMinEngineering = 205;
inline constexpr std::uint32_t kStoneshieldMinLevel = 46;
inline constexpr std::uint32_t kFreeActionMinLevel = 20;

} // namespace combatitems
} // namespace TortoiseBots
