#include "playerbot/playerbot.h"
#include "ResistGearTriggers.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/TbCompatResist.h"
#include "playerbot/policy/raid/ResistArmPolicy.h"

using namespace ai;

bool ResistGearDueTrigger::IsActive()
{
    if (!bot)
        return false;
    bool const enabled = ResistGearEnabledCompat();
    bool const alive = sServerFacade.IsAlive(bot);
    bool const inCombat = sServerFacade.IsInCombat(bot);
    bool const holding = ResistGearHoldingCompat(bot);
    bool const eligible = ResistGearEligibleCompat(bot);
    // The map walk is the expensive part: ask it only for a bot that could take a set, and only for the nearest listed
    // boss in the arming range (that is the set that belongs here).
    bool const bossInRange = enabled && alive && !inCombat && !holding && eligible
        && ResistGearListedBossWithinCompat(bot, ResistGearRangeCompat()).Found();
    return ai::MayArm(enabled, alive, inCombat, holding, eligible, bossInRange);
}

bool ResistGearReleaseTrigger::IsActive()
{
    // A hold whose release is already in flight belongs to the host's world tick (it spaces the passes and never drops
    // the hold): asking again every tick would queue a restore per tick and lose that spacing.
    if (!bot || !ResistGearHoldingCompat(bot) || ResistGearReleasingCompat(bot))
    {
        state.Reset();
        return false;
    }

    ReleaseFacts facts;
    facts.now = ResistGearNowSecondsCompat();   // the world tick's clock: a release delay is not a wall clock
    facts.enabled = ResistGearEnabledCompat();
    facts.eligible = ResistGearEligibleCompat(bot);
    facts.alive = sServerFacade.IsAlive(bot);
    facts.inCombat = sServerFacade.IsInCombat(bot);
    facts.holding = true;
    facts.releaseSeconds = ResistGearReleaseSecondsCompat();
    // The hold's own boss and school: the arming range names the set that belongs here (the nearest listed boss), the
    // wider release range answers "still at this fight", and an armed boss whose grid the core dropped is unknown, not
    // dead. The host answers all of it from one walk of the map's creatures, cached for a second: no per-bot scan.
    ai::HeldBossFacts const bosses = ResistGearHeldBossFactsCompat(bot, ResistGearRangeCompat(),
        ai::ReleaseRangeYd(ResistGearRangeCompat()));
    facts.listedBossAlive = bosses.alive;
    facts.bossWithinReleaseRange = bosses.withinReleaseRange;
    facts.armedBossUnloaded = bosses.unloaded;
    facts.otherSchoolBossInArmRange = bosses.otherSchoolNearest;
    // The hold names the map and instance the set went on for: the bot leaving them is a release reason that owes
    // nothing to this trigger's own history (a role or master change builds a new one mid-hold).
    facts.mapChanged = bosses.mapChanged;
    facts.wiped = ResistGearWipedCompat(bot);

    bool const due = state.Due(facts);
    // Back at the fight: the wipe is over, so a later walk-away may take the set off. The state decides what "back"
    // means (the release range, not merely a live boss somewhere on the map), so this glue cannot lose the protection.
    if (facts.clearWiped)
        ResistGearClearWipedCompat(bot);
    return due;
}
