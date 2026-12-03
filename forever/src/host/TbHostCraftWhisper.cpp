// The `craft` and `wts` whisper words: the world half. A craft plan is per bot and lives only in memory; the trade
// window is driven here, so the reagent hand-over and the fee never race the generic addon `trade` driver (which asks
// HandlesTrade before it acts). All state is world-thread only; the tick walks the open plans, never all bots.
#include "host/TbHostCraftWhisper.h"
#include "host/TbCraftWhisperPure.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbBackpackSlots.h"
#include "host/TbHostProfession.h"
#include "host/TbText.h"
#include "host/player/TbPlayerCmd.h"

#include "TbBotMgr.h"
#include "runtime/ClaimLifecycle.h"
#include "runtime/HireLifecycle.h"
#include "runtime/PlayerbotAIStorage.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"
#include "playerbot/strategy/values/ItemUsageValue.h"

#include "Bag.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellPackets.h"
#include "Timer.h"
#include "TradeData.h"
#include "TradePackets.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tbhost
{
namespace craftwhisper
{
namespace
{

// 15 minutes without a whisper or a window action ends a plan; the bot must not wait forever for a player who walked away.
constexpr std::uint32_t kIdleExpiryMs = 15u * 60u * 1000u;
constexpr std::uint32_t kCastRetryMs = 1500u;
constexpr std::uint32_t kCastTimeoutMs = 12000u;
constexpr std::uint32_t kTradeReopenMs = 5000u;
constexpr std::size_t kKnownListBytes = 200;

enum class Phase
{
    WaitingReagents,
    Casting,
    WaitingPayment,
};

struct Session
{
    Plan plan;
    ObjectGuid botGuid;
    ObjectGuid requesterGuid;
    Phase phase = Phase::WaitingReagents;
    std::uint32_t lastTouchMs = 0;

    // The open window handshake: one BUSY/BEGIN per window serial.
    std::uint64_t tradeSerial = 0;
    bool busySent = false;
    bool begun = false;

    // The reagent hand-over: the bot's counts just before it accepted, so the window completing (not a cancel) is what shows.
    bool acceptedReagents = false;
    std::vector<std::uint32_t> reagentCountsBefore;

    // The cast: two attempts, each a few seconds apart, and a product count that must rise.
    std::uint32_t castAttempts = 0;
    std::uint32_t castAtMs = 0;
    std::uint32_t itemCountBefore = 0;

    // The fee window.
    std::uint64_t placedSerial = 0;
    std::uint64_t advisedSerial = 0;
    bool paymentAccepted = false;
    std::uint64_t moneyBefore = 0;
    std::uint32_t itemCountBeforePayment = 0;
    std::uint32_t initiatedMs = 0;
    bool readySaid = false;
};

std::unordered_map<std::uint32_t, Session>& Sessions()
{
    static std::unordered_map<std::uint32_t, Session> sessions;
    return sessions;
}

std::uint32_t KeyOf(Player* player)
{
    return player ? std::uint32_t(player->GetGUID().GetCounter()) : 0;
}

std::uint32_t NowMs()
{
    return getMSTime();
}

std::string ItemLink(ItemTemplate const* proto, std::uint32_t count = 0)
{
    if (!proto)
        return {};
    char const* name = proto->GetDefaultLocaleName();
    if (!name)
        return {};
    char color[16];
    std::snprintf(color, sizeof(color), "%x", ItemQualityColors[proto->GetQuality()]);
    std::string out = std::string("|c") + color + "|Hitem:" + std::to_string(proto->GetId()) +
        ":0:0:0:0:0:0:0|h[" + name + "]|h|r";
    if (count > 1)
        out += "x" + std::to_string(count);
    return out;
}

bool BuildPlan(Player* bot, std::uint32_t itemId, Plan& plan)
{
    ItemTemplate const* proto = itemId ? sObjectMgr->GetItemTemplate(itemId) : nullptr;
    if (!proto)
        return false;
    std::uint32_t const spellId = tbhost::prof::FindCraftRecipeForItem(bot, itemId);
    if (!spellId)
        return false;
    SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spell)
        return false;

    Plan out;
    out.itemId = itemId;
    out.spellId = spellId;
    std::uint32_t const requiredLevel = proto->GetBaseRequiredLevel() > 0
        ? std::uint32_t(proto->GetBaseRequiredLevel()) : 0u;
    out.feeCopper = CraftFeeCopper(proto->GetBaseItemLevel(), requiredLevel);
    for (std::uint8_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
        if (spell->Reagent[i] > 0 && spell->ReagentCount[i] > 0)
            out.reagents.push_back(Reagent{ std::uint32_t(spell->Reagent[i]), std::uint32_t(spell->ReagentCount[i]) });
    if (out.reagents.empty())
        return false;

    plan = std::move(out);
    return true;
}

// The recipes the bot can start itself: a known CREATE_ITEM spell whose recipe passes the profession gate. Deduplicated by the
// created item and sorted by name; explicit commands only, so this scan never runs on a tick.
std::vector<std::pair<std::string, std::string>> KnownCrafts(Player* bot)
{
    std::vector<std::pair<std::string, std::string>> rows;
    if (!bot)
        return rows;

    std::vector<std::uint32_t> candidates;
    for (auto const& [spellId, playerSpell] : bot->GetSpellMap())
    {
        if (playerSpell.state == PLAYERSPELL_REMOVED || playerSpell.disabled)
            continue;
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!spell)
            continue;
        for (SpellEffectInfo const& effect : spell->GetEffects())
            if (effect.Effect == SPELL_EFFECT_CREATE_ITEM && effect.ItemType > 0)
                candidates.push_back(std::uint32_t(effect.ItemType));
    }
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

    for (std::uint32_t itemId : candidates)
    {
        if (!tbhost::prof::FindCraftRecipeForItem(bot, itemId))
            continue;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (!proto || !proto->GetDefaultLocaleName())
            continue;
        rows.emplace_back(proto->GetDefaultLocaleName(), ItemLink(proto));
    }
    std::sort(rows.begin(), rows.end(), [](auto const& left, auto const& right) { return left.first < right.first; });
    return rows;
}

std::vector<SideItem> PlayerSideItems(Player* player)
{
    std::vector<SideItem> out;
    TradeData* trade = player ? player->GetTradeData() : nullptr;
    if (!trade)
        return out;
    for (std::uint32_t slot = 0; slot < TRADE_SLOT_TRADED_COUNT; ++slot)
        if (Item* item = trade->GetItem(TradeSlots(slot)))
            out.push_back(SideItem{ item->GetEntry(), item->GetCount() });
    return out;
}

bool BotSideHasItem(TradeData* trade, std::uint32_t itemId)
{
    if (!trade)
        return false;
    for (std::uint32_t slot = 0; slot < TRADE_SLOT_TRADED_COUNT; ++slot)
        if (Item* item = trade->GetItem(TradeSlots(slot)))
            if (item->GetEntry() == itemId)
                return true;
    return false;
}

Item* FindBagItem(Player* bot, std::uint32_t itemId)
{
    if (!bot)
        return nullptr;
    for (std::uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            if (item->GetEntry() == itemId)
                return item;
    for (std::uint8_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Bag* bag = bot->GetBagByPos(bagSlot);
        if (!bag)
            continue;
        for (std::uint32_t slot = 0; slot < bag->GetBagSize(); ++slot)
            if (Item* item = bag->GetItemByPos(std::uint8_t(slot)))
                if (item->GetEntry() == itemId)
                    return item;
    }
    return nullptr;
}

void CancelTrade(Player* bot)
{
    if (!bot || !bot->GetSession() || !bot->GetTrader())
        return;
    WorldPackets::Trade::CancelTrade cancel{ WorldPacket(CMSG_CANCEL_TRADE) };
    bot->GetSession()->HandleCancelTradeOpcode(cancel);
}

void AcceptTrade(Player* bot, TradeData* his)
{
    if (!bot || !bot->GetSession() || !his)
        return;
    WorldPackets::Trade::AcceptTrade accept{ WorldPacket(CMSG_ACCEPT_TRADE) };
    accept.StateIndex = his->GetServerStateIndex();
    bot->GetSession()->HandleAcceptTradeOpcode(accept);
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

bool PlaceItem(Player* bot, TradeData* mine, Item* item)
{
    if (!bot || !bot->GetSession() || !mine || !item)
        return false;
    for (std::uint32_t slot = 0; slot < TRADE_SLOT_TRADED_COUNT; ++slot)
    {
        if (mine->GetItem(TradeSlots(slot)))
            continue;
        WorldPackets::Trade::SetTradeItem packet{ WorldPacket(CMSG_SET_TRADE_ITEM) };
        packet.TradeSlot = std::uint8_t(slot);
        packet.PackSlot = item->GetBagSlot();
        packet.ItemSlotInPack = item->GetSlot();
        bot->GetSession()->HandleSetTradeItemOpcode(packet);
        return true;
    }
    return false;
}

void CastCraft(Player* bot, std::uint32_t spellId)
{
    if (!bot || !bot->GetSession())
        return;
    if (bot->IsMounted())
        bot->Dismount();
    WorldPackets::Spells::CastSpell packet{ WorldPacket(CMSG_CAST_SPELL) };
    packet.Cast.SpellID = int32(spellId);
    packet.Cast.Target.Flags = TARGET_FLAG_NONE;
    packet.Cast.Target.Unit = bot->GetGUID();
    bot->GetSession()->HandleCastSpellOpcode(packet);
}

bool IsWtsBot(Player* bot)
{
    if (!bot)
        return false;
    ObjectGuid const guid = bot->GetGUID();
    return TortoiseBots::BotMgr::Instance().IsFreePoolBot(guid) &&
        !TortoiseBots::HireLifecycle::Instance().IsHired(guid) &&
        !TortoiseBots::ClaimLifecycle::Instance().IsClaimed(std::uint32_t(guid.GetCounter()));
}

std::string_view FirstWord(std::string_view text, std::string_view& rest)
{
    text = TrimSpace(text);
    std::size_t split = 0;
    while (split < text.size() && !IsSpace(text[split]))
        ++split;
    rest = TrimSpace(text.substr(split));
    return text.substr(0, split);
}

// The headless side answers the proposal the way a client does: a proposer clears its own busy flag, then the window begins.
void RunWindowHandshake(Player* bot, TradeData* mine, Session& session)
{
    if (!bot || !mine)
        return;
    if (mine->GetSerial() != session.tradeSerial)
    {
        session.tradeSerial = mine->GetSerial();
        session.busySent = false;
        session.begun = false;
    }
    if (mine->IsAwaitingProposerBusy() && !session.busySent)
    {
        WorldPackets::Trade::BusyTrade busy{ WorldPacket(CMSG_BUSY_TRADE) };
        bot->GetSession()->HandleBusyTradeOpcode(busy);
        session.busySent = true;
    }
    else if (!mine->IsAwaitingProposerBusy() && !session.begun)
    {
        WorldPackets::Trade::BeginTrade begin{ WorldPacket(CMSG_BEGIN_TRADE) };
        bot->GetSession()->HandleBeginTradeOpcode(begin);
        session.begun = true;
    }
}

void ForgetSession(Player* bot, Session const& session)
{
    if (bot && bot->GetTrader() && bot->GetTrader()->GetGUID() == session.requesterGuid)
        CancelTrade(bot);
    Sessions().erase(KeyOf(bot));
}

bool TickSession(Session& session, Player* bot, Player* requester, std::uint32_t now)
{
    if (!bot->IsInWorld() || !bot->IsAlive() || !requester->IsInWorld())
        return false;
    if (getMSTimeDiff(session.lastTouchMs, now) > kIdleExpiryMs)
    {
        TortoiseBots::tbtext::Whisper(bot, requester, "tb_craft_expired");
        CancelTrade(bot);
        return false;
    }

    TradeData* mine = bot->GetTradeData();
    bool const ourWindow = mine && mine->GetTrader() == requester;
    if (ourWindow)
        RunWindowHandshake(bot, mine, session);

    switch (session.phase)
    {
        case Phase::WaitingReagents:
        {
            if (ourWindow)
            {
                TradeData* his = requester->GetTradeData();
                if (his && his->GetTrader() == bot)
                {
                    TradeCheck const check = CheckReagentTrade(session.plan, PlayerSideItems(requester), his->GetMoney());
                    if (check.verdict == TradeVerdict::Refuse)
                    {
                        if (session.advisedSerial != mine->GetSerial())
                        {
                            TortoiseBots::tbtext::Whisper(bot, requester, "tb_craft_reagents_only");
                            session.advisedSerial = mine->GetSerial();
                        }
                        session.lastTouchMs = now;
                        CancelTrade(bot);
                        return true;
                    }
                    if (check.verdict == TradeVerdict::Accept && !mine->IsAccepted())
                    {
                        session.acceptedReagents = true;
                        session.reagentCountsBefore.clear();
                        session.reagentCountsBefore.reserve(session.plan.reagents.size());
                        for (Reagent const& reagent : session.plan.reagents)
                            session.reagentCountsBefore.push_back(bot->GetItemCount(reagent.itemId, false));
                        AcceptTrade(bot, his);
                        session.lastTouchMs = now;
                    }
                }
            }
            else if (session.acceptedReagents)
            {
                bool gained = true;
                for (std::size_t i = 0; i < session.plan.reagents.size(); ++i)
                {
                    Reagent const& reagent = session.plan.reagents[i];
                    if (bot->GetItemCount(reagent.itemId, false) < session.reagentCountsBefore[i] + reagent.need)
                    {
                        gained = false;
                        break;
                    }
                }
                if (gained)
                {
                    session.acceptedReagents = false;
                    session.phase = Phase::Casting;
                    session.castAttempts = 0;
                    session.castAtMs = 0;
                    session.itemCountBefore = bot->GetItemCount(session.plan.itemId, false);
                    session.lastTouchMs = now;
                }
            }
            return true;
        }
        case Phase::Casting:
        {
            if (ourWindow)
                CancelTrade(bot);
            if (bot->GetItemCount(session.plan.itemId, false) > session.itemCountBefore)
            {
                session.phase = Phase::WaitingPayment;
                session.placedSerial = 0;
                session.advisedSerial = 0;
                session.paymentAccepted = false;
                session.readySaid = false;
                session.lastTouchMs = now;
                return true;
            }
            if (bot->IsNonMeleeSpellCast(false) || bot->IsInCombat())
                return true;
            if (session.castAttempts >= 2 && getMSTimeDiff(session.castAtMs, now) > kCastTimeoutMs)
            {
                TortoiseBots::tbtext::Whisper(bot, requester, "tb_craft_failed");
                session.phase = Phase::WaitingReagents;
                session.acceptedReagents = false;
                session.castAttempts = 0;
                session.castAtMs = 0;
                session.lastTouchMs = now;
                return true;
            }
            if (session.castAttempts < 2 &&
                (session.castAtMs == 0 || getMSTimeDiff(session.castAtMs, now) > kCastRetryMs))
            {
                bot->StopMoving();
                if (bot->GetStandState() != UNIT_STAND_STATE_STAND)
                    bot->SetStandState(UNIT_STAND_STATE_STAND);
                CastCraft(bot, session.plan.spellId);
                ++session.castAttempts;
                session.castAtMs = now;
                session.lastTouchMs = now;
            }
            return true;
        }
        case Phase::WaitingPayment:
        {
            if (ourWindow)
            {
                TradeData* his = requester->GetTradeData();
                if (his && his->GetTrader() == bot)
                {
                    if (session.placedSerial != mine->GetSerial())
                    {
                        Item* item = FindBagItem(bot, session.plan.itemId);
                        if (!item || !PlaceItem(bot, mine, item) || !BotSideHasItem(mine, session.plan.itemId))
                        {
                            TortoiseBots::tbtext::Whisper(bot, requester, "tb_craft_failed");
                            CancelTrade(bot);
                            return false;
                        }
                        session.placedSerial = mine->GetSerial();
                        session.lastTouchMs = now;
                    }
                    TradeCheck const check = CheckPaymentTrade(session.plan, PlayerSideItems(requester),
                        his->GetMoney(), BotSideHasItem(mine, session.plan.itemId));
                    if (check.verdict == TradeVerdict::Refuse)
                    {
                        if (session.advisedSerial != mine->GetSerial())
                        {
                            TortoiseBots::tbtext::Whisper(bot, requester, "tb_craft_fee_only");
                            session.advisedSerial = mine->GetSerial();
                        }
                        session.lastTouchMs = now;
                    }
                    else if (check.verdict == TradeVerdict::Accept && !mine->IsAccepted())
                    {
                        session.paymentAccepted = true;
                        session.moneyBefore = bot->GetMoney();
                        session.itemCountBeforePayment = bot->GetItemCount(session.plan.itemId, false);
                        AcceptTrade(bot, his);
                        session.lastTouchMs = now;
                    }
                }
            }
            else
            {
                if (session.paymentAccepted)
                {
                    bool const itemLeft = bot->GetItemCount(session.plan.itemId, false) < session.itemCountBeforePayment;
                    bool const feePaid = bot->GetMoney() >= session.moneyBefore + session.plan.feeCopper;
                    if (itemLeft && feePaid)
                        return false;
                    session.paymentAccepted = false;
                    session.placedSerial = 0;
                }
                if (!session.readySaid)
                {
                    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(session.plan.itemId);
                    TortoiseBots::tbtext::Whisper(bot, requester, "tb_craft_ready",
                        { ItemLink(proto), FormatCopper(session.plan.feeCopper) });
                    session.readySaid = true;
                    session.lastTouchMs = now;
                }
                if (getMSTimeDiff(session.initiatedMs, now) > kTradeReopenMs)
                {
                    OpenTradeWith(bot, requester);
                    session.initiatedMs = now;
                    session.lastTouchMs = now;
                }
            }
            return true;
        }
    }
    return true;
}

bool HandleCraft(Player* bot, Player* sender, std::string_view tail)
{
    TortoiseBots::player::Verdict const verdict =
        TortoiseBots::player::CallerVerdict(sender, bot, TortoiseBots::player::Tier::Owner);
    if (verdict == TortoiseBots::player::Verdict::InRun)
    {
        TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_busy");
        return true;
    }
    if (verdict != TortoiseBots::player::Verdict::Allowed)
        return false;

    Command const command = ParseCommand(tail);
    switch (command.kind)
    {
        case CommandKind::Usage:
            TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_usage");
            return true;
        case CommandKind::Help:
        {
            std::vector<std::pair<std::string, std::string>> const rows = KnownCrafts(bot);
            if (rows.empty())
            {
                TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_no_crafts");
                return true;
            }
            std::vector<std::string> links;
            links.reserve(rows.size());
            for (auto const& row : rows)
                links.push_back(row.second);
            TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_known",
                { FormatCraftList(links, kKnownListBytes) });
            return true;
        }
        case CommandKind::Reset:
        {
            if (auto it = Sessions().find(KeyOf(bot)); it != Sessions().end())
                ForgetSession(bot, it->second);
            TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_reset");
            return true;
        }
        case CommandKind::Item:
        {
            Plan plan;
            if (!BuildPlan(bot, command.itemId, plan))
            {
                TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_none");
                return true;
            }
            if (!bot->IsAlive() || bot->IsInCombat())
            {
                TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_busy");
                return true;
            }
            if (bot->GetFreeInventorySlotCount() == 0)
            {
                TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_bags");
                return true;
            }

            if (auto it = Sessions().find(KeyOf(bot)); it != Sessions().end())
                ForgetSession(bot, it->second);

            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(plan.itemId);
            std::vector<std::string> reagents;
            reagents.reserve(plan.reagents.size());
            for (Reagent const& reagent : plan.reagents)
                reagents.push_back(ItemLink(sObjectMgr->GetItemTemplate(reagent.itemId), reagent.need));

            Session session;
            session.plan = std::move(plan);
            session.botGuid = bot->GetGUID();
            session.requesterGuid = sender->GetGUID();
            session.lastTouchMs = NowMs();
            session.initiatedMs = session.lastTouchMs;
            TortoiseBots::tbtext::Whisper(bot, sender, "tb_craft_plan",
                { ItemLink(proto), FormatReagentList(reagents), FormatCopper(session.plan.feeCopper) });
            Sessions()[KeyOf(bot)] = std::move(session);
            return true;
        }
        case CommandKind::None:
            break;
    }
    return false;
}

bool HandleWts(Player* bot, Player* sender, std::string_view tail)
{
    if (!IsWtsBot(bot))
        return false;
    std::uint32_t const itemId = WtsItemId(tail);
    if (!itemId)
        return false;
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
    if (!proto)
        return true;

    WtsFacts facts;
    facts.poolBot = true;
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (ai && ai->GetAiObjectContext())
    {
        ai::Value<ai::ItemUsage>* value = ai->GetAiObjectContext()->GetValue<ai::ItemUsage>(
            "item usage", ai::ItemQualifier(itemId).GetQualifier());
        facts.itemUseful = value && value->Get() != ai::ItemUsage::ITEM_USAGE_NONE;
    }
    facts.buyPriceCopper = ai::ItemUsageValue::GetBotBuyPrice(proto, bot);
    facts.roll = urand(0, 15);

    if (ShouldOfferWts(facts))
        TortoiseBots::tbtext::Whisper(bot, sender, "tb_wts_offer",
            { ItemLink(proto), FormatCopper(facts.buyPriceCopper) });
    return true;
}

class tortoisebots_craft_whisper_tick : public WorldScript
{
public:
    tortoisebots_craft_whisper_tick() : WorldScript("tortoisebots_craft_whisper_tick") { }

    void OnUpdate(std::uint32_t /*diff*/) override
    {
        if (!TortoiseBots::BotMgr::Instance().Enabled())
        {
            Sessions().clear();
            return;
        }
        std::uint32_t const now = NowMs();
        for (auto it = Sessions().begin(); it != Sessions().end();)
        {
            Player* bot = ObjectAccessor::FindConnectedPlayer(it->second.botGuid);
            Player* requester = ObjectAccessor::FindConnectedPlayer(it->second.requesterGuid);
            if (!bot || !requester || !TortoiseBots::BotMgr::Instance().IsBot(bot->GetGUID()) ||
                !TickSession(it->second, bot, requester, now))
            {
                it = Sessions().erase(it);
                continue;
            }
            ++it;
        }
    }
};
} // namespace

bool HandleChat(Player* bot, Player* sender, std::string const& text)
{
    if (!bot || !sender || bot == sender)
        return false;
    if (TortoiseBots::BotMgr::Instance().IsBot(sender->GetGUID()))
        return false;

    std::string_view rest;
    std::string_view const word = FirstWord(text, rest);
    if (EqualsLower(word, "craft"))
        return HandleCraft(bot, sender, rest);
    if (EqualsLower(word, "wts"))
        return HandleWts(bot, sender, rest);
    return false;
}

bool HandlesTrade(Player* bot, Player* trader)
{
    if (!bot || !trader)
        return false;
    auto const it = Sessions().find(KeyOf(bot));
    return it != Sessions().end() && it->second.requesterGuid == trader->GetGUID();
}

void RegisterScripts()
{
    new tortoisebots_craft_whisper_tick();
}

} // namespace craftwhisper
} // namespace tbhost

#else

namespace tbhost
{
namespace craftwhisper
{
bool HandleChat(Player*, Player*, std::string const&) { return false; }
bool HandlesTrade(Player*, Player*) { return false; }
void RegisterScripts() { }
}
}

#endif
