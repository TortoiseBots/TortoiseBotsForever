#include "playerbot/playerbot.h"
#include "host/TbTalents.h"
#include "ChangeTalentsAction.h"

#include <algorithm>
#include <cctype>

using namespace ai;

bool ChangeTalentsAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : ai->GetMaster();

    std::string option = event.GetParam();
    std::transform(option.begin(), option.end(), option.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    bool reset = false;
    if (!option.empty())
    {
        if (option == "reset" || option == "respec")
            reset = true;
        else
        {
            ai->TellPlayer(requester, "Usage: talents [reset]");
            return true;
        }
    }

    if (bot->GetLevel() < 10)
    {
        ai->TellPlayer(requester, "I have no talent points before level 10.");
        return true;
    }

    TortoiseBots::talents::TalentsReport const report = TortoiseBots::talents::Apply(bot, reset);
    if (reset && !report.respecced)
    {
        ai->TellPlayer(requester, "I could not re-spend a point; I kept my old build.");
        return true;
    }
    if (report.tab < 0 && report.spent == 0 && report.free == 0)
    {
        ai->TellPlayer(requester, "I have no active talent build.");
        return true;
    }
    ai->TellPlayer(requester, "My talents: " + TortoiseBots::talents::Describe(bot, report));
    return true;
}
