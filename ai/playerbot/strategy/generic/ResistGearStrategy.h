// The resistance-gear swap's brain rows (issue #20 round 2): a non-combat strategy that puts a bot's resistance pieces
// on while a listed raid boss is alive inside the arming range and takes them off again when that boss is gone, or when
// the boss at hand asks for another school. The host (forever/src/host/TbResistGear.*) owns the swap, the hold and the
// store; these rows only decide WHEN to ask, and the rules for that are pure (policy/raid/ResistArmPolicy.h).
//
// Nothing here touches a rotation, a talent or a stat weight: the only thing the rows change is which of the pieces the
// bot already owns it wears, and only between a boss's approach and the release delay after the boss is gone.
#pragma once

#include "playerbot/strategy/generic/NonCombatStrategy.h"

namespace ai
{
    class ResistGearStrategy : public NonCombatStrategy
    {
    public:
        ResistGearStrategy(PlayerbotAI* ai) : NonCombatStrategy(ai) {}
        int GetType() override { return STRATEGY_TYPE_NONCOMBAT; }
        std::string getName() override { return "resist gear"; }

    private:
        void InitNonCombatTriggers(std::list<TriggerNode*>& triggers) override;
    };
}
