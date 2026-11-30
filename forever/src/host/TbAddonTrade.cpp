// The `trade` addon verb and headless trade-window driver (TBF #134 piece P134-C).
#include "runtime/ClaimLifecycle.h"
#include "runtime/PoolBotTradePolicy.h"
#include "host/TbAddonTrade.h"
#include "host/TbAddonTradePure.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "runtime/HireLifecycle.h"
#include "host/TbAddonChannel.h"
#include "host/cmd/TbCmdBinding.h"
#include "host/player/TbPlayerAuthPure.h"
#include "host/run/TbRunHooks.h"
#include "host/TbHostGuildOrderEnchant.h"
#include "TbBotMgr.h"
#include "playerbot/PlayerbotAIConfig.h"

#include "BattlenetAccountMgr.h"
#include "CharacterCache.h"
#include "Group.h"
#include "Item.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "TradeData.h"
#include "TradePackets.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace TortoiseBots
{
namespace trade
{
namespace
{
std::unordered_map<std::uint64_t, TradeBotState> g_tradeStates;

std::uint32_t CallerBnet(Player* requester)
{
    WorldSession* session = requester ? requester->GetSession() : nullptr;
    if (!session)
        return 0;
    std::uint32_t const bnet = session->GetBattlenetAccountId();
    if (!bnet || Battlenet::AccountMgr::GetIdByGameAccount(session->GetAccountId()) != bnet)
        return 0;
    return bnet;
}

player::BotFacts FactsFor(Player* requester, Player* bot, std::uint32_t bnet)
{
    player::BotFacts facts;
    if (!bot)
        return facts;
    ObjectGuid const guid = bot->GetGUID();
    facts.isBot = BotMgr::Instance().IsBot(guid);
    std::uint32_t const gameAccount = sCharacterCache->GetCharacterAccountIdByGuid(guid);
    if (bnet && gameAccount && Battlenet::AccountMgr::GetIdByGameAccount(gameAccount) == bnet)
        facts.account = bnet;
    facts.master = BotMgr::Instance().MasterOf(guid).GetCounter();
    facts.commandedByCaller = requester && cmd::IsCommandedBy(requester, bot);
    if (Group* group = bot->GetGroup())
    {
        ObjectGuid const leader = group->GetLeaderGUID();
        facts.groupLeader = leader.GetCounter();
        facts.leaderIsBot = BotMgr::Instance().IsBot(leader);
    }
    facts.inRun = run::BotInRunningRun(bot);
    facts.guildControl = ClaimLifecycle::Instance().MayControl(std::uint32_t(bot->GetGUID().GetCounter()), requester);
    return facts;
}

player::Verdict CheckOwnerVerdict(Player* requester, Player* bot)
{
    WorldSession* const session = requester ? requester->GetSession() : nullptr;
    if (!session)
        return player::Verdict::NotYours;
    player::Caller caller;
    caller.gm = session->HasPermission(rbac::RBAC_PERM_COMMAND_GM);
    caller.account = CallerBnet(requester);
    caller.guid = requester->GetGUID().GetCounter();
    return player::Decide(caller, FactsFor(requester, bot, caller.account), player::Tier::Owner);
}

// A pool bot still playing free: the one the pool trade mode governs. An
// owned alt, a hire, a claimed guild bot and a bot with a master keep their
// ordinary trades.
bool IsMasterlessPoolBot(Player* bot)
{
    if (!bot)
        return false;
    ObjectGuid const guid = bot->GetGUID();
    return BotMgr::Instance().IsFreePoolBot(guid) &&
        !HireLifecycle::Instance().IsHired(guid) &&
        !ClaimLifecycle::Instance().IsClaimed(std::uint32_t(guid.GetCounter()));
}

bool TraderInBotGroup(Player* requester, Player* bot)
{
    if (!requester || !bot)
        return false;
    Group* group = bot->GetGroup();
    return group && group->IsMember(requester->GetGUID());
}

struct TradeValue
{
    bool botGives = false;
    bool playerGives = false;
};

TradeValue ValueInTrade(TradeData const* botTrade, TradeData const* playerTrade)
{
    TradeValue value;
    if (!botTrade || !playerTrade)
        return value;
    value.botGives = botTrade->GetMoney() != 0;
    value.playerGives = playerTrade->GetMoney() != 0;
    for (std::uint32_t slot = 0; slot < TRADE_SLOT_TRADED_COUNT; ++slot)
    {
        if (!value.botGives && botTrade->GetItem(static_cast<TradeSlots>(slot)))
            value.botGives = true;
        if (!value.playerGives && playerTrade->GetItem(static_cast<TradeSlots>(slot)))
            value.playerGives = true;
    }
    return value;
}

bool OpenTradeWith(Player* bot, Player* requester)
{
    if (!bot || !requester || !bot->GetSession())
        return false;
    if (bot->GetTrader() == requester)
        return true;
    if (bot->GetTrader() || requester->GetTrader())
        return false;

    WorldPackets::Trade::InitiateTrade packet{ WorldPacket(CMSG_INITIATE_TRADE) };
    packet.Guid = requester->GetGUID();
    bot->GetSession()->HandleInitiateTradeOpcode(packet);
    return bot->GetTrader() == requester;
}

void HandleTradeVerb(Player* requester, std::string_view args)
{
    if (!requester || !requester->GetSession())
        return;

    ParsedTradeArgs const parsed = ParseTradeArgs(args);
    if (!parsed.valid)
    {
        addon::Err(requester, "trade", "invalid", "Usage: trade [<bot>]");
        return;
    }

    Player* bot = nullptr;
    if (parsed.hasBotName)
        bot = ObjectAccessor::FindPlayerByName(parsed.botName);

    std::string code, detail, botName;
    if (!Request(requester, bot, code, detail, botName))
    {
        addon::Err(requester, "trade", code, detail);
        return;
    }

    std::string const scope = "bot:" + addon::Safe(botName);
    addon::Ack(requester, "trade", scope, 1, "open");
}

class tortoisebots_trade_tick : public WorldScript
{
public:
    tortoisebots_trade_tick() : WorldScript("tortoisebots_trade_tick") { }

    void OnUpdate(uint32 /*diff*/) override
    {
        if (!BotMgr::Instance().Enabled())
        {
            g_tradeStates.clear();
            return;
        }

        PoolBotTradeMode const tradeMode = ParsePoolBotTradeMode(sPlayerbotAIConfig.poolBotTradeMode);
        std::vector<std::uint64_t> activeBotCounters;
        for (ObjectGuid const& guid : BotMgr::Instance().BotGuids())
        {
            Player* bot = ObjectAccessor::FindConnectedPlayer(guid);
            if (!bot || !bot->IsInWorld() || !bot->GetSession())
                continue;

            TradeData* myTrade = bot->GetTradeData();
            if (!myTrade)
                continue;

            std::uint64_t const key = guid.GetCounter();
            activeBotCounters.push_back(key);

            Player* trader = myTrade->GetTrader();
            // A guild order's enchant window belongs to the enchant service:
            // the giver is not the bot owner, and the window's spell and
            // accept are driven there (TbHostGuildOrderEnchant.cpp).
            if (trader && tbhost::guild_orders::IsEnchantOrderTrader(bot, trader))
                continue;

            TradeData* hisTrade = trader ? trader->GetTradeData() : nullptr;
            player::Verdict const ownerVerdict = trader ? CheckOwnerVerdict(trader, bot) : player::Verdict::NotYours;
            bool const traderTrusted = ownerVerdict == player::Verdict::Allowed;
            // Only a real player's window is a stranger's to open: bot-to-bot
            // trade life stays on the engine's own path. A running dungeon
            // keeps its refusal too: the mode never reopens a window the run
            // closed for every caller.
            bool const traderIsRealPlayer = trader && trader->GetSession() && !trader->GetSession()->IsBot();
            bool const poolModeApplies = traderIsRealPlayer && IsMasterlessPoolBot(bot) &&
                ownerVerdict == player::Verdict::NotYours;
            bool const traderInGroup = TraderInBotGroup(trader, bot);

            TradeTickInput in;
            in.hasTrade = true;
            in.hasPartnerTrade = hisTrade && hisTrade->GetTrader() == bot;
            in.serial = myTrade->GetSerial();
            in.awaitingProposerBusy = myTrade->IsAwaitingProposerBusy();
            in.traderAllowed = trader &&
                PoolBotTradeWindowAllowed(tradeMode, poolModeApplies, traderTrusted, traderInGroup);
            if (in.hasPartnerTrade)
            {
                TradeValue const value = ValueInTrade(myTrade, hisTrade);
                in.settleAllowed = PoolBotTradeCompletionAllowed(tradeMode, poolModeApplies, traderTrusted,
                    traderInGroup, value.botGives, value.playerGives);
                in.hisAccepted = hisTrade->IsAccepted();
                in.myAccepted = myTrade->IsAccepted();
                in.hisServerStateIndex = hisTrade->GetServerStateIndex();
            }

            TradeBotState prevState;
            if (auto it = g_tradeStates.find(key); it != g_tradeStates.end())
                prevState = it->second;

            TradeTickDecision const decision = DecideTradeTick(in, prevState);
            g_tradeStates[key] = decision.nextState;

            // The mode forbade the direction of an already-accepted trade:
            // say so once instead of leaving the trader guessing.
            bool const refusedCompletion = decision.action == TradeTickAction::Cancel &&
                in.traderAllowed && in.hasPartnerTrade && in.hisAccepted && !in.myAccepted && !in.settleAllowed;

            switch (decision.action)
            {
                case TradeTickAction::Cancel:
                {
                    if (refusedCompletion && trader)
                        bot->Whisper("I can't complete that trade.", LANG_UNIVERSAL, trader);
                    WorldPackets::Trade::CancelTrade cancel{ WorldPacket(CMSG_CANCEL_TRADE) };
                    bot->GetSession()->HandleCancelTradeOpcode(cancel);
                    break;
                }
                case TradeTickAction::BeginTrade:
                {
                    WorldPackets::Trade::BeginTrade begin{ WorldPacket(CMSG_BEGIN_TRADE) };
                    bot->GetSession()->HandleBeginTradeOpcode(begin);
                    break;
                }
                case TradeTickAction::AcceptTrade:
                {
                    WorldPackets::Trade::AcceptTrade accept{ WorldPacket(CMSG_ACCEPT_TRADE) };
                    accept.StateIndex = in.hisServerStateIndex;
                    bot->GetSession()->HandleAcceptTradeOpcode(accept);
                    break;
                }
                case TradeTickAction::None:
                    break;
            }
        }

        for (auto it = g_tradeStates.begin(); it != g_tradeStates.end();)
        {
            bool stillActive = false;
            for (std::uint64_t counter : activeBotCounters)
            {
                if (counter == it->first)
                {
                    stillActive = true;
                    break;
                }
            }
            if (!stillActive)
                it = g_tradeStates.erase(it);
            else
                ++it;
        }
    }
};
} // namespace

// TB's `.bot trade` (commands/Upkeep.cpp HandleTrade) and the addon's `trade` verb: the trade window with `bot`,
// or with the requester's selection when `bot` is null. `openedWith` is the bot the window opened with.
bool Request(Player* requester, Player* bot, std::string& code, std::string& detail, std::string& openedWith)
{
    if (!requester || !requester->GetSession())
    {
        code = "requester";
        detail = "Requester must be in world.";
        return false;
    }
    if (!bot)
    {
        Unit* selected = requester->GetSelectedUnit();
        bot = selected ? selected->ToPlayer() : nullptr;
    }
    if (!bot || !BotMgr::Instance().IsBot(bot->GetGUID()) || !bot->IsInWorld())
    {
        code = "no-bot";
        detail = "Target an alive companion bot to trade.";
        return false;
    }
    player::Verdict const verdict = CheckOwnerVerdict(requester, bot);
    if (verdict != player::Verdict::Allowed)
    {
        code = player::CodeOf(verdict);
        detail = "You cannot trade with that bot.";
        return false;
    }
    if (!bot->IsAlive())
    {
        code = "dead";
        detail = "The bot must be alive.";
        return false;
    }
    if (!OpenTradeWith(bot, requester))
    {
        code = "busy";
        detail = "Trade could not be opened (busy, too far, or in combat).";
        return false;
    }
    openedWith = bot->GetName();
    return true;
}

void RegisterAddonVerbsTrade()
{
    addon::RegisterVerb("trade", &HandleTradeVerb);
    new tortoisebots_trade_tick();
}

bool HandleItemTrade(Player* requester, std::string_view botName)
{
    if (!requester || !requester->GetSession())
        return false;

    Player* bot = ObjectAccessor::FindPlayerByName(std::string(botName));
    if (!bot || !BotMgr::Instance().IsBot(bot->GetGUID()) || !bot->IsInWorld())
    {
        addon::Err(requester, "item trade", "no-bot", "Unknown or uncontrollable bot name.");
        return true;
    }

    player::Verdict const verdict = CheckOwnerVerdict(requester, bot);
    if (verdict != player::Verdict::Allowed)
    {
        addon::Err(requester, "item trade", player::CodeOf(verdict), "Unknown or uncontrollable bot name.");
        return true;
    }

    if (!bot->IsAlive())
    {
        addon::Err(requester, "item trade", "dead", "The bot must be alive.");
        return true;
    }

    if (!OpenTradeWith(bot, requester))
    {
        addon::Err(requester, "item trade", "busy", "Trade could not be opened (busy, too far, or in combat).");
        return true;
    }

    std::string const scope = "bot:" + addon::Safe(bot->GetName());
    addon::Ack(requester, "item trade", scope, 1, "open");
    return true;
}

bool PlaceItemInOpenTrade(Player* requester, Player* bot, Item* item, std::uint8_t bag, std::uint8_t slot)
{
    if (!requester || !bot || !item || !bot->GetSession())
        return false;

    std::string const scope = "bot:" + addon::Safe(bot->GetName());
    std::uint32_t const itemId = item->GetEntry();

    if (!item->CanBeTraded(false, true) || item->IsBindedNotWith(requester))
    {
        addon::Err(requester, "item give", "no-trade", "This item cannot be traded (soulbound or quest item).");
        return true;
    }

    if (bot->GetTrader() != requester)
    {
        if (!OpenTradeWith(bot, requester))
        {
            addon::Err(requester, "item give", "busy", "Trade could not be opened (busy, too far, or in combat).");
            return true;
        }
        addon::Ack(requester, "item give", scope, 1, std::to_string(itemId) + " pending");
        return true;
    }

    TradeData* trade = bot->GetTradeData();
    if (!trade)
    {
        addon::Err(requester, "item give", "busy", "Trade could not be opened (busy, too far, or in combat).");
        return true;
    }

    if (trade->HasItem(item->GetGUID()))
    {
        addon::Ack(requester, "item give", scope, 1, std::to_string(itemId));
        return true;
    }

    std::array<bool, kTradedSlotCount> occupied{};
    for (std::size_t i = 0; i < kTradedSlotCount; ++i)
        occupied[i] = trade->GetItem(TradeSlots(i)) != nullptr;

    int const tradeSlot = FindFreeTradeSlot(occupied);
    if (tradeSlot < 0)
    {
        addon::Err(requester, "item give", "trade-full", "The trade window is full.");
        return true;
    }

    WorldPackets::Trade::SetTradeItem packet{ WorldPacket(CMSG_SET_TRADE_ITEM) };
    packet.TradeSlot = static_cast<uint8>(tradeSlot);
    packet.PackSlot = bag;
    packet.ItemSlotInPack = slot;
    bot->GetSession()->HandleSetTradeItemOpcode(packet);

    if (!trade->HasItem(item->GetGUID()))
    {
        addon::Err(requester, "item give", "failed", "The trade refused this item.");
        return true;
    }

    addon::Ack(requester, "item give", scope, 1, std::to_string(itemId));
    return true;
}

} // namespace trade
} // namespace TortoiseBots

#else

namespace TortoiseBots
{
namespace trade
{
void RegisterAddonVerbsTrade() { }
bool HandleItemTrade(Player*, std::string_view) { return false; }
bool PlaceItemInOpenTrade(Player*, Player*, Item*, std::uint8_t, std::uint8_t) { return false; }
bool Request(Player*, Player*, std::string& code, std::string& detail, std::string&)
{
    code = "no-engine";
    detail = "the engine is not built in";
    return false;
}
} // namespace trade
} // namespace TortoiseBots

#endif
