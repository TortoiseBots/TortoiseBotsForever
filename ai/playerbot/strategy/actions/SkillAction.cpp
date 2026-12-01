#include "playerbot/playerbot.h"
#include "SkillAction.h"
#include "DB2Stores.h"

using namespace ai;

bool SkillAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    std::string cmd = event.GetParam();

    bool unlearn = (cmd.find("unlearn ") == 0);
    std::string skillName = unlearn ? cmd.substr(8) : cmd;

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
            if (unlearn)
            {
                SkillRaceClassInfoEntry const* raceClass = sDB2Manager.GetSkillRaceClassInfo(id, bot->GetRace(), bot->GetClass());
                if (!raceClass || !(raceClass->Flags & SKILL_FLAG_UNLEARNABLE))
                {
                    std::ostringstream out;
                    out << "Unable to unlearn " << ChatHelper::formatSkill(id, bot);
                    ai->TellPlayerNoFacing(requester, out);
                    return false;
                }

                bot->SetSkill(id, 0, 0, 0);

                std::ostringstream out;
                out << "Unlearned " << ChatHelper::formatSkill(id, bot);
                ai->TellPlayerNoFacing(requester, out);
                return true;
            }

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
