#pragma once

// One movement owner per bot per tick for the boss-tactics movers (Karrz port step 1, out of the #537 rounds).
//
// Before: seven movers (survival, tank post, post healer, gather, stand, spread, the generic reach) competed only by
// action priority. The winner took the tick, the loser stayed valid and fired back the next one (stand<->reach,
// stand<->spread, stand<->seek, stand<->post healer), and every fix was one more pairwise "if X return false".
//
// Now: the claims are read top-down and the first one owns the bot. A mover below the owner does nothing, trigger and
// action alike. Each claim is a state, not a "needs to move" test, so it holds until its own end condition (the aura
// is gone, the post is done, the buff landed, the pick died) and a finished walk does not hand the bot back.
//
// Karrz keeps the move order, the post and the attack target apart (Karrz1/Karrz-playerbots-wow-forever@f61b4b4,
// GPL-2.0, design read only, no code copied: Bot/Raid/RaidOrder.h:18-100, RaidCombat.cpp:73-160,
// RaidBrain.cpp:3570-3625): a post only stops the generic formation walk, and a caster near its post casts from there.
// The kill-pick rule below is that separation for our seats. RaidOrder.h's `at_post` also keeps the spacing step off a
// posted bot ("each would walk it off the post, and the next brain pass walk it back"): our Stand above Spread.
//
// No core includes: forever/src/slice/SliceBossTactics.cpp reads the claims, tools/test_boss_movement_owner.cpp tests
// the order (owner x contender).

#include <cstdint>

namespace ai
{
    // Highest first. Stand sits above Spread: a spread step is measured from the nearest member and ignores the seat,
    // so with Spread on top two seats closer than the spacing never settle; with Stand on top the seated bot sits and
    // the spread places the unseated ones.
    enum class BossMover : std::uint8_t
    {
        None = 0,
        Survival = 1,      // freeze, flee (while the flee aura is up), avoid cast, step out of a frontal
        TankPost = 2,      // the assigned tank belongs to its post (walk, hold, leash, drag, engage)
        DutyHealer = 3,    // a post's healer belongs to its holder
        Gather = 4,        // seek: from the order until the buff lands or the source is gone (in place included)
        KillPickReach = 5, // a seated caster whose kill_first pick is out of reach from the seat
        Stand = 6,         // a valid seat
        Spread = 7,        // ranged spacing for bots without a higher claim
    };

    struct BossMoverClaims
    {
        bool survival = false;
        bool tankPost = false;
        bool dutyHealer = false;
        bool gather = false;
        bool killPickReach = false;
        bool stand = false;
        bool spread = false;
    };

    inline BossMover BossMovementOwner(BossMoverClaims const& c)
    {
        if (c.survival) return BossMover::Survival;
        if (c.tankPost) return BossMover::TankPost;
        if (c.dutyHealer) return BossMover::DutyHealer;
        if (c.gather) return BossMover::Gather;
        if (c.killPickReach) return BossMover::KillPickReach;
        if (c.stand) return BossMover::Stand;
        if (c.spread) return BossMover::Spread;
        return BossMover::None;
    }

    // A mover acts only while nothing above it owns the bot. Survival never yields.
    inline bool BossMoverYields(BossMover owner, BossMover self)
    {
        return owner != BossMover::None && static_cast<std::uint8_t>(owner) < static_cast<std::uint8_t>(self);
    }

    // The ownership rule runs only while a mover it orders is switched on by its own key (tank post, post healers,
    // seek, spread, aura tactics). All of them off: the owner is always None and every mover behaves as before.
    inline bool BossMovementOwnershipOn(bool tankPost, bool tankPostHealers, bool seekAura, bool bossSpread,
        bool auraTactics)
    {
        return tankPost || tankPostHealers || seekAura || bossSpread || auraTactics;
    }

    // Kill-pick reach: the bot has a seat, and its kill_first target (the pick, the one a re-rank just left behind, or the
    // pending pick) is out of the bot's reach measured from the seat. Read from the seat, not from where the bot stands: the walk to the pick does
    // not end the claim, so the seat cannot pull the bot back mid-kill (the #537 round-12 stand<->reach ping-pong). A
    // pick in reach of the seat leaves the bot on its seat to cast from there.
    inline bool KillPickReachClaims(bool seatValid, bool targetIsKillPick, float seatToTargetYd, float reachYd)
    {
        return seatValid && targetIsKillPick && seatToTargetYd > reachYd;
    }

    // The movement hold while the rule is on: only a gathering bot is held, and then every movement action but the seek
    // and the survival movers waits (the reach, the follow, the formation walk), in place at the source included. Any
    // other owner leaves the actions to their own triggers: survival's step behind must move, and the post tank and the
    // kill-pick caster need the ordinary reach to close in.
    // A target pick (AttackAction and its kill-first and assist children inherit MovementAction but never move the bot:
    // the walk is the reach's, which stays held) is never held, so a gatherer can still switch to the source or the
    // kill-first add from where it stands (#727 review after the dev merge).
    inline bool BossMoverHoldsAction(BossMover owner, bool isMovementAction, bool isSeekAction, bool isSurvivalAction,
        bool isTargetPick)
    {
        return owner == BossMover::Gather && isMovementAction && !isSeekAction && !isSurvivalAction && !isTargetPick;
    }

    // A flee row claims the bot only where its flee can act: a to_tank row never moves a tank (the trigger and the
    // action both refuse it) nor a bot without a usable main tank; an away row claims every carrier while the aura is up.
    inline bool FleeClaims(bool hasRow, bool toTank, bool botIsTank, bool mainTankUsable)
    {
        if (!hasRow) return false;
        if (!toTank) return true;
        return !botIsTank && mainTankUsable;
    }

    // A frontal or cast danger claims the bot unless its own escape just found no route (step behind refused both flanks,
    // the avoid-cast radial was refused: a wall, a ledge; a cast or a running spline is not a refusal): the claim rests
    // kEscapeRestSec so the seat or the reach, held below it, can move the bot out instead.
    constexpr int kEscapeRestSec = 3;
    inline bool EscapeClaims(bool inDanger, bool escapeRecentlyRefused)
    {
        return inDanger && !escapeRecentlyRefused;
    }

    // The caster reach (ReachSpellAction) with the rule on, asked before it moves or stops a spline at all (#727 review:
    // its early branches stop the current spline, step off a ledge or walk to a friend before MoveIntoRange):
    // survival, the post tank, the post healer, the gatherer and the seated bot are not moved by it; the kill-pick
    // owner is moved only toward its pick; nobody owning the bot, or the spread owning it, leaves the reach free.
    inline bool CasterReachHeld(BossMover owner, bool targetIsKillPick)
    {
        switch (owner)
        {
            case BossMover::None:
            case BossMover::Spread:
                return false;
            case BossMover::KillPickReach:
                return !targetIsKillPick;
            case BossMover::Survival:
            case BossMover::TankPost:
            case BossMover::DutyHealer:
            case BossMover::Gather:
            case BossMover::Stand:
                return true;
        }
        return false;
    }

    // The melee reach (ReachMeleeAction) with the rule on. It is also run directly, without the engine's multipliers, by
    // AttackAction::Attack (the kill-first and assist picks pass a walk distance) and the target choosers, so it asks the
    // owner itself: as the caster reach, except that the post tank keeps it (the post's engage is Attack + this reach)
    // and so does the seated bot. A melee seat is not a melee spot: FindBossStand seats melee DPS too, only a tank seat
    // asks for the boss in melee range, and a seat is released only by a kill_first pick, so holding the reach under
    // Stand left a melee bot on a seat out of reach (Captain Greenskin's melee seat is 11.2 yd from his anchor and he has
    // no kill_first row). The seated melee reach closes in as on dev, where it never asked the owner (#727 extra review
    // of 664ed4c74).
    inline bool MeleeReachHeld(BossMover owner, bool targetIsKillPick)
    {
        if (owner == BossMover::TankPost || owner == BossMover::Stand)
            return false;
        return CasterReachHeld(owner, targetIsKillPick);
    }

    // The heal reach (ReachPartyMemberToHealAction) with the rule on, asked as early as the caster reach: a post healer
    // walks only toward its holder (or the holder's unit), every other owner keeps the bot, nobody or the spread owning
    // it leaves the heal walk free. Rule off: the heal reach as before (its own seat veto in MoveIntoRange).
    inline bool HealReachHeld(BossMover owner, bool targetIsDutyFocus)
    {
        switch (owner)
        {
            case BossMover::None:
            case BossMover::Spread:
                return false;
            case BossMover::DutyHealer:
                return !targetIsDutyFocus;
            case BossMover::Survival:
            case BossMover::TankPost:
            case BossMover::Gather:
            case BossMover::KillPickReach:
            case BossMover::Stand:
                return true;
        }
        return false;
    }

    // One read per bot per AI update: the owner, and the post task whose grid search the claim, the trigger and the
    // action would each pay (#727 review). The key's `tick` is the AI update's scan-scope epoch, and the slice reuses a
    // value only while that scope is open, so a held Unit* never outlives the update that read it. A new bot or a new
    // epoch reads again.
    template <class T>
    struct TickMemo
    {
        void const* ai = nullptr;
        void const* bot = nullptr;
        std::uint32_t tick = 0;
        bool has = false;
        T value{};

        template <class Read>
        T const& Get(void const* forAi, void const* forBot, std::uint32_t forTick, Read&& read)
        {
            if (!has || forAi != ai || forBot != bot || forTick != tick)
            {
                value = read();
                ai = forAi;
                bot = forBot;
                tick = forTick;
                has = true;
            }
            return value;
        }
    };

    // The seat stops the generic caster reach (ReachSpellAction) unless the kill-pick reach owns the bot.
    inline bool SeatVetoesReach(bool seatValid, BossMover owner)
    {
        return seatValid && owner != BossMover::KillPickReach;
    }
}
