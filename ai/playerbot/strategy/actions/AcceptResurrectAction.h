#pragma once
#include "playerbot/PlayerbotAI.h"

#include "MiscPackets.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/Action.h"

namespace ai
{
    // May this bot take a resurrection from this player? Only from a member of its own group or from its commander; a
    // request from anybody else is declined.
    inline bool MayTakeResurrection(PlayerbotAI* ai, ObjectGuid const& offerer)
    {
        Player* const bot = ai->GetBot();
        if (!bot || offerer.IsEmpty())
            return false;
        if (Group* const group = bot->GetGroup())
            if (group->IsMember(offerer))
                return true;
        Player* const master = ai->GetMaster();
        return master && master->GetGUID() == offerer;
    }

    // Answer a pending request through the core's own handler: Response 0 = accept, 1 = decline. False when the bot is not
    // dead or has no request from that offerer, so the caller never reports an answer the core did not take.
    inline bool AnswerResurrection(Player* bot, ObjectGuid const& offerer, bool accept)
    {
        WorldSession* const session = bot->GetSession();
        if (!session || bot->IsAlive() || !bot->IsResurrectRequestedBy(offerer))
            return false;
        WorldPackets::Misc::ResurrectResponse packet{ WorldPacket(CMSG_RESURRECT_RESPONSE) };
        packet.Resurrecter = offerer;
        packet.Response = accept ? 0 : 1;
        session->HandleResurrectResponse(packet);
        return true;
    }

    class AcceptResurrectAction : public Action {
    public:
        AcceptResurrectAction(PlayerbotAI* ai) : Action(ai, "accept resurrect") {}

        virtual bool Execute(Event& event) override
        {
            if (!sServerFacade.IsAlive(bot))
            {
                // The event carries the offerer's guid as its packet: the first guid of the server's resurrect request.
                ObjectGuid const offerer = event.getObject();

                if (!MayTakeResurrection(ai, offerer))
                {
                    AnswerResurrection(bot, offerer, false);
                    return false;
                }

                // The core delays a near resurrection to the teleport's acknowledgement, which the host session sends
                // itself, so the bot is alive one tick later at the offerer's position.
                return AnswerResurrection(bot, offerer, true);
            }

            return false;
        }

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "accept resurrect"; } //Must equal iternal name
        virtual std::string GetHelpDescription()
        {
            return "This action clicks the accept button asked if it wants to be resurrected by a player.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return {}; }
#endif
    };

}
