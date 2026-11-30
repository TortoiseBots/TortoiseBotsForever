#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"
#include "Group.h"
#include "../../runtime/BotManager.h"

namespace ai
{
    // The `give leader` whisper word: hands the bot's party leadership to the player who asked.
    class GiveLeaderAction : public ChatCommandAction
    {
    public:
        GiveLeaderAction(PlayerbotAI* ai, std::string message = "Lead the way!") : ChatCommandAction(ai, "give leader"), message(message) {}

        virtual bool Execute(Event& event) override
        {
            Player* passLeaderTo = event.GetOwner();
            Group* group = bot->GetGroup();
            if (passLeaderTo && passLeaderTo != bot && group && group->IsLeader(bot->GetGUID()) && group->IsMember(passLeaderTo->GetGUID()))
            {
                group->ChangeLeader(passLeaderTo->GetGUID());

                if (!message.empty())
                    ai->TellPlayerNoFacing(passLeaderTo, message);

                if (TortoiseBots::BotManager::Instance().IsRandomBot(bot->GetGUID()))
                {
                    ai->ResetStrategies();
                    ai->Reset();
                }

                return true;
            }

            ai->TellPlayer(passLeaderTo, "I am not leading your group", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            return false;
        }

        virtual bool isUsefulWhenStunned() override { return true; }

    protected:
        std::string message;
    };
}
