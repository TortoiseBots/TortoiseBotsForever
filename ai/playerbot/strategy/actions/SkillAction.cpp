#include "playerbot/playerbot.h"
#include "SkillAction.h"

using namespace ai;

bool SkillAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    std::string cmd = event.GetParam();

    if (cmd.find("unlearn ") == 0)
    {
        ai->TellPlayer(requester, "I cannot unlearn a skill", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    std::string skillName = cmd;

    std::wstring wnamepart;
    if (!Utf8toWStr(skillName, wnamepart))
        return false;

    std::set<uint32> skillIds = ChatHelper::ExtractAllSkillIds(skillName);
    wstrToLower(wnamepart);

    int preferredLoc = 0;
    if (requester && requester->GetSession())
        preferredLoc = int(requester->GetSession()->GetSessionDbcLocale());
    else if (bot && bot->GetSession())
        preferredLoc = int(bot->GetSession()->GetSessionDbcLocale());
    if (preferredLoc < 0 || preferredLoc >= int(TOTAL_LOCALES) || preferredLoc == int(LOCALE_none))
        preferredLoc = 0;

    bool skillFound = false;
    for (uint32 id = 0; id < sSkillLineStore.GetNumRows(); ++id)
    {
        if (!bot->HasSkill(id))
            continue;

        SkillLineEntry const* skillInfo = sSkillLineStore.LookupEntry(id);
        if (!skillInfo)
            continue;

        int loc = preferredLoc;

        if (!skillName.empty() && skillIds.empty())
        {
            std::string name = skillInfo->DisplayName[LocaleConstant(loc)];
            if (name.empty())
                continue;

            // A failed search leaves loc at TOTAL_LOCALES, which the match test below reads as "no match".
            if (!Utf8FitTo(name, wnamepart))
            {
                loc = 0;
                for (; loc < TOTAL_LOCALES; ++loc)
                {
                    if (loc == preferredLoc)
                        continue;

                    name = skillInfo->DisplayName[LocaleConstant(loc)];
                    if (name.empty())
                        continue;

                    if (Utf8FitTo(name, wnamepart))
                        break;
                }
            }
        }

        if (skillName.empty() || skillIds.find(id) != skillIds.end() || (loc < TOTAL_LOCALES && skillIds.empty()))
        {
            ai->TellPlayerNoFacing(requester, ChatHelper::formatSkill(id, bot));
            skillFound = true;
        }
    }

    if (!skillFound)
    {
        if (skillName.empty())
            ai->TellPlayerNoFacing(requester, "I do not have any skills");
        else
            ai->TellPlayerNoFacing(requester, "I do not have " + skillName);
        return false;
    }

    return true;
}
