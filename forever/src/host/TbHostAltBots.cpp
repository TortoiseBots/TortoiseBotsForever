// Alt-bots on ForeverCore (TBF #299): see host/TbHostAltBots.h. The rules are the shared runtime/AltBotPolicy.h; this file owns
// the live sessions, the free-kit switch and the owner-facing summaries.
//
// An alt is a player's own character (`.bot add`), never a pool bot. It leaves its owner's party, gets the free kit (the pool's
// leisure: grind, travel, food, loot, roll, quests as configured) and keeps everything the player owns: no auction house, mail,
// guild joining or bank errands, no mount/bag buys, no talent spending, no gear upkeep, no forced PvP flag. The action-level
// gates are TB's own, already compiled in the slice (they ask AltBotService::IsAutonomous).
#include "host/TbCoreGlue.h"
#include "host/TbBackpackSlots.h"
#include "host/TbHostAltBots.h"

#include "TbBotMgr.h"
#include "host/TbAddonInfoPure.h"
#include "host/TbHostAltLevelZone.h"
#include "runtime/AltBotPolicy.h"
#include "runtime/AltBotService.h"
#include "runtime/HireLifecycle.h"

#include "Bag.h"
#include "Chat.h"
#include "DB2Stores.h"
#include "Group.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include "Timer.h"
#include "Transport.h"
#include "World.h"
#include "WorldSession.h"

// The legacy prelude last, as TbAutogear does: the core headers above keep the core names, the two legacy headers below
// need it (sLog, the compat names, and runtime/BotManager.h's analyzer fallback ObjectGuid is suppressed by its guard).
#include "runtime/BotManager.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/values/TravelValues.h"
#include "PlayerbotAIStorage.h"

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tbhost
{
namespace altbots
{
namespace
{

using TortoiseBots::AltBotAwayPoint;
using TortoiseBots::AltBotSessionCounters;

struct Session
{
    uint32 ownerBnet = 0;
    ObjectGuid ownerGuid;
    AltBotSessionCounters counters;
    AltBotAwayPoint awayBaseline;
    bool awayBaselineSet = false;
    uint32 displacedPoolGuidLow = 0;   // the pool bot logged out for this alt (TB F37)
    uint32 displacedPoolAccountId = 0;
    std::vector<uint32> takenQuests;
};

struct State
{
    std::mutex mutex;                                   // sessions, takingOver, pendingSummaries
    std::unordered_map<uint32, Session> sessions;       // key = alt guid counter
    std::unordered_set<uint32> takingOver;              // the account's player is logging in on the alt
    std::unordered_map<uint32, std::string> pendingSummaries; // guid counter -> line for that player's login
    std::mutex pendingMutex;
    std::vector<std::pair<ObjectGuid, ObjectGuid>> pending; // bot, the owner it had at the group event
    uint32 sweepMs = 0;
};

State& S()
{
    static State s;
    return s;
}

ObjectGuid PlayerGuid(uint32 guidLow)
{
    return ObjectGuid::Create<HighGuid::Player>(guidLow);
}

void Tell(Player* player, std::string const& text)
{
    if (!player || !player->GetSession())
        return;
    ChatHandler(player->GetSession()).SendSysMessage("TortoiseBots: " + text);
}

// The owner is a real player in the world; a bot session never owns an alt.
Player* OnlineOwner(ObjectGuid ownerGuid)
{
    if (ownerGuid.IsEmpty())
        return nullptr;
    Player* owner = ObjectAccessor::FindPlayer(ownerGuid);
    if (!owner || !owner->IsInWorld() || !owner->GetSession())
        return nullptr;
    if (TortoiseBots::BotMgr::Instance().IsBot(owner->GetGUID()))
        return nullptr;
    return owner;
}

uint32 FreeBagSlots(Player* bot)
{
    uint32 free = 0;
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        if (!bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            ++free;
    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
        if (Bag* bag = bot->GetBagByPos(bagSlot))
            free += bag->GetFreeSlots();
    return free;
}

// Away-summary snapshot: level, money, quest/death totals and the equipped item entry per slot. In memory only, as in TB.
AltBotAwayPoint SnapshotAway(Player* bot, AltBotSessionCounters const& counters)
{
    static_assert(TortoiseBots::kAltBotAwayEquipSlots == EQUIPMENT_SLOT_END, "the away snapshot covers every equipment slot");
    AltBotAwayPoint point;
    if (!bot)
        return point;
    point.level = bot->GetLevel();
    point.money = uint32(bot->GetMoney());
    point.quests = counters.quests;
    point.deaths = counters.deaths;
    point.equipped.assign(TortoiseBots::kAltBotAwayEquipSlots, 0);
    for (uint32 slot = 0; slot < TortoiseBots::kAltBotAwayEquipSlots; ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, static_cast<uint8>(slot)))
            point.equipped[slot] = item->GetEntry();
    return point;
}

// A chat link for the away line. TB's ChatHelper needs the legacy prelude; the host builds the modern item link itself.
std::string ItemLinkText(Item* item)
{
    if (!item)
        return {};
    ItemTemplate const* proto = item->GetTemplate();
    char const* name = proto ? proto->GetDefaultLocaleName() : nullptr;
    if (!name)
        return {};
    char color[16];
    std::snprintf(color, sizeof(color), "%x", ItemQualityColors[proto->GetQuality()]);
    return std::string("|c") + color + "|Hitem:" + std::to_string(item->GetEntry()) +
        ":0:0:0:0:0:0:0|h[" + name + "]|h|r";
}

// Newly equipped uncommon-or-better items since the baseline.
std::vector<std::string> AwayEquippedLinks(Player* bot, AltBotAwayPoint const& from, AltBotAwayPoint const& to)
{
    std::vector<std::string> links;
    if (!bot || from.equipped.size() != to.equipped.size())
        return links;
    for (size_t slot = 0; slot < to.equipped.size(); ++slot)
    {
        if (!to.equipped[slot] || to.equipped[slot] == from.equipped[slot])
            continue;
        Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, static_cast<uint8>(slot));
        if (!item || !item->GetTemplate() || item->GetTemplate()->GetQuality() < ITEM_QUALITY_UNCOMMON)
            continue;
        links.push_back(ItemLinkText(item));
    }
    return links;
}

// The zone name `.bot status` answers with.
std::string AwayZoneName(Player* bot)
{
    if (!bot)
        return {};
    uint32 const display = bot->GetAreaId() ? bot->GetAreaId() : bot->GetZoneId();
    if (!display)
        return {};
    AreaTableEntry const* entry = sAreaTableStore.LookupEntry(display);
    if (!entry)
        return {};
    char const* name = entry->AreaName[LOCALE_enUS];
    return name ? name : "";
}

// One activity word: dead, fighting, questing (on a quest errand), travelling, in town, resting, else grinding.
std::string AwayActivity(Player* bot)
{
    if (!bot)
        return {};
    if (!bot->IsAlive())
        return TortoiseBots::AltBotAwayActivityWord(true, false, false, false, false, false);
    bool const fighting = bot->IsInCombat();
    bool const resting = bot->HasPlayerFlag(PLAYER_FLAGS_RESTING) || bot->IsInFlight();
    bool questTravel = false;
    bool anyTravel = false;
    bool inTown = false;
    if (PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot); ai && ai->GetAiObjectContext())
    {
        if (ai::Value<ai::TravelTarget*>* value = ai->GetAiObjectContext()->GetValue<ai::TravelTarget*>("travel target"))
        {
            ai::TravelTarget* target = value->Get();
            if (target && target->IsActive() && target->GetDestination())
            {
                anyTravel = true;
                uint32 const purpose = static_cast<uint32>(target->GetDestination()->GetPurpose());
                uint32 const questBits = static_cast<uint32>(ai::TravelDestinationPurpose::QuestGiver) |
                    static_cast<uint32>(ai::TravelDestinationPurpose::QuestAllObjective) |
                    static_cast<uint32>(ai::TravelDestinationPurpose::QuestTaker);
                questTravel = (purpose & questBits) != 0;
            }
        }
        inTown = ai->IsInCapitalCity();
    }
    return TortoiseBots::AltBotAwayActivityWord(false, fighting, questTravel, anyTravel, inTown, resting);
}

// Location inputs for PickAltBotStartExit.
TortoiseBots::AltBotLocation DescribeLocation(Player* bot)
{
    TortoiseBots::AltBotLocation where;
    if (!bot || !bot->IsInWorld())
        return where;
    where.inWorld = true;
    where.alive = bot->IsAlive();
    where.inBattleGround = bot->InBattleground();
    where.onTransport = bot->GetTransport() != nullptr;
    if (Map* map = bot->GetMap())
    {
        where.instanceableMap = map->Instanceable();
        where.dungeonMap = map->IsDungeon();
    }
    if (where.dungeonMap)
        where.haveExit = sObjectMgr->GetGoBackTrigger(bot->GetMapId()) != nullptr;
    WorldSafeLocsEntry const* grave = sObjectMgr->GetClosestGraveyard(
        WorldLocation(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()),
        uint32(bot->GetTeam()), bot);
    where.haveGrave = grave != nullptr;
    where.graveSameMap = grave && grave->Loc.GetMapId() == bot->GetMapId();
    return where;
}

// True when no other real player shares the bot's group on its map.
bool GroupAloneOnMap(Player* bot)
{
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (!group)
        return true;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (member && member != bot && member->IsInWorld() && member->GetMapId() == bot->GetMapId() &&
            member->GetSession() && !TortoiseBots::BotMgr::Instance().IsBot(member->GetGUID()))
            return false;
    }
    return true;
}

bool Relocate(Player* bot, TortoiseBots::AltBotExitTarget target)
{
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
        return false;
    if (!bot->IsAlive())
    {
        sLog.outDetail("TortoiseBots: alt-bot %s is misplaced but dead: it keeps its corpse", bot->GetName().c_str());
        return false;
    }
    switch (target)
    {
        case TortoiseBots::AltBotExitTarget::InstanceExit:
        {
            AreaTriggerTeleport const* exit = sObjectMgr->GetGoBackTrigger(bot->GetMapId());
            if (!exit)
                return false;
            bot->GetMotionMaster()->Clear();
            bot->StopMoving();
            bool const ok = bot->TeleportTo(exit->Loc);
            sLog.outString("TortoiseBots: alt-bot %s left its instance through the exit portal: %s", bot->GetName().c_str(),
                ok ? "ok" : "failed");
            return ok;
        }
        case TortoiseBots::AltBotExitTarget::Graveyard:
        {
            if (TransportBase* transport = bot->GetTransport())
                transport->RemovePassenger(bot);
            bot->GetMotionMaster()->Clear();
            bot->StopMoving();
            if (bot->InBattleground())
                return bot->TeleportToBGEntryPoint();
            WorldSafeLocsEntry const* grave = sObjectMgr->GetClosestGraveyard(
                WorldLocation(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()),
                uint32(bot->GetTeam()), bot);
            if (!grave)
                return false;
            bool const ok = bot->TeleportTo(grave->Loc);
            sLog.outString("TortoiseBots: alt-bot %s released to its graveyard (map %u): %s", bot->GetName().c_str(),
                grave->Loc.GetMapId(), ok ? "ok" : "failed");
            return ok;
        }
        case TortoiseBots::AltBotExitTarget::LevelZone:
            return altlevelzone::TryMove(bot);
        case TortoiseBots::AltBotExitTarget::None:
            return false;
    }
    return false;
}

std::string SummaryLine(Player* bot, AltBotSessionCounters const& counters)
{
    return TortoiseBots::FormatAltBotSummary(bot->GetName(), counters);
}

// F37: an alt takes one pool bot's slot. Only a pool bot nobody is using can go: not grouped, not in combat, not in an
// instance, no master. TB logs the chosen bot out at session start and re-adds it at the end; the pool scheduler sees both
// through BotMgr, so its own count stays consistent.
void DisplacePoolBot(Session& session, Player* alt)
{
    TortoiseBots::BotMgr& manager = TortoiseBots::BotMgr::Instance();
    std::vector<TortoiseBots::PoolDisplaceCandidate> candidates;
    std::vector<Player*> players;
    for (ObjectGuid const& guid : manager.BotGuids())
    {
        if (guid == alt->GetGUID() || !manager.IsPoolBot(guid))
            continue;
        Player* bot = manager.FindBot(guid);
        if (!bot || !bot->IsInWorld())
            continue;
        if (TortoiseBots::HireLifecycle::Instance().IsHired(guid))
            continue;
        TortoiseBots::PoolDisplaceCandidate candidate;
        candidate.guidLow = guid.GetCounter();
        candidate.level = bot->GetLevel();
        candidate.grouped = bot->GetGroup() != nullptr;
        candidate.inCombat = bot->IsInCombat();
        candidate.inInstance = bot->GetMap() && bot->GetMap()->Instanceable();
        candidate.hasMaster = !manager.MasterOf(guid).IsEmpty();
        candidates.push_back(candidate);
        players.push_back(bot);
    }
    uint32 const pick = TortoiseBots::PickPoolBotToDisplace(candidates, urand(0, UINT32_MAX - 1));
    if (!pick)
        return;
    for (Player* bot : players)
    {
        if (bot->GetGUID().GetCounter() != pick)
            continue;
        session.displacedPoolGuidLow = pick;
        session.displacedPoolAccountId = bot->GetSession() ? bot->GetSession()->GetAccountId() : 0;
        manager.Logout(bot->GetGUID(), "an alt bot took its pool slot");
        sLog.outString("TortoiseBots: alt-bot %s displaced pool bot %s", alt->GetName().c_str(), bot->GetName().c_str());
        return;
    }
}

// The slot comes back when the alt session ends. A failed login is not retried: the pool's own top-up refills it, as in TB.
void RestoreDisplacedPoolBot(Session const& session)
{
    // A SIGTERM stop sets World::IsStopped without IsShuttingDown, and an owner kick then lands here.
    if (!session.displacedPoolGuidLow || sWorld->IsShuttingDown() || World::IsStopped())
        return;
    ObjectGuid const guid = PlayerGuid(session.displacedPoolGuidLow);
    TortoiseBots::BotMgr& manager = TortoiseBots::BotMgr::Instance();
    if (manager.IsBot(guid) || ObjectAccessor::FindPlayer(guid))
        return;
    std::string const error = manager.Login(guid, ObjectGuid::Empty, true, true);
    if (!error.empty())
        sLog.outError("TortoiseBots: the alt-bot slot of pool bot %u (account %u) could not be restored: %s",
            session.displacedPoolGuidLow, session.displacedPoolAccountId, error.c_str());
}

// Ends the session and records the summary. `bot` may be null when it is already gone.
void End(uint32 guidLow, Player* bot, TortoiseBots::AltBotEnd why)
{
    Session session;
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        auto it = S().sessions.find(guidLow);
        if (it == S().sessions.end())
            return;
        session = it->second;
        S().sessions.erase(it);
    }
    if (!bot)
    {
        RestoreDisplacedPoolBot(session);
        return;
    }
    session.counters.endLevel = bot->GetLevel();
    session.counters.endMoney = uint32(bot->GetMoney());
    std::string const summary = SummaryLine(bot, session.counters);
    if (why == TortoiseBots::AltBotEnd::PlayerLogin)
    {
        // The player is logging in on the alt: the line belongs to that session.
        std::lock_guard<std::mutex> lock(S().mutex);
        S().pendingSummaries[guidLow] = summary;
    }
    else if (Player* reader = OnlineOwner(session.ownerGuid))
        Tell(reader, summary);
    sLog.outString("TortoiseBots: alt-bot session ended (%u): %s", uint32(why), summary.c_str());
    RestoreDisplacedPoolBot(session);
}

// The account bound the alt while it was a stranger's companion; the group is over, so it plays on its own again.
void Resume(uint32 guidLow, Player* bot, uint32 ownerBnet, ObjectGuid ownerGuid)
{
    if (!sPlayerbotAIConfig.altBots || !bot || bot->GetGroup())
        return;
    if (!TortoiseBots::BotMgr::Instance().MasterOf(bot->GetGUID()).IsEmpty())
        return;
    if (TortoiseBots::BotMgr::Instance().IsFreeBot(bot->GetGUID()))
        return;
    // The stranger's group left the engine's master pointer behind; the free kit must see no master.
    if (!TortoiseBots::BotManager::Instance().ClearBotMaster(bot->GetGUID()))
        return;
    std::string const error = TortoiseBots::BotMgr::Instance().SetFree(bot->GetGUID(), true);
    if (!error.empty())
    {
        sLog.outError("TortoiseBots: alt-bot %s could not resume on its own: %s", bot->GetName().c_str(), error.c_str());
        return;
    }
    bot->AttackStop();
    bot->GetMotionMaster()->Clear();
    bot->StopMoving();
    std::lock_guard<std::mutex> lock(S().mutex);
    auto it = S().sessions.find(guidLow);
    if (it != S().sessions.end())
    {
        it->second.ownerBnet = ownerBnet;
        it->second.ownerGuid = ownerGuid;
    }
    sLog.outString("TortoiseBots: alt-bot %s plays on its own again", bot->GetName().c_str());
}

void TryStart(ObjectGuid guid, ObjectGuid queuedOwner)
{
    TortoiseBots::BotMgr& manager = TortoiseBots::BotMgr::Instance();
    Player* bot = manager.FindBot(guid);
    if (!bot || !bot->IsInWorld())
        return;
    if (!sPlayerbotAIConfig.altBots)
        return;
    if (IsAutonomous(guid))
    {
        // A stranger's group could bind a master and clear free mode without ending the session. When that group is over,
        // the alt resumes: the session itself never ended.
        if (!bot->GetGroup() && manager.MasterOf(guid).IsEmpty() && !manager.IsFreeBot(guid))
        {
            uint32 ownerBnet = 0;
            ObjectGuid ownerGuid;
            {
                std::lock_guard<std::mutex> lock(S().mutex);
                auto it = S().sessions.find(guid.GetCounter());
                if (it != S().sessions.end())
                {
                    ownerBnet = it->second.ownerBnet;
                    ownerGuid = it->second.ownerGuid;
                }
            }
            Resume(guid.GetCounter(), bot, ownerBnet, ownerGuid);
        }
        return;
    }
    if (!manager.IsOwnedBot(guid) || manager.IsPoolBot(guid))
        return;
    if (TortoiseBots::HireLifecycle::Instance().IsHired(guid))
        return;
    // Still (or again) grouped: another member was removed, not this alt.
    if (bot->GetGroup())
        return;
    ObjectGuid const ownerGuid = !queuedOwner.IsEmpty() ? queuedOwner : manager.MasterOf(guid);
    Player* owner = OnlineOwner(ownerGuid);
    if (!owner)
        return;
    // Hardcore challenge modes do not exist on ForeverCore: the policy's Hardcore answer is unreachable here.
    if (TortoiseBots::CheckAltBotStart(sPlayerbotAIConfig.altBots, true, false, bot->IsInWorld()) !=
        TortoiseBots::AltBotStartRefusal::None)
        return;
    if (!TortoiseBots::BotManager::Instance().ClearBotMaster(guid))
        return;
    std::string const freeError = manager.SetFree(guid, true);
    if (!freeError.empty())
    {
        sLog.outError("TortoiseBots: alt-bot %s could not start on its own: %s", bot->GetName().c_str(), freeError.c_str());
        return;
    }
    bot->AttackStop();
    bot->GetMotionMaster()->Clear();
    bot->StopMoving();

    uint32 ownerBnet = manager.AddingOwnerBnetOf(guid);
    if (!ownerBnet)
        ownerBnet = owner->GetSession() ? owner->GetSession()->GetBattlenetAccountId() : 0;

    Session session;
    session.ownerBnet = ownerBnet;
    session.ownerGuid = owner->GetGUID();
    session.counters.startLevel = bot->GetLevel();
    session.counters.startMoney = uint32(bot->GetMoney());
    session.awayBaseline = SnapshotAway(bot, session.counters);
    session.awayBaselineSet = true;
    DisplacePoolBot(session, bot);
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        S().sessions[guid.GetCounter()] = session;
    }

    TortoiseBots::AltBotExitTarget const target = TortoiseBots::PickAltBotStartExit(DescribeLocation(bot), false);
    if (target == TortoiseBots::AltBotExitTarget::InstanceExit || target == TortoiseBots::AltBotExitTarget::Graveyard)
        Relocate(bot, target);
    else if (target == TortoiseBots::AltBotExitTarget::None)
        altlevelzone::TryMove(bot);

    Tell(owner, bot->GetName() + " now plays on its own; .bot remove " + bot->GetName() + " logs it out.");
    if (!FreeBagSlots(bot))
        Tell(owner, bot->GetName() + "'s bags are full: it will not equip upgrades it finds until there is room.");
    sLog.outString("TortoiseBots: alt-bot %s (owner account %u) plays on its own", bot->GetName().c_str(), ownerBnet);
}
} // namespace

void Update()
{
    std::vector<std::pair<ObjectGuid, ObjectGuid>> pending;
    {
        std::lock_guard<std::mutex> lock(S().pendingMutex);
        pending.swap(S().pending);
    }
    for (auto const& entry : pending)
        TryStart(entry.first, entry.second);

    uint32 const nowMs = WorldTimer::getMSTime();
    if (!TortoiseBots::AltBotSweepDue(nowMs, S().sweepMs))
        return;
    S().sweepMs = nowMs;

    std::vector<std::pair<ObjectGuid, ObjectGuid>> strays; // bot, owner
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        strays.reserve(S().sessions.size());
        for (auto const& kv : S().sessions)
            strays.emplace_back(PlayerGuid(kv.first), kv.second.ownerGuid);
    }
    for (auto const& stray : strays)
    {
        Player* bot = TortoiseBots::BotMgr::Instance().FindBot(stray.first);
        if (!bot || !bot->GetMap() || !bot->GetMap()->IsDungeon())
            continue;
        if (!TortoiseBots::ShouldAltBotLeaveInstance(true, bot->IsInWorld(), bot->IsAlive(), bot->IsBeingTeleported(), true,
                bot->GetGroup() != nullptr, !GroupAloneOnMap(bot)))
            continue;
        if (Relocate(bot, TortoiseBots::AltBotExitTarget::InstanceExit))
            Tell(OnlineOwner(stray.second), bot->GetName() + " was alone in an instance and came out to the entrance.");
    }
}

void QueueGroupLeave(ObjectGuid guid)
{
    if (!sPlayerbotAIConfig.altBots || !guid.IsPlayer())
        return;
    ObjectGuid const master = TortoiseBots::BotMgr::Instance().MasterOf(guid);
    std::lock_guard<std::mutex> lock(S().pendingMutex);
    S().pending.emplace_back(guid, master);
}

void QueueGroupDisband(Group* group)
{
    if (!sPlayerbotAIConfig.altBots || !group)
        return;
    std::lock_guard<std::mutex> lock(S().pendingMutex);
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
        S().pending.emplace_back(slot.guid, TortoiseBots::BotMgr::Instance().MasterOf(slot.guid));
}

bool IsAutonomous(uint32_t guidLow)
{
    if (!guidLow)
        return false;
    std::lock_guard<std::mutex> lock(S().mutex);
    return S().sessions.find(guidLow) != S().sessions.end();
}

bool IsAutonomous(ObjectGuid guid)
{
    return IsAutonomous(guid.GetCounter());
}

uint32_t ActiveCount()
{
    std::lock_guard<std::mutex> lock(S().mutex);
    return static_cast<uint32_t>(S().sessions.size());
}

uint32_t PoolSlotCount()
{
    std::lock_guard<std::mutex> lock(S().mutex);
    uint32_t count = 0;
    for (auto const& kv : S().sessions)
    {
        uint32 const displaced = kv.second.displacedPoolGuidLow;
        if (displaced && TortoiseBots::BotMgr::Instance().IsBot(PlayerGuid(displaced)))
            continue;
        ++count;
    }
    return count;
}

uint32_t OwnerBnetOf(uint32_t guidLow)
{
    std::lock_guard<std::mutex> lock(S().mutex);
    auto it = S().sessions.find(guidLow);
    return it == S().sessions.end() ? 0 : it->second.ownerBnet;
}

void TellOwner(uint32_t guidLow, std::string const& text)
{
    ObjectGuid ownerGuid;
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        auto it = S().sessions.find(guidLow);
        if (it == S().sessions.end())
            return;
        ownerGuid = it->second.ownerGuid;
    }
    Tell(OnlineOwner(ownerGuid), text);
}

std::vector<std::string> Names(uint32_t ownerBnet)
{
    std::vector<std::string> names;
    if (!ownerBnet)
        return names;
    std::vector<uint32> guids;
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        for (auto const& kv : S().sessions)
            if (kv.second.ownerBnet == ownerBnet)
                guids.push_back(kv.first);
    }
    for (uint32 guidLow : guids)
        if (Player* bot = TortoiseBots::BotMgr::Instance().FindBot(PlayerGuid(guidLow)))
            names.push_back(bot->GetName());
    std::sort(names.begin(), names.end());
    return names;
}

std::vector<std::pair<std::string, std::string>> AwayLines(uint32_t ownerBnet)
{
    struct AwayRow
    {
        uint32 guidLow = 0;
        AltBotAwayPoint from;
        AltBotAwayPoint to;
    };
    std::vector<AwayRow> rows;
    if (!ownerBnet)
        return {};
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        for (auto const& kv : S().sessions)
        {
            if (kv.second.ownerBnet != ownerBnet || !kv.second.awayBaselineSet)
                continue;
            Player* bot = TortoiseBots::BotMgr::Instance().FindBot(PlayerGuid(kv.first));
            if (!bot)
                continue;
            AwayRow row;
            row.guidLow = kv.first;
            row.from = kv.second.awayBaseline;
            row.to = SnapshotAway(bot, kv.second.counters);
            rows.push_back(row);
        }
    }
    std::vector<std::pair<std::string, std::string>> out;
    for (AwayRow const& row : rows)
    {
        Player* bot = TortoiseBots::BotMgr::Instance().FindBot(PlayerGuid(row.guidLow));
        if (!bot)
            continue;
        std::string const name = bot->GetName();
        out.emplace_back(name, TortoiseBots::FormatAltBotAwayLine(name, TortoiseBots::DiffAltBotAway(row.from, row.to),
            AwayEquippedLinks(bot, row.from, row.to), AwayZoneName(bot), AwayActivity(bot)));
    }
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    return out;
}

std::vector<std::string> FeatureLines()
{
    return {
        TortoiseBots::addoninfo::FeatureLine("alt-bots", sPlayerbotAIConfig.altBots ? "on" : "off", "Alt bots"),
    };
}

bool CanTakeBack(Player* requester, Player* bot, bool gm)
{
    if (!requester || !bot)
        return false;
    uint32 const guidLow = bot->GetGUID().GetCounter();
    std::lock_guard<std::mutex> lock(S().mutex);
    auto it = S().sessions.find(guidLow);
    if (it == S().sessions.end())
        return false;
    if (gm)
        return true;
    if (!it->second.ownerGuid.IsEmpty() && it->second.ownerGuid == requester->GetGUID())
        return true;
    uint32 const requesterBnet = requester->GetSession() ? requester->GetSession()->GetBattlenetAccountId() : 0;
    return requesterBnet && it->second.ownerBnet && requesterBnet == it->second.ownerBnet;
}

std::string TakeBack(Player* requester, Player* bot, bool gm)
{
    if (!requester || !bot)
        return "no such bot";
    ObjectGuid const botGuid = bot->GetGUID();
    if (!IsAutonomous(botGuid))
        return "that character is not playing on its own";
    if (!CanTakeBack(requester, bot, gm))
        return "that alt is not yours";
    // The party join binds the master, and the binding ends the session (OnMasterBound).
    std::string const error = TortoiseBots::BotMgr::Instance().GroupWith(botGuid, requester->GetGUID());
    if (!error.empty())
        return error;
    return {};
}

void OnMasterBound(Player* bot, Player* master)
{
    if (!bot || !master || !master->IsInWorld() || !master->GetSession())
        return;
    // A bot commander binds a master too; only a real player takes the alt back (TB HasNetworkTransportCompat).
    if (TortoiseBots::BotMgr::Instance().IsBot(master->GetGUID()))
        return;
    uint32 const guidLow = bot->GetGUID().GetCounter();
    Session copy;
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        auto it = S().sessions.find(guidLow);
        if (it == S().sessions.end())
            return;
        copy = it->second;
    }
    // Another player's group may bind a master too; only the owner's account takes the alt back.
    bool const owner = (!copy.ownerGuid.IsEmpty() && copy.ownerGuid == master->GetGUID()) ||
        (copy.ownerBnet && master->GetSession()->GetBattlenetAccountId() == copy.ownerBnet);
    if (!owner)
        return;
    End(guidLow, bot, TortoiseBots::AltBotEnd::TakenBack);
}

void OnBotLogout(Player* bot)
{
    if (!bot)
        return;
    uint32 const guidLow = bot->GetGUID().GetCounter();
    bool login = false;
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        login = S().takingOver.erase(guidLow) != 0;
    }
    End(guidLow, bot, login ? TortoiseBots::AltBotEnd::PlayerLogin : TortoiseBots::AltBotEnd::Removed);
}

void OnOwnerTakingOver(ObjectGuid botGuid)
{
    uint32 const guidLow = botGuid.GetCounter();
    std::lock_guard<std::mutex> lock(S().mutex);
    if (S().sessions.find(guidLow) == S().sessions.end())
        return;
    S().takingOver.insert(guidLow);
}

void OnOwnerLogout(Player* owner)
{
    if (!owner || !owner->GetSession() || TortoiseBots::BotMgr::Instance().IsBot(owner->GetGUID()))
        return;
    uint32 const ownerBnet = owner->GetSession()->GetBattlenetAccountId();
    if (!ownerBnet)
        return;
    std::vector<uint32> leaving;
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        for (auto& kv : S().sessions)
        {
            if (kv.second.ownerBnet != ownerBnet)
                continue;
            if (Player* bot = TortoiseBots::BotMgr::Instance().FindBot(PlayerGuid(kv.first)))
            {
                kv.second.awayBaseline = SnapshotAway(bot, kv.second.counters);
                kv.second.awayBaselineSet = true;
            }
            leaving.push_back(kv.first);
        }
    }
    if (!sPlayerbotAIConfig.altBotsLogoutWithOwner)
        return;
    for (uint32 guidLow : leaving)
        TortoiseBots::BotMgr::Instance().Logout(PlayerGuid(guidLow), "its owner logged out");
}

void OnOwnerLogin(Player* owner)
{
    if (!owner || !owner->GetSession() || TortoiseBots::BotMgr::Instance().IsBot(owner->GetGUID()))
        return;
    std::string summary;
    bool haveSummary = false;
    {
        std::lock_guard<std::mutex> lock(S().mutex);
        auto it = S().pendingSummaries.find(owner->GetGUID().GetCounter());
        if (it != S().pendingSummaries.end())
        {
            summary = it->second;
            haveSummary = true;
            S().pendingSummaries.erase(it);
        }
    }
    if (haveSummary)
        Tell(owner, summary);
    for (auto const& named : AwayLines(owner->GetSession()->GetBattlenetAccountId()))
        Tell(owner, named.second);
}

void OnQuestCompleted(Player* bot)
{
    if (!bot)
        return;
    std::lock_guard<std::mutex> lock(S().mutex);
    auto it = S().sessions.find(bot->GetGUID().GetCounter());
    if (it != S().sessions.end())
        ++it->second.counters.quests;
}

void OnDeath(Player* bot)
{
    if (!bot)
        return;
    std::lock_guard<std::mutex> lock(S().mutex);
    auto it = S().sessions.find(bot->GetGUID().GetCounter());
    if (it != S().sessions.end())
        ++it->second.counters.deaths;
}

void AddTakenQuest(uint32_t guidLow, uint32_t questId)
{
    if (!guidLow || !questId)
        return;
    std::lock_guard<std::mutex> lock(S().mutex);
    auto it = S().sessions.find(guidLow);
    if (it == S().sessions.end())
        return;
    std::vector<uint32>& taken = it->second.takenQuests;
    if (std::find(taken.begin(), taken.end(), questId) == taken.end())
        taken.push_back(questId);
}

bool IsTakenQuest(uint32_t guidLow, uint32_t questId)
{
    if (!guidLow || !questId)
        return false;
    std::lock_guard<std::mutex> lock(S().mutex);
    auto it = S().sessions.find(guidLow);
    if (it == S().sessions.end())
        return false;
    std::vector<uint32> const& taken = it->second.takenQuests;
    return std::find(taken.begin(), taken.end(), questId) != taken.end();
}

void ForgetBot(ObjectGuid guid)
{
    uint32 const guidLow = guid.GetCounter();
    std::lock_guard<std::mutex> lock(S().mutex);
    S().sessions.erase(guidLow);
    S().takingOver.erase(guidLow);
}

} // namespace altbots
} // namespace tbhost

namespace TortoiseBots
{
// The legacy engine's questions (runtime/AltBotService.h). Only the queries the slice calls are answered here; the rest of the
// Turtle service has no Forever caller.
AltBotService& AltBotService::Instance()
{
    static AltBotService instance;
    return instance;
}

bool AltBotService::IsAutonomous(uint32_t guidLow) const
{
    return tbhost::altbots::IsAutonomous(guidLow);
}

void AltBotService::TellOwner(uint32_t altGuidLow, std::string const& text) const
{
    tbhost::altbots::TellOwner(altGuidLow, text);
}

void AltBotService::AddTakenQuest(Player* bot, uint32_t questId)
{
    if (bot)
        tbhost::altbots::AddTakenQuest(bot->GetGUID().GetCounter(), questId);
}

void AltBotService::AddTakenQuest(uint32_t guidLow, uint32_t questId)
{
    tbhost::altbots::AddTakenQuest(guidLow, questId);
}

bool AltBotService::IsTakenQuest(uint32_t guidLow, uint32_t questId) const
{
    return tbhost::altbots::IsTakenQuest(guidLow, questId);
}
} // namespace TortoiseBots
