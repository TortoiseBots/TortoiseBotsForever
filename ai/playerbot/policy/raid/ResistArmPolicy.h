// When the brain puts a resist set on and when it asks for it back (issue #20 round 2): the pure rules, with no core
// include (fully testable on the toolchain alone).
//
// The host (forever/src/host/TbResistGear.cpp) owns the swap, the hold and the characters store; these answers only say
// whether the brain should ask at all, so the engine's rows do not knock on the host every tick with a question it
// would refuse. The facts come from the caller: `eligible` is the host's own "a host bot on a raid map in a group with a
// real player" (ResistGearEligibleCompat), and the boss facts are the host's look at its map's creatures (a listed boss
// alive anywhere on the raid map, and one alive inside the wider release range).
//
// Arming and releasing are one state machine with hysteresis, never two independent tests:
//   - arm inside TortoiseBots.RaidResistGear.Range;
//   - release only once the reason is really gone: the feature is off, the bot left the raid map or the group (or the
//     group has no real player), or no listed boss has been alive inside Range + kReleaseMarginYd for ReleaseSeconds
//     (the boss died or left, or the bot walked well beyond the arming distance). A death does not release anything on
//     its own: a bot that cannot move pieces waits, and a wipe with the boss alive keeps the set through the ghost
//     and the run back from the graveyard, however far it is.
//
// Tests: forever/tools/test_resist_gear_policy.cpp (ArmNeedsAListedBossInRangeAndNoHold, ReleaseNeedsARealReason,
// AZeroDelayNeverReleasesOnTopOfTheBoss, WalkingAcrossTheArmingEdgeDoesNotFlap, AWipeKeepsTheSetUntilTheBossIsGone).
#pragma once

#include <cstdint>

namespace ai
{
// The set goes on before the pull only: out of combat and alive, never on top of a hold, only for a bot the host would
// accept, and only while a listed boss is already inside the arming range (the bot waits for the raid, it does not walk
// to a boss on its own).
inline bool MayArm(bool enabled, bool alive, bool inCombat, bool holding, bool eligible, bool listedBossInRange)
{
    return enabled && alive && !inCombat && !holding && eligible && listedBossInRange;
}

// How much farther than the arming range the bot has to be before distance alone may take the set off. Without it, a
// bot standing at the arming range's edge would arm and release on successive ticks; with it the two decisions are one
// state machine (arm inside `Range`, release only beyond `Range + kReleaseMarginYd`) and the release delay runs from
// the moment nothing is left inside the wider range.
inline constexpr std::uint32_t kReleaseMarginYd = 20;

inline std::uint32_t ReleaseRangeYd(std::uint32_t armRange)
{
    return armRange + kReleaseMarginYd;
}

// The listed boss an arming row found: its school, its creature entry (the hold records which boss the set went on for)
// and its distance. The arming scan and the "wrong set" release reason name the same boss, the nearest one.
struct ListedBoss
{
    std::uint32_t entry = 0;
    int school = 0;
    float distance = 0.0f;

    bool Found() const { return entry != 0 && school != 0; }
};

// The held set's boss half, as the host answers it from the hold and its map.
struct HeldBossFacts
{
    bool alive = false;                 // a listed boss of the held school is alive (an unloaded one counts as alive)
    bool withinReleaseRange = false;    // ... and one is loaded and alive inside ReleaseRangeYd of the bot
    bool unloaded = false;              // the armed boss's grid is unloaded and its spawn has not died
    bool otherSchoolNearest = false;    // the nearest listed boss inside the arming range asks for another school
};

// Everything the release decides on, gathered by the trigger.
struct ReleaseFacts
{
    std::uint32_t now = 0;            // the caller's clock, in seconds
    std::uint32_t mapId = 0;          // the map the bot stands on
    std::uint32_t instanceId = 0;     // ... and its instance (a new instance of the same raid is a new map)
    bool enabled = false;             // the feature is on
    bool eligible = false;            // a host bot on a raid map in a group with a real player
    bool alive = false;
    bool inCombat = false;
    bool holding = false;
    bool mapChanged = false;          // the bot left the map and the instance the set was armed on
    bool listedBossAlive = false;     // a listed boss of the held school is alive (an unloaded armed boss counts)
    bool bossWithinReleaseRange = false;   // ... and one is loaded and alive inside ReleaseRangeYd of the bot
    bool armedBossUnloaded = false;   // the armed boss is not loaded and its spawn has not died in this instance
    bool otherSchoolBossInArmRange = false;   // the nearest listed boss inside the arming range is another school
    bool wiped = false;               // the bot died with this set on (a wipe, or the run back to the body)
    bool clearWiped = false;          // from ReleaseState: back inside the release range, the wipe is over
    std::uint32_t outOfRangeSeconds = 0;   // since a boss of the held school was last inside the release range
    std::uint32_t releaseSeconds = 0;      // the release delay; 0 means "as soon as the reason is really gone"
};

// The set comes off when its reason is really gone. A delay of 0 releases as soon as the reason is gone, never "now":
// the boss still inside the release range, or a wipe whose boss is still up, keeps the set whatever the delay says.
inline bool ReleaseDue(ReleaseFacts const& facts)
{
    if (!facts.holding)
        return false;
    // A dead or fighting bot cannot move pieces: the host holds on and retries once it can.
    if (!facts.alive || facts.inCombat)
        return false;
    // Reasons that need no delay: the feature was switched off, the bot left the map the set went on for, or it is no
    // longer in a raid group that has a real player.
    if (!facts.enabled || facts.mapChanged || !facts.eligible)
        return true;
    // Still the same encounter: the arming range's edge does not count as leaving.
    if (facts.bossWithinReleaseRange)
        return false;
    // A wipe with the boss still up, and the ghost or the run back from the graveyard: the raid goes back to the same
    // fight, so the set stays however far the bot is.
    if (facts.listedBossAlive && facts.wiped)
        return false;
    return facts.outOfRangeSeconds >= facts.releaseSeconds;
}

// The trigger's side of the machine: the map the set went on for, and the clock since a listed boss was last alive
// inside the release range. Kept out of the trigger so the timing is testable without a core.
class ReleaseState
{
public:
    // One evaluation, whether or not a set is held (a hold that ended resets the state). `facts.now` is the caller's
    // clock in seconds and `facts.mapId` the map the bot stands on; both are filled in here.
    bool Due(ReleaseFacts& facts);

    void Reset()
    {
        tracking = false;
        lastNear = 0;
        armedMapId = 0;
    }

private:
    bool tracking = false;
    std::uint32_t lastNear = 0;
    std::uint32_t armedMapId = 0;
};

inline bool ReleaseState::Due(ReleaseFacts& facts)
{
    if (!facts.holding)
    {
        Reset();
        return false;
    }
    if (!tracking)
    {
        // The set just went on (or this bot logged in holding one): the map it went on for and the clock start here.
        tracking = true;
        armedMapId = facts.mapId;
        lastNear = facts.now;
    }
    if (facts.bossWithinReleaseRange)
        lastNear = facts.now;
    facts.mapChanged = facts.mapId != armedMapId;
    facts.outOfRangeSeconds = facts.now > lastNear ? facts.now - lastNear : 0;
    return ReleaseDue(facts);
}
}
