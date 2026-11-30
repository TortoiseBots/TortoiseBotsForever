#include "playerbot/playerbot.h"
#include "playerbot/TaxiRouteGuard.h"
#include "TaxiAction.h"
#include "playerbot/strategy/values/LastMovementValue.h"

using namespace ai;

bool TaxiAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    std::string param = event.GetParam();

    ai->RemoveShapeshift();

    if (param == "clear")
    {
        bot->m_taxi.ClearTaxiDestinations();
        ai->TellPlayer(requester, "I am ready for the next flight");
        return true;
    }

    std::list<ObjectGuid> units = AI_VALUE(std::list<ObjectGuid>, "nearest npcs");
    for (std::list<ObjectGuid>::iterator i = units.begin(); i != units.end(); i++)
    {
        Creature* npc = bot->GetNPCIfCanInteractWith(*i, UNIT_NPC_FLAG_FLIGHTMASTER, UNIT_NPC_FLAG_2_NONE);
        if (!npc)
            continue;

        uint32 curloc = sObjectMgr->GetNearestTaxiNode(npc->GetPositionX(), npc->GetPositionY(), npc->GetPositionZ(), npc->GetMapId(), bot->GetTeam());

        std::vector<uint32> nodes;
        for (uint32 pathId = 0; pathId < sTaxiPathStore.GetNumRows(); ++pathId)
        {
            TaxiPathEntry const* entry = sTaxiPathStore.LookupEntry(pathId);
            if (entry && entry->FromTaxiNode == curloc)
                nodes.push_back(pathId);
        }

        if (param == "?" || param.empty())
        {
            ai->TellPlayerNoFacing(requester, "=== Taxi ===");
            int index = 1;
            for (std::vector<uint32>::iterator i = nodes.begin(); i != nodes.end(); ++i)
            {
                TaxiPathEntry const* entry = sTaxiPathStore.LookupEntry(*i);
                if (!entry) continue;

                TaxiNodesEntry const* dest = sTaxiNodesStore.LookupEntry(entry->ToTaxiNode);
                if (!dest) continue;

                std::ostringstream out;
                out << index++ << ": " << dest->Name[LOCALE_enUS];
                ai->TellPlayerNoFacing(requester, out.str());
            }
            return true;
        }

        int selected = atoi(param.c_str());
        if (selected > 0 && selected <= int(nodes.size()))
        {
            uint32 path = nodes[selected - 1];
            TaxiPathEntry const* entry = sTaxiPathStore.LookupEntry(path);
            if (!entry) return false;
            ai->Unmount();
            if (bot->GetStandState() != UNIT_STAND_STATE_STAND)
                bot->SetStandState(UNIT_STAND_STATE_STAND);
            bot->GetSession()->SendLearnNewTaxiNode(npc);
            bool didTaxi = ai::BotTaxiRouteAllowed({ entry->FromTaxiNode, entry->ToTaxiNode }) &&
                bot->ActivateTaxiPathTo({ entry->FromTaxiNode, entry->ToTaxiNode }, npc, 0);
            if (didTaxi)
                ai::BotInstantFlightFinish(bot, { entry->FromTaxiNode, entry->ToTaxiNode });
            else
                ai->TellPlayerNoFacing(requester, "I can't fly there");
            return didTaxi;
        }

        LastMovement& movement = context->GetValue<LastMovement&>("last taxi")->Get();
        if (!movement.taxiNodes.empty())
        {
            ai->Unmount();
            if (bot->GetStandState() != UNIT_STAND_STATE_STAND)
                bot->SetStandState(UNIT_STAND_STATE_STAND);
            bot->GetSession()->SendLearnNewTaxiNode(npc);
            if (!ai::BotTaxiRouteAllowed(movement.taxiNodes) || !bot->ActivateTaxiPathTo(movement.taxiNodes, npc))
            {
                movement.taxiNodes.clear();
                movement.Set(NULL);
                ai->TellPlayerNoFacing(requester, "I can't fly with you");
                return false;
            }

            ai::BotInstantFlightFinish(bot, movement.taxiNodes);
            movement.taxiNodes.clear();
            movement.Set(NULL);
            return true;
        }

        ai->TellPlayerNoFacing(requester, "Give me a flight number: taxi ? lists them");
        return false;
    }

    ai->TellPlayerNoFacing(requester, "Cannot find any flightmaster to talk");
    return false;
}
