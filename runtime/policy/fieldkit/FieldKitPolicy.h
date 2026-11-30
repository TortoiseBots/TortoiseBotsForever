#pragma once

// The companion field kit without the core: the per-class reagent table, the level potion ladder, First Aid
// bandages, the rogue/warrior thrown ladder, the class-consumable lines `.bot maintenance` stocks (weapon oils by
// class and spec, sharpening stones and weightstones, the rogue poisons), the named combat items (Thistle Tea, the
// Sapper Charge, Stoneshield and Free Action potions), the bounded stack targets and the hourly top-up interval.
// TortoiseBots restocks a hire from PlayerbotFactory::RestockCompanion and seeds the same kit in
// ProvisionSpellsAndGear; this is the Forever catalog both paths share, so the hire provisioner, the hourly hire
// sweep and `.bot maintenance` can never drift apart.
//
// Ids are server data verified against the ForeverCore effect DB2 (ItemSparse.db2: required level, stack size and
// inventory type) and, for the potion ladder, the Classic healing/mana potion families. The plan is pure: the caller
// supplies each item's maximum stack (ItemTemplate::GetMaxStackSize on the host, a table in the standalone test).
//
// Unit-tested standalone by tools/test_field_kit_policy.cpp.

#include <array>
#include <cstddef>
#include <cstdint>

#include "runtime/policy/combat/NamedCombatItems.h"

namespace TortoiseBots
{
namespace fieldkit
{

// Classic class ids (SharedDefines.h), kept as plain numbers so this header stays core-free.
inline constexpr std::uint8_t kClassWarrior = 1;
inline constexpr std::uint8_t kClassPaladin = 2;
inline constexpr std::uint8_t kClassHunter = 3;
inline constexpr std::uint8_t kClassRogue = 4;
inline constexpr std::uint8_t kClassPriest = 5;
inline constexpr std::uint8_t kClassShaman = 7;
inline constexpr std::uint8_t kClassMage = 8;
inline constexpr std::uint8_t kClassWarlock = 9;
inline constexpr std::uint8_t kClassDruid = 11;

// The same hourly cadence TortoiseBots gives a live hire (HireLifecycle: 3600000 ms).
inline constexpr std::uint64_t kRestockIntervalMs = 3600000;

// One class reagent: the item, the level it first matters at, how many stacks a fresh kit carries and a hard cap for
// items whose count the engine prunes (soul shards).
struct ReagentRow
{
    std::uint8_t classId;
    std::uint8_t minLevel;
    std::uint8_t maxLevel;   // 0 = no upper gate
    std::uint32_t itemId;
    std::uint32_t stackFactor;
    std::uint32_t cap;
};

// TortoiseBots' PlayerbotFactory::InitReagents table, every id present in ForeverCore's ItemSparse.db2.
inline constexpr ReagentRow kReagents[] = {
    { kClassMage, 12, 0, 17056, 2, 0 },     // Light Feather
    { kClassMage, 20, 0, 17031, 2, 0 },     // Rune of Teleportation
    { kClassMage, 36, 0, 17032, 2, 0 },     // Rune of Portals
    { kClassMage, 56, 0, 17020, 2, 0 },     // Arcane Powder
    // The seed families replace each other on level-up, as TortoiseBots' InitReagents list does: a level-60 druid
    // carries Ironwood Seed and Wild Thornroot, not one seed from every past bracket.
    { kClassDruid, 20, 29, 17034, 2, 0 },   // Maple Seed
    { kClassDruid, 30, 39, 17035, 2, 0 },   // Stranglethorn Seed
    { kClassDruid, 40, 49, 17036, 2, 0 },   // Ashwood Seed
    { kClassDruid, 50, 59, 17037, 2, 0 },   // Hornbeam Seed
    { kClassDruid, 50, 59, 17021, 2, 0 },   // Wild Berries
    { kClassDruid, 60, 0, 17038, 2, 0 },    // Ironwood Seed
    { kClassDruid, 60, 0, 17026, 2, 0 },    // Wild Thornroot
    { kClassPaladin, 30, 0, 17033, 3, 0 },  // Symbol of Divinity
    { kClassPaladin, 52, 0, 21177, 3, 0 },  // Symbol of Kings
    { kClassShaman, 23, 0, 17057, 1, 0 },   // Shiny Fish Scales
    { kClassShaman, 29, 0, 17058, 1, 0 },   // Fish Oil
    { kClassShaman, 30, 0, 17030, 1, 0 },   // Ankh
    { kClassWarlock, 10, 0, 6265, 2, 5 },   // Soul Shard (topped up to the keep band, never bulk-seeded)
    { kClassWarlock, 50, 0, 5565, 2, 0 },   // Infernal Stone
    { kClassPriest, 48, 59, 17028, 3, 0 },  // Holy Candle (a level-60 priest casts the higher rank)
    { kClassPriest, 60, 0, 17029, 3, 0 },   // Sacred Candle
    { kClassRogue, 22, 0, 5140, 1, 0 },     // Flash Powder
    { kClassRogue, 34, 0, 5530, 1, 0 },     // Blinding Powder
};

// A level-gated kit item, the classic ladder TortoiseBots' RandomItemMgr caches resolve at runtime.
struct LevelItem
{
    std::uint8_t minLevel;
    std::uint32_t itemId;
};

// Classic healing potions (item level 5, 13, 22, 31, 45, 55).
inline constexpr LevelItem kHealingPotions[] = {
    { 1, 118 },     // Minor Healing Potion
    { 3, 858 },     // Lesser Healing Potion
    { 12, 929 },    // Healing Potion
    { 21, 1710 },   // Greater Healing Potion
    { 35, 3928 },   // Superior Healing Potion
    { 45, 13446 },  // Major Healing Potion
};

// Classic mana potions (item level 15, 24, 32, 41, 51, 59).
inline constexpr LevelItem kManaPotions[] = {
    { 5, 2455 },    // Minor Mana Potion
    { 14, 3385 },   // Lesser Mana Potion
    { 22, 3827 },   // Mana Potion
    { 31, 6149 },   // Greater Mana Potion
    { 41, 13443 },  // Superior Mana Potion
    { 49, 13444 },  // Major Mana Potion
};

// TortoiseBots' First Aid ladder (PlayerbotFactory::InitBandages): skill threshold and the vendored cloth bandage.
struct BandageRow
{
    std::uint16_t minSkill;
    std::uint32_t itemId;
};

inline constexpr BandageRow kBandages[] = {
    { 225, 14530 },  // Heavy Runecloth Bandage
    { 200, 14529 },  // Runecloth Bandage
    { 175, 8545 },   // Heavy Mageweave Bandage
    { 150, 8544 },   // Mageweave Bandage
    { 125, 6451 },   // Heavy Silk Bandage
    { 100, 6450 },   // Silk Bandage
    { 75, 3531 },    // Heavy Wool Bandage
    { 50, 3530 },    // Wool Bandage
    { 20, 2581 },    // Heavy Linen Bandage
    { 0, 1251 },     // Linen Bandage
};

// TortoiseBots' InitThrown ladder, minus the ids ForeverCore's DB2 does not carry (3104, 3105, 3106). Thrown weapons
// are one durable item, never a stack.
inline constexpr LevelItem kThrown[] = {
    { 1, 2947 },     // Small Throwing Knife
    { 3, 2946 },     // Balanced Throwing Dagger
    { 11, 3135 },    // Sharp Throwing Axe
    { 22, 3108 },    // Heavy Throwing Dagger
    { 35, 15326 },   // Gleaming Throwing Axe
    { 60, 20814 },   // Master's Throwing Dagger
};

inline constexpr std::uint32_t kDarkRuneItemId = 20520;
inline constexpr std::uint8_t kDarkRuneMinLevel = 45;

// The last ladder row whose gate the level clears; 0 before the first rung.
template <std::size_t N>
inline std::uint32_t BestForLevel(LevelItem const (&ladder)[N], std::uint8_t level)
{
    std::uint32_t itemId = 0;
    for (LevelItem const& row : ladder)
        if (level >= row.minLevel)
            itemId = row.itemId;
    return itemId;
}

inline std::uint32_t HealingPotionForLevel(std::uint8_t level)
{
    return BestForLevel(kHealingPotions, level);
}

inline std::uint32_t ManaPotionForLevel(std::uint8_t level)
{
    return BestForLevel(kManaPotions, level);
}

inline std::uint32_t BandageForSkill(std::uint16_t firstAidSkill)
{
    for (BandageRow const& row : kBandages)
        if (firstAidSkill >= row.minSkill)
            return row.itemId;
    return 0;
}

// A hire is provisioned before it has trained First Aid (only pool bots take the automatic professions), so a zero
// skill falls back to the skill cap its level would allow: 5 per level, 300 at 60. A trained bot keeps its own tier.
inline std::uint16_t BandageSkillFor(std::uint8_t level, std::uint16_t firstAidSkill)
{
    if (firstAidSkill)
        return firstAidSkill;
    std::uint32_t const cap = std::uint32_t(level) * 5;
    return static_cast<std::uint16_t>(cap > 300 ? 300 : cap);
}

inline std::uint32_t BandageForCharacter(std::uint8_t level, std::uint16_t firstAidSkill)
{
    return BandageForSkill(BandageSkillFor(level, firstAidSkill));
}

inline std::uint32_t ThrownForLevel(std::uint8_t level)
{
    return BestForLevel(kThrown, level);
}

inline bool WantsThrown(std::uint8_t classId)
{
    return classId == kClassRogue || classId == kClassWarrior;
}

// The item cheat's thrown top-up: only a random-pool rogue or warrior is
// handed the level's weapon. An owned alt or a companion may carry a
// player-gifted thrown weapon that must not be replaced, so it gets none from
// the cheat.
inline bool ItemCheatSeedsThrown(std::uint8_t classId, bool randomPoolBot, bool hasItemCheat)
{
    return randomPoolBot && hasItemCheat && WantsThrown(classId);
}

// Weapon imbues and poisons: TB's AddConsumables lines, by class and (for a priest) by spec. Oils are one item per
// stack (two kept), stones and poisons are counted in items like TB's TopUpConsumableFamily. The gates are TB's own
// brackets and match the ids' required levels in ItemSparse.db2.
inline constexpr std::uint32_t kOilKeepCount = 2;
inline constexpr std::uint32_t kStoneKeepCount = 5;
inline constexpr std::uint32_t kPoisonKeepCount = 5;

inline constexpr LevelItem kWizardOils[] = {
    { 5, 20744 },    // Minor Wizard Oil
    { 30, 20746 },   // Lesser Wizard Oil
    { 40, 20750 },   // Wizard Oil
    { 45, 20749 },   // Brilliant Wizard Oil
};

inline constexpr LevelItem kManaOils[] = {
    { 20, 20745 },   // Minor Mana Oil
    { 40, 20747 },   // Lesser Mana Oil
    { 45, 20748 },   // Brilliant Mana Oil
};

inline constexpr LevelItem kSharpeningStones[] = {
    { 1, 2862 },     // Rough Sharpening Stone
    { 5, 2863 },     // Coarse Sharpening Stone
    { 15, 2871 },    // Heavy Sharpening Stone
    { 25, 7964 },    // Solid Sharpening Stone
    { 35, 12404 },   // Dense Sharpening Stone
};

inline constexpr LevelItem kWeightstones[] = {
    { 1, 3239 },     // Rough Weightstone
    { 5, 3240 },     // Coarse Weightstone
    { 15, 3241 },    // Heavy Weightstone
    { 25, 7965 },    // Solid Weightstone
    { 35, 12643 },   // Dense Weightstone
};

// The rogue's four lines, each rung the rank TB's bracket table names.
inline constexpr LevelItem kInstantPoisons[] = {
    { 20, 6947 },    // Instant Poison
    { 28, 6949 },    // Instant Poison II
    { 36, 6950 },    // Instant Poison III
    { 44, 8926 },    // Instant Poison IV
    { 52, 8927 },    // Instant Poison V
    { 60, 8928 },    // Instant Poison VI
};

inline constexpr LevelItem kDeadlyPoisons[] = {
    { 30, 2892 },    // Deadly Poison
    { 38, 2893 },    // Deadly Poison II
    { 46, 8984 },    // Deadly Poison III
    { 54, 8985 },    // Deadly Poison IV
    { 60, 20844 },   // Deadly Poison V
};

inline constexpr LevelItem kCripplingPoisons[] = {
    { 20, 3775 },    // Crippling Poison
    { 52, 3776 },    // Crippling Poison II
};

inline constexpr LevelItem kMindPoisons[] = {
    { 28, 5237 },    // Mind-numbing Poison
    { 38, 6951 },    // Mind-numbing Poison II
    { 52, 9186 },    // Mind-numbing Poison III
};

// The named combat items the class and battleground kits fire: a rogue's Thistle Tea, the engineer's Goblin Sapper
// Charge, the tanks' Greater Stoneshield Potion and the PvP Free Action Potion. TortoiseBots handed these out through
// the item cheat whenever a bot carried none; this build keeps the items real, so the field kit stocks a small bounded
// count at the gate each row itself asks for and the row still only fires when the bot holds one. The ids and gates are
// runtime/policy/combat/NamedCombatItems.h, the same catalog the action layer reads; stacks are ItemSparse.db2's (tea
// and sapper 10, the two potions 5). The rocket boots and the battleground banner are not supplied: the boots are only
// used by a carrier that owns a pair, and the banner row is not ported.
inline constexpr std::uint32_t kStoneshieldSupplyLevel = 60;   // tank specs at the cap (the potion itself needs 46)
inline constexpr std::uint32_t kCombatChargeKeepCount = 5;
inline constexpr std::uint32_t kCombatPotionKeepCount = 2;

// The reagent applies to this class and level. A row with an upper gate belongs to one bracket only (the druid seed
// families and the Holy Candle, which a level-60 priest no longer uses).
inline bool ReagentApplies(ReagentRow const& row, std::uint8_t classId, std::uint8_t level)
{
    if (row.classId != classId || level < row.minLevel)
        return false;
    return row.maxLevel == 0 || level <= row.maxLevel;
}

// Bounded targets, all measured against the item's real maximum stack.
inline std::uint32_t ReagentWant(std::uint32_t maxStack, ReagentRow const& row)
{
    std::uint32_t want = maxStack * row.stackFactor;
    if (row.cap != 0 && want > row.cap)
        want = row.cap;
    return want;
}

// A potion stack is kept full once it falls below half, as TortoiseBots' InitPotions does for hired companions.
inline std::uint32_t PotionWant(std::uint32_t maxStack)
{
    return maxStack;
}

inline std::uint32_t PotionThreshold(std::uint32_t maxStack)
{
    std::uint32_t const half = maxStack / 2;
    return half > 0 ? half : 1;
}

inline std::uint32_t BandageWant(std::uint32_t maxStack)
{
    std::uint32_t const half = maxStack / 2;
    return half > 0 ? half : 1;
}

inline std::uint32_t DarkRuneWant(std::uint32_t maxStack)
{
    std::uint32_t const half = maxStack / 2;
    return half > 0 ? half : 1;
}

enum class KitKind : std::uint8_t
{
    Reagent,
    HealingPotion,
    ManaPotion,
    Bandage,
    Thrown,
    DarkRune,
    ClassConsumable,
    CombatItem,
};

// One bounded top-up: grant up to `want`, and only while the held count is below `threshold`. A full kit and an hourly
// restock therefore run the same rule.
struct KitSlot
{
    KitKind kind;
    std::uint32_t itemId;
    std::uint32_t want;
    std::uint32_t threshold;
};

struct KitFacts
{
    std::uint8_t classId = 0;
    std::uint8_t level = 1;
    bool manaUser = false;
    std::uint16_t firstAidSkill = 0;
    std::uint16_t engineeringSkill = 0;
    bool tank = false;
    bool healer = false;
};

inline constexpr std::size_t kKitPlanSlots = 10;

struct KitPlan
{
    std::array<KitSlot, kKitPlanSlots> slots{};
    std::size_t count = 0;
};

namespace detail
{
template <typename Plan>
inline void AddSlot(Plan& plan, KitSlot slot)
{
    if (plan.count < plan.slots.size() && slot.itemId && slot.want)
        plan.slots[plan.count++] = slot;
}
} // namespace detail

// The field kit for one bot, in stock order: reagents, healing potion, mana potion, bandage, thrown, dark rune.
// `maxStack(itemId)` returns the item's maximum stack, 0 when the core does not know the item.
template <typename MaxStackFn>
inline KitPlan BuildKit(KitFacts const& facts, MaxStackFn&& maxStackOf)
{
    KitPlan plan;
    for (ReagentRow const& row : kReagents)
    {
        if (!ReagentApplies(row, facts.classId, facts.level))
            continue;
        std::uint32_t const maxStack = maxStackOf(row.itemId);
        if (!maxStack)
            continue;
        std::uint32_t const want = ReagentWant(maxStack, row);
        detail::AddSlot(plan, KitSlot{ KitKind::Reagent, row.itemId, want, want });
    }

    std::uint32_t const healing = HealingPotionForLevel(facts.level);
    if (std::uint32_t const maxStack = maxStackOf(healing))
        detail::AddSlot(plan, KitSlot{ KitKind::HealingPotion, healing, PotionWant(maxStack), PotionThreshold(maxStack) });

    if (facts.manaUser)
    {
        std::uint32_t const mana = ManaPotionForLevel(facts.level);
        if (std::uint32_t const maxStack = maxStackOf(mana))
            detail::AddSlot(plan, KitSlot{ KitKind::ManaPotion, mana, PotionWant(maxStack), PotionThreshold(maxStack) });
    }

    std::uint32_t const bandage = BandageForCharacter(facts.level, facts.firstAidSkill);
    if (std::uint32_t const maxStack = maxStackOf(bandage))
        detail::AddSlot(plan, KitSlot{ KitKind::Bandage, bandage, BandageWant(maxStack), BandageWant(maxStack) });

    if (WantsThrown(facts.classId))
    {
        std::uint32_t const thrown = ThrownForLevel(facts.level);
        if (maxStackOf(thrown))
            detail::AddSlot(plan, KitSlot{ KitKind::Thrown, thrown, 1, 1 });
    }

    if (facts.manaUser && facts.level >= kDarkRuneMinLevel)
        if (std::uint32_t const maxStack = maxStackOf(kDarkRuneItemId))
            detail::AddSlot(plan, KitSlot{ KitKind::DarkRune, kDarkRuneItemId, DarkRuneWant(maxStack), 1 });

    return plan;
}

// The class-consumable lines for one bot (TB's AddConsumables): wizard oil for mages, warlocks and shadow priests,
// mana oil for the other priests, sharpening stones and weightstones for warriors and paladins, and the rogue's four
// poison lines. A class with no line plans nothing. `maxStack(itemId)` prunes an id the core does not carry, as in
// BuildKit. `.bot maintenance` stocks this; a hire's field kit does not (TB seeded these for maintained bots only).
inline constexpr std::size_t kConsumablePlanSlots = 4;

struct ConsumablePlan
{
    std::array<KitSlot, kConsumablePlanSlots> slots{};
    std::size_t count = 0;
};

template <typename MaxStackFn>
inline ConsumablePlan BuildConsumables(std::uint8_t classId, std::uint8_t level, bool shadowPriest, MaxStackFn&& maxStackOf)
{
    ConsumablePlan plan;
    auto add = [&plan, &maxStackOf](std::uint32_t itemId, std::uint32_t want)
    {
        if (!itemId || !maxStackOf(itemId))
            return;
        detail::AddSlot(plan, KitSlot{ KitKind::ClassConsumable, itemId, want, want });
    };

    switch (classId)
    {
        case kClassMage:
        case kClassWarlock:
            add(BestForLevel(kWizardOils, level), kOilKeepCount);
            break;
        case kClassPriest:
            add(shadowPriest ? BestForLevel(kWizardOils, level) : BestForLevel(kManaOils, level), kOilKeepCount);
            break;
        case kClassPaladin:
        case kClassWarrior:
            add(BestForLevel(kSharpeningStones, level), kStoneKeepCount);
            add(BestForLevel(kWeightstones, level), kStoneKeepCount);
            break;
        case kClassRogue:
            add(BestForLevel(kInstantPoisons, level), kPoisonKeepCount);
            add(BestForLevel(kDeadlyPoisons, level), kPoisonKeepCount);
            add(BestForLevel(kCripplingPoisons, level), kPoisonKeepCount);
            add(BestForLevel(kMindPoisons, level), kPoisonKeepCount);
            break;
        default:
            break;
    }
    return plan;
}

// The named combat items for one bot, at the gate the row itself asks for: Thistle Tea to a level-60 rogue, the Sapper
// Charge to a non-healer engineer with Engineering 205, the Greater Stoneshield Potion to a tank spec at the cap, and
// the Free Action Potion to anyone past its required level. `maxStack(itemId)` prunes an id the core does not carry, as
// in BuildKit; the count is bounded well below a full stack.
inline constexpr std::size_t kCombatPlanSlots = 4;

struct CombatPlan
{
    std::array<KitSlot, kCombatPlanSlots> slots{};
    std::size_t count = 0;
};

template <typename MaxStackFn>
inline CombatPlan BuildCombatItems(KitFacts const& facts, MaxStackFn&& maxStackOf)
{
    CombatPlan plan;
    auto add = [&plan, &maxStackOf](std::uint32_t itemId, std::uint32_t keep)
    {
        std::uint32_t const maxStack = maxStackOf(itemId);
        if (!itemId || !maxStack)
            return;
        std::uint32_t const want = maxStack < keep ? maxStack : keep;
        detail::AddSlot(plan, KitSlot{ KitKind::CombatItem, itemId, want, want });
    };

    if (facts.classId == kClassRogue && facts.level >= combatitems::kThistleTeaMinLevel)
        add(combatitems::kThistleTeaItemId, kCombatChargeKeepCount);
    if (!facts.healer && facts.engineeringSkill >= combatitems::kGoblinSapperMinEngineering)
        add(combatitems::kGoblinSapperChargeItemId, kCombatChargeKeepCount);
    if (facts.tank && facts.level >= kStoneshieldSupplyLevel)
        add(combatitems::kStoneshieldPotionItemId, kCombatPotionKeepCount);
    if (facts.level >= combatitems::kFreeActionMinLevel)
        add(combatitems::kFreeActionPotionItemId, kCombatPotionKeepCount);
    return plan;
}

} // namespace fieldkit
} // namespace TortoiseBots
