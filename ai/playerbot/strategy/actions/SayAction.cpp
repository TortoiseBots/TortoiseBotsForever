#include "playerbot/playerbot.h"
#include "host/TbBotSay.h"
#include "host/TbBotSayPure.h"
#include "SayAction.h"

using namespace ai;

bool SayAction::Execute(Event& /*event*/)
{
    if (qualifier.empty() || !tbhost::botsay::Enabled())
        return false;

    std::string text = tbhost::botsay::Line(qualifier, urand(0, 15));
    if (text.empty() || !ai->Say(text))
        return false;

    SET_AI_VALUE2(time_t, "last said", qualifier, time(nullptr));
    return true;
}

bool SayAction::isUseful()
{
    if (qualifier.empty() || !tbhost::botsay::Enabled())
        return false;
    if (!ai->AllowActivity())
        return false;
    if (ai->HasStrategy("silent", BotState::BOT_STATE_NON_COMBAT))
        return false;
    return TortoiseBots::botsay::pure::MaySay(AI_VALUE2(time_t, "last said", qualifier), time(nullptr));
}

bool SpeakAction::Execute(Event& event)
{
    bool botsTalkLikePlayers = true;

    std::string text = event.GetParam();
    if (text.find("/y ") == 0)
        ai->Yell(text.substr(3), botsTalkLikePlayers);
    else if (text.find("/p ") == 0)
        ai->SayToParty(text.substr(3), botsTalkLikePlayers);
    else if (text.find("/r ") == 0)
        ai->SayToRaid(text.substr(3));
    else if (text.find("/g ") == 0)
        ai->SayToGuild(text.substr(3), botsTalkLikePlayers);
    else if (text.find("/s ") == 0)
        ai->Say(text.substr(3), botsTalkLikePlayers);
    else if (text.find("/1 ") == 0)
        ai->SayToGeneral(text.substr(3));
    else if (text.find("/2 ") == 0)
        ai->SayToTrade(text.substr(3));
    else if (text.find("/3 ") == 0)
        ai->SayToLocalDefense(text.substr(3));
    else if (text.find("/4 ") == 0)
        ai->SayToLFG(text.substr(3));
    else
        ai->Say(text, botsTalkLikePlayers);

    return true;
}
