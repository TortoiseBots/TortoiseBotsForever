#include "SendMailAction.h"

#include "playerbot/playerbot.h"
#include "playerbot/policy/item/MailSendPolicy.h"
#include "playerbot/strategy/ItemVisitors.h"
#include "playerbot/strategy/values/ItemUsageValue.h"
#include "MailAction.h"
#include "host/TbHostGuild.h"
#include "TbBotMgr.h"

#include "Item.h"

#include <cstddef>
#include <list>
#include <sstream>
#include <string>
#include <vector>

using namespace ai;

namespace
{
std::string TrimSpaces(std::string const& text)
{
    std::size_t const begin = text.find_first_not_of(" \t");
    if (begin == std::string::npos)
        return std::string();
    std::size_t const end = text.find_last_not_of(" \t");
    return text.substr(begin, end - begin + 1);
}
}

bool SendMailAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    if (!requester)
        return false;

    ObjectGuid const mailbox = MailProcessor::FindMailbox(ai);
    if (mailbox.IsEmpty())
    {
        ai->TellError(requester, "There is no mailbox nearby");
        return false;
    }

    // `<character> <item link|money>`: an item link is everything from its colour code on (names may hold a space, so
    // the link is where the character name ends), otherwise the last word is the money.
    std::string const text = TrimSpaces(event.GetParam());
    std::string recipient, payload;
    std::uint32_t copper = 0;
    std::size_t const link = text.find("|Hitem:");
    if (link != std::string::npos)
    {
        std::size_t const start = text.rfind("|c", link);
        std::size_t const payloadAt = start == std::string::npos ? link : start;
        recipient = TrimSpaces(text.substr(0, payloadAt));
        payload = text.substr(payloadAt);
    }
    else
    {
        std::size_t const space = text.find_last_of(" \t");
        if (space == std::string::npos)
            recipient = text;
        else
        {
            recipient = TrimSpaces(text.substr(0, space));
            payload = TrimSpaces(text.substr(space + 1));
            copper = chat->parseMoney(payload);
        }
    }

    ItemIds const itemIds = chat->parseItems(payload);
    Item* item = nullptr;
    if (itemIds.size() == 1)
    {
        std::list<Item*> const found = ai->InventoryParseItems(payload, IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
        if (!found.empty())
            item = found.front();
    }

    MailSendFacts facts;
    facts.hasRecipient = !recipient.empty();
    facts.itemLinks = itemIds.size();
    facts.botMoney = bot->GetMoney();
    facts.copper = copper;
    facts.itemFound = item != nullptr;
    if (item)
    {
        facts.soulbound = item->IsSoulBound();
        facts.conjured = item->IsConjuredConsumable();
        facts.guildOrderStock = bot->GetGuildId() != 0 && GuildOrderConsumesItem(bot, item->GetEntry());
        facts.itemCount = item->GetCount();
        facts.poolBot = TortoiseBots::BotMgr::Instance().IsPoolBot(bot->GetGUID());
        if (facts.poolBot && item->GetTemplate())
            facts.unitSellPrice = ItemUsageValue::GetBotSellPrice(item->GetTemplate(), bot);
    }

    MailSendDecision const decision = DecideMailSend(facts);
    if (decision.refusal != MailSendRefusal::None)
    {
        std::string const refusal = MailSendRefusalText(decision.refusal);
        ai->TellPlayer(requester, item ? refusal + " " + chat->formatItem(item) : refusal);
        return false;
    }

    std::string const itemLabel = item ? chat->formatItem(item) : std::string();

    std::ostringstream body;
    body << "Hello, " << recipient << ",\n\n";
    body << (decision.itemMail ? "Here are the item(s) you asked for" : "Here is the money you asked for");
    body << "\n\nThanks,\n" << bot->GetName() << "\n";

    std::vector<ObjectGuid> attachments;
    if (item)
        attachments.push_back(item->GetGUID());

    std::string failReason;
    bool const sent = tbhost::guild::SendMail(bot, mailbox, recipient,
        decision.itemMail ? "Item(s) you asked for" : "Money you asked for", body.str(),
        decision.itemMail ? 0 : copper, decision.cod, attachments, &failReason);
    if (!sent)
    {
        ai->TellPlayer(requester, failReason == "not-enough-money"
            ? "I don't have enough money for that and the postage."
            : "The mail was refused; check the name, the mailbox and the postage.");
        return false;
    }

    if (decision.itemMail)
    {
        std::string const sentTo = "Sent " + itemLabel + " to " + recipient;
        ai->TellPlayer(requester, decision.cod > 0
            ? sentTo + ", cash on delivery for " + ChatHelper::formatMoney(std::uint32_t(decision.cod)) + "."
            : sentTo + ".");
    }
    else
        ai->TellPlayer(requester, "Sent " + ChatHelper::formatMoney(copper) + " to " + recipient + ".");

    return true;
}
