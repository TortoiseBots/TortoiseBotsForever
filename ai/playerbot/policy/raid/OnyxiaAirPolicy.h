#pragma once

// Pure decision rules for Onyxia's Lair (map 249), phase 2 (the air phase): airborne detection, the Deep Breath
// safe-zone choice, the whelp crew and the egg traps. Phase 1/3 stay on the ground and are the host's "onyxia ground"
// action or ordinary combat.
//
// Every id here is ForeverCore's own: Onyxia 10184 and the Onyxian Whelp 11262 are `creature_template` entries of the
// test realm's world DB, the Onyxia Egg 176511 is a `gameobject_template` trap (radius 10, spell 17647), and the Hover
// aura 17131 plus the eight directional Deep Breath spells are cast by `classic_boss_onyxia.cpp` (the script the world
// DB names for 10184). The two safe pockets per breath lane are the donor's (mod-playerbots `OnyActions.h`
// GetSafeZonesForBreath), on the same map geometry; the lair's floor heights at those spots come from the same
// classic script's ground coordinates.
//
// No core includes: callers translate game state into plain inputs so the rules stay testable in
// tools/test_onyxia_air_policy.cpp.

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ai
{
    constexpr std::uint32_t kOnyxiaMapId = 249;
    constexpr std::uint32_t kOnyxiaEntry = 10184;
    constexpr std::uint32_t kOnyxianWhelpEntry = 11262;
    constexpr std::uint32_t kOnyxiaEggEntry = 176511;
    // The core's phase-2 flight mark (`SPELL_ONY_HOVER`, classic_boss_onyxia.cpp): it is cast while taking off and
    // removed on the landing flight, and `IsFlying()` covers the transition frames while the aura is mid-update.
    constexpr std::uint32_t kOnyxiaHoverSpell = 17131;

    struct OnyxiaPoint
    {
        float x;
        float y;
        float z;
    };

    // What the fight switch sees: airborne while the Hover aura is on or the unit flies.
    inline bool IsOnyxiaAirborne(bool hoverAura, bool flying)
    {
        return hoverAura || flying;
    }

    enum class OnyxiaPhase : std::uint8_t
    {
        Idle = 0,  // no Onyxia in the bot's reach, or she is out of combat
        Ground = 1,
        Air = 2,
        Dead = 3,
    };

    inline OnyxiaPhase OnyxiaPhaseOf(bool found, bool alive, bool inCombat, bool hoverAura, bool flying)
    {
        if (!found)
            return OnyxiaPhase::Idle;
        if (!alive)
            return OnyxiaPhase::Dead;
        if (!inCombat)
            return OnyxiaPhase::Idle;
        return IsOnyxiaAirborne(hoverAura, flying) ? OnyxiaPhase::Air : OnyxiaPhase::Ground;
    }

    // The eight directional Deep Breath spells (classic_boss_onyxia.cpp SPELL_ONY_BREATH_*): the cast carries the lane,
    // where a triggered cast may leave it out of the spell slot.
    inline bool IsOnyxiaBreathSpell(std::uint32_t spellId)
    {
        switch (spellId)
        {
            case 17086:  // N to S
            case 18351:  // S to N
            case 18576:  // E to W
            case 18609:  // W to E
            case 18564:  // SE to NW
            case 18584:  // NW to SE
            case 18596:  // SW to NE
            case 18617:  // NE to SW
                return true;
            default:
                return false;
        }
    }

    // The lane axis a breath spell runs along: 0 = along X, 1 = along Y, 2 = NW/SE, 3 = NE/SW.
    inline int BreathAxisFromSpell(std::uint32_t spellId)
    {
        switch (spellId)
        {
            case 17086:
            case 18351:
                return 0;
            case 18576:
            case 18609:
                return 1;
            case 18564:
            case 18584:
                return 2;
            case 18596:
            case 18617:
                return 3;
            default:
                return -1;
        }
    }

    // The lane axis from the boss orientation. The classic script faces the destination of the breath before it clears
    // its target, and the two spots of an axis are the pockets on either side of that lane. Orientation is atan2(y, x)
    // in core coordinates: 0/+pi run along X, +-pi/2 along Y, and the four diagonals between them.
    inline int BreathAxisFromFacing(float facing)
    {
        constexpr float kTwoPi = 6.2831853072f;
        constexpr float kEighth = 0.7853981634f;
        while (facing < 0.0f)
            facing += kTwoPi;
        while (facing >= kTwoPi)
            facing -= kTwoPi;
        int const eighth = static_cast<int>(facing / kEighth + 0.5f) % 8;
        switch (eighth)
        {
            case 0:
            case 4:
                return 0;
            case 2:
            case 6:
                return 1;
            case 3:
            case 7:
                return 3;
            case 1:
            case 5:
            default:
                return 2;
        }
    }

    // The Deep Breath warning: she stands still with no target during the cast (classic_boss_onyxia.cpp DoMovement
    // stops, clears the target and starts the 5 s cast), or the current cast already names a breath spell.
    inline bool OnyxiaBreathWarning(bool airborne, bool stoppedNoTarget, std::uint32_t castSpell)
    {
        return airborne && (IsOnyxiaBreathSpell(castSpell) || stoppedNoTarget);
    }

    // Safe pockets per lane axis, in core coordinates: the donor's `GetSafeZonesForBreath` pairs with the lair floor
    // height at each point (the script's fZGround).
    inline constexpr OnyxiaPoint kOnyxiaBreathSafeSpots[4][2] =
    {
        { { -10.0f, -180.0f, -87.0f }, { -20.0f, -250.0f, -88.0f } },
        { { 20.0f, -210.0f, -85.5f }, { -75.0f, -210.0f, -83.4f } },
        { { -60.0f, -195.0f, -85.0f }, { 10.0f, -240.0f, -85.9f } },
        { { 7.0f, -185.0f, -86.2f }, { -60.0f, -240.0f, -85.2f } },
    };

    // Already safe: inside the 5 yd hold radius of either pocket of the lane.
    constexpr float kOnyxiaBreathSafeRadius = 5.0f;

    inline bool OnyxiaInBreathSafeZone(int axis, float x, float y)
    {
        if (axis < 0 || axis > 3)
            return false;
        for (OnyxiaPoint const& spot : kOnyxiaBreathSafeSpots[axis])
            if (std::hypot(x - spot.x, y - spot.y) <= kOnyxiaBreathSafeRadius)
                return true;
        return false;
    }

    struct OnyxiaBreathPick
    {
        bool valid = false;
        OnyxiaPoint spot{};
    };

    // The pocket to run to: the nearest one on the bot's own side of the lane, so it never crosses the breath. A bot
    // standing on the lane line has no side and takes the nearest pocket.
    inline OnyxiaBreathPick PickOnyxiaBreathSafeSpot(int axis, float bossX, float bossY, float facing, float botX,
        float botY)
    {
        OnyxiaBreathPick pick;
        if (axis < 0 || axis > 3)
            return pick;
        float const laneX = std::cos(facing);
        float const laneY = std::sin(facing);
        float const botLateral = laneX * (botY - bossY) - laneY * (botX - bossX);
        bool const tie = std::fabs(botLateral) < 0.5f;
        float bestSame = 0.0f;
        float bestAny = 0.0f;
        int same = -1;
        int any = -1;
        for (int i = 0; i < 2; ++i)
        {
            OnyxiaPoint const& spot = kOnyxiaBreathSafeSpots[axis][i];
            float const distance = std::hypot(botX - spot.x, botY - spot.y);
            float const lateral = laneX * (spot.y - bossY) - laneY * (spot.x - bossX);
            if (any < 0 || distance < bestAny)
            {
                any = i;
                bestAny = distance;
            }
            if (!tie && (lateral >= 0.0f) == (botLateral >= 0.0f) && (same < 0 || distance < bestSame))
            {
                same = i;
                bestSame = distance;
            }
        }
        int const index = same >= 0 ? same : any;
        if (index < 0)
            return pick;
        pick.valid = true;
        pick.spot = kOnyxiaBreathSafeSpots[axis][index];
        return pick;
    }

    inline bool ShouldMoveToBreathSafeZone(bool warning, bool alreadySafe)
    {
        return warning && !alreadySafe;
    }

    // --- whelps and eggs ---------------------------------------------------------------------------------------------

    // AiPlayerbot.OnyxiaWhelpsAndEggs governs the whelp hunt and the egg step-out (default on).
    constexpr float kOnyxiaWhelpEngageRange = 40.0f;
    // Egg trap: `gameobject_template` 176511 is type 6 with data2 = 10 (trigger radius) and data3 = 17647 (the trap
    // spell); the margin keeps a bot walking past out of the circle.
    constexpr float kOnyxiaEggTriggerRadius = 10.0f;
    constexpr float kOnyxiaEggMargin = 2.0f;
    constexpr float kOnyxiaEggDangerRadius = kOnyxiaEggTriggerRadius + kOnyxiaEggMargin;

    // The egg fields are west of the arena. The world DB's 176511 spawns span x -115.0..-29.4, y -276.8..-149.9;
    // outside this box (each side padded by the 12 yd danger radius) no bot can stand in an egg's circle, so no game
    // object search runs there.
    constexpr float kOnyxiaEggZoneMinX = -128.0f;
    constexpr float kOnyxiaEggZoneMaxX = -16.0f;
    constexpr float kOnyxiaEggZoneMinY = -290.0f;
    constexpr float kOnyxiaEggZoneMaxY = -137.0f;

    inline bool IsInOnyxiaEggZone(float x, float y)
    {
        return x >= kOnyxiaEggZoneMinX && x <= kOnyxiaEggZoneMaxX && y >= kOnyxiaEggZoneMinY &&
            y <= kOnyxiaEggZoneMaxY;
    }

    inline bool IsInsideOnyxiaEggDanger(float distance2d)
    {
        return distance2d < kOnyxiaEggDangerRadius;
    }

    // Room-side exits of the two egg caves (the donor's AvoidEggs targets).
    inline constexpr OnyxiaPoint kOnyxiaEggExits[2] =
    {
        { -10.0f, -180.0f, -87.0f },
        { -16.0f, -250.0f, -88.0f },
    };

    inline int NearestOnyxiaEggExit(float x, float y)
    {
        float const first = std::hypot(x - kOnyxiaEggExits[0].x, y - kOnyxiaEggExits[0].y);
        float const second = std::hypot(x - kOnyxiaEggExits[1].x, y - kOnyxiaEggExits[1].y);
        return first <= second ? 0 : 1;
    }

    inline bool ShouldAvoidOnyxiaEggs(bool featureOn, bool onOnyxiaMap, bool inEggZone, bool eggInDanger)
    {
        return featureOn && onOnyxiaMap && inEggZone && eggInDanger;
    }

    // The AoE-capable ranged classes (1.12 Classes enum: Hunter 3, Mage 8, Warlock 9, Shaman 7, Druid 11).
    inline bool IsOnyxiaWhelpHunterClass(std::uint8_t classId)
    {
        switch (classId)
        {
            case 3:
            case 7:
            case 8:
            case 9:
            case 11:
                return true;
            default:
                return false;
        }
    }

    inline bool IsOnyxiaWhelpHunter(std::uint8_t classId, bool tank, bool healer, bool ranged)
    {
        return !tank && !healer && ranged && IsOnyxiaWhelpHunterClass(classId);
    }

    // A whelp is pickable when it is alive, within reach, and not standing inside an egg's trigger circle (chasing it
    // would walk the bot onto the eggs). The core's two whelp spawns stand 13.8 and 10.2 yd from the nearest egg, so
    // both are pickable at spawn.
    inline bool IsOnyxiaWhelpPickable(bool alive, float distance, bool nearEgg)
    {
        return alive && distance <= kOnyxiaWhelpEngageRange && !nearEgg;
    }

    // "onyxia whelps": the feature is on, this bot is on the crew, she is airborne, no explicit order, it is not on a
    // whelp yet, and a pickable whelp is near.
    inline bool ShouldHuntOnyxiaWhelps(bool featureOn, bool onOnyxiaMap, bool bossAirborne, bool assigned,
        bool hasExplicitOrder, bool alreadyOnWhelp, bool whelpAvailable)
    {
        return featureOn && onOnyxiaMap && bossAirborne && assigned && !hasExplicitOrder && !alreadyOnWhelp &&
            whelpAvailable;
    }

    // Keep the whelp target against the generic assist/AoE re-pick while she stays airborne.
    inline bool ShouldHoldOnyxiaWhelpTarget(bool featureOn, bool onOnyxiaMap, bool bossAirborne, bool assigned,
        bool hasExplicitOrder, bool targetIsLiveWhelp)
    {
        return featureOn && onOnyxiaMap && bossAirborne && assigned && !hasExplicitOrder && targetIsLiveWhelp;
    }

    // "onyxia airborne" (the keep-attacking-the-boss duty): a ranged damage dealer that is not on the whelp crew
    // attacks her while she hovers, which melee cannot reach. An explicit order always wins.
    inline bool IsOnyxiaBossDuty(bool tank, bool healer, bool ranged, bool whelpDuty)
    {
        return !tank && !healer && ranged && !whelpDuty;
    }

    inline bool ShouldKeepOnyxiaBossTarget(bool onOnyxiaMap, bool bossAirborne, bool bossDuty, bool hasExplicitOrder,
        bool bossValid, bool targetIsBoss)
    {
        return onOnyxiaMap && bossAirborne && bossDuty && !hasExplicitOrder && bossValid && !targetIsBoss;
    }
}
