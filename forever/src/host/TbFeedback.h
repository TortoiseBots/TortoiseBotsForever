// The bot's own failed purchase or equip on ForeverCore: the BotSession copies the core's SMSG_BUY_FAILED and
// SMSG_INVENTORY_CHANGE_FAILURE into its bounded failure queue (forever/src/TbBotSession.cpp), and the default
// strategy's tell triggers take them here, on the world thread, each check. The row that fires is the default
// strategy's: `not enough money` / `not enough reputation` whisper a fixed line (TellMasterAction), `inventory change
// failure` whispers the message its table has for the core's InventoryResult (InventoryChangeFailureAction).
//
// The packet handed to the trigger carries the core's result code; the tell actions read it (the inventory one) or do
// not look at the packet at all. A notice is taken at raise time: the trigger copies the packet, so an event the
// engine's queue runs a tick later still has it, and the same failed buy is not whispered twice.
#pragma once

#include "host/TbFeedbackPure.h"

#include <string>

class Player;

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "Opcodes.h"
#include "Player.h"
#include "WorldPacket.h"
#include "ItemDefines.h"

#include "TbBotSession.h"

// The pure policy carries the core's BuyResult numbers; a core renumber must fail here, not whisper the wrong reason.
static_assert(tbhost::feedback::kBuyNotEnoughMoney == uint8_t(BUY_ERR_NOT_ENOUGHT_MONEY), "BuyResult BUY_ERR_NOT_ENOUGHT_MONEY moved in the core");
static_assert(tbhost::feedback::kBuyReputationRequire == uint8_t(BUY_ERR_REPUTATION_REQUIRE), "BuyResult BUY_ERR_REPUTATION_REQUIRE moved in the core");
#endif

namespace tbhost
{
namespace feedback
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
template <class TriggerType>
inline void Poll(Player* bot, std::string const& name, TriggerType& trigger)
{
    FailurePoll const kind = PollFor(name.c_str());
    if (kind == FailurePoll::None)
        return;
    if (!bot || !bot->IsInWorld())
        return;
    auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot->GetSession());
    if (!session || !session->HasFailure())
        return;

    TortoiseBots::FailureNotice notice;
    bool taken = false;
    switch (kind)
    {
    case FailurePoll::BuyNotEnoughMoney:
        taken = session->TakeFailure(SMSG_BUY_FAILED, kBuyNotEnoughMoney, notice);
        break;
    case FailurePoll::BuyNotEnoughReputation:
        taken = session->TakeFailure(SMSG_BUY_FAILED, kBuyReputationRequire, notice);
        break;
    case FailurePoll::InventoryChange:
        taken = session->TakeFailure(SMSG_INVENTORY_CHANGE_FAILURE, notice);
        break;
    case FailurePoll::None:
        break;
    }
    if (!taken)
        return;

    WorldPacket event(notice.opcode);
    event << int32_t(notice.result);
    trigger.ExternalEvent(event, nullptr);
}
#else
template <class TriggerType>
inline void Poll(Player* /*bot*/, std::string const& /*name*/, TriggerType& /*trigger*/) {}
#endif

// The engine refused a purchase itself - its budget gate knew the bot cannot afford it, before the core was asked -
// and queues the failure the core's own packet would have made, so the one tell row whispers it. World thread; inert
// without a bot brain. The caller passes a BuyResult (BUY_ERR_NOT_ENOUGHT_MONEY / BUY_ERR_REPUTATION_REQUIRE).
inline void NoteBuyFailure(Player* bot, uint8_t result)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    if (!bot)
        return;
    if (auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot->GetSession()))
        session->NoteFailure(SMSG_BUY_FAILED, int32_t(result));
#else
    (void)bot;
    (void)result;
#endif
}
}
}
