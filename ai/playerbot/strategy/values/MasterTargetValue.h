#pragma once
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"
#include "../../../../runtime/CommandedGroupQuery.h"

namespace ai
{
    class MasterTargetValue : public UnitCalculatedValue
	{
	public:
        MasterTargetValue(PlayerbotAI* ai, std::string name = "master target") : UnitCalculatedValue(ai, name) {}

        virtual Unit* Calculate() override
        {
            // A commanded bot follows its commander when the commander is in the world on the bot's map;
            // otherwise it follows the group master.
            Player* const bot = ai->GetBot();
            if (bot && TortoiseBots::BotCommands::IsInCommandedGroup(bot))
            {
                Player* const commander = ai->GetMaster();
                if (commander && commander != bot && commander->IsInWorld() && commander->GetMapId() == bot->GetMapId())
                    return commander;
            }
            return ai->GetGroupMaster();
        }
    };
}
