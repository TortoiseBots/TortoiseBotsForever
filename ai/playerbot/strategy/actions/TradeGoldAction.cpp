#include "TradeGoldAction.h"

#include "playerbot/playerbot.h"
#include "host/TbAddonTrade.h"

#include <cstdint>
#include <string>

using namespace ai;

bool TradeGoldAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    if (!requester || requester == bot)
        return false;

    std::uint32_t const copper = chat->parseMoney(event.GetParam());
    if (!copper)
    {
        ai->TellPlayer(requester, "Whisper 'trade <money>' (for example 'trade 10g') so I put that copper in the trade window.");
        return false;
    }

    std::string code, detail, openedWith;
    if (!TortoiseBots::trade::Request(requester, bot, code, detail, openedWith, copper))
    {
        ai->TellPlayer(requester, detail.empty() ? "I cannot open that trade." : detail);
        return false;
    }

    ai->TellPlayer(requester, ChatHelper::formatMoney(copper) + " is on my side of the trade window.");
    return true;
}
