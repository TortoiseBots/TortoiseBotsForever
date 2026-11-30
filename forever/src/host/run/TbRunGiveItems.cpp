// The run's needed items (item-leg skip): see TbRunGiveItems.h.
#include "host/run/TbRunGiveItems.h"

#include "host/run/TbRun.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbCharStore.h"
#include "TbBotMgr.h"
#include "runtime/RunGivenItemRegistry.h"
#include "runtime/RunItemNeedFacts.h"
#include "runtime/RunItemNeedPolicy.h"

#include "DatabaseEnv.h"
#include "GameObject.h"
#include "Group.h"
#include "Item.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "SharedDefines.h"

#include "playerbot/PlayerbotAIConfig.h"

#include <algorithm>
#include <list>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace
{
bool InWorldPlayer(Player* player)
{
    return player && player->IsInWorld() && !player->IsBeingTeleported() && player->FindMap();
}

// The party as the policy's Member list: the lead bot first (the order everybody reads holders and give orders in), then the rest
// of the group. An offline bot is skipped; an offline real player counts as a real player with nothing in its bags.
std::vector<RunItemNeed::Member> ReadNeedParty(Player* lead, std::vector<uint32> const& items)
{
    std::vector<RunItemNeed::Member> out;
    if (!lead)
        return out;
    Group* group = lead->GetGroup();
    if (!group)
    {
        RunItemNeed::Member self;
        self.name = lead->GetName();
        self.bot = BotMgr::Instance().IsBot(lead->GetGUID());
        for (uint32 item : items)
            if (item && lead->HasItemCount(item, 1, false))
                self.carries.push_back(item);
        out.push_back(self);
        return out;
    }
    std::vector<Group::MemberSlot const*> slots;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
        if (slot.guid == lead->GetGUID())
            slots.insert(slots.begin(), &slot);
        else
            slots.push_back(&slot);
    for (Group::MemberSlot const* slotPtr : slots)
    {
        Group::MemberSlot const& slot = *slotPtr;
        bool const isBot = BotMgr::Instance().IsBot(slot.guid);
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (!InWorldPlayer(member))
        {
            if (!isBot)
            {
                RunItemNeed::Member offline;
                offline.name = slot.name;
                offline.bot = false;
                out.push_back(std::move(offline));
            }
            continue;
        }
        RunItemNeed::Member entry;
        entry.name = member->GetName();
        entry.bot = isBot;
        if (!isBot)
            entry.lockpick = member->GetSkillValue(SKILL_LOCKPICKING);
        for (uint32 item : items)
            if (item && member->HasItemCount(item, 1, false))
                entry.carries.push_back(item);
        out.push_back(std::move(entry));
    }
    return out;
}

// The run's crash ledger lives in a module migration; on a server that never applied it the statement would abort the
// world, so every access asks the schema first.
bool RunGivenLedgerReady()
{
    bool answered = false;
    bool const has = TbCharStore::HasColumns("ai_run_given_item", { "item_guid", "guid", "item" }, &answered);
    return answered && has;
}

// The crash ledger's row. A failed write leaves the item without a row: the run's in-memory take-back still covers a
// normal end, but the login cleanup can no longer find that instance after a restart.
void RunGivenRowInsert(uint32 itemGuidLow, uint32 botGuidLow, uint32 item)
{
    if (!RunGivenLedgerReady())
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots run: ai_run_given_item is not installed; item {} has no crash ledger row", itemGuidLow);
        return;
    }
    TbCharStore::Execute("INSERT INTO ai_run_given_item (`item_guid`, `guid`, `item`) VALUES (" +
        std::to_string(itemGuidLow) + ", " + std::to_string(botGuidLow) + ", " + std::to_string(item) + ")");
}

void RunGivenRowDelete(uint32 itemGuidLow)
{
    if (!RunGivenLedgerReady())
        return;
    TbCharStore::Execute("DELETE FROM ai_run_given_item WHERE `item_guid` = " + std::to_string(itemGuidLow));
}

Player* PartyBotNamed(Player* lead, std::string const& name)
{
    if (!lead || !lead->GetGroup())
        return nullptr;
    for (Group::MemberSlot const& slot : lead->GetGroup()->GetMemberSlots())
    {
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (member && member->GetName() == name)
            return member;
    }
    return nullptr;
}
}

NeedStart CheckStartNeeds(Player* leader, ai::DungeonPlan const& plan, size_t fromStep)
{
    NeedStart out;
    out.giveRun = false;
    if (!leader)
        return out;
    std::vector<uint32> const items = RunItemNeed::PlanNeedItems(plan, fromStep);
    std::vector<RunItemNeed::Member> const party = ReadNeedParty(leader, items);
    RunItemNeed::StartPlan const start = RunItemNeed::PlanStart(plan, fromStep, party,
        sPlayerbotAIConfig.dungeonRunGiveItems, sPlayerbotAIConfig.dungeonRunBotKeysForPlayers);
    if (start.refuse)
    {
        out.code = "requirement";
        out.detail = start.refusal;
        return out;
    }
    out.warn = start.warn;
    out.give = start.give;
    out.giveRun = start.giveRun;
    return out;
}

void ReadNeedFacts(RunRec& rec, Player* lead, DungeonRun::Facts& f)
{
    f.botKeysForPlayers = sPlayerbotAIConfig.dungeonRunBotKeysForPlayers;
    if (!lead || !rec.run.plan)
        return;
    std::vector<uint32> const items = RunItemNeed::LegNeedItems(rec.run);
    if (items.empty())
        return;
    RunItemNeed::FillLegNeedFacts(rec.run, ReadNeedParty(lead, items), f);
    // The leg's door, found near the lead bot this tick (DoorNear): not found is NOT known closed, so nothing is held on it.
    ai::PlanLegNeed const* door = DungeonRun::LegDoorNeed(rec.run);
    if (!door || !door->object)
        return;
    std::list<GameObject*> found;
    lead->GetGameObjectListWithEntryInGrid(found, door->object, DungeonRun::kDoorNearYd);
    GameObject* best = nullptr;
    float bestYd = 0.0f;
    for (GameObject* go : found)
    {
        if (!go || !go->IsInWorld())
            continue;
        float const yd = lead->GetDistance(go);
        if (yd > DungeonRun::kDoorNearYd)
            continue;
        if (!best || yd < bestYd)
        {
            best = go;
            bestYd = yd;
        }
    }
    if (!best)
        return;
    f.doorNeedRead = true;
    f.doorNeedState = best->GetGoState() == GO_STATE_ACTIVE ? 1 : 0;
    f.doorNeedX = best->GetPositionX();
    f.doorNeedY = best->GetPositionY();
    f.doorNeedZ = best->GetPositionZ();
}

void GiveNeeded(RunRec& rec, Player* lead, std::vector<RunItemNeed::GiveOrder> const& orders)
{
    if (!InWorldPlayer(lead) || !lead->GetGroup())
        return;
    for (RunItemNeed::GiveOrder const& order : orders)
    {
        if (!order.item || order.bot.empty())
            continue;
        Player* bot = PartyBotNamed(lead, order.bot);
        if (!InWorldPlayer(bot) || !BotMgr::Instance().IsBot(bot->GetGUID()))
            continue;
        if (bot->HasItemCount(order.item, 1, false))
            continue;   // its own copy: nothing given, and the take-back never touches it (by item GUID)
        ItemPosCountVec dest;
        if (bot->CanStoreNewItem(INVENTORY_SLOT_BAG_0, NULL_SLOT, dest, order.item, 1) != EQUIP_ERR_OK)
        {
            if (rec.bagsFullLogged.insert(bot->GetGUID()).second)
            {
                sLog.outString("TortoiseBots run: %s cannot give item %u to %s (no bag space): the leg gate / step pause covers it",
                    rec.leaderName.c_str(), order.item, bot->GetName());
                if (!rec.run.note.empty())
                    rec.run.note += " ";
                rec.run.note += std::string(bot->GetName()) + "'s bags are full: item " + std::to_string(order.item) +
                    " not given (the leg gate / step pause covers it)";
            }
            continue;
        }
        // The exact instance: created, bound (the core refuses trade, mail and auction of a soulbound item), written to the ledger,
        // and only then stored in the bot's bags.
        Item* given = Item::CreateItem(order.item, 1, ItemContext::NONE, bot);
        if (!given)
            continue;
        given->SetBinding(true);
        uint32 const itemGuidLow = given->GetGUID().GetCounter();
        RunGivenRowInsert(itemGuidLow, bot->GetGUID().GetCounter(), order.item);
        Item* stored = bot->StoreItem(dest, given, true);
        if (!stored || stored->GetGUID().GetCounter() != itemGuidLow)
        {
            // Merged into a stack the bot had after all: no instance of the run's own stands in its bags.
            RunGivenRowDelete(itemGuidLow);
            continue;
        }
        RunGivenItems::Add(itemGuidLow);
        rec.given[bot->GetGUID()].push_back(RunRec::GivenItem{order.item, itemGuidLow});
    }
}

void TakeGiven(RunRec& rec, ObjectGuid bot)
{
    for (auto it = rec.given.begin(); it != rec.given.end();)
    {
        if (!bot.IsEmpty() && it->first != bot)
        {
            ++it;
            continue;
        }
        Player* player = ObjectAccessor::FindPlayer(it->first);
        if (InWorldPlayer(player))
            for (RunRec::GivenItem const& row : it->second)
            {
                if (Item* item = player->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(row.itemGuid)))
                    player->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
                RunGivenRowDelete(row.itemGuid);
                RunGivenItems::Erase(row.itemGuid);
            }
        it = rec.given.erase(it);
        if (!bot.IsEmpty())
            break;
    }
}

void TickGiven(RunRec& rec, Player* lead, bool realPlayer)
{
    if (!lead)
        return;
    // Nothing held and nothing the current step needs: no party read this tick (most runs have no need rows at all).
    if (rec.given.empty() && (!rec.giveRun || !rec.run.plan || RunItemNeed::PlanNeedItems(*rec.run.plan, rec.run.step).empty()))
        return;
    RunItemNeed::GiveTickIn in;
    in.giveRun = rec.giveRun;
    in.realPlayer = realPlayer;
    in.botKeys = sPlayerbotAIConfig.dungeonRunBotKeysForPlayers;
    in.system = false;      // the host has no system binding under a run; the join pause is the run's own (TbRun.cpp)
    in.running = rec.run.state == DungeonRun::State::Running && !rec.stopped;
    in.done = Ended(rec) || rec.run.state == DungeonRun::State::Done;
    for (auto const& entry : rec.given)
        in.givenBots.push_back(entry.first.GetCounter());
    if (Group* group = lead->GetGroup())
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            in.groupBots.push_back(slot.guid.GetCounter());
    else
        in.groupBots.push_back(rec.leader.GetCounter());
    RunItemNeed::GiveTickPlan const plan = RunItemNeed::DecideGiveTick(in);
    for (uint64 left : plan.takeBots)
    {
        ObjectGuid found;
        for (auto const& entry : rec.given)
            if (entry.first.GetCounter() == left)
            {
                found = entry.first;
                break;
            }
        if (!found.IsEmpty())
            TakeGiven(rec, found);
    }
    if (plan.takeAll)
        TakeGiven(rec);
    if (plan.giveAgain && rec.run.plan)
    {
        // Nothing held any more and no real player (or the key on): give again from the current step.
        std::vector<uint32> const items = RunItemNeed::PlanNeedItems(*rec.run.plan, rec.run.step);
        RunItemNeed::StartPlan const again = RunItemNeed::PlanStart(*rec.run.plan, rec.run.step, ReadNeedParty(lead, items),
            sPlayerbotAIConfig.dungeonRunGiveItems, sPlayerbotAIConfig.dungeonRunBotKeysForPlayers);
        GiveNeeded(rec, lead, again.give);
    }
}

void CleanupGivenOnLogin(Player* player)
{
    if (!InWorldPlayer(player))
        return;
    ObjectGuid const guid = player->GetGUID();
    for (RunRec* rec : All())
        if (!Ended(*rec) && rec->given.count(guid))
            return;     // a live run still owns this bot's items
    if (!RunGivenLedgerReady())
        return;
    std::string const sql = "SELECT `item_guid` FROM `ai_run_given_item` WHERE `guid` = " + std::to_string(guid.GetCounter());
    QueryResult rows = TbCharStore::Query(sql);
    if (!rows)
        return;
    std::vector<uint32> itemGuids;
    do
    {
        itemGuids.push_back(rows->Fetch()[0].GetUInt32());
    } while (rows->NextRow());
    for (uint32 itemGuidLow : itemGuids)
    {
        if (Item* item = player->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(itemGuidLow)))
            player->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
        RunGivenRowDelete(itemGuidLow);
        RunGivenItems::Erase(itemGuidLow);
    }
}
}
}

#else

namespace TortoiseBots
{
namespace run
{
void CleanupGivenOnLogin(Player*) {}
}
}

#endif
