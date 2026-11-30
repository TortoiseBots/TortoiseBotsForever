// Craft for hire on the ForeverCore build (TBF #620).
//
// The whispered `craft` action (strategy/actions/SetCraftAction.cpp) answers
// with the reagents and the fee and stores the plan in the `craft` AI value.
// This service runs the two trade legs: the player hands over every reagent
// (whole stacks are fine), the bot casts the recipe, then the bot puts the
// finished item on its side of a second trade and takes the fee. The plan
// never uses the bot's own reagents or a guild order's reserved stock; the
// player supplies all of them.
//
// World thread only, from BotMgr's per-bot pass. The decisions are
// ai/playerbot/policy/profession/CraftHirePolicy.h; this file only reads the
// core and runs the effects.
#include "host/TbHostCraftHire.h"

#include "host/TbHostProfession.h"

#include "playerbot/WorldPosition.h"
#include "playerbot/ChatHelper.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/policy/profession/CraftHirePolicy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/values/CraftValues.h"
#include "runtime/PlayerbotAIStorage.h"

#include "GameTime.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "TradeData.h"
#include "TradePackets.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tbhost
{
namespace crafthire
{
namespace
{

enum class Stage : std::uint8_t
{
    Reagents = 0,
    Casting = 1,
    Delivery = 2,
    Failed = 3,
};

struct State
{
    std::uint32_t itemId = 0;
    std::uint32_t spellId = 0;
    std::uint32_t requesterLow = 0;
    std::uint64_t tradeSerial = 0;
    std::uint32_t openedMs = 0;
    std::uint32_t lastWhisperMs = 0;
    std::uint32_t castStartedMs = 0;
    std::uint32_t itemCountBefore = 0;
    bool busySent = false;
    bool begun = false;
    Stage stage = Stage::Reagents;
};

std::map<std::uint32_t, State>& States()
{
    static std::map<std::uint32_t, State> states;
    return states;
}

std::uint32_t NowMs()
{
    return std::uint32_t(GameTime::GetGameTimeMS());
}

ObjectGuid PlayerGuid(std::uint32_t guidLow)
{
    return ObjectGuid::Create<HighGuid::Player>(guidLow);
}

std::uint32_t BotKey(Player const* bot)
{
    return std::uint32_t(bot->GetGUID().GetCounter());
}

ai::CraftData* PlanOf(Player* bot)
{
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai)
        return nullptr;
    ai::Value<ai::CraftData&>* value = ai->GetAiObjectContext()->GetValue<ai::CraftData&>("craft");
    return value ? &value->Get() : nullptr;
}

void WhisperOnce(State& state, Player* bot, Player* to, std::uint32_t nowMs, std::string const& text)
{
    if (state.lastWhisperMs && nowMs - state.lastWhisperMs < 5000)
        return;
    state.lastWhisperMs = nowMs;
    bot->Whisper(text, LANG_UNIVERSAL, to);
}

void CancelTrade(Player* bot)
{
    if (!bot || !bot->GetSession() || !bot->GetTrader())
        return;
    WorldPackets::Trade::CancelTrade cancel{ WorldPacket(CMSG_CANCEL_TRADE) };
    bot->GetSession()->HandleCancelTradeOpcode(cancel);
}

void ResetWindow(State& state)
{
    state.tradeSerial = 0;
    state.openedMs = 0;
    state.busySent = false;
    state.begun = false;
}

// The headless side answers the proposal the way a client does: the proposer
// clears its own busy flag, then the window begins. One call per window.
void BeginWindow(Player* bot, State& state, TradeData* mine, std::uint32_t nowMs)
{
    if (!mine)
        return;
    if (mine->GetSerial() != state.tradeSerial)
    {
        state.tradeSerial = mine->GetSerial();
        state.busySent = false;
        state.begun = false;
        state.openedMs = nowMs;
    }

    if (mine->IsAwaitingProposerBusy() && !state.busySent)
    {
        WorldPackets::Trade::BusyTrade busy{ WorldPacket(CMSG_BUSY_TRADE) };
        bot->GetSession()->HandleBusyTradeOpcode(busy);
        state.busySent = true;
    }
    else if (!state.begun)
    {
        WorldPackets::Trade::BeginTrade begin{ WorldPacket(CMSG_BEGIN_TRADE) };
        bot->GetSession()->HandleBeginTradeOpcode(begin);
        state.begun = true;
    }
}

void AcceptTrade(Player* bot, Player* trader)
{
    TradeData* mine = bot ? bot->GetTradeData() : nullptr;
    TradeData* theirs = trader ? trader->GetTradeData() : nullptr;
    if (!mine || !theirs || !bot->GetSession())
        return;
    WorldPackets::Trade::AcceptTrade accept{ WorldPacket(CMSG_ACCEPT_TRADE) };
    accept.StateIndex = theirs->GetServerStateIndex();
    bot->GetSession()->HandleAcceptTradeOpcode(accept);
}

Item* FindItemInBags(Player* bot, std::uint32_t itemId)
{
    Item* found = nullptr;
    bot->ForEachItem(ItemSearchLocation::Inventory, [&found, itemId](Item* item)
    {
        if (!item || item->GetEntry() != itemId || item->IsInTrade())
            return ItemSearchCallbackResult::Continue;
        found = item;
        return ItemSearchCallbackResult::Stop;
    });
    return found;
}

void PlaceTradeItem(Player* bot, Item* item)
{
    TradeData* trade = bot ? bot->GetTradeData() : nullptr;
    if (!trade || !item)
        return;
    for (std::uint8_t slot = 0; slot < TRADE_SLOT_TRADED_COUNT; ++slot)
    {
        if (trade->GetItem(TradeSlots(slot)))
            continue;
        WorldPackets::Trade::SetTradeItem packet{ WorldPacket(CMSG_SET_TRADE_ITEM) };
        packet.TradeSlot = slot;
        packet.PackSlot = item->GetBagSlot();
        packet.ItemSlotInPack = item->GetSlot();
        bot->GetSession()->HandleSetTradeItemOpcode(packet);
        return;
    }
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> OfferedStacks(Player* trader)
{
    std::vector<std::pair<std::uint32_t, std::uint32_t>> offered;
    TradeData* theirs = trader ? trader->GetTradeData() : nullptr;
    if (!theirs)
        return offered;
    for (std::uint8_t slot = 0; slot < TRADE_SLOT_TRADED_COUNT; ++slot)
        if (Item* item = theirs->GetItem(TradeSlots(slot)))
            offered.emplace_back(item->GetEntry(), item->GetCount());
    return offered;
}

std::vector<ai::crafthire::ReagentNeed> ReagentsOf(ai::CraftData const& plan)
{
    std::vector<ai::crafthire::ReagentNeed> reagents;
    for (auto const& [itemId, count] : plan.required)
    {
        ai::crafthire::ReagentNeed reagent;
        reagent.itemId = itemId;
        reagent.count = count > 0 ? std::uint32_t(count) : 0;
        reagents.push_back(reagent);
    }
    return reagents;
}

std::string ItemLink(std::uint32_t itemId)
{
    if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId))
        return ai::ChatHelper::formatItem(proto);
    return "item " + std::to_string(itemId);
}

std::string MissingReagentText(ai::crafthire::OfferCheck const& check)
{
    std::string text = "I still need ";
    if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(check.missingItemId))
        text += ai::ChatHelper::formatItem(proto, int(check.missingCount));
    else
        text += std::to_string(check.missingCount) + " of item " + std::to_string(check.missingItemId);
    text += ".";
    return text;
}

void TickReagents(Player* bot, Player* requester, State& state, ai::CraftData& plan, std::uint32_t nowMs)
{
    Player* trader = bot->GetTrader();
    if (!trader || trader != requester)
        return;
    TradeData* mine = bot->GetTradeData();
    TradeData* theirs = trader->GetTradeData();
    if (!mine || !theirs)
        return;

    BeginWindow(bot, state, mine, nowMs);
    if (state.openedMs && nowMs - state.openedMs > 120000)
    {
        CancelTrade(bot);
        ResetWindow(state);
        WhisperOnce(state, bot, requester, nowMs, "That trade took too long; whisper craft when you are ready.");
        return;
    }

    std::vector<std::pair<std::uint32_t, std::uint32_t>> const offered = OfferedStacks(trader);
    ai::crafthire::OfferCheck const check = ai::crafthire::CheckReagentOffer(ReagentsOf(plan), offered);
    if (!check.complete)
    {
        if (theirs->IsAccepted())
            WhisperOnce(state, bot, requester, nowMs, MissingReagentText(check));
        return;
    }

    // Whole stacks are normal, so the player's side can take one bag slot per
    // distinct item; the crafted item needs one more. Refuse before taking
    // anything the bot could not hold.
    std::set<std::uint32_t> offeredIds;
    for (auto const& stack : offered)
        offeredIds.insert(stack.first);
    if (bot->GetFreeInventorySlotCount() < offeredIds.size() + 1)
    {
        if (theirs->IsAccepted())
            WhisperOnce(state, bot, requester, nowMs,
                "I need at least one free bag slot beyond the reagent stacks.");
        return;
    }

    if (!theirs->IsAccepted() || mine->IsAccepted())
        return;

    state.itemCountBefore = bot->GetItemCount(plan.itemId, false);
    AcceptTrade(bot, trader);
    if (bot->GetTrader())
        return;

    ResetWindow(state);
    state.castStartedMs = nowMs;
    std::string code;
    std::string detail;
    if (!tbhost::prof::StartCraft(bot, plan.spellId, 1, 0, code, detail))
    {
        bot->Whisper("I cannot craft that (" + (detail.empty() ? code : detail) +
            "). Your reagents are in my bags; whisper craft reset.", LANG_UNIVERSAL, requester);
        state.stage = Stage::Failed;
        return;
    }
    state.stage = Stage::Casting;
}

void TickCasting(Player* bot, Player* requester, State& state, ai::CraftData& plan, std::uint32_t nowMs)
{
    if (tbhost::prof::HasActiveErrand(bot))
        return;

    if (bot->GetItemCount(plan.itemId, false) > state.itemCountBefore)
    {
        state.stage = Stage::Delivery;
        bot->Whisper("Your " + ItemLink(plan.itemId) + " is ready; trade me to collect it (fee " +
            ai::ChatHelper::formatMoney(plan.fee) + ").", LANG_UNIVERSAL, requester);
        return;
    }

    if (state.castStartedMs && nowMs - state.castStartedMs > 30000)
    {
        bot->Whisper("The craft did not finish. Whisper craft reset and try again.", LANG_UNIVERSAL, requester);
        state.stage = Stage::Failed;
    }
}

void TickDelivery(Player* bot, Player* requester, State& state, ai::CraftData& plan, std::uint32_t nowMs)
{
    Player* trader = bot->GetTrader();
    if (!trader)
        return;
    if (trader != requester)
        return;

    TradeData* mine = bot->GetTradeData();
    TradeData* theirs = trader->GetTradeData();
    if (!mine || !theirs)
        return;

    BeginWindow(bot, state, mine, nowMs);
    if (state.openedMs && nowMs - state.openedMs > 120000)
    {
        CancelTrade(bot);
        ResetWindow(state);
        WhisperOnce(state, bot, requester, nowMs, "That trade took too long; whisper craft when you are ready.");
        return;
    }

    bool placed = false;
    for (std::uint8_t slot = 0; slot < TRADE_SLOT_TRADED_COUNT && !placed; ++slot)
        if (Item* item = mine->GetItem(TradeSlots(slot)))
            placed = item->GetEntry() == plan.itemId;
    if (!placed)
    {
        Item* item = FindItemInBags(bot, plan.itemId);
        if (!item)
        {
            bot->Whisper("I cannot find the crafted item. Whisper craft reset.", LANG_UNIVERSAL, requester);
            plan.Reset();
            States().erase(BotKey(bot));
            return;
        }
        PlaceTradeItem(bot, item);
        return;
    }

    if (plan.fee != 0 && theirs->GetMoney() < plan.fee)
    {
        if (theirs->IsAccepted())
            WhisperOnce(state, bot, requester, nowMs,
                "The fee is " + ai::ChatHelper::formatMoney(plan.fee) + ".");
        return;
    }

    if (!theirs->IsAccepted() || mine->IsAccepted())
        return;

    AcceptTrade(bot, trader);
    if (bot->GetTrader())
        return;

    bot->Whisper("A pleasure doing business with you.", LANG_UNIVERSAL, requester);
    plan.Reset();
    States().erase(BotKey(bot));
}

} // namespace

void NotePlan(Player* bot, std::uint32_t requesterGuidLow)
{
    if (!bot)
        return;
    State& state = States()[BotKey(bot)];
    state = State{};
    state.requesterLow = requesterGuidLow;
}

void ForgetPlan(Player* bot)
{
    if (!bot)
        return;
    States().erase(BotKey(bot));
}

void Forget(ObjectGuid bot)
{
    States().erase(std::uint32_t(bot.GetCounter()));
}

void Tick(Player* bot)
{
    if (!bot)
        return;
    auto itr = States().find(BotKey(bot));
    if (itr == States().end())
        return;

    ai::CraftData* plan = PlanOf(bot);
    if (!plan || plan->IsEmpty())
    {
        States().erase(itr);
        return;
    }

    State& state = itr->second;
    if (state.itemId != plan->itemId || state.spellId != plan->spellId)
    {
        std::uint32_t const requesterLow = state.requesterLow ? state.requesterLow : plan->requesterGuidLow;
        state = State{};
        state.requesterLow = requesterLow ? requesterLow : plan->requesterGuidLow;
        state.itemId = plan->itemId;
        state.spellId = plan->spellId;
    }
    if (!state.requesterLow)
        state.requesterLow = plan->requesterGuidLow;

    if (!bot->IsInWorld() || !bot->IsAlive() || bot->IsInCombat())
        return;

    Player* requester = ObjectAccessor::FindConnectedPlayer(PlayerGuid(state.requesterLow));
    if (!requester)
        return;

    std::uint32_t const nowMs = NowMs();
    switch (state.stage)
    {
        case Stage::Reagents: TickReagents(bot, requester, state, *plan, nowMs); break;
        case Stage::Casting:  TickCasting(bot, requester, state, *plan, nowMs); break;
        case Stage::Delivery: TickDelivery(bot, requester, state, *plan, nowMs); break;
        case Stage::Failed:   break;
    }
}

bool HasActiveErrand(Player* bot)
{
    if (!bot)
        return false;
    auto itr = States().find(BotKey(bot));
    if (itr == States().end())
        return false;
    if (!bot->IsAlive() || bot->IsInCombat())
        return false;
    if (Player* trader = bot->GetTrader())
        return itr->second.requesterLow != 0 &&
            std::uint32_t(trader->GetGUID().GetCounter()) == itr->second.requesterLow;
    return itr->second.stage == Stage::Casting;
}

} // namespace crafthire
} // namespace tbhost
