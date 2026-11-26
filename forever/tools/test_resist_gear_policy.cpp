// The resistance-gear swap rules (issue #20): ai/playerbot/policy/raid/ResistGearPolicy.h (which pieces swap),
// ResistHoldPolicy.h (putting the set back: a dead bot keeps its hold, a partial pass keeps only the pieces it could
// not move, the retry slows down but never gives up, switching the key off releases) and ResistArmPolicy.h (round 2, the
// brain: when the set goes on and when the release is due).
// Build: g++ -std=c++20 -I. forever/tools/test_resist_gear_policy.cpp -o /tmp/t && /tmp/t
// (`policy-tests.sh` on the build VM compiles every forever/tools/test_*.cpp the same way.)
// Every case fails against a plausible wrong rule: the slot list, the 5-point gain, the pin, the ring pairing, an
// erased hold on a dead bot, a retry that stops after its fast budget, an arm in combat, a release with the boss still up,
// a 0-second delay that releases under the boss, and a release that keys off the arming range's edge and flaps.
#include "ai/playerbot/policy/raid/ResistGearPolicy.h"
#include "ai/playerbot/policy/raid/ResistHoldPolicy.h"
#include "ai/playerbot/policy/raid/ResistArmPolicy.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

namespace
{
constexpr int kFire = 2;

ai::Piece Worn(std::uint64_t guid, std::uint8_t slot, std::int32_t res, bool pinned = false)
{
    return ai::Piece{guid, slot, res, pinned};
}

ai::Piece Bag(std::uint64_t guid, std::uint8_t slot, std::int32_t res)
{
    return ai::Piece{guid, slot, res, false};
}

ai::Swap const* Find(std::vector<ai::Swap> const& swaps, std::uint8_t slot)
{
    for (ai::Swap const& swap : swaps)
        if (swap.slot == slot)
            return &swap;
    return nullptr;
}

// A tank and a damage dealer get the same answer on every slot where armour is at stake, and no answer on the slots
// the rule never touches. The list is spelled out because the slot numbers are the core's (Player.h:735-755) and the
// output lists `not allowed` slots by name only when a later change moves the numeric list.
void TankKeepsArmourSlots()
{
    // head, shoulders, chest, legs, feet, hands: the armour a tank's survivability is
    for (std::uint8_t slot : { 0, 2, 4, 6, 7, 9 })
    {
        assert(!ai::SlotAllowed(slot, true));
        assert(ai::SlotAllowed(slot, false));
    }
    // neck, waist, wrists, both fingers, back: no armour to lose
    for (std::uint8_t slot : { 1, 5, 8, 10, 11, 14 })
    {
        assert(ai::SlotAllowed(slot, true));
        assert(ai::SlotAllowed(slot, false));
    }
    // shirt (3), trinkets (12, 13), weapons (15, 16, 17) and the tabard (18) never
    for (std::uint8_t slot : { 3, 12, 13, 15, 16, 17, 18 })
    {
        assert(!ai::SlotAllowed(slot, true));
        assert(!ai::SlotAllowed(slot, false));
    }

    // A plan for a tank fills the neck and leaves the head: the slot rule reaches PlanSwaps, not just SlotAllowed.
    std::vector<ai::Piece> const worn = { Worn(1, ai::kSlotHead, 0), Worn(2, ai::kSlotNeck, 0) };
    std::vector<ai::Piece> const bag = { Bag(11, ai::kSlotHead, 60), Bag(12, ai::kSlotNeck, 60) };
    std::vector<ai::Swap> const tankPlan = ai::PlanSwaps(kFire, true, worn, bag);
    assert(tankPlan.size() == 1);
    assert(tankPlan[0].slot == ai::kSlotNeck);
    assert(tankPlan[0].resistGuid == 12);

    std::vector<ai::Swap> const dpsPlan = ai::PlanSwaps(kFire, false, worn, bag);
    assert(dpsPlan.size() == 2);
}

void TrinketNeverSwapped()
{
    std::vector<ai::Piece> worn;   // every slot empty
    std::vector<ai::Piece> bag;
    for (std::uint8_t slot : { 3, 12, 13, 15, 16, 17, 18 })
        bag.push_back(Bag(100 + slot, slot, 200));
    assert(ai::PlanSwaps(kFire, false, worn, bag).empty());
    assert(ai::PlanSwaps(kFire, true, worn, bag).empty());

    // ... even next to a piece the plan does take.
    bag.push_back(Bag(200, ai::kSlotNeck, 30));
    std::vector<ai::Swap> const swaps = ai::PlanSwaps(kFire, false, worn, bag);
    assert(swaps.size() == 1);
    assert(swaps[0].slot == ai::kSlotNeck);
}

void GainBelowFiveIgnored()
{
    // 4 points over the worn piece is not worth the swap; 5 is (the threshold is inclusive).
    {
        std::vector<ai::Piece> const worn = { Worn(1, ai::kSlotNeck, 20) };
        std::vector<ai::Piece> const bag = { Bag(2, ai::kSlotNeck, 24) };
        assert(ai::PlanSwaps(kFire, false, worn, bag).empty());
    }
    {
        std::vector<ai::Piece> const worn = { Worn(1, ai::kSlotNeck, 20) };
        std::vector<ai::Piece> const bag = { Bag(2, ai::kSlotNeck, 25) };
        std::vector<ai::Swap> const swaps = ai::PlanSwaps(kFire, false, worn, bag);
        assert(swaps.size() == 1);
        assert(swaps[0].wornRes == 20);
        assert(swaps[0].resistRes == 25);
    }
    // An EMPTY slot is 0: a piece with less than 5 of the school stays in the bag.
    {
        std::vector<ai::Piece> const bag = { Bag(2, ai::kSlotNeck, 4) };
        assert(ai::PlanSwaps(kFire, false, {}, bag).empty());
    }
    {
        std::vector<ai::Piece> const bag = { Bag(2, ai::kSlotNeck, 5) };
        std::vector<ai::Swap> const swaps = ai::PlanSwaps(kFire, false, {}, bag);
        assert(swaps.size() == 1);
        assert(swaps[0].wornGuid == 0);
    }
}

void PinnedPieceStays()
{
    std::vector<ai::Piece> const worn = { Worn(1, ai::kSlotBack, 5, true) };
    std::vector<ai::Piece> const bag = { Bag(2, ai::kSlotBack, 40) };
    assert(ai::PlanSwaps(kFire, false, worn, bag).empty());

    std::vector<ai::Piece> const unpinned = { Worn(1, ai::kSlotBack, 5, false) };
    std::vector<ai::Swap> const swaps = ai::PlanSwaps(kFire, false, unpinned, bag);
    assert(swaps.size() == 1);
    assert(swaps[0].wornGuid == 1);
    assert(swaps[0].resistGuid == 2);
}

void BestOfTwoRingsBothFingers()
{
    // Both fingers take a ring; the best ring goes to the first finger and the next best to the second, and one ring is
    // never planned twice (the caller lists every ring for both finger slots: either finger accepts it).
    std::vector<ai::Piece> const worn = { Worn(1, ai::kSlotFinger1, 0), Worn(2, ai::kSlotFinger2, 0) };
    std::vector<ai::Piece> bag;
    for (std::uint64_t guid : { 30ull, 10ull, 20ull })
    {
        bag.push_back(Bag(guid, ai::kSlotFinger1, guid == 20 ? 15 : guid == 10 ? 30 : 25));
        bag.push_back(Bag(guid, ai::kSlotFinger2, guid == 20 ? 15 : guid == 10 ? 30 : 25));
    }
    std::vector<ai::Swap> const swaps = ai::PlanSwaps(kFire, false, worn, bag);
    assert(swaps.size() == 2);
    ai::Swap const* first = Find(swaps, ai::kSlotFinger1);
    ai::Swap const* second = Find(swaps, ai::kSlotFinger2);
    assert(first && second);
    assert(first->resistGuid == 10);    // the most resistance
    assert(second->resistGuid == 30);   // the next most, not the same ring again
    assert(first->wornGuid == 1);
    assert(second->wornGuid == 2);

    // A second ring under the 5-point gain stays home: one finger filled, the other as it was.
    std::vector<ai::Piece> const thin = { Bag(40, ai::kSlotFinger1, 30), Bag(41, ai::kSlotFinger1, 33) };
    std::vector<ai::Piece> const oneWorn = { Worn(1, ai::kSlotFinger1, 30), Worn(2, ai::kSlotFinger2, 0) };
    std::vector<ai::Swap> const one = ai::PlanSwaps(kFire, false, oneWorn, thin);
    assert(one.empty());
}

// The school guard: 0 (no school) plans nothing, so a caller that could not resolve a boss's school never swaps.
void NoSchoolNoPlan()
{
    std::vector<ai::Piece> const bag = { Bag(2, ai::kSlotNeck, 40) };
    assert(ai::PlanSwaps(0, false, {}, bag).empty());
}

// A dead bot's restore must not touch the hold: every piece stays recorded for the living retry.
void RestoreLeavesADeadBotsHold()
{
    assert(!ai::MayRestoreHold(false));
    assert(ai::MayRestoreHold(true));
}

// One restore pass: the slot no longer holding the resist piece is stale, the own piece goes back when the core
// accepts it, an empty slot takes a free bag position, and everything else stays in the hold (never dropped).
void PartialRestoreKeepsTheRest()
{
    using ai::PieceBack;
    assert(ai::PlanPieceBack(false, false, true, true, true) == PieceBack::DropStale);
    assert(ai::PlanPieceBack(true, false, true, true, false) == PieceBack::SwapOwn);
    assert(ai::PlanPieceBack(true, false, false, false, true) == PieceBack::Hold);
    assert(ai::PlanPieceBack(true, false, true, false, true) == PieceBack::Hold);
    assert(ai::PlanPieceBack(true, true, false, false, true) == PieceBack::BagResist);
    assert(ai::PlanPieceBack(true, true, false, false, false) == PieceBack::Hold);

    assert(ai::HoldHasPieces(1));
    assert(!ai::HoldHasPieces(0));
}

// The automatic retry waits for a living bot out of combat and never stops: the fast passes are seconds apart, then
// the hold waits a minute between passes and keeps waiting for as long as the bot lives.
void RetryNeverStopsWhileTheBotCanMove()
{
    assert(!ai::ShouldRetryRestore(false, false));
    assert(!ai::ShouldRetryRestore(false, true));
    assert(!ai::ShouldRetryRestore(true, true));
    assert(ai::ShouldRetryRestore(true, false));

    for (std::uint32_t attempts = 0; attempts < ai::kMaxRestoreAttempts; ++attempts)
    {
        assert(ai::ShouldRetryRestore(true, false));
        assert(ai::RetryDelaySeconds(attempts) == ai::kRetrySeconds);
    }
    for (std::uint32_t attempts : { ai::kMaxRestoreAttempts, ai::kMaxRestoreAttempts + 1u, 1000u })
    {
        assert(ai::ShouldRetryRestore(true, false));
        assert(ai::RetryDelaySeconds(attempts) == ai::kBackoffRetrySeconds);
    }
}

// The shape of the fix Codex asked for: a full bag outlasts every fast pass, the hold keeps waiting, and the bag
// position that frees up later still gets the set back.
void BackoffWaitsUntilTheBagFrees()
{
    std::uint32_t attempts = 0;
    while (attempts < 40)
    {
        assert(ai::ShouldRetryRestore(true, false));
        // The slot was empty when the set went on and no bag position is free: the piece stays in the hold.
        assert(ai::PlanPieceBack(true, true, false, false, false) == ai::PieceBack::Hold);
        assert(ai::HoldHasPieces(1));
        ++attempts;
    }
    assert(ai::RetryDelaySeconds(attempts) == ai::kBackoffRetrySeconds);
    // A bag position is free again: the next pass takes the resist piece off the slot.
    assert(ai::ShouldRetryRestore(true, false));
    assert(ai::PlanPieceBack(true, true, false, false, true) == ai::PieceBack::BagResist);
}

// Switching the feature off does not resolve a hold the bot cannot put back yet: a dead or fighting bot keeps every
// piece recorded, and the first living pass out of combat takes them.
void DisableWaitsForABotThatCanMove()
{
    assert(ai::ReleaseOnDisable(true, false, true));
    assert(!ai::MayRestoreHold(false));
    assert(!ai::ShouldRetryRestore(false, false));
    assert(!ai::ShouldRetryRestore(true, true));
    assert(ai::ShouldRetryRestore(true, false));
}

// Turning TortoiseBots.RaidResistGear.Enable off while a set is held releases it; a world that started at 0, a world
// still at 1 and a bot holding nothing are not release edges.
void DisableReleasesTheHold()
{
    assert(ai::ReleaseOnDisable(true, false, true));
    assert(!ai::ReleaseOnDisable(false, false, true));
    assert(!ai::ReleaseOnDisable(true, true, true));
    assert(!ai::ReleaseOnDisable(true, false, false));
}

// A hold read back from the characters store is restored on login unless the bot already holds one.
void AStoredHoldIsRecoveredOnLogin()
{
    assert(ai::RecoverOnLogin(true, false));
    assert(!ai::RecoverOnLogin(false, false));
    assert(!ai::RecoverOnLogin(true, true));
}

// A fresh set is HELD: the world tick must not touch it, however long the bot keeps it on. Only a restore that was
// asked for (and did not finish) is RELEASING, and only that state is retried.
void OnlyARequestedReleaseIsRetried()
{
    assert(!ai::ShouldRetryHold(ai::HoldState::Held));
    assert(ai::ShouldRetryHold(ai::HoldState::Releasing));
}

// Round 2, the brain's arming rule: the set goes on for a bot the host would accept (feature on, alive, out of combat,
// a raid map, a group with a real player, no hold yet) only while a listed boss is alive inside the arming range.
void ArmNeedsAListedBossInRangeAndNoHold()
{
    assert(ai::MayArm(true, true, false, false, true, true));
    assert(!ai::MayArm(false, true, false, false, true, true));   // feature off
    assert(!ai::MayArm(true, false, false, false, true, true));   // dead
    assert(!ai::MayArm(true, true, true, false, true, true));     // in combat
    assert(!ai::MayArm(true, true, false, true, true, true));     // already holding a set
    assert(!ai::MayArm(true, true, false, false, false, true));   // no raid map, or no real player in the group
    assert(!ai::MayArm(true, true, false, false, true, false));   // no listed boss inside the range
}

// Round 2, the release rule: a dead or fighting bot never asks; the reasons that need no delay release at once; a boss
// inside the release range keeps the set; otherwise the delay decides, and 0 means as soon as the reason is really gone.
void ReleaseNeedsARealReason()
{
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.holding = true;
    facts.releaseSeconds = 15;

    assert(!ai::ReleaseDue(facts));                 // nothing is out of range yet
    facts.outOfRangeSeconds = 14;
    assert(!ai::ReleaseDue(facts));                 // inside the delay
    facts.outOfRangeSeconds = 15;
    assert(ai::ReleaseDue(facts));                  // the boss has been gone for the whole delay

    // A boss inside the wider release range keeps the set, however long the bot has stood there: the arming range's edge
    // is not a release.
    facts.bossWithinReleaseRange = true;
    facts.listedBossAlive = true;
    facts.outOfRangeSeconds = 300;
    assert(!ai::ReleaseDue(facts));

    // Reasons that need no delay.
    facts.bossWithinReleaseRange = false;
    facts.outOfRangeSeconds = 0;
    facts.mapChanged = true;
    assert(ai::ReleaseDue(facts));                  // left the map the set went on for
    facts.mapChanged = false;
    facts.eligible = false;
    assert(ai::ReleaseDue(facts));                  // left the group, or no real player left in it
    facts.eligible = true;
    facts.enabled = false;
    assert(ai::ReleaseDue(facts));                  // the feature was switched off

    // A dead or fighting bot cannot move pieces: the host keeps the hold and retries once it can.
    facts.enabled = true;
    facts.alive = false;
    assert(!ai::ReleaseDue(facts));
    facts.alive = true;
    facts.inCombat = true;
    assert(!ai::ReleaseDue(facts));
    facts.inCombat = false;
    facts.holding = false;
    assert(!ai::ReleaseDue(facts));                 // nothing is held
}

// The review's zero-delay case: with ReleaseSeconds = 0 the set stays while the boss is inside the release range. The
// old rule compared "0 seconds since the boss was seen" with a 0 delay, so it took the set off under the boss's nose.
void AZeroDelayNeverReleasesOnTopOfTheBoss()
{
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.holding = true;
    facts.listedBossAlive = true;
    facts.bossWithinReleaseRange = true;
    facts.releaseSeconds = 0;
    assert(!ai::ReleaseDue(facts));
    facts.outOfRangeSeconds = 300;                  // even a clock that says "long ago"
    assert(!ai::ReleaseDue(facts));

    // The boss is dead or gone: now the 0 delay means "as soon as the reason is gone".
    facts.listedBossAlive = false;
    facts.bossWithinReleaseRange = false;
    facts.outOfRangeSeconds = 0;
    assert(ai::ReleaseDue(facts));

    // Alive but beyond the wider range: the same, at once.
    facts.listedBossAlive = true;
    assert(ai::ReleaseDue(facts));
}

// The state machine with hysteresis: the bot paces around the arming range's edge (60 yd) without leaving the wider
// release range (80 yd). One arm, no release, however many times it crosses the edge; a release that keyed off the
// arming range alone flapped once per passage. Then the clock is shown to be real: staying beyond the release range
// longer than the delay does release the set.
void WalkingAcrossTheArmingEdgeDoesNotFlap()
{
    ai::ReleaseState state;
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.releaseSeconds = 15;
    facts.listedBossAlive = true;

    float const armRange = 60.0f;
    float const releaseRange = float(ai::ReleaseRangeYd(60));
    int arms = 0;
    int releases = 0;
    for (int tick = 0; tick < 240; ++tick)          // four minutes of pacing
    {
        facts.now = 1000 + std::uint32_t(tick);
        // 30 s inside the arming range, 30 s outside it but inside the release range, and so on.
        float const distance = (tick % 60 < 30) ? 55.0f : 78.0f;
        facts.bossWithinReleaseRange = distance <= releaseRange;
        if (!facts.holding)
        {
            if (ai::MayArm(facts.enabled, facts.alive, facts.inCombat, facts.holding, facts.eligible, distance <= armRange))
            {
                ++arms;                             // the host puts the set on
                facts.holding = true;
            }
            continue;
        }
        if (state.Due(facts))
        {
            ++releases;
            facts.holding = false;
        }
    }
    assert(arms == 1);                              // one arm for the whole pacing, not one per passage
    assert(releases == 0);

    // The clock is real: 15 s beyond the release range is the reason, so the set comes off.
    for (int tick = 0; tick < 20; ++tick)
    {
        facts.now = 1240 + std::uint32_t(tick);
        facts.bossWithinReleaseRange = false;
        facts.holding = true;
        if (state.Due(facts))
        {
            ++releases;
            facts.holding = false;
            break;
        }
    }
    assert(releases == 1);
}

// A wipe with the boss alive keeps the set through the death, the ghost and the run back from the graveyard: the state's
// clock runs far past the delay, but neither the ghost nor the distance releases anything. Only the boss being gone (or
// the bot leaving the map or the group) does.
void AWipeKeepsTheSetUntilTheBossIsGone()
{
    // The same walk-away without a death is a normal distance release: the wipe flag is what a death adds.
    {
        ai::ReleaseState walked;
        ai::ReleaseFacts away;
        away.enabled = true;
        away.eligible = true;
        away.alive = true;
        away.holding = true;
        away.listedBossAlive = true;
        away.bossWithinReleaseRange = true;
        away.releaseSeconds = 15;
        away.now = 500;
        assert(!walked.Due(away));
        away.bossWithinReleaseRange = false;
        away.now += 15;
        assert(!walked.Due(away));                  // the clock starts at the first tick that sees the boss gone
        away.now += 15;
        assert(walked.Due(away));                   // alive and walking away: the delay is enough
    }

    ai::ReleaseState state;
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.holding = true;
    facts.listedBossAlive = true;
    facts.bossWithinReleaseRange = true;
    facts.releaseSeconds = 15;
    facts.now = 100;

    assert(!state.Due(facts));                      // the pull is on, the boss is right there
    facts.alive = false;
    facts.wiped = true;                             // the tick saw the death
    for (std::uint32_t step = 0; step < 10; ++step)
    {
        facts.now += 10;
        assert(!state.Due(facts));                  // a dead bot cannot move pieces
    }
    // Ghost at the graveyard, then raised and running back: the body and the boss are far behind.
    facts.alive = true;
    facts.bossWithinReleaseRange = false;
    for (std::uint32_t step = 0; step < 30; ++step)
    {
        facts.now += 10;
        assert(!state.Due(facts));                  // 300 s past the delay and still held: the boss is alive
    }
    // Back at the fight: the brain clears the wipe, the fight goes on in the same set.
    facts.bossWithinReleaseRange = true;
    facts.now += 1;
    assert(!state.Due(facts));
    facts.wiped = false;
    assert(!state.Due(facts));

    // The boss dies: the reason is really gone, and the delay runs from the first tick that saw it gone.
    facts.listedBossAlive = false;
    facts.bossWithinReleaseRange = false;
    facts.now += 1;
    assert(!state.Due(facts));
    facts.now += 15;
    assert(state.Due(facts));
}
} // namespace

// Round 3 (M1): the release is about the boss the set was armed for and its school. A boss of another school at the
// arming distance is a reason to take the held set off, even while a boss of the held school is alive elsewhere on the
// map and the bot died wearing it: the next boss is not this set's fight, and the set must be off before that pull.
void ASecondSchoolsBossReleasesTheHeldSet()
{
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.holding = true;
    facts.wiped = true;                             // the bot died on the fire boss
    facts.listedBossAlive = true;                   // another fire boss is alive on the map
    facts.bossWithinReleaseRange = false;           // ... but not near the bot
    facts.otherSchoolBossInArmRange = true;         // a shadow boss is right there
    facts.releaseSeconds = 15;
    facts.now = 1000;

    ai::ReleaseState state;
    assert(state.Due(facts));                       // the fire set comes off now, not after the shadow pull

    // While a boss of the held school is inside the release range the set stays: the second boss does not win at once,
    // so pacing between two bosses that stand close does not flap.
    facts.bossWithinReleaseRange = true;
    facts.listedBossAlive = true;
    assert(!ai::ReleaseDue(facts));
}

// Round 3 (M2): an armed boss whose grid is unloaded is not a dead boss. The core drops an empty grid after a few
// minutes, and a raid waiting out a wipe at the entrance must not take the set off for it.
void AnUnloadedBossIsNotADeadBoss()
{
    ai::ReleaseState state;
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.holding = true;
    facts.releaseSeconds = 15;
    facts.armedBossUnloaded = true;
    facts.listedBossAlive = true;                   // unknown is alive
    facts.bossWithinReleaseRange = false;           // the boss's grid is gone, so nothing answers "in range"
    facts.now = 200;
    assert(!state.Due(facts));
    for (std::uint32_t step = 0; step < 40; ++step)
    {
        facts.now += 15;
        assert(!state.Due(facts));                  // ten minutes outside and the set is still on
    }

    // A delay of 0 is "as soon as the reason is gone", and an unloaded boss is not gone: the set stays.
    {
        ai::ReleaseState fresh;
        ai::ReleaseFacts zero;
        zero.enabled = true;
        zero.eligible = true;
        zero.alive = true;
        zero.holding = true;
        zero.releaseSeconds = 0;
        zero.armedBossUnloaded = true;
        zero.listedBossAlive = true;
        zero.bossWithinReleaseRange = false;
        zero.now = 900;
        assert(!fresh.Due(zero));
    }

    // The boss's spawn is recorded dead (or it loads again as a corpse): the clock starts on the tick that sees it,
    // and the delay means what the setting says from there.
    facts.armedBossUnloaded = false;
    facts.listedBossAlive = false;
    facts.now += 15;
    assert(!state.Due(facts));
    facts.now += 15;
    assert(state.Due(facts));
}

// Round 3 (L1): the release delay runs from the moment the reason was first seen gone. The trigger is non-combat only,
// so the state's clock must not keep counting through the fight: after a kill the set comes off ReleaseSeconds after
// the kill, not on the first out-of-combat tick.
void TheReleaseDelayStartsWhenTheReasonIsFirstSeenGone()
{
    ai::ReleaseState state;
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.holding = true;
    facts.releaseSeconds = 15;
    facts.listedBossAlive = true;
    facts.bossWithinReleaseRange = true;
    facts.now = 100;
    assert(!state.Due(facts));

    // The pull: 300 s of fight in which the trigger never ran, and the boss dies.
    facts.now = 400;
    facts.listedBossAlive = true;                   // another boss of the school is alive elsewhere on the map
    facts.bossWithinReleaseRange = false;
    assert(!state.Due(facts));                      // the clock starts here, not 300 s ago
    facts.now = 414;
    assert(!state.Due(facts));
    facts.now = 415;
    assert(state.Due(facts));
}

// L2/R4: a new instance of the same raid is a new map, and the map the set went on for belongs to the hold: the host
// answers it (facts.mapChanged), not the trigger's first evaluation. A trigger rebuilt mid-hold (a role or master change
// builds a new one) must release at once instead of adopting the bot's new location as the arming map and keeping a set
// for a fight it does not belong to.
void ALeftMapReleasesWithAFreshBrain()
{
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.holding = true;
    facts.releaseSeconds = 15;
    facts.listedBossAlive = true;                   // the armed boss is not loaded here, so it is unknown, not dead
    facts.armedBossUnloaded = true;
    facts.bossWithinReleaseRange = false;
    facts.mapChanged = true;                        // the hold's map and instance, asked of the bot's location
    facts.now = 700;

    ai::ReleaseState fresh;
    assert(fresh.Due(facts));                       // the first evaluation of a rebuilt trigger, not after a delay

    // A hold whose map is the bot's own (a store row read back at login) still leaves by the delay.
    facts.mapChanged = false;
    assert(!fresh.Due(facts));
    facts.armedBossUnloaded = false;
    facts.listedBossAlive = false;
    facts.now += 1;
    assert(!fresh.Due(facts));                      // the clock starts at the first tick that sees the reason gone
    facts.now += 15;
    assert(fresh.Due(facts));
}

// The trigger's other half: the wipe flag is cleared when the bot is back inside the release range, not merely when a
// boss of its school is alive somewhere on the map (clearing it early would let the graveyard run take the set off).
void TheWipeFlagClearsOnlyBackAtTheFight()
{
    ai::ReleaseState state;
    ai::ReleaseFacts facts;
    facts.enabled = true;
    facts.eligible = true;
    facts.alive = true;
    facts.holding = true;
    facts.releaseSeconds = 15;
    facts.wiped = true;
    facts.listedBossAlive = true;
    facts.bossWithinReleaseRange = true;
    facts.now = 500;
    assert(!state.Due(facts));
    assert(facts.clearWiped);                       // right at the boss: the fight goes on

    // The ghost and the graveyard: the boss is alive on the map but the bot is far from it.
    facts.bossWithinReleaseRange = false;
    facts.now = 510;
    assert(!state.Due(facts));                      // the wipe still holds
    assert(!facts.clearWiped);                      // ... and the flag stays set for the run back
    assert(facts.wiped);
}

int main()
{
    TankKeepsArmourSlots();
    TrinketNeverSwapped();
    GainBelowFiveIgnored();
    PinnedPieceStays();
    BestOfTwoRingsBothFingers();
    NoSchoolNoPlan();
    RestoreLeavesADeadBotsHold();
    PartialRestoreKeepsTheRest();
    RetryNeverStopsWhileTheBotCanMove();
    BackoffWaitsUntilTheBagFrees();
    DisableWaitsForABotThatCanMove();
    DisableReleasesTheHold();
    AStoredHoldIsRecoveredOnLogin();
    OnlyARequestedReleaseIsRetried();
    ArmNeedsAListedBossInRangeAndNoHold();
    ReleaseNeedsARealReason();
    AZeroDelayNeverReleasesOnTopOfTheBoss();
    WalkingAcrossTheArmingEdgeDoesNotFlap();
    AWipeKeepsTheSetUntilTheBossIsGone();
    ASecondSchoolsBossReleasesTheHeldSet();
    AnUnloadedBossIsNotADeadBoss();
    TheReleaseDelayStartsWhenTheReasonIsFirstSeenGone();
    TheWipeFlagClearsOnlyBackAtTheFight();
    ALeftMapReleasesWithAFreshBrain();
    std::cout << "PASS: test_resist_gear_policy (24 cases)" << std::endl;
    return 0;
}
