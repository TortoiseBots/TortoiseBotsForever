// The chat half of bot mail and trade gold (host/TbHostMail.h): a player's `sendmail` whisper is
// answered at a mailbox through the core's own mail handler, and `trade <money>` opens the trade
// window and places the coins on the bot's side through the core's trade-gold handler. The rules
// are host/TbHostMailPure.h; this file only reads the bot and reports the refusal.
#include "host/TbHostMail.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonTrade.h"
#include "host/TbBackpackSlots.h"
#include "host/TbHostAltBots.h"
#include "host/TbHostMailPure.h"
#include "host/TbHostTown.h"
#include "host/chat/TbChatIn.h"
#include "host/player/TbPlayerCmd.h"

#include "runtime/ClaimLifecycle.h"
#include "runtime/PlayerbotAIStorage.h"

#include "Bag.h"
#include "CharacterCache.h"
#include "GameObject.h"
#include "Item.h"
#include "Mail.h"
#include "MailPackets.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "RBAC.h"
#include "SharedDefines.h"
#include "TbBotMgr.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include "playerbot/policy/town/TownErrandPolicy.h"
#include "playerbot/strategy/ItemVisitors.h"

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace tbhost
{
namespace mail
{
using namespace TortoiseBots;
using namespace TortoiseBots::mail;
namespace
{
std::string Lower(std::string_view word)
{
    std::string out;
    out.reserve(word.size());
    for (char c : word)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

// The first word, with `rest` the text after it; false when the line is only blanks.
bool SplitFirstWord(std::string_view text, std::string& word, std::string_view& rest)
{
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])))
        ++begin;
    std::size_t end = begin;
    while (end < text.size() && !std::isspace(static_cast<unsigned char>(text[end])))
        ++end;
    if (end == begin)
        return false;
    word.assign(text.substr(begin, end - begin));
    rest = text.substr(end);
    return true;
}

// The owner tier of a chat word (PlayerbotAI::IsBotOwnerOrGm): a GM, a guild bot the sender may
// claim, the bot's own owner account, the master binding a group invite records, or the fresh
// Battle.net ownership read `.bot` uses.
bool ChatOwnerOrGm(Player* bot, Player* sender)
{
    WorldSession* session = sender ? sender->GetSession() : nullptr;
    if (!bot || !session)
        return false;
    if (session->HasPermission(rbac::RBAC_PERM_COMMAND_GM))
        return true;
    if (ClaimLifecycle::Instance().MayControl(static_cast<std::uint32_t>(bot->GetGUID().GetCounter()), sender))
        return true;

    ObjectGuid const master = BotMgr::Instance().MasterOf(bot->GetGUID());
    if (!master.IsEmpty() && master == sender->GetGUID() &&
        !altbots::IsAutonomous(bot->GetGUID()))
        return true;

    return player::CallerOwnsBotForChat(*sender, *bot);
}

// The whisper path's admission rule before the owner tier: a line from someone the bot may not
// receive at all is dropped without a reply (the engine's chat gate does the same). A GM is always
// admitted; the owner tier below then decides who may move the bot's mail and money.
bool Admitted(Player* bot, Player* sender)
{
    WorldSession* session = sender ? sender->GetSession() : nullptr;
    if (session && session->HasPermission(rbac::RBAC_PERM_COMMAND_GM))
        return true;
    return chatin::StillAuthorized(bot, sender);
}

// One item stack from the bags, the first that matches the link. The bank and the equipment slots
// are not mail candidates: the core takes the item from the bags.
Item* FindBagItem(Player* bot, std::uint32_t itemId)
{
    for (std::uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < BackpackSlotEnd(bot); ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            if (item->GetEntry() == itemId)
                return item;
    for (std::uint8_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Bag* bag = bot->GetBagByPos(bagSlot);
        if (!bag)
            continue;
        for (std::uint32_t slot = 0; slot < bag->GetBagSize(); ++slot)
            if (Item* item = bag->GetItemByPos(static_cast<std::uint8_t>(slot)))
                if (item->GetEntry() == itemId)
                    return item;
    }
    return nullptr;
}

bool SendThroughCore(Player* bot, ObjectGuid const& mailbox, std::string const& recipient,
    std::string const& subject, std::string const& body, std::uint64_t copper, std::uint64_t cod,
    Item* attachment)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld() || mailbox.IsEmpty())
        return false;

    std::uint64_t const postage = kPostage;
    if (!bot->HasEnoughMoney(copper + postage))
        return false;

    // The core resolves the recipient itself; the name is normalised here so the online test
    // below reads the same character. An offline recipient's mail count is checked on a DB
    // callback after this call returns, so only an online recipient can be confirmed now.
    std::string target = recipient;
    if (!normalizePlayerName(target))
        return false;
    ObjectGuid const receiverGuid = sCharacterCache->GetCharacterGuidByName(target);
    if (receiverGuid.IsEmpty() || receiverGuid == bot->GetGUID())
        return false;
    bool const receiverOnline = ObjectAccessor::FindConnectedPlayer(receiverGuid) != nullptr;

    std::uint32_t const entry = attachment ? attachment->GetEntry() : 0;
    std::uint32_t const beforeCount = entry ? bot->GetItemCount(entry, false) : 0;
    std::uint64_t const beforeMoney = bot->GetMoney();

    WorldPackets::Mail::SendMail packet{ WorldPacket(CMSG_SEND_MAIL) };
    packet.Info.Mailbox = mailbox;
    packet.Info.StationeryID = MAIL_STATIONERY_DEFAULT;
    packet.Info.SendMoney = static_cast<std::int64_t>(copper);
    packet.Info.Cod = static_cast<std::int64_t>(cod);
    packet.Info.Target = target;
    packet.Info.Subject = subject;
    packet.Info.Body = body;
    if (attachment)
    {
        WorldPackets::Mail::SendMail::StructSendMail::MailAttachment att;
        att.AttachPosition = 0;
        att.ItemGUID = attachment->GetGUID();
        packet.Info.Attachments.push_back(att);
    }

    bot->GetSession()->HandleSendMail(packet);

    if (!receiverOnline)
        return true;

    std::uint32_t const afterCount = entry ? bot->GetItemCount(entry, false) : 0;
    return ai::MailSendConfirmed(entry, beforeCount, afterCount, copper + postage, beforeMoney, bot->GetMoney());
}

void HandleSendMailWhisper(Player* bot, Player* sender, std::string_view args)
{
    if (!ChatOwnerOrGm(bot, sender))
    {
        bot->Whisper("Only this bot's owner (or a GameMaster) may do that.", LANG_UNIVERSAL, sender);
        return;
    }

    SendMailArgs const parsed = ParseSendMailArgs(args);
    if (!parsed.valid)
    {
        bot->Whisper(RefusalText(Refusal::Invalid), LANG_UNIVERSAL, sender);
        return;
    }

    GameObject* const mailbox = town::FindNearestMailbox(bot);
    MailFacts facts;
    facts.atMailbox = mailbox != nullptr;
    ObjectGuid const botGuid = bot->GetGUID();
    bool const claimed = ClaimLifecycle::Instance().IsClaimed(static_cast<std::uint32_t>(botGuid.GetCounter()));
    facts.poolPurse = PoolPurseRestricted(BotMgr::Instance().IsPoolBot(botGuid),
        BotMgr::Instance().IsOwnedBot(botGuid), claimed);
    facts.botMoney = bot->GetMoney();

    Item* item = nullptr;
    if (parsed.hasItem)
    {
        item = FindBagItem(bot, parsed.itemId);
        if (item)
        {
            facts.itemFound = true;
            facts.soulbound = item->IsSoulBound();
            facts.conjured = item->IsConjuredConsumable();
            facts.guildStock = ai::GuildOrderConsumesItem(bot, item->GetEntry());
            ItemTemplate const* const proto = item->GetTemplate();
            if (proto && facts.poolPurse)
                facts.codPrice = std::uint64_t(ai::ItemUsageValue::GetBotSellPrice(proto, bot)) * item->GetCount();
        }
    }

    MailPlan const plan = JudgeMail(parsed, facts);
    if (plan.refusal != Refusal::None)
    {
        bot->Whisper(RefusalText(plan.refusal), LANG_UNIVERSAL, sender);
        return;
    }

    std::string const subject = item ? "Item you asked for" : "Money you asked for";
    std::string const body = std::string("Here is the ") + (item ? "item" : "money") +
        " you asked for.\n\nThanks,\n" + bot->GetName();
    if (!SendThroughCore(bot, mailbox->GetGUID(), parsed.recipient, subject, body, plan.copper, plan.cod, item))
    {
        bot->Whisper("I could not send that mail.", LANG_UNIVERSAL, sender);
        return;
    }

    bot->Whisper("Sent mail to " + parsed.recipient + ".", LANG_UNIVERSAL, sender);
}

void HandleTradeGoldWhisper(Player* bot, Player* sender, std::string_view args)
{
    if (!ChatOwnerOrGm(bot, sender))
    {
        bot->Whisper("Only this bot's owner (or a GameMaster) may do that.", LANG_UNIVERSAL, sender);
        return;
    }

    std::uint64_t copper = 0;
    if (!ParseMoney(args, copper))
    {
        bot->Whisper(JudgeTradeGold(0, bot->GetMoney()).text, LANG_UNIVERSAL, sender);
        return;
    }

    TradeGoldPlan const plan = JudgeTradeGold(copper, bot->GetMoney());
    if (!plan.ok)
    {
        bot->Whisper(plan.text, LANG_UNIVERSAL, sender);
        return;
    }

    std::string code, detail;
    if (!trade::OpenWindow(sender, bot, code, detail))
    {
        bot->Whisper(detail, LANG_UNIVERSAL, sender);
        return;
    }

    if (!trade::PlaceGold(bot, sender, plan.copper, code, detail))
    {
        bot->Whisper(detail, LANG_UNIVERSAL, sender);
        return;
    }

    bot->Whisper("Trade window is ready.", LANG_UNIVERSAL, sender);
}
} // namespace

bool HandleWhisper(Player* bot, Player* sender, std::string const& text)
{
    if (!bot || !sender)
        return false;

    std::string word;
    std::string_view rest;
    if (!SplitFirstWord(text, word, rest))
        return false;
    std::string const lower = Lower(word);
    if (lower != "sendmail" && lower != "trade")
        return false;
    if (!Admitted(bot, sender))
        return true;
    // The whisper path's last admission rule: a bot without a brain does nothing with chat commands.
    if (!PlayerbotAIStorage::Instance().GetAI(bot))
        return true;
    if (lower == "sendmail")
    {
        HandleSendMailWhisper(bot, sender, rest);
        return true;
    }
    HandleTradeGoldWhisper(bot, sender, rest);
    return true;
}

} // namespace mail
} // namespace tbhost

#endif
