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
        tracking = false;
        return false;
    }

    time_t const now = time(0);
    if (!tracking)
    {
        // The set just went on: the map it went on for and the clock start here, so a fresh set is never released
        // before its release delay has really passed.
        tracking = true;
        armedMapId = bot->GetMapId();
        lastListedBoss = now;
    }
    if (ListedBossSchoolInRange(ai, float(ResistGearRangeCompat())) != 0)
        lastListedBoss = now;

    uint32 const seconds = uint32(now > lastListedBoss ? now - lastListedBoss : 0);
    bool const mapChanged = bot->GetMapId() != armedMapId;
    return ai::ReleaseDue(true, sServerFacade.IsAlive(bot), sServerFacade.IsInCombat(bot), mapChanged,
        seconds, ResistGearReleaseSecondsCompat());
}
