#include "playerbot/playerbot.h"
#include "ResistGearTriggers.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/TbCompatResist.h"
#include "playerbot/policy/raid/ResistArmPolicy.h"
#include "playerbot/strategy/generic/ResistGearStrategy.h"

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
    // The scan is the expensive part (it walks the units the bot can see): only run it for a bot that could take a set.
    bool const listedBossInRange = enabled && alive && !inCombat && !holding && eligible
        && ListedBossSchoolInRange(ai, float(ResistGearRangeCompat())) != 0;
    return ai::MayArm(enabled, alive, inCombat, holding, eligible, listedBossInRange);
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
    facts.now = uint32(time(0));
    facts.mapId = bot->GetMapId();
    facts.enabled = ResistGearEnabledCompat();
    facts.eligible = ResistGearEligibleCompat(bot);
    facts.alive = sServerFacade.IsAlive(bot);
    facts.inCombat = sServerFacade.IsInCombat(bot);
    facts.holding = true;
    facts.releaseSeconds = ResistGearReleaseSecondsCompat();
    // The release range is wider than the arming one (one state machine with hysteresis, so the arming range's edge
    // never takes the set off and puts it back on). The host answers both boss facts from one walk of the map's
    // creatures, cached for a second: this is no per-bot scan.
    facts.listedBossAlive = ResistGearListedBossAliveCompat(bot);
    facts.bossWithinReleaseRange = facts.listedBossAlive
        && ResistGearListedBossWithinCompat(bot, ai::ReleaseRangeYd(ResistGearRangeCompat()));
    facts.wiped = ResistGearWipedCompat(bot);

    bool const due = state.Due(facts);
    // Back at the fight: the wipe is over, so a later walk-away may take the set off.
    if (facts.bossWithinReleaseRange && facts.wiped)
        ResistGearClearWipedCompat(bot);
    return due;
}
