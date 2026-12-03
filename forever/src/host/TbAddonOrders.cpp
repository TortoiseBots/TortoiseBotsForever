// The guild-order window the addon speaks (TBF #155): the `order` verb over
// the TBM addon channel. Every answer is one of the shapes
// TortoiseBotsForeverManager parses (BotOrder.lua:57-75); the live store,
// permissions and read logic stay where the `.tb guildorder` verbs put them.
//
// Search, who, preview and steps replay the existing read handlers through a
// capturing ChatHandler and reshape their stable `.tb` records into TBM lines,
// so the two transports cannot drift. Mutations call the same store functions
// the `.tb` verbs call, with the same permission gates.
#include "host/TbAddonOrders.h"
#include "host/TbAddonOrdersPure.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "World.h"
#include "host/TbAddonChannel.h"
#include "host/TbH3.h"
#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrderAccess.h"
#include "host/TbHostGuildOrderRead.h"
#include "host/TbHostGuildOrderReassign.h"
#include "host/TbHostGuildOrderEnchant.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostTown.h"

#include "CharacterCache.h"
#include "Chat.h"
#include "DB2Stores.h"
#include "Guild.h"
#include "ItemTemplate.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Util.h"

#include "runtime/GuildOrderBringPolicy.h"
#include "runtime/GuildOrderContract.h"
#include "runtime/GuildOrderCraftPolicy.h"
#include "runtime/GuildOrderGiveUpPolicy.h"
#include "runtime/GuildOrderPlayerBuyPolicy.h"
#include "runtime/GuildOrderSourcesPolicy.h"

#include "playerbot/PlayerbotAIConfig.h"

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace addonorders
{
namespace
{

using GuildOrders::OrderRecord;
using GuildOrders::OrderType;

constexpr char const* kIntent = "order";

// One gate for the addon window and the chat command: the player-Buy switch is
// read live, so a config reload changes the answer without a restart.
bool PlayerBuyAllowed()
{
    return !GuildOrders::PlayerBuyOrderRefused(GuildOrders::OrderType::Buy,
        sPlayerbotAIConfig.guildOrderPlayerBuy);
}

// The `.tb` reply grammar goes through ChatHandler::SendSysMessage (TbH3.cpp
// Reply::Send); a console handler with the override captures those lines, so
// the read verbs run unchanged and their permission checks stay authoritative.
class CaptureHandler final : public ChatHandler
{
public:
    CaptureHandler() : ChatHandler(nullptr) { }

    void SendSysMessage(std::string_view text, bool /*escapeCharacters*/) override
    {
        lines.emplace_back(text);
    }

    std::vector<std::string> lines;
};

void SendLines(Player* requester, std::vector<std::string> const& lines)
{
    for (std::string const& line : lines)
        addon::Send(requester, line);
}

std::uint32_t GuildOf(Player* player)
{
    return player ? static_cast<std::uint32_t>(tbhost::guild::GetGuildId(player)) : 0;
}

Player* FindOnlineHostBot(std::string const& name)
{
    std::string normalized(name);
    if (normalized.empty() || !normalizePlayerName(normalized))
        return nullptr;
    ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(normalized);
    if (guid.IsEmpty())
        return nullptr;
    Player* bot = ObjectAccessor::FindPlayer(guid);
    if (!bot || !bot->IsInWorld() || !h3::IsHostBot(bot))
        return nullptr;
    return bot;
}

std::string BotName(std::uint32_t guidLow)
{
    std::string name;
    if (sCharacterCache->GetCharacterNameByGuid(ObjectGuid::Create<HighGuid::Player>(guidLow), name))
        return name;
    return "?";
}

std::string ItemName(std::uint32_t itemId)
{
    if (ItemTemplate const* tpl = sObjectMgr->GetItemTemplate(itemId))
        return tpl->GetName(sWorld->GetDefaultDbcLocale());
    return "?";
}

std::string OrderItemName(OrderRecord const& order)
{
    if (order.type == OrderType::Enchant)
    {
        if (SpellInfo const* spell = sSpellMgr->GetSpellInfo(order.itemId, DIFFICULTY_NONE))
            if (spell->SpellName)
                return (*spell->SpellName)[LOCALE_enUS];
    }
    return ItemName(order.itemId);
}

std::string ZoneName(std::uint32_t zoneId)
{
    if (!zoneId)
        return "-";
    AreaTableEntry const* area = sAreaTableStore.LookupEntry(zoneId);
    if (!area)
        return "-";
    char const* name = area->AreaName[LOCALE_enUS];
    return name && *name ? name : "-";
}

std::string DifficultyFor(OrderRecord const& order)
{
    if (order.type != OrderType::Farm || order.farmChance == 0)
        return "-";
    return GuildOrders::DifficultyToken(GuildOrders::EstimateDifficulty(
        GuildOrders::ExpectedKills(order.amount, static_cast<float>(order.farmChance))));
}

std::uint32_t MailItemCount(Player* bot, std::uint32_t itemId)
{
    if (!bot || !itemId)
        return 0;
    std::uint32_t total = 0;
    for (tbhost::town::MailView const& mail : tbhost::town::GetMails(bot))
    {
        if (mail.state == 2)
            continue;
        for (auto const& [itemGuid, templateId] : mail.items)
            if (templateId == itemId)
                ++total;
    }
    return total;
}

std::uint32_t CarryOf(OrderRecord const& order)
{
    Player* bot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(order.botGuidLow));
    bool const online = bot && bot->IsInWorld();
    bool const terminal = GuildOrders::IsTerminal(order.state);
    std::uint32_t const live = online && !terminal
        ? tbhost::guild_orders::BotBagItemCount(bot, order.itemId) + MailItemCount(bot, order.itemId)
        : 0;
    return GuildOrders::ListedCarry(terminal, online, live, order.reportedCarry);
}

std::string OrderLineFor(OrderRecord const& order)
{
    OrderView view;
    view.bot = BotName(order.botGuidLow);
    view.type = GuildOrders::TypeToken(order.type);
    view.itemId = order.itemId;
    view.item = OrderItemName(order);
    view.have = GuildOrders::ReportedHave(order.delivered, order.reportedHave);
    view.want = order.amount;
    view.state = GuildOrders::StateToken(order.state);
    view.reason = GuildOrders::ReasonToken(order.reason);
    view.zone = ZoneName(order.farmZoneId);
    if (order.type == OrderType::Buy && view.zone == "-")
        view.zone = "Auction House";
    view.difficulty = DifficultyFor(order);
    view.hours = GuildOrders::HoursToken(order.hours);
    view.keep = GuildOrders::KeepToken(order.keep);
    view.parent = order.parentBotGuidLow ? BotName(order.parentBotGuidLow) : "-";
    view.goldCap = order.hasGoldCap ? std::to_string(order.goldCap) : "-";
    view.step = GuildOrders::SupplyStepToken(order.supplyStep);
    view.need = GuildOrders::NeedItemsToken(order.needItems);
    view.carry = CarryOf(order);
    view.bring = GuildOrders::BringItemsToken(order.bringItems);
    return OrderLine(view);
}

AccessView AccessFor(std::uint32_t guildId, Player* requester)
{
    AccessView view;
    tbhost::guild_order_access::AccessReport report;
    if (guildId && tbhost::guild_order_access::BuildAccessReport(guildId, requester, report) && report.enabled)
    {
        view.rank = std::to_string(report.botRank);
        view.rankName = report.rankName.empty() ? "-" : report.rankName;
        view.tabsOk = report.tabsOk;
        view.tabsDenied = report.tabsDenied;
        view.gold = report.bankGold;
        view.canSetRank = report.canSetRank;
    }
    return view;
}

void SendOrderList(Player* requester, std::uint32_t guildId)
{
    std::vector<OrderRecord> const orders = tbhost::guild_orders::ListOrdersForGuild(guildId);
    std::vector<std::string> lines;
    lines.push_back(OrderBegin(static_cast<std::uint32_t>(orders.size())));
    lines.push_back(AccessLine(AccessFor(guildId, requester)));
    for (OrderRecord const& order : orders)
        lines.push_back(OrderLineFor(order));
    lines.push_back(OrderEnd());
    SendLines(requester, lines);
}

bool RelayReplyError(Player* requester, std::vector<addonorders::Record> const& reply)
{
    for (Record const& rec : reply)
    {
        if (rec.kind != "error")
            continue;
        std::string code = Field(rec, "code");
        std::string message = Field(rec, "msg");
        if (code.empty())
            code = "rejected";
        if (message.empty())
            message = code;
        addon::Err(requester, kIntent, code, message);
        return true;
    }
    return false;
}

// The hand-over rule TB applies before a give: a bound, quest, timed or
// conjured item can never reach the giver, so neither the preview nor the
// give may promise it. The read preview already reports the facts.
bool RefuseHandoff(Player* requester, std::vector<Record> const& reply)
{
    bool seen = false;
    bool handoff = false;
    bool bound = false;
    bool quest = false;
    bool timed = false;
    bool conjured = false;
    for (Record const& rec : reply)
    {
        if (rec.kind != "orderpreview")
            continue;
        seen = true;
        handoff = Field(rec, "handoff") == "yes";
        bound = Field(rec, "bound") == "yes";
        quest = Field(rec, "quest") == "yes";
        timed = Field(rec, "timed") == "yes";
        conjured = Field(rec, "conjured") == "yes";
    }
    if (!seen || handoff)
        return false;
    if (bound || quest || timed)
        addon::Err(requester, kIntent, "bound",
            "That item is bound when picked up (or a quest or timed item), so the bot cannot hand it over.");
    else if (conjured)
        addon::Err(requester, kIntent, "bad-item", "That item is conjured and cannot be handed over.");
    else
        addon::Err(requester, kIntent, "bad-item", "That item cannot be handed over.");
    return true;
}

// The give checks the plan before storing the row; the preview shows the same
// plan. A bot that cannot make or source the pick answers with the reason
// token, and the addon paints an error line instead of a plan it cannot run.
bool RefusePlan(Player* requester, std::vector<addonorders::Record> const& reply,
    std::string const& kind, std::uint32_t itemId)
{
    std::string verdict;
    for (Record const& rec : reply)
        if (rec.kind == "orderpreview")
            verdict = Field(rec, "verdict");
    if (verdict.empty())
    {
        addon::Err(requester, kIntent, "invalid", "The order could not be checked.");
        return true;
    }
    if (verdict == "ok")
        return false;
    GuildOrders::OrderReason reason = GuildOrders::OrderReason::NoSource;
    GuildOrders::ParseReason(verdict, reason);
    char const* detail;
    if (reason == GuildOrders::OrderReason::Grouped)
        detail = "That bot is following a player, so it cannot travel for an order. Release it and give the order again.";
    else
        detail = kind == "craft"
            ? GuildOrders::CraftOrderRefusal(reason)
            : (kind == "farm" && tbhost::guild_orders::IsUnlimitedShopItem(itemId)
                ? "Every shop sells that item: a farm order only farms."
                : (kind == "farm" && reason == GuildOrders::OrderReason::Dangerous
                    ? "Everywhere that item comes from is too dangerous for this bot's level."
                    : "The bot cannot get that item."));
    addon::Err(requester, kIntent, verdict, detail);
    return true;
}

std::vector<addonorders::Record> RunRead(Player* requester, std::string const& tail, std::string const& sub)
{
    CaptureHandler handler;
    // Build the words directly: the read verbs need no `#token`, and a search
    // text may legitimately contain a `#` the `.tb` echo-token splitter would
    // eat.
    h3::Words words;
    words.w = SplitWords(tail);
    h3::guild_read::Handle(&handler, words, requester, sub);
    return ParseReply(handler.lines);
}

std::string JoinFrom(std::vector<std::string> const& words, std::size_t from)
{
    std::string out;
    for (std::size_t i = from; i < words.size(); ++i)
    {
        if (!out.empty())
            out += ' ';
        out += words[i];
    }
    return out;
}

void HandleList(Player* requester)
{
    std::uint32_t const guildId = GuildOf(requester);
    if (!guildId)
    {
        addon::Err(requester, kIntent, "not-guild", "You are not in a guild.");
        return;
    }
    SendOrderList(requester, guildId);
}

void HandleAccess(Player* requester)
{
    std::uint32_t const guildId = GuildOf(requester);
    if (!guildId)
    {
        addon::Err(requester, kIntent, "not-guild", "You are not in a guild.");
        return;
    }
    addon::Send(requester, AccessLine(AccessFor(guildId, requester)));
}

void HandleRank(Player* requester, std::vector<std::string> const& words)
{
    std::uint32_t wanted = 0;
    if (words.size() < 2 || !ParseUint(words[1], wanted))
    {
        addon::Err(requester, kIntent, "invalid", "Usage: order rank <rankIndex>.");
        return;
    }
    std::uint32_t const guildId = GuildOf(requester);
    if (!guildId)
    {
        addon::Err(requester, kIntent, "not-guild", "You are not in a guild.");
        return;
    }
    std::string code;
    std::string detail;
    if (!tbhost::guild_order_access::MayChangeBotRank(guildId, requester, code, detail))
    {
        addon::Err(requester, kIntent, code, detail);
        return;
    }
    std::uint32_t moved = 0;
    if (!tbhost::guild_order_access::SetBotRank(guildId, wanted, &code, &detail, &moved))
    {
        addon::Err(requester, kIntent, code, detail);
        return;
    }
    addon::Ack(requester, kIntent, "rank:" + std::to_string(wanted), 1, "rank");
    addon::Send(requester, AccessLine(AccessFor(guildId, requester)));
}

void HandleReassign(Player* requester, std::vector<std::string> const& words)
{
    if (words.size() < 3)
    {
        addon::Err(requester, kIntent, "invalid", "Usage: order reassign <bot> <newBot>.");
        return;
    }
    Player* bot = FindOnlineHostBot(words[1]);
    if (!bot)
    {
        addon::Err(requester, kIntent, "no-bot", "No such bot.");
        return;
    }
    Player* newBot = FindOnlineHostBot(words[2]);
    if (!newBot)
    {
        addon::Err(requester, kIntent, "no-bot", "No such bot.");
        return;
    }
    std::uint32_t const guildId = GuildOf(bot);
    std::string code;
    std::string detail;
    if (!tbhost::guild_order_access::MayGiveOrders(guildId, requester, code, detail))
    {
        addon::Err(requester, kIntent, code, detail);
        return;
    }
    if (!tbhost::guild_orders::ReassignOrder(bot->GetGUID().GetCounter(),
            newBot->GetGUID().GetCounter(), code, detail))
    {
        addon::Err(requester, kIntent, code.empty() ? "invalid" : code, detail);
        return;
    }
    addon::Ack(requester, kIntent, "bot:" + bot->GetName(), 1, "reassign");
}

void HandleCancel(Player* requester, std::vector<std::string> const& words)
{
    if (words.size() < 2)
    {
        addon::Err(requester, kIntent, "invalid", "Usage: order <bot> cancel.");
        return;
    }
    Player* bot = FindOnlineHostBot(words[0]);
    if (!bot)
    {
        addon::Err(requester, kIntent, "no-bot", "No such bot.");
        return;
    }
    std::uint32_t const guildId = GuildOf(bot);
    std::string code;
    std::string detail;
    if (!tbhost::guild_order_access::MayGiveOrders(guildId, requester, code, detail))
    {
        addon::Err(requester, kIntent, code, detail);
        return;
    }
    std::uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    if (!tbhost::guild_orders::FindOrder(botGuidLow))
    {
        addon::Err(requester, kIntent, "not-found", "That bot has no order.");
        return;
    }
    bool deliveryKept = false;
    if (!tbhost::guild_orders::CancelOrder(botGuidLow, &deliveryKept))
    {
        addon::Err(requester, kIntent, "not-found", "That bot has no order.");
        return;
    }
    // The row was already carrying its quota: the cancel detaches it into a
    // final delivery, so the stock still reaches the guild. Say so, or the
    // player reads the ACK as "everything stopped".
    if (!deliveryKept)
        tbhost::guild_orders::SetOrderWorking(botGuidLow, false);
    addon::Ack(requester, kIntent, "bot:" + bot->GetName(), 1, "cancel");
    if (deliveryKept && requester->GetSession())
        ChatHandler(requester->GetSession()).SendSysMessage(
            bot->GetName() + ": order cancelled; the items it is carrying will still be delivered.");
}

// The player enchant give runs the same `.tb guildorder create ... enchant`
// handler the GameMaster path uses, over a capturing handler: one record and
// one lifecycle for both transports.
void HandleEnchantCreateAddon(Player* requester, std::string_view tail)
{
    EnchantGiveArgs args;
    if (!ParseEnchantGiveArgs(tail, args))
    {
        addon::Err(requester, kIntent, "invalid", args.error);
        return;
    }
    h3::Words words;
    words.w.push_back("create");
    for (std::string const& word : SplitWords(tail))
        words.w.push_back(word);
    CaptureHandler handler;
    tbhost::guild_orders::HandleEnchantCreate(&handler, words, requester);
    std::vector<Record> const reply = ParseReply(handler.lines);
    if (RelayReplyError(requester, reply))
        return;
    bool created = false;
    for (Record const& rec : reply)
        if (rec.kind == "guildorder" && Field(rec, "op") == "create")
            created = true;
    if (!created)
    {
        addon::Err(requester, kIntent, "invalid", "The enchant order could not be stored.");
        return;
    }
    Player* bot = FindOnlineHostBot(args.bot);
    addon::Ack(requester, kIntent, "bot:" + (bot ? bot->GetName() : args.bot), 1, "enchant");
    if (bot)
        if (std::uint32_t const guildId = GuildOf(bot))
            SendOrderList(requester, guildId);
}

// `.bot order <bot> meet`: the same Meet decision the `.tb guildorder meet`
// path makes (capital, cooldown, materials, bot tied up), with the outcomes
// the addon can show.
void HandleMeetAddon(Player* requester, std::vector<std::string> const& words)
{
    if (words.size() < 2)
    {
        addon::Err(requester, kIntent, "invalid", "Usage: order <bot> meet.");
        return;
    }
    Player* bot = FindOnlineHostBot(words[0]);
    if (!bot)
    {
        addon::Err(requester, kIntent, "no-bot", "No such bot.");
        return;
    }
    h3::Words meetWords;
    meetWords.w = { "meet", bot->GetName() };
    CaptureHandler handler;
    tbhost::guild_orders::HandleEnchantMeet(&handler, meetWords, requester);
    std::vector<Record> const reply = ParseReply(handler.lines);
    if (RelayReplyError(requester, reply))
        return;
    std::string status;
    std::string code;
    std::string message;
    std::string waitMinutes;
    for (Record const& rec : reply)
    {
        if (rec.kind != "guildorder")
            continue;
        status = Field(rec, "status");
        code = Field(rec, "code");
        message = Field(rec, "msg");
        waitMinutes = Field(rec, "wait");
    }
    if (status.empty())
    {
        addon::Err(requester, kIntent, "noorder", "That bot has no enchant order from you.");
        return;
    }
    if (status == "refused")
    {
        if (message.empty() && code == "cooldown")
            message = "The bot just came for nothing. Try again in " +
                (waitMinutes.empty() ? std::string("a few") : waitMinutes) + " min.";
        if (message.empty())
            message = code.empty() ? "The bot cannot meet now." : code;
        addon::Err(requester, kIntent, code.empty() ? "refused" : code, message);
        return;
    }
    addon::Ack(requester, kIntent, "bot:" + bot->GetName(), 1, "meet " + status);
}

void HandleCreate(Player* requester, std::string_view tail)
{
    std::vector<std::string> const words = SplitWords(tail);
    if (words.size() >= 2 && addon::pure::Lower(words[1]) == "enchant")
    {
        HandleEnchantCreateAddon(requester, tail);
        return;
    }
    GiveArgs args;
    if (!ParseGiveArgs(tail, args))
    {
        addon::Err(requester, kIntent, "invalid", args.error);
        return;
    }
    if (args.kind == "buy" && !PlayerBuyAllowed())
    {
        addon::Err(requester, kIntent, GuildOrders::PlayerBuyRefusalCode(), GuildOrders::PlayerBuyRefusal());
        return;
    }
    if (args.kind != "farm" && args.kind != "craft" && args.kind != "buy")
    {
        addon::Err(requester, kIntent, "bad-type", args.kind);
        return;
    }
    Player* bot = FindOnlineHostBot(args.bot);
    if (!bot)
    {
        addon::Err(requester, kIntent, "no-bot", "No such bot.");
        return;
    }
    std::uint32_t const guildId = GuildOf(bot);
    if (!guildId)
    {
        addon::Err(requester, kIntent, "not-guild", "The bot is not in a guild.");
        return;
    }
    if (!tbhost::guild_order_access::TakesGuildOrders(bot->GetGUID().GetCounter()))
    {
        addon::Err(requester, kIntent, "hired", "Only the guild's own bots and your alts take guild orders, not a hired companion.");
        return;
    }
    std::string code;
    std::string detail;
    if (!tbhost::guild_order_access::MayGiveOrders(guildId, requester, code, detail))
    {
        addon::Err(requester, kIntent, code, detail);
        return;
    }
    if (!tbhost::guild_orders::IsOrderStoreAvailable())
    {
        addon::Err(requester, kIntent, "store-unavailable", "The order store is not available.");
        return;
    }

    // The same plan the preview and search show: a craft the bot cannot make,
    // or an item nothing can source, is refused before the row exists.
    std::vector<Record> const preview = RunRead(requester,
        "preview " + bot->GetName() + " " + args.kind + " " + std::to_string(args.itemId) + " " +
            std::to_string(args.amount),
        "preview");
    if (RelayReplyError(requester, preview))
        return;
    if (RefusePlan(requester, preview, args.kind, args.itemId))
        return;
    if (RefuseHandoff(requester, preview))
        return;

    OrderRecord record;
    record.botGuidLow = bot->GetGUID().GetCounter();
    record.guildId = guildId;
    record.giverGuidLow = requester ? requester->GetGUID().GetCounter() : record.botGuidLow;
    record.rootGiverGuidLow = record.giverGuidLow;
    record.giverCanWithdrawGold = tbhost::guild_orders::GiverMayDrawGuildGold(record.guildId, record.giverGuidLow);
    record.type = args.kind == "craft" ? OrderType::Craft
        : (args.kind == "buy" ? OrderType::Buy : OrderType::Farm);
    record.itemId = args.itemId;
    record.amount = args.amount;
    record.hours = args.hasHours ? args.hours : GuildOrders::kDefaultOrderHours;
    record.keep = args.keep;
    record.stockTarget = args.keep ? args.amount : 0;
    record.goldCap = args.gold;
    record.hasGoldCap = args.hasGold;
    record.bringItems = args.bring;
    record.state = GuildOrders::OrderState::Working;
    record.reason = GuildOrders::OrderReason::None;
    // The row starts on the zone the preview promised. A farm order is never
    // a blank plan: without this the addon row read '-' until the travel leg
    // first ran, so a bot that was recovering or fighting showed no zone at
    // all while its order clock was already ticking.
    if (record.type == OrderType::Farm)
        for (Record const& rec : preview)
            if (rec.kind == "orderpreview")
            {
                record.farmZoneId = ParseUintOr(Field(rec, "zoneid"));
                record.farmChance = std::uint8_t(ParseUintOr(Field(rec, "chance")));
                record.farmItemId = args.itemId;
                break;
            }
    if (!tbhost::guild_orders::GiveOrder(record))
    {
        addon::Err(requester, kIntent, "store-write-failed", "The order could not be stored.");
        return;
    }
    // `.tb guildorder create` stores the row; `work` is what starts the bot.
    // The addon's give is one action, so the order starts here.
    tbhost::guild_orders::SetOrderWorking(bot->GetGUID().GetCounter(), true);
    addon::Ack(requester, kIntent, "bot:" + bot->GetName(), 1, args.kind);
    // The TB server pushes a live TBM:ORDER; TBF has no live order push yet, so
    // the new row is reported with the snapshot the addon already accepts.
    SendOrderList(requester, guildId);
}

void HandlePreview(Player* requester, std::string_view tail)
{
    PreviewArgs args;
    if (!ParsePreviewArgs(tail, args))
    {
        addon::Err(requester, kIntent, "invalid", args.error);
        return;
    }
    if (args.kind == "buy" && !PlayerBuyAllowed())
    {
        addon::Err(requester, kIntent, GuildOrders::PlayerBuyRefusalCode(), GuildOrders::PlayerBuyRefusal());
        return;
    }
    if (args.kind != "farm" && args.kind != "craft" && args.kind != "buy")
    {
        addon::Err(requester, kIntent, "bad-type", args.kind);
        return;
    }
    std::vector<Record> const reply = RunRead(requester,
        "preview " + args.bot + " " + args.kind + " " + std::to_string(args.itemId) + " " +
            std::to_string(args.amount),
        "preview");
    if (RelayReplyError(requester, reply))
        return;
    if (RefusePlan(requester, reply, args.kind, args.itemId))
        return;
    if (RefuseHandoff(requester, reply))
        return;

    std::string goldCap = "-";
    if (Player* bot = FindOnlineHostBot(args.bot))
        if (auto const order = tbhost::guild_orders::FindOrder(bot->GetGUID().GetCounter()))
            if (order->hasGoldCap)
                goldCap = std::to_string(order->goldCap);

    std::vector<std::string> const lines = PreviewLines(reply, goldCap, args.bring);
    if (lines.empty())
    {
        addon::Err(requester, kIntent, "invalid", "The preview is not available.");
        return;
    }
    SendLines(requester, lines);
}

void HandleSteps(Player* requester, std::vector<std::string> const& words)
{
    if (words.size() < 2)
    {
        addon::Err(requester, kIntent, "invalid", "Usage: order <bot> steps.");
        return;
    }
    std::vector<Record> const reply = RunRead(requester, "steps " + words[0], "steps");
    if (RelayReplyError(requester, reply))
        return;
    std::vector<std::string> const lines = StepLines(reply);
    if (lines.empty())
    {
        addon::Err(requester, kIntent, "no-bot", "No such bot.");
        return;
    }
    SendLines(requester, lines);
}

void HandleSearch(Player* requester, std::string const& tailAfterSearch)
{
    std::vector<std::string> const words = SplitWords(tailAfterSearch);
    if (words.empty())
    {
        addon::Err(requester, kIntent, "invalid", "Usage: order search <bot> <farm|craft|buy|enchant> <text>.");
        return;
    }
    std::string const first = addon::pure::Lower(words[0]);
    if (first == "craft" || first == "enchant")
    {
        // Guild-wide pick-a-bot search (no bot named).
        std::vector<Record> const reply = RunRead(requester, "who " + tailAfterSearch, "who");
        if (RelayReplyError(requester, reply))
            return;
        SendLines(requester, WhoLines(reply, first));
        return;
    }

    if (words.size() < 2)
    {
        addon::Err(requester, kIntent, "invalid", "Usage: order search <bot> <farm|craft|buy|enchant> <text>.");
        return;
    }
    std::string const kind = addon::pure::Lower(words[1]);
    if (kind == "buy" && !PlayerBuyAllowed())
    {
        addon::Err(requester, kIntent, GuildOrders::PlayerBuyRefusalCode(), GuildOrders::PlayerBuyRefusal());
        return;
    }
    if (kind != "farm" && kind != "craft" && kind != "buy" && kind != "enchant")
    {
        addon::Err(requester, kIntent, "bad-type", kind);
        return;
    }
    std::vector<Record> const reply = RunRead(requester, "search " + tailAfterSearch, "search");
    if (RelayReplyError(requester, reply))
        return;
    SendLines(requester, kind == "enchant" ? EnchantLines(reply) : ItemLines(reply));
}

void HandleOrderVerb(Player* requester, std::string_view args)
{
    OrderCall const call = ParseOrderCall(args);
    std::vector<std::string> const words = SplitWords(args);
    if (call.verb.empty())
    {
        addon::Err(requester, kIntent, "invalid",
            words.size() < 2
                ? "Usage: order <bot> <farm|craft|buy|enchant|preview|cancel|steps|meet>."
                : "Usage: order list|access|rank|reassign|search <args>|<bot> <farm|craft|buy|enchant|preview|cancel|steps|meet>.");
        return;
    }
    if (call.verb == "list")
    {
        HandleList(requester);
        return;
    }
    if (call.verb == "access")
    {
        HandleAccess(requester);
        return;
    }
    if (call.verb == "rank")
    {
        HandleRank(requester, words);
        return;
    }
    if (call.verb == "reassign")
    {
        HandleReassign(requester, words);
        return;
    }
    if (call.verb == "search")
    {
        HandleSearch(requester, call.tail);
        return;
    }
    if (call.verb == "cancel")
    {
        HandleCancel(requester, words);
        return;
    }
    if (call.verb == "steps")
    {
        HandleSteps(requester, words);
        return;
    }
    if (call.verb == "meet")
    {
        HandleMeetAddon(requester, words);
        return;
    }
    if (call.verb == "preview")
    {
        HandlePreview(requester, call.tail);
        return;
    }
    if (call.verb == "farm" || call.verb == "craft" || call.verb == "buy" || call.verb == "enchant")
    {
        HandleCreate(requester, call.tail);
        return;
    }
    addon::Err(requester, kIntent, "invalid", "Unknown order verb.");
}

} // namespace

void RegisterAddonVerbsOrders()
{
    addon::RegisterVerb("order", &HandleOrderVerb);
    addon::AdvertiseCap("guild-orders");
    addon::AdvertiseCap("guild-order-steps");
}

void AppendDynamicOrderCaps(std::vector<std::string>& caps)
{
    if (!PlayerBuyAllowed())
        caps.push_back(GuildOrders::PlayerBuyCapToken());
}

} // namespace addonorders
} // namespace TortoiseBots

#else // no engine: the order store and the `.tb guildorder` verbs do not exist

namespace TortoiseBots
{
namespace addonorders
{
void RegisterAddonVerbsOrders() { }
void AppendDynamicOrderCaps(std::vector<std::string>& /*caps*/) { }
} // namespace addonorders
} // namespace TortoiseBots

#endif
