#include "playerbot/playerbot.h"
#include "ResistGearTriggers.h"
#include "playerbot/ServerFacade.h"
#include "host/TbResistGear.h"
#include "playerbot/policy/raid/ResistArmPolicy.h"

using namespace ai;

namespace
{
    // The nearest listed boss inside `range` of the bot, in the shape the arming policy reads.
    ai::ListedBoss NearestListedBoss(Player* bot, uint32 range)
    {
        TortoiseBots::resistgear::BossInRange const boss = TortoiseBots::resistgear::NearestListedBossWithin(bot, range);
        ai::ListedBoss listed;
        listed.entry = boss.entry;
        listed.school = boss.school;
        listed.distance = boss.distance;
        return listed;
    }

    // The held set's own boss and school, in the shape the release policy reads.
    ai::HeldBossFacts HeldBossFactsFor(Player* bot, uint32 armRange, uint32 releaseRange)
    {
        TortoiseBots::resistgear::HeldBossFacts const held = TortoiseBots::resistgear::HeldBossFactsFor(bot, armRange, releaseRange);
        ai::HeldBossFacts facts;
        facts.alive = held.alive;
        facts.withinReleaseRange = held.withinReleaseRange;
        facts.unloaded = held.unloaded;
        facts.otherSchoolNearest = held.otherSchoolNearest;
        facts.mapChanged = held.mapChanged;
        return facts;
    }
}  // namespace

bool ResistGearDueTrigger::IsActive()
{
    if (!bot)
        return false;
    bool const enabled = TortoiseBots::resistgear::Enabled();
    bool const alive = sServerFacade.IsAlive(bot);
    bool const inCombat = sServerFacade.IsInCombat(bot);
    bool const holding = TortoiseBots::resistgear::Holding(bot);
    bool const eligible = TortoiseBots::resistgear::Eligible(bot);
    // The map walk is the expensive part: ask it only for a bot that could take a set, and only for the nearest listed
    // boss in the arming range (that is the set that belongs here).
    bool const bossInRange = enabled && alive && !inCombat && !holding && eligible
        && NearestListedBoss(bot, TortoiseBots::resistgear::Range()).Found();
    return ai::MayArm(enabled, alive, inCombat, holding, eligible, bossInRange);
}

bool ResistGearReleaseTrigger::IsActive()
{
    // A hold whose release is already in flight belongs to the host's world tick (it spaces the passes and never drops
    // the hold): asking again every tick would queue a restore per tick and lose that spacing.
    if (!bot || !TortoiseBots::resistgear::Holding(bot) || TortoiseBots::resistgear::Releasing(bot))
    {
        state.Reset();
        return false;
    }

    ReleaseFacts facts;
    facts.now = TortoiseBots::resistgear::NowSeconds();   // the world tick's clock: a release delay is not a wall clock
    facts.enabled = TortoiseBots::resistgear::Enabled();
    facts.eligible = TortoiseBots::resistgear::Eligible(bot);
    facts.alive = sServerFacade.IsAlive(bot);
    facts.inCombat = sServerFacade.IsInCombat(bot);
    facts.holding = true;
    facts.releaseSeconds = TortoiseBots::resistgear::ReleaseSeconds();
    // The hold's own boss and school: the arming range names the set that belongs here (the nearest listed boss), the
    // wider release range answers "still at this fight", and an armed boss whose grid the core dropped is unknown, not
    // dead. The host answers all of it from one walk of the map's creatures, cached for a second: no per-bot scan.
    ai::HeldBossFacts const bosses = HeldBossFactsFor(bot, TortoiseBots::resistgear::Range(),
        ai::ReleaseRangeYd(TortoiseBots::resistgear::Range()));
    facts.listedBossAlive = bosses.alive;
    facts.bossWithinReleaseRange = bosses.withinReleaseRange;
    facts.armedBossUnloaded = bosses.unloaded;
    facts.otherSchoolBossInArmRange = bosses.otherSchoolNearest;
    // The hold names the map and instance the set went on for: the bot leaving them is a release reason that owes
    // nothing to this trigger's own history (a role or master change builds a new one mid-hold).
    facts.mapChanged = bosses.mapChanged;
    facts.wiped = TortoiseBots::resistgear::Wiped(bot);

    bool const due = state.Due(facts);
    // Back at the fight: the wipe is over, so a later walk-away may take the set off. The state decides what "back"
    // means (the release range, not merely a live boss somewhere on the map), so this glue cannot lose the protection.
    if (facts.clearWiped)
        TortoiseBots::resistgear::ClearWiped(bot);
    return due;
}
