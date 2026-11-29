#include "playerbot/playerbot.h"
#include "FactionAction.h"

using namespace ai;

bool FactionAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    std::string cmd = event.GetParam();

    bool setWar = (cmd.find("+atwar") == 0);
    bool removeWar = (cmd.find("-atwar") == 0);

    // The nowar strategy asks for the removal itself, once its trigger sees an at-war faction.
    if (event.getSource() == "at war")
        removeWar = true;

    std::string factionName;
    if ((setWar || removeWar) && cmd.size() > 6)
        factionName = cmd.substr(7);

    std::wstring wnamepart;
    if (!Utf8toWStr(factionName, wnamepart))
        return false;

    std::set<uint32> factionIds = ChatHelper::ExtractAllFactionIds(factionName);
    wstrToLower(wnamepart);

    ReputationMgr& mgr = bot->GetReputationMgr();

    int preferredLoc = 0;
    if (requester && requester->GetSession())
        preferredLoc = int(requester->GetSession()->GetSessionDbcLocale());
    else if (bot && bot->GetSession())
        preferredLoc = int(bot->GetSession()->GetSessionDbcLocale());
    if (preferredLoc < 0 || preferredLoc >= int(TOTAL_LOCALES) || preferredLoc == int(LOCALE_none))
        preferredLoc = 0;

    bool factionFound = false;
    std::map<std::string, std::string> args;
    for (uint32 id = 0; id < sFactionStore.GetNumRows(); ++id)
    {
        const FactionEntry* factionEntry = sFactionStore.LookupEntry(id);
        if (!factionEntry)
            continue;

        FactionState const* repState = mgr.GetState(factionEntry);
        if (!repState)
            continue;

        if (!repState->Flags.HasFlag(ReputationFlags::Visible))
            continue;
        if (repState->Flags.HasFlag(ReputationFlags::Hidden))
            continue;
        if (repState->Flags.HasFlag(ReputationFlags::Header))
            continue;

        int loc = preferredLoc;

        if (!factionName.empty() && factionIds.empty())
        {
            std::string name = factionEntry->Name[LocaleConstant(loc)];
            if (name.empty())
                continue;

            // A failed search leaves loc at TOTAL_LOCALES, which the match test below reads as "no match":
            // one loop both finds the locale and records the verdict.
            if (!Utf8FitTo(name, wnamepart))
            {
                loc = 0;
                for (; loc < TOTAL_LOCALES; ++loc)
                {
                    if (loc == preferredLoc)
                        continue;

                    name = factionEntry->Name[LocaleConstant(loc)];
                    if (name.empty())
                        continue;

                    if (Utf8FitTo(name, wnamepart))
                        break;
                }
            }
        }

        if (factionName.empty() || factionIds.find(id) != factionIds.end() || (loc < TOTAL_LOCALES && factionIds.empty()))
        {
            if (setWar || removeWar)
            {
                args["%factionname"] = ChatHelper::formatFaction(id);

                bool canToggle = true;
                if (removeWar && repState->Flags.HasFlag(ReputationFlags::AtWar) && mgr.GetRank(factionEntry) < REP_HOSTILE)
                {
                    if (!factionName.empty())
                        ai->TellPlayerNoFacing(requester, BOT_TEXT2("Unable uncheck at war for %factionname because they hate me too much.", args));
                    canToggle = false;
                }

                if (repState->Flags.HasFlag(ReputationFlags::Peaceful))
                {
                    if (!factionName.empty())
                        ai->TellPlayerNoFacing(requester, BOT_TEXT2("Unable change at war for %factionname because peace is forced for this faction.", args));
                    canToggle = false;
                }

                if (removeWar && !repState->Flags.HasFlag(ReputationFlags::AtWar))
                {
                    if (!factionName.empty())
                        ai->TellPlayerNoFacing(requester, BOT_TEXT2("I already have at war unchecked for %factionname.", args));
                    canToggle = false;
                }

                if (setWar && repState->Flags.HasFlag(ReputationFlags::AtWar))
                {
                    if (!factionName.empty())
                        ai->TellPlayerNoFacing(requester, BOT_TEXT2("I already have at war checked for %factionname.", args));
                    canToggle = false;
                }

                if (canToggle)
                {
                    mgr.SetAtWar(repState->ReputationListID, setWar);

                    if (setWar)
                        ai->TellPlayerNoFacing(requester, BOT_TEXT2("Checked at war for %factionname", args));
                    else
                        ai->TellPlayerNoFacing(requester, BOT_TEXT2("Unchecked at war for %factionname", args));
                }
            }
            else
                ai->TellPlayerNoFacing(requester, ChatHelper::formatFaction(id, bot));

            factionFound = true;
        }
    }

    if (!factionFound)
    {
        if (factionName.empty())
        {
            if (setWar || removeWar)
                ai->TellPlayerNoFacing(requester, BOT_TEXT2("I do not have any factions where I can toggle at war.", args));
            else
                ai->TellPlayerNoFacing(requester, BOT_TEXT2("I do not have any visible factions.", args));
        }
        else
        {
            args["%factionname"] = factionName;
            ai->TellPlayerNoFacing(requester, BOT_TEXT2("I do not know %factionname.", args));
        }
        return false;
    }

    return true;
}
