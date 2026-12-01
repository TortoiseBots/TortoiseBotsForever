#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "runtime/AutoToolsKitPolicy.h"

// Pure decision rules for Blackwing Lair (map 469): the ranged spacing and cone
// escape the shared row engine cannot express, the suppression-room sapper gate,
// Chromaggus' hourglass sand and Nefarian's wild-magic answer and class-call
// order. No core includes, so the rules are testable in
// tools/test_blackwing_lair_policy.cpp.
//
// Ids: ForeverCore's own data. Creature entries are the world DB
// creature_template rows the classic scripts spawn; spell ids are the
// classic scripts' constants with a client DB2 row (Spell.db2 1.60.1 build
// 70399); the suppression device is gameobject_template 179784 (type 6, trap)
// and the sand is item 19183 ("Hourglass Sand", ItemSparse.db2).

namespace ai
{
    constexpr std::uint32_t kBwlMapId = TortoiseBots::BWL_MAP_ID;

    constexpr std::uint32_t kRazorgoreEntry = 12435;
    constexpr std::uint32_t kVaelastraszEntry = 13020;
    constexpr std::uint32_t kBroodlordEntry = 12017;
    constexpr std::uint32_t kChromaggusEntry = 14020;
    constexpr std::uint32_t kNefarianEntry = 11583;

    // Razorgore: the orb's Possess marks the controlled phase, when the raid holds.
    constexpr std::uint32_t kRazorgorePossessSpellId = 19832;
    // Vaelastrasz: the aura the shared flee_on_aura row sends the carrier out with.
    constexpr std::uint32_t kBurningAdrenalineSpellId = 23620;
    // Chromaggus: Brood Affliction: Bronze, answered with Hourglass Sand item 19183.
    constexpr std::uint32_t kBronzeAfflictionSpellId = TortoiseBots::BRONZE_AFFLICTION_SPELL_ID;
    constexpr std::uint32_t kHourglassSandItemId = TortoiseBots::HOURGLASS_SAND_ITEM_ID;
    // Nefarian: Wild Magic on a mage is answered with Ice Block.
    constexpr std::uint32_t kWildMagicSpellId = 23410;
    // Rogue: Disarm Trap on the suppression device.
    constexpr std::uint32_t kDisarmTrapSpellId = 1842;
    constexpr std::uint32_t kSuppressionDeviceEntry = 179784;

    // Razorgore: the 15 yd frontal half-circle (War Stomp) and the ranged
    // distance behind the boss; Broodlord: the 18 yd Blast Wave distance.
    constexpr float kRazorgoreConeRadiusYd = 15.0f;
    constexpr float kRazorgoreRangedDistanceYd = 15.0f;
    constexpr float kBroodlordRangedDistanceYd = 18.0f;

    // Nefarian's shaman and warlock class calls. The corrupted Fire Nova Totem
    // (14662) is left out: the core despawns it on its first update. The plain
    // Corrupted Totem marker (14667) is not a kill target either.
    constexpr std::uint32_t kNefarianClassCallTotems[] = {14663, 14664, 14666};
    constexpr std::uint32_t kNefarianCorruptedInfernal = 14668;

    // Kill order: the totems buff and heal Nefarian and his drakonids, so they
    // die before the infernals. 0 = not a class-call add.
    inline int NefarianClassCallRank(std::uint32_t entry)
    {
        for (std::uint32_t totem : kNefarianClassCallTotems)
            if (entry == totem)
                return 2;
        if (entry == kNefarianCorruptedInfernal)
            return 1;
        return 0;
    }

    // Damage dealers only switch, and never over an explicit player order.
    inline bool ShouldNefarianKillClassCallAdd(bool isTank, bool isHealer, bool hasExplicitTarget)
    {
        return !isTank && !isHealer && !hasExplicitTarget;
    }

    // Switch only to a higher-ranked add than the current target, so a bot
    // already on a totem is not bounced between totems.
    inline bool ShouldSwitchToClassCallAdd(int bestAddRank, int currentTargetRank)
    {
        return bestAddRank > 0 && bestAddRank > currentTargetRank;
    }

    // A ranged non-victim inside `radius` steps out; the boss's victim holds,
    // because moving rotates the boss into the raid.
    inline bool ShouldStepOutFromBoss(bool isRanged, bool isVictim, float distanceYd, float radiusYd)
    {
        return isRanged && !isVictim && distanceYd < radiusYd;
    }

    // The shared behind row measures center-to-center (BossTacticsPolicy.h's
    // InsideBossFront), so the cone defer uses the same convention.
    inline bool RazorgoreConeCovers(bool hasArc, float centerDistanceYd, float radiusYd)
    {
        return hasArc && centerDistanceYd <= radiusYd;
    }

    // Razorgore: the orb controller drives; the raid holds. A ranged bot inside
    // the cone is handled by the behind row, so this answer is for a ranged bot
    // outside the cone and inside 15 yd (War Stomp).
    inline bool ShouldBackOffRazorgore(bool isRanged, bool isVictim, bool bossControlled, bool insideCone,
        float distanceYd)
    {
        return !bossControlled && !insideCone &&
            ShouldStepOutFromBoss(isRanged, isVictim, distanceYd, kRazorgoreRangedDistanceYd);
    }

    // Cone escape: the victim holds; everyone else inside the frontal half-circle
    // steps behind the boss (the row engine's `behind` row).
    // Where a BWL step-out finds its boss: each list in turn (the host passes "attackers", then "possible targets no
    // los", as ScanBossTactics reads them), the first unit of the boss entry that `engaged` accepts. "attackers" alone
    // missed the boss whenever bots focus a marked add: with `focus rti targets` that value holds only the marked unit
    // (review of ad77eb43a, medium).
    template <class UnitPtr, class EntryOf, class Engaged>
    inline UnitPtr FindEngagedBossIn(std::vector<std::vector<UnitPtr>> const& lists, std::uint32_t entry,
                                     EntryOf entryOf, Engaged engaged)
    {
        for (auto const& list : lists)
            for (UnitPtr unit : list)
                if (unit && entryOf(unit) == entry && engaged(unit))
                    return unit;
        return nullptr;
    }

    inline bool ShouldEscapeRazorgoreCone(bool isVictim, bool insideCone)
    {
        return !isVictim && insideCone;
    }

    // One step directly away from the boss, to `distanceYd` + 2 yd, keeping the
    // bot's height. Pure point only: the action calls the protected
    // MovementAction::MoveTo itself, so this helper has no core or action type.
    inline bool StepAwayPoint(float botX, float botY, float botZ, float bossX, float bossY, float bossOrientation,
        float distanceYd, float& x, float& y, float& z)
    {
        float dx = botX - bossX;
        float dy = botY - bossY;
        float length = std::sqrt(dx * dx + dy * dy);
        if (length < 0.5f)
        {
            float const angle = bossOrientation + float(M_PI);
            dx = std::cos(angle);
            dy = std::sin(angle);
            length = 1.0f;
        }
        float const reach = distanceYd + 2.0f;
        x = bossX + dx / length * reach;
        y = bossY + dy / length * reach;
        z = botZ;
        return true;
    }

    // Broodlord: ranged non-victims inside 18 yd step out (Blast Wave).
    inline bool ShouldBackOffBroodlord(bool isRanged, bool isVictim, float distanceYd)
    {
        return ShouldStepOutFromBoss(isRanged, isVictim, distanceYd, kBroodlordRangedDistanceYd);
    }

    // The suppression room: only a rogue that knows Stealth and Disarm Trap works
    // the devices. A party without one simply runs no suppression row.
    inline bool IsSuppressionSapper(bool isRogue, bool knowsStealth, bool knowsDisarmTrap)
    {
        return isRogue && knowsStealth && knowsDisarmTrap;
    }

    // A disarmed device keeps loot state GO_READY; the script marks it with
    // GO_STATE_ACTIVE and GO_FLAG_IN_USE. Only an armed device is selected.
    inline bool SuppressionDeviceArmed(bool lootReady, bool gameObjectReady, bool inUse)
    {
        return lootReady && gameObjectReady && !inUse;
    }


    // Chromaggus: a bronze carrier uses the sand it holds.
    inline bool ShouldUseHourglassSand(bool hasBronzeAffliction, bool hasSand)
    {
        return hasBronzeAffliction && hasSand;
    }

    // Nefarian: only a mage carries Wild Magic, and the answer is Ice Block.
    inline bool ShouldIceBlockWildMagic(bool isMage, bool hasWildMagic)
    {
        return isMage && hasWildMagic;
    }
}
