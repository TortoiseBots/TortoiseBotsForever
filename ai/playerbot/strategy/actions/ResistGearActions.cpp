#include "playerbot/playerbot.h"
#include "ResistGearActions.h"
#include "playerbot/TbCompatResist.h"
#include "playerbot/strategy/generic/ResistGearStrategy.h"

using namespace ai;

bool ResistGearOnAction::isUseful()
{
    return ResistGearEnabledCompat() && !ResistGearHoldingCompat(bot);
}

bool ResistGearOnAction::Execute(Event&)
{
    ai::ListedBoss const boss = ResistGearListedBossWithinCompat(bot, ResistGearRangeCompat());
    if (!boss.Found())
        return false;
    return ResistGearApplyCompat(bot, boss.school, boss.entry);
}

bool ResistGearOffAction::isUseful()
{
    // One ask per hold: a release that did not finish is the world tick's to retry.
    return ResistGearHoldingCompat(bot) && !ResistGearReleasingCompat(bot);
}

bool ResistGearOffAction::Execute(Event&)
{
    return ResistGearRestoreCompat(bot, "release");
}
