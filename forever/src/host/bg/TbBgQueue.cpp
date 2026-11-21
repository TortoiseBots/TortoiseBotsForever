// BG1 (BATTLEGROUNDS-SPEC.md, rounds BG1 and decisions D4/D5/D6/D11), see host/bg/TbBgQueue.h. World thread only.
//
// The module never touches a queue structure: a bot is queued through WorldSession::JoinBattlegroundQueue, answers an invitation
// through HandleBattleFieldPortOpcode, leaves through Player::LeaveBattleground and is taken out of a queue with the same
// BattlegroundQueue::RemovePlayer + RemoveBattlegroundQueueId pair the core uses. The decisions are the pure headers under
// ai/playerbot/policy/bg/ (tested by forever/tools/test_bg*_policy.cpp).
#include "host/bg/TbBgQueue.h"

#include <algorithm>
#include <cctype>
#include <deque>
#include <list>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "host/bg/TbBgMapData.h"
#include "TbBotMgr.h"

#include "ai/playerbot/policy/bg/BgIds.h"
#include "ai/playerbot/policy/bg/BgJoinLeavePolicy.h"
#include "ai/playerbot/policy/bg/BgLimits.h"
#include "ai/playerbot/policy/bg/BgQueuePolicy.h"
#include "runtime/policy/pvp/HumanBgDemandPolicy.h"

#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "BattlegroundPackets.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DB2Stores.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "MiscPackets.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "World.h"
#include "WorldSession.h"
#include "WorldStateMgr.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "host/run/TbRun.h"
#endif

namespace TortoiseBots
{
namespace bg
{
namespace
{

ObjectGuid PlayerGuidOf(std::uint64_t guid)
{
    return ObjectGuid::Create<HighGuid::Player>(std::uint32_t(guid));
}

std::uint32_t NowMs()
{
    return GameTime::GetGameTimeMS();
}

// A bot a live dungeon run drives: a queued free bot a run took leaves the queue (D5). Runs exist only in the engine build.
bool InRun(ObjectGuid guid)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    for (run::RunRec* rec : run::All())
    {
        if (!rec || rec->stopped || rec->run.state == DungeonRun::State::Done)
            continue;
        if (rec->leader == guid || rec->bound.count(guid) != 0)
            return true;
    }
#else
    (void)guid;
#endif
    return false;
}

// One bot the module is following through a queue or a match.
struct Track
{
    std::string name;
    std::uint32_t listId = 0;
    std::uint32_t bracket = 0;          // the core's bracket id the bot queued in
    bool weQueued = false;              // the module queued it (only those are cleaned out of a queue)
    bool invited = false;
    std::uint32_t inviteDueMs = 0;
    std::uint32_t queuedAtMs = 0;
    bool inside = false;
    std::uint32_t instance = 0;
    std::uint32_t insideSinceMs = 0;
    std::uint32_t leaveDueMs = 0;       // STATUS_WAIT_LEAVE: when the 10-30 s roll is up
    bool leaving = false;               // a LeaveBattleground was sent for this stay
    bool havePos = false;
    float x = 0, y = 0, z = 0;
    std::uint32_t lastMoveMs = 0;
    bool released = false;              // the release (CMSG_REPOP_REQUEST) was sent for this death
    bool healerQueued = false;          // CMSG_AREA_SPIRIT_HEALER_QUEUE was sent for this death
    std::uint32_t healerRetryMs = 0;    // the next walk to a spirit healer out of queue range
};

struct BgEvent
{
    std::uint32_t seq = 0;
    std::uint32_t atMs = 0;
    std::string kind;
    std::string bot;
    std::string map;
    std::string team;
    std::uint32_t instance = 0;
    std::int32_t flag = -1;
    std::int32_t node = -1;
    std::string why;
};

struct Deficit
{
    std::uint32_t sinceMs = 0;
    bool told = false;
};

struct State
{
    bool configured = false;
    bool enabled = false;
    bool mapOn[2] = { true, true };      // index 0 = WSG, 1 = AB (BgMapKind - 1)
    bool fillHumanQueues = true;
    bool autonomous = false;
    std::uint32_t minPerTeam = 5;
    std::uint32_t maxInstances = 2;
    std::uint32_t maxBots = 50;
    std::uint32_t maxMinutes = 45;
    std::uint32_t accMs = 0;
    std::uint32_t fillAccMs = 0;
    std::unordered_map<std::uint64_t, Track> bots;
    std::deque<BgEvent> events;
    std::uint32_t nextSeq = 1;
    std::map<std::uint64_t, Deficit> deficits;
};

State& S()
{
    static State state;
    return state;
}

std::uint64_t DeficitKey(std::uint32_t listId, std::uint32_t bracket, std::uint32_t side)
{
    return (std::uint64_t(listId) << 40) | (std::uint64_t(bracket) << 8) | side;
}

char const* TeamWord(Team team)
{
    return team == ALLIANCE ? "alliance" : "horde";
}

char const* StatusWord(std::int32_t status)
{
    switch (status)
    {
        case 1: return "wait-queue";
        case 2: return "wait-join";
        case 3: return "in-progress";
        case 4: return "wait-leave";
        default: return "none";
    }
}

std::string LevelRange(std::uint32_t mapId, std::uint32_t level)
{
    PVPDifficultyEntry const* entry = DB2Manager::GetBattlegroundBracketByLevel(mapId, level);
    if (!entry)
        return "-";
    return std::to_string(entry->MinLevel) + "-" + std::to_string(entry->MaxLevel);
}

void LogEventImpl(char const* kind, Track const& track, char const* why, char const* team = "", std::uint32_t instance = 0,
                  std::int32_t flag = -1, std::int32_t node = -1)
{
    State& s = S();
    BgEvent event;
    event.seq = s.nextSeq++;
    event.atMs = NowMs();
    event.kind = kind;
    event.bot = track.name;
    event.map = BgMapName(track.listId);
    event.team = team;
    event.instance = instance ? instance : track.instance;
    event.flag = flag;
    event.node = node;
    event.why = why ? why : "";
    s.events.push_back(std::move(event));
    while (s.events.size() > 1024)
        s.events.pop_front();
}

void LogEvent(char const* kind, Track const& track, char const* why, char const* team = "", std::uint32_t instance = 0,
              std::int32_t flag = -1, std::int32_t node = -1)
{
    LogEventImpl(kind, track, why, team, instance, flag, node);
}

std::string EventLine(BgEvent const& event)
{
    std::string const flag = event.flag >= 0 ? std::to_string(event.flag) : "-";
    std::string const node = event.node >= 0 ? std::to_string(event.node) : "-";
    return Trinity::StringFormat("bg event seq={} t={} kind={} bot={} map={} team={} instance={} flag={} node={} why={}",
        event.seq, event.atMs / 1000, event.kind, event.bot, event.map, event.team, event.instance, flag, node, event.why);
}

std::uint32_t TeamIndex(Team team)
{
    return team == ALLIANCE ? 0 : 1;
}

std::uint32_t SideTeam(std::uint32_t side)
{
    return side == 0 ? TEAM_ALLIANCE : TEAM_HORDE;
}

BgQueueCaps CapsOfCurrentWorld()
{
    BgQueueCaps caps;
    caps.maxInstances = S().maxInstances;
    caps.maxBots = S().maxBots;
    std::set<std::pair<std::uint32_t, std::uint32_t>> instances;
    for (ObjectGuid const guid : BotMgr::Instance().BotGuids())
    {
        Player* player = BotMgr::Instance().FindBot(guid);
        if (!player || !player->InBattleground())
            continue;
        Battleground* battleground = player->GetBattleground();
        if (!battleground || !battleground->isBattleground())
            continue;
        ++caps.botsInBattlegrounds;
        instances.emplace(battleground->GetMapId(), battleground->GetInstanceID());
    }
    caps.instancesWithBots = std::uint32_t(instances.size());
    return caps;
}

void FillFacts(Player* player, BgMapInfo const* map, PVPDifficultyEntry const* bracket, BgQueueCaps const& caps,
               BgQueueFacts& facts)
{
    facts.pool = BotMgr::Instance().IsPoolBot(player->GetGUID());
    facts.free = BotMgr::Instance().IsFreeBot(player->GetGUID());
    facts.alive = player->IsAlive();
    facts.inBattleground = player->InBattleground();
    facts.inQueue = player->InBattlegroundQueue();
    facts.inLfg = player->isUsingLfg();
    facts.inRun = InRun(player->GetGUID());
    facts.deserter = player->IsDeserter();
    facts.inCombat = player->IsInCombat();
    facts.caps = caps;
    if (map && bracket && map->mapId)
    {
        PVPDifficultyEntry const* own = DB2Manager::GetBattlegroundBracketByLevel(map->mapId, player->GetLevel());
        facts.inBracket = own && own->GetBracketId() == bracket->GetBracketId();
    }
    else
        facts.inBracket = false;
}

// The bracket entry of a queued bot, read again from its level (the core does the same when it accepts an invite).
PVPDifficultyEntry const* BracketOf(BgMapInfo const* map, Player* player)
{
    if (!map || !map->mapId)
        return nullptr;
    return DB2Manager::GetBattlegroundBracketByLevel(map->mapId, player->GetLevel());
}

bool SendPort(Player* player, std::uint32_t listId, bool accept)
{
    WorldSession* session = player->GetSession();
    if (!session)
        return false;
    BattlegroundQueueTypeId const queueId =
        BattlegroundMgr::BGQueueTypeId(uint16(listId), BattlegroundQueueIdType::Battleground, false, 0);
    std::uint32_t const slot = player->GetBattlegroundQueueIndex(queueId);
    if (slot >= PLAYER_MAX_BATTLEGROUND_QUEUES)
        return false;
    WorldPackets::Battleground::BattlefieldPort packet{ WorldPacket(CMSG_BATTLEFIELD_PORT) };
    packet.Ticket.RequesterGuid = player->GetGUID();
    packet.Ticket.Id = slot;
    packet.Ticket.Type = WorldPackets::LFG::RideType::Battlegrounds;
    packet.Ticket.Time = player->GetBattlegroundQueueJoinTime(queueId);
    packet.AcceptedInvite = accept;
    session->HandleBattleFieldPortOpcode(packet);
    return true;
}

// D5: the core's own pair, as BattleGroundHandler.cpp:575-582 does it.
void RemoveFromQueue(Player* player, Track const& track)
{
    for (std::uint8_t i = 0; i < PLAYER_MAX_BATTLEGROUND_QUEUES; ++i)
    {
        BattlegroundQueueTypeId const queueId = player->GetBattlegroundQueueTypeId(i);
        if (queueId == BATTLEGROUND_QUEUE_NONE || queueId.BattlemasterListId != track.listId)
            continue;
        sBattlegroundMgr->GetBattlegroundQueue(queueId).RemovePlayer(player->GetGUID(), true);
        player->RemoveBattlegroundQueueId(queueId);
    }
}

// D6: release at once, then queue at the nearest area spirit healer (the core sets Waiting to Resurrect and revives in waves).
void SpiritHealer(Player* player, Track& track, std::uint32_t now)
{
    std::list<Creature*> creatures;
    FindCreatureOptions options;
    options.IsAlive = FindCreatureAliveState::Alive;
    player->GetCreatureListWithOptionsInGrid(creatures, kSpiritHealerSearchYd, options);
    Creature* nearest = nullptr;
    float nearestYd = 0;
    for (Creature* creature : creatures)
    {
        if (!creature || !creature->IsAreaSpiritHealer())
            continue;
        float const yd = player->GetDistance(creature);
        if (!nearest || yd < nearestYd)
        {
            nearest = creature;
            nearestYd = yd;
        }
    }
    if (!nearest)
        return;
    if (nearestYd > kSpiritHealerQueueYd)
    {
        if (now < track.healerRetryMs)
            return;
        track.healerRetryMs = now + kSpiritHealerWalkRetryMs;
        player->GetMotionMaster()->MovePoint(0, nearest->GetPosition(), true);
        return;
    }
    if (track.healerQueued)
        return;
    if (WorldSession* session = player->GetSession())
    {
        WorldPackets::Battleground::AreaSpiritHealerQueue packet{ WorldPacket(CMSG_AREA_SPIRIT_HEALER_QUEUE) };
        packet.HealerGuid = nearest->GetGUID();
        session->HandleAreaSpiritHealerQueueOpcode(packet);
        track.healerQueued = true;
        TC_LOG_INFO("tortoisebots", "TortoiseBots bg: {} queues at the area spirit healer {:.0f} yd away", player->GetName(),
            nearestYd);
    }
}

bool AcceptEligible(Player* player, Track& track)
{
    if (!BotMgr::Instance().IsBot(player->GetGUID()))
        return false;
    BgMapInfo const* map = BgMapByList(track.listId);
    PVPDifficultyEntry const* bracket = BracketOf(map, player);
    BgQueueCaps unlimited;
    unlimited.maxInstances = 0xffffffffu;
    unlimited.maxBots = 0xffffffffu;
    unlimited.instancesWithBots = 0;
    unlimited.botsInBattlegrounds = 0;
    BgQueueFacts facts;
    FillFacts(player, map, bracket, unlimited, facts);
    facts.inQueue = false;                       // it is queued: that is how the invitation found it
    if (BotMgr::Instance().IsFreeBot(player->GetGUID()))
        return BgQueueEligible(facts);
    // A bound bot was queued by its human's group join; the core already put it in its group's bracket. A run that took it since
    // is the one case D5 declines.
    return !facts.inRun && !facts.inBattleground;
}

void TickInside(Player* player, Track& track, std::uint32_t now)
{
    Battleground* battleground = player->GetBattleground();
    if (!battleground || !battleground->isBattleground())
        return;                                      // an arena is not this round's business
    std::int32_t const status = std::int32_t(battleground->GetStatus());
    std::string const name = player->GetName();

    if (!track.inside)
    {
        track.inside = true;
        track.instance = battleground->GetInstanceID();
        track.listId = battleground->GetTypeID();
        track.insideSinceMs = now;
        track.invited = false;
        track.leaveDueMs = 0;
        track.leaving = false;
        track.released = false;
        track.healerQueued = false;
        track.havePos = false;
        track.name = name;
        LogEventImpl("join", track, "", TeamWord(player->GetBGTeam()), track.instance);
    }

    // D6: a dead bot in a battleground does not corpse-run (W1 is off here): it releases at once and waits at the spirit healer.
    if (!player->IsAlive())
    {
        if (!player->HasPlayerFlag(PLAYER_FLAGS_GHOST))
        {
            if (!track.released)
            {
                if (WorldSession* session = player->GetSession())
                {
                    WorldPackets::Misc::RepopRequest packet{ WorldPacket(CMSG_REPOP_REQUEST) };
                    session->HandleRepopRequest(packet);
                    track.released = true;
                }
            }
        }
        else
            SpiritHealer(player, track, now);
    }
    else
    {
        track.released = false;
        track.healerQueued = false;
    }

    if (!track.havePos)
    {
        track.x = player->GetPositionX();
        track.y = player->GetPositionY();
        track.z = player->GetPositionZ();
        track.havePos = true;
        track.lastMoveMs = now;
    }
    else
    {
        float const dx = player->GetPositionX() - track.x;
        float const dy = player->GetPositionY() - track.y;
        float const dz = player->GetPositionZ() - track.z;
        if (dx * dx + dy * dy + dz * dz > kMoveSampleYd * kMoveSampleYd)
        {
            track.x = player->GetPositionX();
            track.y = player->GetPositionY();
            track.z = player->GetPositionZ();
            track.lastMoveMs = now;
        }
    }

    if (status == STATUS_WAIT_LEAVE && !track.leaveDueMs)
        track.leaveDueMs = now + BgMatchOverLeaveDelayMs(rand32());
    bool const matchOverDone = track.leaveDueMs && now >= track.leaveDueMs;
    BgLeaveAction const action = BgLeaveDecision(BotMgr::Instance().IsFreeBot(player->GetGUID()),
        status == STATUS_WAIT_LEAVE ? 4 : status, matchOverDone, now - track.insideSinceMs, S().maxMinutes * 60000u);
    if (!track.leaving && action != BgLeaveAction::Stay)
    {
        if (action == BgLeaveAction::LeaveMatchOver)
        {
            player->LeaveBattleground();                 // the core casts no Deserter in STATUS_WAIT_LEAVE
            LogEvent("leave", track, "match-over", TeamWord(player->GetBGTeam()));
        }
        else
        {
            player->LeaveBattleground(true, /*withoutDeserterDebuff*/ true);
            LogEvent("leave", track, "max-minutes", TeamWord(player->GetBGTeam()));
        }
        track.leaving = true;
    }
}

void TickQueued(Player* player, Track& track, std::uint32_t now)
{
    BgMapInfo const* map = BgMapByList(track.listId);
    PVPDifficultyEntry const* bracket = BracketOf(map, player);

    if (track.invited)
    {
        if (now < track.inviteDueMs ||
            !player->InBattlegroundQueueForBattlegroundQueueType(
                BattlegroundMgr::BGQueueTypeId(uint16(track.listId), BattlegroundQueueIdType::Battleground, false, 0)))
        {
            return;
        }
        bool const eligible = AcceptEligible(player, track);
        track.invited = false;
        track.inviteDueMs = 0;
        if (!SendPort(player, track.listId, eligible))
        {
            track.leaving = true;                    // the queue slot is gone: nothing to answer
            LogEvent("leave", track, "no-slot");
            return;
        }
        if (!eligible)
        {
            track.leaving = true;                    // the decline takes the queue entry with it
            LogEvent("leave", track, "declined");
            TC_LOG_INFO("tortoisebots", "TortoiseBots bg: {} declined its invitation (no longer eligible)", player->GetName());
        }
        else
            TC_LOG_INFO("tortoisebots", "TortoiseBots bg: {} accepted its invitation (map {})", player->GetName(),
                BgMapName(track.listId));
        return;
    }

    if (!track.weQueued)
        return;                                     // a human's group put it here: the core owns that entry
    BgQueueCaps const caps = CapsOfCurrentWorld();
    BgQueueFacts facts;
    FillFacts(player, map, bracket, caps, facts);
    if (BgMustLeaveQueue(facts))
    {
        char const* why = !facts.free ? "bound" : (facts.inRun ? "run" : "left-pool");
        RemoveFromQueue(player, track);
        LogEvent("leave", track, why, TeamWord(player->GetTeam()));
        TC_LOG_INFO("tortoisebots", "TortoiseBots bg: {} leaves the {} queue ({})", player->GetName(),
            BgMapName(track.listId), why);
    }
}

void TickBots(std::uint32_t now)
{
    State& s = S();
    for (auto itr = s.bots.begin(); itr != s.bots.end();)
    {
        ObjectGuid const guid = PlayerGuidOf(itr->first);
        Track& track = itr->second;
        Player* player = BotMgr::Instance().FindBot(guid);
        if (!player)
        {
            if (!track.leaving)
                LogEvent("leave", track, "logout");
            itr = s.bots.erase(itr);
            continue;
        }
        if (player->InBattleground())
        {
            TickInside(player, track, now);
            ++itr;
            continue;
        }
        if (player->InBattlegroundQueue())
        {
            TickQueued(player, track, now);
            ++itr;
            continue;
        }
        if (!track.leaving)
            LogEvent("leave", track, track.inside ? "out" : "queue-end");
        itr = s.bots.erase(itr);
    }
}

struct Demand
{
    std::uint32_t listId = 0;
    std::uint32_t bracket = 0;
    std::vector<ObjectGuid> humans;
};

void FillHumanQueues(std::uint32_t now)
{
    State& s = S();
    if (!s.fillHumanQueues)
        return;
    std::vector<Demand> demands;
    for (auto const& [accountId, session] : sWorld->GetAllSessions())
    {
        if (!session || session->IsBot())
            continue;
        Player* player = session->GetPlayer();
        if (!player || !player->IsInWorld() || player->InBattleground() || !player->InBattlegroundQueue())
            continue;
        for (std::uint8_t i = 0; i < PLAYER_MAX_BATTLEGROUND_QUEUES; ++i)
        {
            BattlegroundQueueTypeId const queueId = player->GetBattlegroundQueueTypeId(i);
            if (queueId == BATTLEGROUND_QUEUE_NONE)
                continue;
            BgMapInfo const* map = BgMapByList(queueId.BattlemasterListId);
            if (!map || !map->enabled || int(map->kind) - 1 < 0 || !s.mapOn[int(map->kind) - 1])
                continue;
            BattlegroundTemplate const* templ =
                sBattlegroundMgr->GetBattlegroundTemplateByTypeId(BattlegroundTypeId(map->listId));
            if (!templ || templ->MapIDs.empty())
                continue;
            PVPDifficultyEntry const* bracket = DB2Manager::GetBattlegroundBracketByLevel(templ->MapIDs.front(), player->GetLevel());
            if (!bracket)
                continue;
            auto found = std::find_if(demands.begin(), demands.end(), [&](Demand const& demand)
            {
                return demand.listId == map->listId && demand.bracket == std::uint32_t(bracket->GetBracketId());
            });
            if (found == demands.end())
            {
                Demand demand;
                demand.listId = map->listId;
                demand.bracket = std::uint32_t(bracket->GetBracketId());
                demands.push_back(std::move(demand));
                found = demands.end() - 1;
            }
            if (std::find(found->humans.begin(), found->humans.end(), player->GetGUID()) == found->humans.end())
                found->humans.push_back(player->GetGUID());
        }
    }
    if (demands.empty())
        return;

    std::vector<ObjectGuid> guids = BotMgr::Instance().BotGuids();
    std::sort(guids.begin(), guids.end(), [](ObjectGuid const& a, ObjectGuid const& b)
    {
        return a.GetCounter() < b.GetCounter();
    });
    BgQueueCaps const caps = CapsOfCurrentWorld();

    for (Demand const& demand : demands)
    {
        BgMapInfo const* map = BgMapByList(demand.listId);
        BattlegroundTemplate const* templ =
            sBattlegroundMgr->GetBattlegroundTemplateByTypeId(BattlegroundTypeId(demand.listId));
        if (!map || !templ)
            continue;
        std::uint32_t const maxPerTeam = templ->GetMaxPlayersPerTeam();
        std::uint32_t const minPerTeam = std::min(s.minPerTeam, maxPerTeam);
        std::uint32_t const target = HumanBgSideTarget(minPerTeam, maxPerTeam);
        BattlegroundQueue& queue = sBattlegroundMgr->GetBattlegroundQueue(
            BattlegroundMgr::BGQueueTypeId(uint16(demand.listId), BattlegroundQueueIdType::Battleground, false, 0));

        for (std::uint32_t side = 0; side < 2; ++side)
        {
            std::uint32_t const waiting = queue.GetQueuedPlayersCount(TeamId(SideTeam(side)), BattlegroundBracketId(demand.bracket));
            std::uint32_t const need = HumanBgSideNeed(target, waiting);
            std::uint64_t const key = DeficitKey(demand.listId, demand.bracket, side);
            if (!need)
            {
                s.deficits.erase(key);
                continue;
            }
            std::uint32_t queued = 0;
            for (ObjectGuid const guid : guids)
            {
                if (!HumanBgSideWantsBot(need - queued, queued))
                    break;
                Player* player = BotMgr::Instance().FindBot(guid);
                if (!player || TeamIndex(player->GetTeam()) != side)
                    continue;
                BgQueueFacts facts;
                FillFacts(player, map, BracketOf(map, player), caps, facts);
                if (BgQueueRefusalOf(facts) != BgRefusal::None)
                    continue;
                WorldSession* session = player->GetSession();
                if (!session)
                    continue;
                std::string const name = player->GetName();
                BattlegroundQueueTypeId const queueId =
                    BattlegroundMgr::BGQueueTypeId(uint16(demand.listId), BattlegroundQueueIdType::Battleground, false, 0);
                session->JoinBattlegroundQueue(queueId);
                if (!player->InBattlegroundQueueForBattlegroundQueueType(queueId))
                {
                    TC_LOG_INFO("tortoisebots", "TortoiseBots bg: pool bot {} was refused the {} queue: {}", name,
                        BgMapName(demand.listId), BgRefusalName(BgQueueRefusalOf(facts)));
                    continue;
                }
                Track& track = s.bots[guid.GetCounter()];
                track.name = name;
                track.listId = demand.listId;
                track.bracket = demand.bracket;
                track.weQueued = true;
                track.queuedAtMs = now;
                track.invited = false;
                track.inside = false;
                track.leaving = false;
                LogEventImpl("queue", track, "", TeamWord(player->GetTeam()));
                ++queued;
            }

            std::uint32_t const remaining = need > queued ? need - queued : 0;
            if (!remaining)
            {
                s.deficits.erase(key);
                continue;
            }
            Deficit& deficit = s.deficits[key];
            if (!deficit.sinceMs)
                deficit.sinceMs = now;
            if (deficit.told || now - deficit.sinceMs < 180000u)
                continue;
            deficit.told = true;
            std::string const sideWord = side == 0 ? "Alliance" : "Horde";
            // One line to every human waiting in this queue and bracket, naming the side that is short.
            for (ObjectGuid const guid : demand.humans)
            {
                Player* human = ObjectAccessor::FindConnectedPlayer(guid);
                if (!human || !human->GetSession() || human->GetSession()->IsBot())
                    continue;
                PVPDifficultyEntry const* own = DB2Manager::GetBattlegroundBracketByLevel(map->mapId, human->GetLevel());
                if (!own || std::uint32_t(own->GetBracketId()) != demand.bracket)
                    continue;
                ChatHandler(human->GetSession()).SendSysMessage(Trinity::StringFormat(
                    "TortoiseBots: not enough {} bots for levels {}-{}: {} of {}", sideWord, own->MinLevel, own->MaxLevel,
                    queued, need));
            }
        }
    }
}

// `.tb bg status` helpers.
struct InstanceView
{
    std::uint32_t mapId = 0;
    std::uint32_t listId = 0;
    std::uint32_t instance = 0;
    std::uint32_t alliance = 0;
    std::uint32_t horde = 0;
    std::uint32_t humansAlliance = 0;
    std::uint32_t humansHorde = 0;
    std::uint32_t scoreAlliance = 0;
    std::uint32_t scoreHorde = 0;
    std::int32_t status = 0;
};

} // namespace

void LoadConfig()
{
    State& s = S();
    s.configured = true;
    s.enabled = sConfigMgr->GetIntDefault("TortoiseBots.Bg.Enable", 0) != 0;
    s.fillHumanQueues = sConfigMgr->GetIntDefault("TortoiseBots.Bg.FillHumanQueues", 1) != 0;
    s.autonomous = sConfigMgr->GetIntDefault("TortoiseBots.Bg.Autonomous", 0) != 0;
    s.minPerTeam = std::uint32_t(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.Bg.MinPlayersPerTeam", 5), 0, 40));
    s.maxInstances = std::uint32_t(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.Bg.MaxInstancesWithBots", 2), 0, 50));
    s.maxBots = std::uint32_t(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.Bg.MaxBots", 50), 0, 2000));
    s.maxMinutes = std::uint32_t(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.Bg.MaxMinutes", 45), 1, 240));

    bool maps[2] = { false, false };
    std::string const spec = sConfigMgr->GetStringDefault("TortoiseBots.Bg.Maps", "wsg,ab");
    std::string token;
    auto apply = [&](std::string const& word)
    {
        if (word == "wsg")
            maps[0] = true;
        else if (word == "ab")
            maps[1] = true;
        else if (!word.empty())
            TC_LOG_WARN("tortoisebots", "TortoiseBots bg: unknown map '{}' in TortoiseBots.Bg.Maps (wsg, ab)", word);
    };
    for (char const c : spec)
    {
        if (c == ',' || c == ' ' || c == '\t')
        {
            apply(token);
            token.clear();
        }
        else
            token.push_back(char(std::tolower(static_cast<unsigned char>(c))));
    }
    apply(token);
    s.mapOn[0] = maps[0];
    s.mapOn[1] = maps[1];
}

bool Enabled()
{
    State& s = S();
    if (!s.configured)
        LoadConfig();
    return s.enabled;
}

bool Update(std::uint32_t diff)
{
    State& s = S();
    if (!s.configured)
        LoadConfig();
    if (!s.enabled)
        return false;
    s.accMs += diff;
    if (s.accMs < 1000)
        return false;
    s.accMs = 0;
    std::uint32_t const now = NowMs();
    TickBots(now);
    s.fillAccMs += 1000;
    if (s.fillAccMs >= kHumanBgDemandIntervalMs)
    {
        s.fillAccMs = 0;
        FillHumanQueues(now);
    }
    return true;
}

namespace
{

class BgPlayerScript final : public PlayerScript
{
public:
    BgPlayerScript() : PlayerScript("tortoisebots_bg") { }

    void OnBattlegroundQueueJoin(Player* player, uint32 /*bgTypeId*/, uint8 /*bracketId*/) override
    {
        if (!Enabled() || !player)
            return;
        // A human just joined: the fill runs on the next tick instead of waiting out the 5 s check.
        if (!BotMgr::Instance().IsBot(player->GetGUID()))
            S().fillAccMs = kHumanBgDemandIntervalMs;
    }

    void OnBattlegroundInvite(Player* player, uint32 instanceId, uint32 bgTypeId) override
    {
        if (!Enabled() || !player || !BotMgr::Instance().IsBot(player->GetGUID()))
            return;
        BgMapInfo const* map = BgMapByList(bgTypeId);
        if (!map || !map->enabled)
            return;
        State& s = S();
        Track& track = s.bots[player->GetGUID().GetCounter()];
        if (track.invited)
            return;
        track.name = player->GetName();
        track.listId = bgTypeId;
        PVPDifficultyEntry const* bracket = BracketOf(map, player);
        track.bracket = bracket ? std::uint32_t(bracket->GetBracketId()) : 0;
        track.invited = true;
        track.inviteDueMs = NowMs() + BgAcceptDelayMs(rand32());
        track.inside = false;
        track.leaving = false;
        track.instance = instanceId;
    }

    void OnBattlegroundPortFailed(Player* player, uint8 reason, uint32 /*instanceId*/) override
    {
        if (!Enabled() || !player || !BotMgr::Instance().IsBot(player->GetGUID()))
            return;
        State& s = S();
        auto itr = s.bots.find(player->GetGUID().GetCounter());
        if (itr == s.bots.end() || !itr->second.invited)
            return;
        itr->second.invited = false;
        LogEvent("leave", itr->second, Trinity::StringFormat("port-failed:{}", uint32(reason)).c_str());
    }
};

} // namespace

void RegisterScripts()
{
    new BgPlayerScript();
}

std::vector<std::string> Status()
{
    State& s = S();
    if (!s.configured)
        LoadConfig();
    std::vector<std::string> lines;
    std::uint32_t queued = 0, inside = 0;
    for (auto const& [guid, track] : s.bots)
    {
        if (track.inside)
            ++inside;
        else
            ++queued;
    }
    std::string maps;
    for (int i = 0; i < 2; ++i)
    {
        if (!s.mapOn[i])
            continue;
        maps += (maps.empty() ? "" : ",") + std::string(i == 0 ? "wsg" : "ab");
    }
    lines.push_back(Trinity::StringFormat(
        "bg: enabled={} maps={} fill={} autonomous={} min_per_team={} max_instances={} max_bots={} max_minutes={} queued={} inside={} events={}",
        s.enabled ? 1 : 0, maps.empty() ? "-" : maps, s.fillHumanQueues ? 1 : 0, s.autonomous ? 1 : 0, s.minPerTeam,
        s.maxInstances, s.maxBots, s.maxMinutes, queued, inside, s.events.size()));

    if (!BgMapDataLoaded())
        lines.push_back("bg maps: not loaded yet (the world is still starting)");
    else
    {
        std::string mapLine = "bg maps:";
        for (std::uint32_t listId : { kWsgListId, kAbListId })
        {
            BgMapInfo const* map = BgMapByList(listId);
            if (!map)
                continue;
            if (map->kind == BgMapKind::Wsg)
                mapLine += Trinity::StringFormat(" wsg map=489 list=2 enabled={} stands=2", map->enabled ? 1 : 0);
            else
                mapLine += Trinity::StringFormat(" ab map=529 list=3 enabled={} nodes={}", map->enabled ? 1 : 0,
                    map->nodesLoaded);
        }
        lines.push_back(std::move(mapLine));
    }

    // Instances holding bots, one view each, with the per-side humans and bots and the world-state score.
    std::map<std::pair<std::uint32_t, std::uint32_t>, InstanceView> views;
    for (auto const& [guid, track] : s.bots)
    {
        if (!track.inside)
            continue;
        Player* player = BotMgr::Instance().FindBot(PlayerGuidOf(guid));
        Battleground* battleground = player ? player->GetBattleground() : nullptr;
        if (!player || !battleground)
            continue;
        auto const key = std::make_pair(battleground->GetMapId(), battleground->GetInstanceID());
        auto found = views.find(key);
        if (found == views.end())
        {
            InstanceView view;
            view.mapId = battleground->GetMapId();
            view.listId = battleground->GetTypeID();
            view.instance = battleground->GetInstanceID();
            view.status = std::int32_t(battleground->GetStatus());
            Map* map = player->GetMap();
            BgMapInfo const* info = BgMapByMapId(view.mapId);
            if (info && info->kind == BgMapKind::Wsg)
            {
                int32 const alliance = map ? WorldStateMgr::GetValue(kWsgCapturesAlliance, map) : 0;
                int32 const horde = map ? WorldStateMgr::GetValue(kWsgCapturesHorde, map) : 0;
                view.scoreAlliance = std::uint32_t(alliance > 0 ? alliance : 0);
                view.scoreHorde = std::uint32_t(horde > 0 ? horde : 0);
            }
            else if (info && info->kind == BgMapKind::Ab)
            {
                int32 const alliance = map ? WorldStateMgr::GetValue(kAbResourcesAlliance, map) : 0;
                int32 const horde = map ? WorldStateMgr::GetValue(kAbResourcesHorde, map) : 0;
                view.scoreAlliance = std::uint32_t(alliance > 0 ? alliance : 0);
                view.scoreHorde = std::uint32_t(horde > 0 ? horde : 0);
            }
            found = views.emplace(key, view).first;
        }
    }
    for (auto& [key, view] : views)
    {
        Player* sample = nullptr;
        for (auto const& [guid, track] : s.bots)
        {
            if (!track.inside || track.instance != view.instance)
                continue;
            Player* player = BotMgr::Instance().FindBot(PlayerGuidOf(guid));
            if (player && player->GetBattleground() && player->GetBattleground()->GetMapId() == view.mapId)
            {
                sample = player;
                break;
            }
        }
        Battleground* battleground = sample ? sample->GetBattleground() : nullptr;
        if (battleground)
        {
            for (auto const& [guid, data] : battleground->GetPlayers())
            {
                bool const bot = BotMgr::Instance().IsBot(guid);
                bool const alliance = data.Team == ALLIANCE;
                if (alliance)
                    (bot ? view.alliance : view.humansAlliance) += 1;
                else
                    (bot ? view.horde : view.humansHorde) += 1;
            }
        }
        lines.push_back(Trinity::StringFormat(
            "bg instance={} map={} status={} score={}-{} alliance={}h+{}b horde={}h+{}b", view.instance,
            BgMapName(view.listId), StatusWord(view.status), std::to_string(view.scoreAlliance), std::to_string(view.scoreHorde),
            view.humansAlliance, view.alliance, view.humansHorde, view.horde));
    }

    for (auto const& [guid, track] : s.bots)
    {
        Player* player = BotMgr::Instance().FindBot(PlayerGuidOf(guid));
        if (!player)
            continue;
        if (track.inside)
        {
            std::uint32_t const now = NowMs();
            std::string const age = track.lastMoveMs ? std::to_string((now - track.lastMoveMs) / 1000) + "s" : "-";
            lines.push_back(Trinity::StringFormat(
                "bg bot={} role=- objective=- map={} instance={} team={} alive={} move_age={}", player->GetName(),
                BgMapName(track.listId), track.instance, TeamWord(player->GetBGTeam()), player->IsAlive() ? 1 : 0, age));
        }
        else
        {
            std::uint32_t const now = NowMs();
            std::string const since = track.queuedAtMs ? std::to_string((now - track.queuedAtMs) / 1000) + "s" : "-";
            lines.push_back(Trinity::StringFormat(
                "bg queued bot={} map={} bracket={} since={} invited={}", player->GetName(), BgMapName(track.listId),
                LevelRange(BgMapByList(track.listId) ? BgMapByList(track.listId)->mapId : 0, player->GetLevel()),
                track.weQueued ? since : std::string("-"), track.invited ? 1 : 0));
        }
    }
    return lines;
}

EventPage Events(std::uint32_t since)
{
    State& s = S();
    EventPage page;
    if (s.events.empty())
        return page;
    page.oldest = s.events.front().seq;
    page.last = s.events.back().seq;
    for (BgEvent const& event : s.events)
        if (event.seq > since)
            page.lines.push_back(EventLine(event));
    return page;
}

} // namespace bg
} // namespace TortoiseBots
