#include "playerbot/playerbot.h"
#include "ResistGearActions.h"
#include "host/TbResistGear.h"

using namespace ai;

bool ResistGearOnAction::isUseful()
{
    return TortoiseBots::resistgear::Enabled() && !TortoiseBots::resistgear::Holding(bot);
}

bool ResistGearOnAction::Execute(Event&)
{
    TortoiseBots::resistgear::BossInRange const found = TortoiseBots::resistgear::NearestListedBossWithin(bot, TortoiseBots::resistgear::Range());
    ai::ListedBoss boss;
    boss.entry = found.entry;
    boss.school = found.school;
    boss.distance = found.distance;
    if (!boss.Found())
        return false;
    return TortoiseBots::resistgear::Apply(bot, boss.school, boss.entry);
}

bool ResistGearOffAction::isUseful()
{
    // One ask per hold: a release that did not finish is the world tick's to retry.
    return TortoiseBots::resistgear::Holding(bot) && !TortoiseBots::resistgear::Releasing(bot);
}

bool ResistGearOffAction::Execute(Event&)
{
    return TortoiseBots::resistgear::Restore(bot, "release");
}
