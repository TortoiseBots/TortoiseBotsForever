#include "playerbot/playerbot.h"
#include "SetHomeAction.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/TravelMgr.h"
#include "DB2Stores.h"

using namespace ai;

// Binding at an inn the bot has outgrown re-anchors its hearth to a low-level zone (same +10 rule as UnstuckAction's
// HearthLeadsSomewhereUseful). Refuse such binds while the flag is on; unknown inn levels fail closed (allow).
// Capitals are always allowed: their area level is the zone's, and without this every high-level bot could never bind
// in Stormwind/Orgrimmar/etc.
static bool InnLeadsSomewhereUseful(PlayerbotAI* ai, Player* bot, uint32 innAreaId)
{
    if (!sPlayerbotAIConfig.leaveOutgrownZones || ai->HasRealPlayerMaster())
        return true;

    if (AreaTableEntry const* innArea = sAreaTableStore.LookupEntry(innAreaId))
    {
        if (innArea->ParentAreaID)
            innArea = sAreaTableStore.LookupEntry(innArea->ParentAreaID);

        if (innArea && (innArea->Flags[0] & uint32(AreaFlags::LinkedChat)) != 0)
            return true;
    }

    int32 innLevel = 0;
    if (!sTravelMgr.TryGetValidatedAreaLevel(innAreaId, innLevel))
        return true;

    return innLevel + 10 >= (int32)bot->GetLevel();
}

bool SetHomeAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    ObjectGuid selection = bot->GetTarget();
    bool isRpgAction = AI_VALUE(GuidPosition, "rpg target") == selection;

    if (!isRpgAction)
    {
        if (requester)
        {
            selection = requester->GetTarget();
        }
        else
        {
            return false;
        }
    }

    if (!selection.IsEmpty())
    {
        Creature* creature = bot->GetNPCIfCanInteractWith(selection, UNIT_NPC_FLAG_INNKEEPER, UNIT_NPC_FLAG_2_NONE);
        if (creature)
        {
            if (!InnLeadsSomewhereUseful(ai, bot, sServerFacade.GetAreaId(creature)))
            {
                ai->TellPlayer(requester, "This inn is in a zone I have outgrown; keeping my current home");
                return false;
            }

            bot->GetSession()->SendBindPoint(creature);
            ai->TellPlayer(requester, "This inn is my new home", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            RESET_AI_VALUE(WorldPosition, "home bind");
            return true;
        }
    }

    std::list<ObjectGuid> npcs = AI_VALUE(std::list<ObjectGuid>, "nearest npcs");
    for (std::list<ObjectGuid>::iterator i = npcs.begin(); i != npcs.end(); i++)
    {
        Creature* unit = bot->GetNPCIfCanInteractWith(*i, UNIT_NPC_FLAG_INNKEEPER, UNIT_NPC_FLAG_2_NONE);
        if (!unit)
            continue;

        if (!InnLeadsSomewhereUseful(ai, bot, sServerFacade.GetAreaId(unit)))
            continue;

        bot->GetSession()->SendBindPoint(unit);
        ai->TellPlayer(requester, "This inn is my new home", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        RESET_AI_VALUE(WorldPosition, "home bind");
        return true;
    }

    ai->TellPlayer(requester, "Can't find any innkeeper around");
    return false;
}
