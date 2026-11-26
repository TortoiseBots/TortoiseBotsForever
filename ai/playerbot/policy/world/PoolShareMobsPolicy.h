#pragma once

// #24: pool bots leave camps and quest mobs to the real players working them. A pool bot (`.tb pool` login, no master, not an
// owner's alt) does not START a fight on a mob a real player stands next to, nor on a mob that player's open quests need while
// he is near, does not walk to a grind spot he is working, and at one quest objective site only the first `QuestSpotCap` workers
// keep going (real players first, then companions, then pool bots, each by guid); a pool bot past the cap gives that objective
// up for `GiveUpSeconds`. Self-defence is not this rule: a mob already fighting the bot or its group is answered by the attackers
// loop of FindTargetForGrinding before any of this is asked.
//
// Pure (no core types): forever/tools/test_pool_share_mobs_policy.cpp checks every decision; the host (forever/src/host/
// TbHostShareMobs.cpp) rebuilds the real-player table once a second from the world thread and fills the facts from the core.
// The mob rule lives here so it can be read and tested on its own; the host only supplies distance-independent facts
// (the player row, the mob's map/position/entry, and whether the mob's loot has a quest drop for that player).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace world
{

// TortoiseBots.World.PoolShareMobs.*: switch, the two radii in yards, the workers one quest spot feeds, and how long a pool bot
// past the cap leaves the objective alone. The defaults are the spec's; the switch stays OFF until the live rows prove it.
struct ShareMobsConfig
{
    bool enabled = false;
    float nearYd = 30.0f;
    float farYd = 60.0f;
    std::uint32_t questSpotCap = 3;
    std::uint32_t giveUpSeconds = 600;
};

constexpr float ShareMobsNearMinYd = 5.0f;
constexpr float ShareMobsNearMaxYd = 100.0f;
constexpr float ShareMobsFarMaxYd = 150.0f;
constexpr std::uint32_t ShareMobsCapMin = 1;
constexpr std::uint32_t ShareMobsCapMax = 10;
constexpr std::uint32_t ShareMobsGiveUpMinSeconds = 60;
constexpr std::uint32_t ShareMobsGiveUpMaxSeconds = 3600;

// The named bounds of the once-a-second pass. A player counts as working a camp only after this much continuous fighting
// (or fighting within the grace after it, so a drink between pulls is still work): a player who runs through is not working.
constexpr std::uint32_t ShareMobsWorkMinMs = 3000;
constexpr std::uint32_t ShareMobsWorkGraceMs = 10000;
// A bot that stepped aside once is not made to step aside again before this, however many players cross its camp.
constexpr std::uint32_t ShareMobsYieldCooldownMs = 30000;
// Where a fresh fight counts as the camp's work: the player stays within this many yards (or NearYd when that is tighter) of the
// spot where the clock started until the minimum is reached. A fight that moves faster than a few yards a second - a mob
// dragged along a road, a mounted pull - leaves it within seconds and never reaches the minimum, so it is not work on any camp
// it passes. Once the minimum is reached the fight may range over NearYd (a kite, a chase inside the camp).
constexpr float ShareMobsWorkAnchorYd = 15.0f;
// A fresh Grind pick's spot drop looks at this many spawn points at most; the rest of the list is kept (a held target is still
// expired by the tick if its player is working it).
constexpr std::uint32_t ShareMobsDropPointsPerPick = 1024;
// Edge of one spatial-index cell; the row lookup walks the cells the query ring touches only.
constexpr std::uint32_t ShareMobsCellYd = 100;
// What one tick visits: pool bots asked about their held target, players whose row is rebuilt, and the "is there another
// spot" probes. The rest of each list is carried to the next tick by the rotating cursors.
constexpr std::uint32_t ShareMobsBotsPerTick = 64;
constexpr std::uint32_t ShareMobsPlayersPerTick = 512;
constexpr std::uint32_t ShareMobsYieldProbesPerTick = 4;
// Spawn points looked at when asking whether a Grind destination has a spot outside every working player's ring.
constexpr std::uint32_t ShareMobsAltPointsPerProbe = 256;

// The config the host runs with: every key clamped to its range. The far ring can never be tighter than the near one (a config
// that asks for that reads as far = near), and the near radius is clamped first so that bound holds.
inline ShareMobsConfig ClampShareMobsConfig(ShareMobsConfig config)
{
    config.nearYd = std::clamp(config.nearYd, ShareMobsNearMinYd, ShareMobsNearMaxYd);
    config.farYd = std::clamp(config.farYd, config.nearYd, ShareMobsFarMaxYd);
    config.questSpotCap = std::clamp(config.questSpotCap, ShareMobsCapMin, ShareMobsCapMax);
    config.giveUpSeconds = std::clamp(config.giveUpSeconds, ShareMobsGiveUpMinSeconds, ShareMobsGiveUpMaxSeconds);
    return config;
}

// What the host knows about one bot when it asks whether #24 applies to it at all. Every field is one host fact:
// `poolBot`/`freeBot`/`owned` are BotMgr's own flags (`Login(..., pool=true)`, `.tb free`, `.bot add`), `hasRealPlayerMaster` is
// PlayerbotAI::HasRealPlayerMaster, `openGuildOrder` is tbhost::guild_orders::HasOpenOrder, `groupHasRealPlayer` is a party
// member with a network transport, and `mapInstanceable` is Map::Instanceable (dungeons, raids, battlegrounds and arenas never).
struct BotFacts
{
    bool switchOn = false;
    bool poolBot = false;
    bool freeBot = false;
    bool owned = false;
    bool hasRealPlayerMaster = false;
    bool openGuildOrder = false;
    bool groupHasRealPlayer = false;
    bool mapInstanceable = false;
};

// The one gate every part of #24 asks before it looks at a player or a mob. A bot-only quest group (TickQuestGroups) is not a
// real player, so a pool bot in one still applies.
constexpr bool ShareMobsApplies(BotFacts const& facts)
{
    return facts.switchOn && facts.poolBot && facts.freeBot && !facts.owned && !facts.hasRealPlayerMaster &&
        !facts.openGuildOrder && !facts.groupHasRealPlayer && !facts.mapInstanceable;
}

// The one place the work evidence is decided. Sampled for one player with where he is and whether he is fighting; the answer
// is how long he has been fighting at this camp, 0 when he is not working it. A fight starts the clock and anchors it at the
// spot. Blows within ShareMobsWorkGraceMs of the last one keep it going, so the answer stays up through the grace (a drink
// between pulls, and a walk to the next mob while he drinks: out of combat nothing is measured but the grace); a longer gap or
// another map or instance ends it. The first blow after a gap moves the anchor to where he now stands and keeps the time when
// he is within NearYd of the old anchor (a camp spread over a few dozen yards is one camp); farther off it is another camp and
// the clock starts over there. While he keeps fighting, the fight must stay near its anchor: within ShareMobsWorkAnchorYd
// (NearYd when that is tighter) until the minimum is reached, then within NearYd (so a kite inside the camp keeps the work);
// a mob dragged along a road or a mounted pull leaves that ring within seconds and starts over each time, so it never counts on
// the camps it passes. The grace itself is never counted as fighting: a scuffle of one second followed by standing around
// stays under the minimum.
class WorkClock
{
public:
    std::uint32_t Sample(std::uint64_t nowMs, bool inCombat, std::uint32_t mapId, std::uint32_t instanceId, float x, float y,
        float z, float nearYd)
    {
        bool const wasInCombat = _wasInCombat;
        _wasInCombat = inCombat;
        if (_started && (nowMs - _lastCombatMs > ShareMobsWorkGraceMs || mapId != _mapId || instanceId != _instanceId))
            _started = false;
        if (inCombat && _started)
        {
            float const dx = x - _x;
            float const dy = y - _y;
            float const dz = z - _z;
            float const distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!wasInCombat)
            {
                // The first blow after a gap: the same camp when it is near the one he was working, else a new one.
                if (distance > nearYd)
                    _started = false;
                else
                {
                    _x = x;
                    _y = y;
                    _z = z;
                }
            }
            else
            {
                bool const established = _lastCombatMs - _sinceMs >= ShareMobsWorkMinMs;
                float const radius = established ? nearYd : std::min(nearYd, ShareMobsWorkAnchorYd);
                if (distance > radius)
                    _started = false;
            }
        }
        if (inCombat)
        {
            if (!_started)
            {
                _started = true;
                _sinceMs = nowMs;
                _mapId = mapId;
                _instanceId = instanceId;
                _x = x;
                _y = y;
                _z = z;
            }
            _lastCombatMs = nowMs;
        }
        if (!_started)
            return 0;
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(_lastCombatMs - _sinceMs, 0xffffffffu));
    }

private:
    bool _started = false;
    bool _wasInCombat = false;
    std::uint64_t _sinceMs = 0;
    std::uint64_t _lastCombatMs = 0;
    std::uint32_t _mapId = 0;
    std::uint32_t _instanceId = 0;
    float _x = 0.0f;
    float _y = 0.0f;
    float _z = 0.0f;
};

// One real player of the table: the position and instance the mob rule measures from, the party (a bot of his own party is
// never told to step aside from him), and what his open quests still need - the creature entries of his incomplete MONSTER
// objectives and the item ids of his incomplete ITEM objectives, both sorted and unique for a binary search.
struct PlayerRow
{
    std::uint64_t guid = 0;      // the player's guid low (ObjectGuid::GetCounter): identity, and the cap's tie-break
    std::uint32_t mapId = 0;
    std::uint32_t instanceId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    std::uint64_t groupGuid = 0; // group guid low, 0 = not in a party
    bool inCombat = false;       // fighting something right now (informational: the work clock below decides)
    std::uint32_t workMs = 0;    // WorkClock::Sample: the length of the fight at this spot, 0 once it is over or has moved on
    std::vector<std::uint32_t> monsterEntries;
    std::vector<std::uint32_t> itemIds;

    bool needsMonster(std::uint32_t entry) const
    {
        return std::binary_search(monsterEntries.begin(), monsterEntries.end(), entry);
    }

    bool needsItem(std::uint32_t itemId) const
    {
        return std::binary_search(itemIds.begin(), itemIds.end(), itemId);
    }

    // A player standing near is not a player working: only fighting at this spot for the named minimum counts, and the clock
    // (WorkClock) keeps it alive through the grace after a fight, so a drink between pulls is still work. A player who crossed
    // the camp in a fight is under the minimum and is not working it either.
    bool workingCamp() const { return workMs >= ShareMobsWorkMinMs; }
};

// What one of the player's quest objectives asks the world for: a kill (`Monster`), a dropped item (`Item`), or something
// neither a fight nor a loot roll can serve.
enum class QuestNeedKind : std::uint8_t
{
    None = 0,
    Monster = 1,
    Item = 2,
};

// One objective of one open quest into the row's lists. Only an incomplete objective that a kill or a drop can serve is kept:
// a finished objective keeps nothing - bots would otherwise step aside for a quest the player already handed in. `amount` and
// `objectId` are the objective's own fields (a zero of either asks for nothing). The caller sorts the lists once it is done;
// duplicates are allowed here and removed there.
inline void AddQuestObjective(PlayerRow& row, QuestNeedKind kind, std::uint32_t objectId, std::int32_t amount, bool complete)
{
    if (kind == QuestNeedKind::None || complete || amount <= 0 || objectId == 0)
        return;
    if (kind == QuestNeedKind::Monster)
        row.monsterEntries.push_back(objectId);
    else
        row.itemIds.push_back(objectId);
}

// A candidate mob as the rule sees it. `entry` is the creature entry (`Creature::GetEntry`), the key of the player's MONSTER list.
// `taggedBy` is the guid low of the player who has the mob tagged (`Unit::GetLootRecipient`), 0 when nobody does.
struct MobPoint
{
    std::uint32_t mapId = 0;
    std::uint32_t instanceId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    std::uint32_t entry = 0;
    std::uint64_t taggedBy = 0;
};

enum class MobVerdict : std::uint8_t
{
    None,           // the bot may start this fight
    NearPlayer,     // within NearYd of a real player it is not grouped with: any mob, any faction
    QuestNearPlayer, // within FarYd of such a player whose open quests need its kill or its quest drop
};

inline float ShareMobsDistanceYd(PlayerRow const& player, MobPoint const& mob)
{
    float const dx = mob.x - player.x;
    float const dy = mob.y - player.y;
    float const dz = mob.z - player.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// One candidate mob against one real player. `lootNeeded` is the core's answer to "does this mob's loot hold a quest drop for
// that player" (LootTemplate::HasQuestDropForPlayer), asked by the host only inside the far ring and memoised per row per
// sweep. A mob inside the near ring is skipped when the player has it tagged, is working the camp (PlayerRow::workingCamp),
// or holds the quest it serves - proximity alone is not work; between the two rings only a mob the player's open quests name
// (or whose loot they need) is. A same-party real player never makes the bot step aside, and another map or instance is a
// different world.
inline MobVerdict JudgeMob(ShareMobsConfig const& config, PlayerRow const& player, std::uint64_t botGroupGuid,
    MobPoint const& mob, bool lootNeeded)
{
    if (!config.enabled)
        return MobVerdict::None;
    if (player.mapId != mob.mapId || player.instanceId != mob.instanceId)
        return MobVerdict::None;
    if (player.groupGuid != 0 && player.groupGuid == botGroupGuid)
        return MobVerdict::None;

    float const distance = ShareMobsDistanceYd(player, mob);
    bool const questNeed = player.needsMonster(mob.entry) || lootNeeded;
    if (distance > config.farYd)
        return MobVerdict::None;
    if (distance <= config.nearYd)
    {
        // Standing next to the mob is not work: the player must have it tagged, be fighting here for the minimum time, or
        // hold the quest it serves. A player who merely runs through is none of those and moves the bot nowhere.
        if (mob.taggedBy == player.guid || player.workingCamp() || questNeed)
            return MobVerdict::NearPlayer;
        return MobVerdict::None;
    }
    return questNeed ? MobVerdict::QuestNearPlayer : MobVerdict::None;
}

// Is this Grind point a spot this real player is working? `radiusYd` is the caller's ring: a fresh Grind pick asks the far
// one (a spot the player works from 60 yd away is not picked), a held target is only expired inside the near one (a bot that
// is already working a wide camp does not walk away because the player crossed its edge). Only a player who is working the
// camp counts: standing there, riding through, or a scuffle shorter than ShareMobsWorkMinMs is not work.
inline bool SpotWorked(ShareMobsConfig const& config, PlayerRow const& player, std::uint32_t mapId,
    std::uint32_t instanceId, float x, float y, float z, float radiusYd)
{
    if (!config.enabled || !player.workingCamp())
        return false;
    if (player.mapId != mapId || player.instanceId != instanceId)
        return false;
    float const dx = x - player.x;
    float const dy = y - player.y;
    float const dz = z - player.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) <= radiusYd;
}

// The same question over a row list, for the host's tests and small tables. The host asks SpotWorked for the rows the spatial
// index returned around one point instead.
inline bool SpotWorkedByPlayer(ShareMobsConfig const& config, std::vector<PlayerRow> const& players,
    std::uint32_t mapId, std::uint32_t instanceId, float x, float y, float z, float radiusYd)
{
    for (PlayerRow const& player : players)
        if (SpotWorked(config, player, mapId, instanceId, x, y, z, radiusYd))
            return true;
    return false;
}

// The facts a held-Grind-target expiry needs. `alternative` is the host's answer to "is there another spot of this
// destination outside every working player's ring"; `lastYieldMs` is this bot's previous yield (0 = never).
struct SpotYieldFacts
{
    bool worked = false;
    bool alternative = false;
    std::uint64_t lastYieldMs = 0;
};

// Leave the spot only when a working player has it, there is somewhere else to go, and this bot has not just been moved:
// one yield per ShareMobsYieldCooldownMs, so a player cannot bounce a bot between two camps faster than that. Without an
// alternative the bot stays where it is instead of idling.
inline bool ShouldLeaveGrindSpot(ShareMobsConfig const& config, SpotYieldFacts const& facts, std::uint64_t nowMs)
{
    if (!config.enabled || !facts.worked || !facts.alternative)
        return false;
    return facts.lastYieldMs == 0 || nowMs >= facts.lastYieldMs + ShareMobsYieldCooldownMs;
}

// Each bot's last step aside, by guid low (0 = never). Leave() is the one place that both asks ShouldLeaveGrindSpot and records
// the stamp that starts the cooldown, so a bot is never moved twice inside ShareMobsYieldCooldownMs; WouldLeave() asks without
// stamping (the host asks it before it pays for the probe of another spot).
class YieldLedger
{
public:
    std::uint64_t Last(std::uint64_t guidLow) const
    {
        auto const found = _last.find(guidLow);
        return found == _last.end() ? 0 : found->second;
    }

    bool WouldLeave(ShareMobsConfig const& config, std::uint64_t guidLow, SpotYieldFacts facts, std::uint64_t nowMs) const
    {
        facts.lastYieldMs = Last(guidLow);
        return ShouldLeaveGrindSpot(config, facts, nowMs);
    }

    bool Leave(ShareMobsConfig const& config, std::uint64_t guidLow, SpotYieldFacts facts, std::uint64_t nowMs)
    {
        if (!WouldLeave(config, guidLow, facts, nowMs))
            return false;
        _last[guidLow] = std::max<std::uint64_t>(nowMs, 1);
        return true;
    }

    void Forget(std::uint64_t guidLow) { _last.erase(guidLow); }
    void Clear() { _last.clear(); }
    std::size_t Size() const { return _last.size(); }

private:
    std::unordered_map<std::uint64_t, std::uint64_t> _last;
};

// Who is working a quest objective site. The rank is the spec's precedence: a real player with that objective still open, a
// companion (a bot with a real master, or an owner's alt), then a pool bot. Ties are broken by guid, so the order is the same
// on every pass and in every process - no shared counter.
enum class WorkerRank : std::uint8_t
{
    RealPlayer = 0,
    Companion = 1,
    PoolBot = 2,
};

struct Worker
{
    WorkerRank rank = WorkerRank::PoolBot;
    std::uint64_t guid = 0;   // guid low, the tie-break inside a rank
};

inline void SortWorkers(std::vector<Worker>& workers)
{
    std::stable_sort(workers.begin(), workers.end(), [](Worker const& first, Worker const& second)
    {
        if (first.rank != second.rank)
            return static_cast<std::uint8_t>(first.rank) < static_cast<std::uint8_t>(second.rank);
        return first.guid < second.guid;
    });
}

// How many real players / companions / pool bots are in front of `selfGuid` at this site. The caller expires the target and
// books the objective when this answers true, and passes the same `cap` the host runs with.
inline bool PastQuestSpotCap(std::vector<Worker> workers, std::uint32_t cap, std::uint64_t selfGuid)
{
    SortWorkers(workers);
    for (std::size_t index = 0; index < workers.size(); ++index)
        if (workers[index].guid == selfGuid)
            return index >= cap;
    return false;
}

struct GiveUpEntry
{
    std::uint32_t questId = 0;
    std::uint32_t objectiveId = 0;   // QuestObjective::ID (the core's global objective row id)
    std::uint64_t untilMs = 0;
};

// One bot's given-up objectives: while a (quest, objective) is booked, QuestObjectiveTravelDestination::IsActive answers false
// for it, so the bot picks something else. A second booking of the same pair restarts the time; the book is dropped at logout.
class GiveUpBook
{
public:
    void GiveUp(std::uint32_t questId, std::uint32_t objectiveId, std::uint64_t nowMs, std::uint32_t seconds)
    {
        std::uint64_t const until = nowMs + static_cast<std::uint64_t>(seconds) * 1000u;
        for (GiveUpEntry& entry : _entries)
        {
            if (entry.questId == questId && entry.objectiveId == objectiveId)
            {
                entry.untilMs = until;
                return;
            }
        }
        _entries.push_back(GiveUpEntry{ questId, objectiveId, until });
    }

    bool IsGivenUp(std::uint32_t questId, std::uint32_t objectiveId, std::uint64_t nowMs) const
    {
        for (GiveUpEntry const& entry : _entries)
            if (entry.questId == questId && entry.objectiveId == objectiveId)
                return nowMs < entry.untilMs;
        return false;
    }

    void Clear() { _entries.clear(); }
    std::size_t Size() const { return _entries.size(); }

private:
    std::vector<GiveUpEntry> _entries;
};

// One tick's slice of a list: `count` items starting at `begin`, the cursor to start from next tick, and whether this slice
// reached the end (the next slice starts the next pass). The host walks bots and player samples with it so one tick never
// touches the whole list; the rest is carried to the next tick. A list that fits in one tick still finishes in one tick.
struct SweepWindow
{
    std::size_t begin = 0;
    std::size_t count = 0;
    std::size_t next = 0;
    bool passEnds = true;
};

inline SweepWindow NextSweep(std::size_t cursor, std::size_t size, std::uint32_t perTick)
{
    SweepWindow window;
    if (!size || !perTick)
        return window;
    window.begin = cursor % size;
    window.count = std::min<std::size_t>(perTick, size - window.begin);
    window.next = (window.begin + window.count) % size;
    window.passEnds = window.begin + window.count >= size;
    return window;
}

// A row of the spatial index: the caller's id (the host's guid low) and the position it was added at, so a query filters the
// exact distance of what it finds in the ring of cells.
struct CellEntry
{
    std::uint32_t row = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// Real players (and, for the quest-spot cap, the bots ranked against them) bucketed by map, instance and ShareMobsCellYd
// square. A query walks only the cells its ring touches and returns their ids plus how many entries it looked at, so the per
// bot cost is bounded by the players near the point, never by how many are online. The host fills and updates it one sampled
// player at a time on the world thread; no lock is taken.
class PlayerCellIndex
{
public:
    void Clear()
    {
        _cells.clear();
        _size = 0;
    }

    void Add(std::uint32_t mapId, std::uint32_t instanceId, float x, float y, float z, std::uint32_t row)
    {
        _cells[MapKey(mapId, instanceId)][CellKey(x, y)].push_back(CellEntry{ row, x, y, z });
        ++_size;
    }

    void Remove(std::uint32_t mapId, std::uint32_t instanceId, float x, float y, std::uint32_t row)
    {
        auto mapIt = _cells.find(MapKey(mapId, instanceId));
        if (mapIt == _cells.end())
            return;
        auto cellIt = mapIt->second.find(CellKey(x, y));
        if (cellIt == mapIt->second.end())
            return;
        std::vector<CellEntry>& entries = cellIt->second;
        for (auto it = entries.begin(); it != entries.end(); ++it)
        {
            if (it->row == row)
            {
                entries.erase(it);
                --_size;
                return;
            }
        }
    }

    // The ids within `radiusYd` of the point on the same map and instance; returns how many bucket entries were examined.
    std::size_t Collect(std::uint32_t mapId, std::uint32_t instanceId, float x, float y, float z, float radiusYd,
        std::vector<std::uint32_t>& out) const
    {
        out.clear();
        std::size_t examined = 0;
        auto mapIt = _cells.find(MapKey(mapId, instanceId));
        if (mapIt == _cells.end() || radiusYd < 0.0f)
            return examined;
        std::int32_t const ring = static_cast<std::int32_t>(std::ceil(radiusYd / float(ShareMobsCellYd)));
        std::int32_t const cellX = CellCoord(x);
        std::int32_t const cellY = CellCoord(y);
        float const radiusSq = radiusYd * radiusYd;
        for (std::int32_t dx = -ring; dx <= ring; ++dx)
            for (std::int32_t dy = -ring; dy <= ring; ++dy)
            {
                auto cellIt = mapIt->second.find({ cellX + dx, cellY + dy });
                if (cellIt == mapIt->second.end())
                    continue;
                for (CellEntry const& entry : cellIt->second)
                {
                    ++examined;
                    float const ex = entry.x - x;
                    float const ey = entry.y - y;
                    float const ez = entry.z - z;
                    if (ex * ex + ey * ey + ez * ez <= radiusSq)
                        out.push_back(entry.row);
                }
            }
        return examined;
    }

    std::size_t Size() const { return _size; }

private:
    static std::uint64_t MapKey(std::uint32_t mapId, std::uint32_t instanceId)
    {
        return (std::uint64_t(instanceId) << 32) | mapId;
    }

    static std::int32_t CellCoord(float value)
    {
        return static_cast<std::int32_t>(std::floor(value / float(ShareMobsCellYd)));
    }

    static std::pair<std::int32_t, std::int32_t> CellKey(float x, float y)
    {
        return { CellCoord(x), CellCoord(y) };
    }

    std::map<std::uint64_t, std::map<std::pair<std::int32_t, std::int32_t>, std::vector<CellEntry>>> _cells;
    std::size_t _size = 0;
};

} // namespace world
} // namespace TortoiseBots
