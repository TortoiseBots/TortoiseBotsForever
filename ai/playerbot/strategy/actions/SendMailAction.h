#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // `sendmail <character> <item link|money>`: at a mailbox, mail one item from the bags or an amount of copper to
    // the named character through the core's own send-mail handler. A pool bot sends an item cash on delivery at its
    // sell price; the refusal rules are in policy/item/MailSendPolicy.h.
    class SendMailAction : public ChatCommandAction
    {
    public:
        SendMailAction(PlayerbotAI* ai) : ChatCommandAction(ai, "sendmail") {}
        bool Execute(Event& event) override;
    };
}
