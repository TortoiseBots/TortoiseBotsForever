#pragma once

// Pool-bag policy: the four bag slots of a pool bot (and a hired companion).
//
// The owner's contract: every pool bot has all four bag slots filled, sixteen
// slots per plain bag as the baseline; a hunter's one ammo slot holds the
// quiver or ammo pouch that matches its ranged weapon; plain bags and ammo
// bags are upgraded as the bot's level unlocks a better one. The host half
// (forever/src/host/TbPoolBags.cpp) builds the candidate lists once from the
// loaded item store and applies this policy; this file is core-free so
// tools/test_pool_bag_policy.cpp exercises it directly.
//
// Plain-bag ladder: 16 slots from level 1, 18 from 40, 20 from 60. The cap is
// the largest bag this ladder grants (Forever's 20-slot Bottomless Bag); the
// oversized novelty rows in the hotfix store are not general bags and are
// ignored.

#include <cstdint>
#include <vector>

namespace TortoiseBots
{
namespace poolbags
{

inline constexpr std::uint32_t kBagSlotCount = 4;
inline constexpr std::uint32_t kPlainBagBaselineSlots = 16;
inline constexpr std::uint32_t kPlainBagTierTwoLevel = 40;
inline constexpr std::uint32_t kPlainBagTierTwoSlots = 18;
inline constexpr std::uint32_t kPlainBagTierThreeLevel = 60;
inline constexpr std::uint32_t kPlainBagTierThreeSlots = 20;
inline constexpr std::uint32_t kMaxBagSlots = 20;

// SharedDefines.h item subclasses, repeated here so the policy stays free of
// core headers. TbPoolBags.cpp static_asserts each one against the core enum.
inline constexpr std::uint32_t kWeaponSubclassBow = 2;
inline constexpr std::uint32_t kWeaponSubclassGun = 3;
inline constexpr std::uint32_t kWeaponSubclassCrossbow = 18;
inline constexpr std::uint32_t kProjectileSubclassArrow = 2;
inline constexpr std::uint32_t kProjectileSubclassBullet = 3;
inline constexpr std::uint32_t kQuiverSubclass = 2;
inline constexpr std::uint32_t kAmmoPouchSubclass = 3;

enum class AmmoBagKind : std::uint8_t
{
    None = 0,
    Quiver,
    Pouch
};

struct Candidate
{
    std::uint32_t itemId = 0;
    std::uint32_t slots = 0;
    std::uint32_t requiredLevel = 0;
    std::uint32_t itemLevel = 0;
    std::uint32_t quality = 0;
    std::uint8_t subClass = 0;
};

// The plain-bag tier the bot's level has unlocked.
inline std::uint32_t PlainBagTargetSlots(std::uint32_t level)
{
    if (level >= kPlainBagTierThreeLevel)
        return kPlainBagTierThreeSlots;
    if (level >= kPlainBagTierTwoLevel)
        return kPlainBagTierTwoSlots;
    return kPlainBagBaselineSlots;
}

inline std::uint32_t AmmoBagSubclass(AmmoBagKind kind)
{
    if (kind == AmmoBagKind::Quiver)
        return kQuiverSubclass;
    if (kind == AmmoBagKind::Pouch)
        return kAmmoPouchSubclass;
    return 0;
}

// The equipped ranged weapon decides the family; the loaded ammo is the
// fallback only while no suitable weapon is worn (a fresh hunter between a
// weapon swap). Thrown weapons and other ranged types use no ammo bag.
inline AmmoBagKind WantedAmmoBagKind(bool hasRangedWeapon, std::uint32_t weaponSubClass,
    bool hasAmmo, std::uint32_t ammoSubClass)
{
    if (hasRangedWeapon)
    {
        if (weaponSubClass == kWeaponSubclassBow || weaponSubClass == kWeaponSubclassCrossbow)
            return AmmoBagKind::Quiver;
        if (weaponSubClass == kWeaponSubclassGun)
            return AmmoBagKind::Pouch;
        return AmmoBagKind::None;
    }
    if (hasAmmo)
    {
        if (ammoSubClass == kProjectileSubclassArrow)
            return AmmoBagKind::Quiver;
        if (ammoSubClass == kProjectileSubclassBullet)
            return AmmoBagKind::Pouch;
    }
    return AmmoBagKind::None;
}

inline bool PlainCandidateBetter(Candidate const& candidate, Candidate const& best)
{
    if (candidate.slots != best.slots)
        return candidate.slots < best.slots; // closest to the tier, never a jump past it
    if (candidate.itemLevel != best.itemLevel)
        return candidate.itemLevel > best.itemLevel;
    if (candidate.quality != best.quality)
        return candidate.quality > best.quality;
    return candidate.itemId < best.itemId;
}

// The best plain bag the level can use, or null. Candidates above the tier
// are ignored unless the tier itself has no candidate, in which case the
// smallest larger bag is the upgrade.
inline Candidate const* PickPlainBag(std::uint32_t level, std::vector<Candidate> const& candidates)
{
    std::uint32_t const target = PlainBagTargetSlots(level);
    Candidate const* best = nullptr;
    for (Candidate const& candidate : candidates)
    {
        if (!candidate.itemId || candidate.slots < target || candidate.slots > kMaxBagSlots)
            continue;
        if (candidate.requiredLevel > level)
            continue;
        if (!best || PlainCandidateBetter(candidate, *best))
            best = &candidate;
    }
    return best;
}

// The best ammo bag of `kind` the level can use: most slots, then the highest
// item level (the haste effect ranks that way), then quality.
inline Candidate const* PickAmmoBag(std::uint32_t level, AmmoBagKind kind,
    std::vector<Candidate> const& candidates)
{
    std::uint32_t const subclass = AmmoBagSubclass(kind);
    if (!subclass)
        return nullptr;

    Candidate const* best = nullptr;
    for (Candidate const& candidate : candidates)
    {
        if (!candidate.itemId || candidate.subClass != subclass || candidate.slots > kMaxBagSlots)
            continue;
        if (candidate.requiredLevel > level)
            continue;
        if (!best || candidate.slots > best->slots ||
            (candidate.slots == best->slots && candidate.itemLevel > best->itemLevel) ||
            (candidate.slots == best->slots && candidate.itemLevel == best->itemLevel &&
                candidate.quality > best->quality) ||
            (candidate.slots == best->slots && candidate.itemLevel == best->itemLevel &&
                candidate.quality == best->quality && candidate.itemId < best->itemId))
            best = &candidate;
    }
    return best;
}

inline bool PlainBagNeedsUpgrade(std::uint32_t currentSlots, std::uint32_t targetSlots)
{
    return currentSlots < targetSlots;
}

// A worn ammo bag is replaced when its family no longer matches the weapon,
// or when the candidate is larger / higher item level / higher quality.
inline bool AmmoBagIsUpgrade(std::uint32_t currentSubClass, std::uint32_t currentSlots,
    std::uint32_t currentItemLevel, std::uint32_t currentQuality, Candidate const& candidate)
{
    if (currentSubClass != candidate.subClass)
        return true;
    if (candidate.slots != currentSlots)
        return candidate.slots > currentSlots;
    if (candidate.itemLevel != currentItemLevel)
        return candidate.itemLevel > currentItemLevel;
    return candidate.quality > currentQuality;
}

} // namespace poolbags
} // namespace TortoiseBots
