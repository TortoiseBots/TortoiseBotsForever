// The pool's day rhythm, host side: see host/pool/TbPoolDayRhythm.h. World thread only, core APIs only, no DB.
#include "host/pool/TbPoolDayRhythm.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "TbBotMgr.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "host/TbHostAhMarket.h"
#include "host/TbHostCapitalErrands.h"
#include "host/TbHostGuildMail.h"
#include "host/TbHostGuildOrders.h"
#endif

#include "DB2Stores.h"
#include "GameTime.h"
#include "LFG.h"
#include "LFGMgr.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "RestMgr.h"
#include "World.h"
#include "WorldSession.h"

namespace TortoiseBots
{
namespace pool
{
namespace dayrhythm
{
namespace
{

constexpr float kHideRingYd = 50.0f;
constexpr float kPi = 3.14159265358979323846f;
constexpr std::int64_t kPositionSampleMs = 10000;

float DistanceYd(float ax, float ay, float az, float bx, float by, float bz)
{
    float const dx = ax - bx, dy = ay - by, dz = az - bz;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct Watcher
{
    ObjectGuid guid;
    std::uint32_t mapId = 0;
    std::uint32_t instanceId = 0;
    float x = 0, y = 0, z = 0;
};

struct StoredPoint
{
    std::uint32_t mapId = 0;
    std::uint32_t instanceId = 0;
    float x = 0, y = 0, z = 0;
    bool inTavern = false;
};

struct Departure
{
    float x = 0, y = 0, z = 0;
    bool destIsInn = false;
    std::int64_t startedMs = 0;
    float lastX = 0, lastY = 0, lastZ = 0;
    std::int64_t lastSampleMs = 0;
    float movedLast10sYd = 0;
};

struct Inn
{
    float x = 0, y = 0, z = 0;
    std::uint32_t faction = 0;
};

struct State
{
    world::DayRhythmSettings settings;
    int pinnedHour = -1;
    std::vector<Watcher> watchers;
    std::unordered_map<std::uint64_t, Departure> departures;
    std::unordered_map<std::uint64_t, StoredPoint> points;
    bool innIndexReady = false;
    std::unordered_map<std::uint32_t, std::vector<Inn>> inns;
};

State& Get()
{
    static State state;
    return state;
}

std::uint64_t Key(ObjectGuid const& guid)
{
    return guid.GetCounter();
}

// The inn index: one pass over the core's creature store, continents only. Built on the first departure that needs a tavern.
void EnsureInnIndex(State& s)
{
    if (s.innIndexReady)
        return;
    s.innIndexReady = true;
    auto const started = std::chrono::steady_clock::now();
    std::uint32_t innkeepers = 0;
    for (auto const& entry : sObjectMgr->GetAllCreatureData())
    {
        CreatureData const& data = entry.second;
        MapEntry const* map = sMapStore.LookupEntry(data.mapId);
        if (!map || !map->IsContinent())
            continue;
        CreatureTemplate const* tmpl = sObjectMgr->GetCreatureTemplate(data.id);
        if (!tmpl || !(tmpl->npcflag & UNIT_NPC_FLAG_INNKEEPER))
            continue;
        s.inns[data.mapId].push_back(Inn{ data.spawnPoint.GetPositionX(), data.spawnPoint.GetPositionY(),
            data.spawnPoint.GetPositionZ(), tmpl->faction });
        ++innkeepers;
    }
    std::int64_t const ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();
    Log::instance()->OutMessage("tortoisebots", LOG_LEVEL_INFO, "TortoiseBots: day rhythm inn index: {} innkeepers on {} maps ({} ms)",
        innkeepers, std::uint32_t(s.inns.size()), ms);
}

bool FindInn(State& s, Player* bot, float& x, float& y, float& z)
{
    EnsureInnIndex(s);
    auto const itr = s.inns.find(bot->GetMapId());
    if (itr == s.inns.end())
        return false;
    FactionTemplateEntry const* const botFaction = bot->GetFactionTemplateEntry();
    if (!botFaction)
        return false;
    float best = s.settings.innYd;
    bool found = false;
    for (Inn const& inn : itr->second)
    {
        float const dist = DistanceYd(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), inn.x, inn.y, inn.z);
        if (dist > best)
            continue;
        FactionTemplateEntry const* const innFaction = sFactionTemplateStore.LookupEntry(inn.faction);
        if (!innFaction || botFaction->IsHostileTo(innFaction))
            continue;
        best = dist;
        x = inn.x;
        y = inn.y;
        z = inn.z;
        found = true;
    }
    return found;
}

// The 8 hide candidates around the bot, the first angle away from the nearest same-map watcher; a candidate with no ground
// behind it gets a zero distance, which no pick accepts.
bool FindHidePoint(State& s, Player* bot, float& x, float& y, float& z)
{
    std::uint32_t const mapId = bot->GetMapId();
    std::uint32_t const instanceId = bot->GetMap()->GetInstanceId();
    std::vector<Watcher const*> local;
    local.reserve(s.watchers.size());
    for (Watcher const& w : s.watchers)
        if (w.mapId == mapId && w.instanceId == instanceId)
            local.push_back(&w);
    if (local.empty())
        return false;
    float start = 0.0f;
    float nearest = -1.0f;
    for (Watcher const* const w : local)
    {
        float const dist = DistanceYd(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), w->x, w->y, w->z);
        if (nearest < 0 || dist < nearest)
        {
            nearest = dist;
            start = std::atan2(bot->GetPositionY() - w->y, bot->GetPositionX() - w->x);
        }
    }

    std::size_t const watchers = local.size();
    std::vector<Player*> players(watchers, nullptr);
    for (std::size_t w = 0; w < watchers; ++w)
        players[w] = ObjectAccessor::FindPlayer(local[w]->guid);
    std::vector<float> distances(std::size_t(world::kDayRhythmHidePoints) * watchers, 0.0f);
    std::vector<std::uint8_t> los(std::size_t(world::kDayRhythmHidePoints) * watchers, 1);
    std::array<float, world::kDayRhythmHidePoints> cx{}, cy{}, cz{};
    for (std::uint32_t candidate = 0; candidate < world::kDayRhythmHidePoints; ++candidate)
    {
        float const angle = start + float(candidate) * kPi / 4.0f;
        cx[candidate] = bot->GetPositionX() + kHideRingYd * std::cos(angle);
        cy[candidate] = bot->GetPositionY() + kHideRingYd * std::sin(angle);
        cz[candidate] = bot->GetMap()->GetHeight(bot->GetPhaseShift(), cx[candidate], cy[candidate],
            bot->GetPositionZ() + 5.0f);
        if (!(cz[candidate] > INVALID_HEIGHT))
            continue;
        for (std::size_t w = 0; w < watchers; ++w)
        {
            std::size_t const index = std::size_t(candidate) * watchers + w;
            float const dist = DistanceYd(cx[candidate], cy[candidate], cz[candidate], local[w]->x, local[w]->y,
                local[w]->z);
            distances[index] = dist;
            // Only a watcher that could see this point matters; out past WatchYards it cannot.
            los[index] = (dist <= s.settings.watchYd && players[w])
                ? std::uint8_t(players[w]->IsWithinLOS(cx[candidate], cy[candidate], cz[candidate])) : 0;
        }
    }
    int const picked = world::PickHidePoint(distances, los, watchers);
    if (picked < 0)
        return false;
    x = cx[std::size_t(picked)];
    y = cy[std::size_t(picked)];
    z = cz[std::size_t(picked)];
    return true;
}

} // namespace

void Configure(world::DayRhythmSettings const& settings)
{
    Get().settings = settings;
}

world::DayRhythmSettings const& Settings()
{
    return Get().settings;
}

void LocalHourMinute(std::uint32_t& hour, std::uint32_t& minute)
{
    State& s = Get();
    if (s.pinnedHour >= 0)
    {
        hour = std::uint32_t(s.pinnedHour);
        minute = 0;                          // a pin fixes the hour's own percent, not a point on the ramp between hours
        return;
    }
    tm const* const now = GameTime::GetDateAndTime();
    hour = now ? std::uint32_t(now->tm_hour) : 0;
    minute = now ? std::uint32_t(now->tm_min) : 0;
}

void PinHour(int hour)
{
    Get().pinnedHour = hour < 0 ? -1 : std::min(hour, 23);
}

int PinnedHour()
{
    return Get().pinnedHour;
}

void BeginPass()
{
    State& s = Get();
    s.watchers.clear();
    for (auto const& entry : sWorld->GetAllSessions())
    {
        WorldSession* const session = entry.second;
        if (!session || session->IsBot())
            continue;
        Player* const player = session->GetPlayer();
        if (!player || !player->IsInWorld())
            continue;
        s.watchers.push_back(Watcher{ player->GetGUID(), player->GetMapId(), player->GetMap()->GetInstanceId(),
            player->GetPositionX(), player->GetPositionY(), player->GetPositionZ() });
    }
}

float NearestRealPlayerYd(std::uint32_t mapId, std::uint32_t instanceId, float x, float y, float z)
{
    float nearest = -1.0f;
    for (Watcher const& w : Get().watchers)
    {
        if (w.mapId != mapId || w.instanceId != instanceId)
            continue;
        float const dist = DistanceYd(x, y, z, w.x, w.y, w.z);
        if (nearest < 0 || dist < nearest)
            nearest = dist;
    }
    return nearest;
}

bool AnyWatcher(Player* bot)
{
    if (!bot)
        return false;
    float const nearest = NearestRealPlayerYd(bot->GetMapId(), bot->GetMap()->GetInstanceId(), bot->GetPositionX(),
        bot->GetPositionY(), bot->GetPositionZ());
    return nearest >= 0.0f && nearest <= Get().settings.watchYd;
}

bool Busy(Player* bot)
{
    if (!bot)
        return false;
    if (bot->GetGroup() || bot->GetTrader())
        return true;
    if (bot->GetMap()->Instanceable())
        return true;
    if (bot->InBattlegroundQueue() || bot->IsInFlight())
        return true;
    if (sLFGMgr->GetState(bot->GetGUID()) != lfg::LFG_STATE_NONE)
        return true;
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    if (tbhost::errands::HasActiveErrand(bot) || tbhost::ah_market::HasActiveErrand(bot)
        || tbhost::guild_mail::HasActiveErrand(bot) || tbhost::guild_orders::HasOpenOrder(bot->GetGUID().GetCounter()))
        return true;
#endif
    return false;
}

bool BeginDeparture(Player* bot, std::int64_t nowMs)
{
    if (!bot || !world::MayStartDeparture(bot->IsAlive(), bot->IsBeingTeleported()))
        return false;
    State& s = Get();
    bool const watcherNear = AnyWatcher(bot);
    bool const inTavern = bot->GetRestMgr().HasRestFlag(REST_FLAG_IN_TAVERN);
    float innX = 0, innY = 0, innZ = 0;
    bool const innFound = watcherNear && !inTavern && FindInn(s, bot, innX, innY, innZ);
    float innDist = innFound ? DistanceYd(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), innX, innY, innZ) : 0.0f;
    switch (world::ChooseDeparture(watcherNear, inTavern, innFound, innDist, s.settings.innYd))
    {
        case world::DepartureKind::LogoutNow:
            return false;
        case world::DepartureKind::WalkToInn:
        {
            Departure departure;
            departure.x = innX;
            departure.y = innY;
            departure.z = innZ;
            departure.destIsInn = true;
            departure.startedMs = nowMs;
            departure.lastX = bot->GetPositionX();
            departure.lastY = bot->GetPositionY();
            departure.lastZ = bot->GetPositionZ();
            departure.lastSampleMs = nowMs;
            s.departures[Key(bot->GetGUID())] = departure;
            bot->StopMoving();
            bot->GetMotionMaster()->MovePoint(0, innX, innY, innZ);
            return true;
        }
        case world::DepartureKind::WalkOutOfSight:
        {
            float hideX = 0, hideY = 0, hideZ = 0;
            if (!FindHidePoint(s, bot, hideX, hideY, hideZ))
                return false;                // no hiding place is better than a walker stuck in the open
            Departure departure;
            departure.x = hideX;
            departure.y = hideY;
            departure.z = hideZ;
            departure.destIsInn = false;
            departure.startedMs = nowMs;
            departure.lastX = bot->GetPositionX();
            departure.lastY = bot->GetPositionY();
            departure.lastZ = bot->GetPositionZ();
            departure.lastSampleMs = nowMs;
            s.departures[Key(bot->GetGUID())] = departure;
            bot->StopMoving();
            bot->GetMotionMaster()->MovePoint(0, hideX, hideY, hideZ);
            return true;
        }
    }
    return false;
}

world::DepartureStep TickDeparture(Player* bot, std::int64_t nowMs)
{
    if (!bot)
        return world::DepartureStep::Abort;
    State& s = Get();
    auto const itr = s.departures.find(Key(bot->GetGUID()));
    if (itr == s.departures.end())
        return world::DepartureStep::Abort;
    Departure& departure = itr->second;
    bool const interrupted = !bot->IsAlive() || bot->IsInCombat() || bot->IsBeingTeleported() || Busy(bot)
        || !BotMgr::Instance().MasterOf(bot->GetGUID()).IsEmpty();
    bool const inTavern = bot->GetRestMgr().HasRestFlag(REST_FLAG_IN_TAVERN);
    float const distToDest = DistanceYd(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), departure.x,
        departure.y, departure.z);
    if (nowMs - departure.lastSampleMs >= kPositionSampleMs)
    {
        departure.movedLast10sYd = DistanceYd(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), departure.lastX,
            departure.lastY, departure.lastZ);
        departure.lastX = bot->GetPositionX();
        departure.lastY = bot->GetPositionY();
        departure.lastZ = bot->GetPositionZ();
        departure.lastSampleMs = nowMs;
    }
    world::DepartureStep const step = world::StepDeparture(interrupted, distToDest, departure.destIsInn, inTavern, nowMs,
        departure.startedMs, s.settings.walkMs, departure.movedLast10sYd);
    if (step == world::DepartureStep::Continue && !bot->isMoving())
        bot->GetMotionMaster()->MovePoint(0, departure.x, departure.y, departure.z);
    return step;
}

void EndDeparture(ObjectGuid guid)
{
    State& s = Get();
    if (!s.departures.erase(Key(guid)))
        return;
    if (Player* const bot = BotMgr::Instance().FindBot(guid))
        bot->StopMoving();
}

bool DepartureDestinationIsInn(Player const* bot)
{
    if (!bot)
        return false;
    auto const itr = Get().departures.find(Key(bot->GetGUID()));
    return itr != Get().departures.end() && itr->second.destIsInn;
}

std::uint32_t DepartureDistanceYd(Player const* bot)
{
    if (!bot)
        return 0;
    auto const itr = Get().departures.find(Key(bot->GetGUID()));
    if (itr == Get().departures.end())
        return 0;
    return std::uint32_t(std::lround(DistanceYd(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
        itr->second.x, itr->second.y, itr->second.z)));
}

bool HasActiveDeparture(Player const* bot)
{
    return bot && Get().departures.count(bot->GetGUID().GetCounter()) != 0;
}

std::uint32_t Walking()
{
    return std::uint32_t(Get().departures.size());
}

void NoteLogoutPoint(Player* bot)
{
    if (!bot)
        return;
    StoredPoint point;
    point.mapId = bot->GetMapId();
    point.instanceId = bot->GetMap()->GetInstanceId();
    point.x = bot->GetPositionX();
    point.y = bot->GetPositionY();
    point.z = bot->GetPositionZ();
    point.inTavern = bot->GetRestMgr().HasRestFlag(REST_FLAG_IN_TAVERN);
    Get().points[Key(bot->GetGUID())] = point;
}

bool ArrivalAllowed(std::uint64_t guid)
{
    State& s = Get();
    auto const itr = s.points.find(guid);
    if (itr == s.points.end())
        return true;
    StoredPoint const& point = itr->second;
    float const nearest = NearestRealPlayerYd(point.mapId, point.instanceId, point.x, point.y, point.z);
    return world::ArrivalAllowed(true, point.inTavern, nearest, s.settings.watchYd);
}

void Forget(std::uint64_t guid)
{
    State& s = Get();
    s.points.erase(guid);
    s.departures.erase(guid);
}

} // namespace dayrhythm
} // namespace pool
} // namespace TortoiseBots
