
#include "playerbot/playerbot.h"
#include "AttackerWithoutAuraTargetValue.h"
#include "TargetValue.h"
#include "CcMarkHoldPolicy.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/strategy/warlock/WarlockSpreadTargeting.h"

using namespace ai;

Unit* WarlockSpreadAttackerTargetValue::Calculate()
{
    return ai::warlock::WarlockSpreadAttackerTarget(ai, qualifier, auraCheckIsOwner, capCheckIsOwner,
                                                    raidUtility, ignoreHealth);
}

namespace ai
{
bool DotTargetBlockedByCc(PlayerbotAI* botAi, Unit* unit)
{
    CcGuard ccGuard(botAi);
    bool const ccMarkOrControlled = sPlayerbotAIConfig.dungeonRunAutoCc &&
        (ccGuard.IsCcMarkedUnit(unit) || ccGuard.IsCrowdControlledUnit(unit));
    return !CcDotTargetAllowed(sPlayerbotAIConfig.dungeonRunAutoCc, ccGuard.IsHeldCcMark(unit), ccMarkOrControlled);
}
}

Unit* BaneOfHavocTargetValue::Calculate()
{
    std::list<ObjectGuid> attackers = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();
    Unit* target = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();

    Unit* best = NULL;
    for (std::list<ObjectGuid>::iterator i = attackers.begin(); i != attackers.end(); ++i)
    {
        Unit* unit = ai->GetUnit(*i);
        if (!unit || unit == target || !unit->IsAlive())
            continue;
        if (bot->GetDistance(unit) > ai->GetRange("spell"))
            continue;
        if (DotTargetBlockedByCc(ai, unit))
            continue;

        if (!best || unit->GetHealth() > best->GetHealth() ||
            (unit->GetHealth() == best->GetHealth() && unit->GetObjectGuid() < best->GetObjectGuid()))
            best = unit;
    }
    return best;
}

Unit* AttackerWithoutAuraTargetValue::Calculate()
{
    std::list<ObjectGuid> attackers = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();
    Unit* target = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    for (std::list<ObjectGuid>::iterator i = attackers.begin(); i != attackers.end(); ++i)
    {
        Unit* unit = ai->GetUnit(*i);
        if (!unit || unit == target)
            continue;

        // DoT spreading skips a held CC mark: the DoT ticks would break
        // the sheep the moment it lands. With the run's automatic crowd
        // control on, no DoT goes on a CC mark or a unit already under
        // damage-breakable CC either (CcDotTargetAllowed).
        if (DotTargetBlockedByCc(ai, unit))
            continue;

        if (bot->GetDistance(unit) > ai->GetRange("spell"))
            continue;

        if (!ai->HasAura(qualifier, unit, false, checkIsOwner))
            return unit;
    }

    return NULL;
}
