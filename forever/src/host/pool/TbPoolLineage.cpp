// Pool lineages on ForeverCore, see host/pool/TbPoolLineage.h and runtime/LineagePolicy.h. World thread only.
//
// One pass a minute (the first one on the first tick): every pool character's level comes from the world while it is in it
// and from the character cache otherwise (the scheduler's own two sources), so the bands below the cap are the pool's whole
// stock, not only the bots online. Nothing here reads a character table: the registry rows are in memory and the cache is a
// hash lookup.
#include "host/TbCoreGlue.h"
#include "host/pool/TbPoolLineage.h"

#include <algorithm>
#include <ctime>
#include <string>
#include <vector>

#ifdef TORTOISEBOTS_SLICE1

#include "host/pool/TbPoolCreate.h"
#include "runtime/ClaimLifecycle.h"
#include "host/pool/TbPoolLineageStore.h"
#include "host/pool/TbPoolRegistry.h"
#include "host/pool/TbPoolScheduler.h"
#include "TbBotMgr.h"

#include "ai/playerbot/policy/world/PoolCompositionPolicy.h"
#include "ai/playerbot/policy/world/PoolSchedulePolicy.h"
#include "runtime/LineagePolicy.h"

// The engine config's names (and the `sLog` proxy) come from the legacy prelude; the core headers are read before the shim.

#include "host/TbCharStore.h"
#include "host/TbHostGuild.h"

#include "CharacterCache.h"
#include "DatabaseEnv.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "Random.h"
#include "StringFormat.h"
#include "World.h"
#include "playerbot/PlayerbotAIConfig.h"

// The prelude's sLog is its printf proxy, which TC_LOG_*'s `Log* logInstance = sLog;` cannot take; put the core's
// logger back for this file's own lines.
#undef sLog
#define sLog Log::instance()

namespace TortoiseBots
{
namespace pool
{
namespace lineage
{
namespace
{

constexpr std::uint32_t kPassMs = 60000;
// An attempt that produced no row (a refused name, a core refusal, the queue that never landed) waits this long before it
// tries again: a broken realm must not log a creation job a minute.
constexpr std::int64_t kRetryAfterFailedMs = 600000;

struct State
{
    std::uint32_t elapsedMs = kPassMs;      // the first pass runs on the first tick
    std::uint32_t passes = 0;               // the character database's size is read on every tenth pass (ten minutes)
    std::uint64_t characterDbBytes = 0;
    bool configTried = false;
    std::int64_t lastAttemptAt = 0;         // the last StartLineage that was accepted
    bool ceilingLogged = false;
    std::string refusalLogged;              // the last creation refusal, said once
    Health health;
};

State& Get()
{
    static State state;
    return state;
}

int64_t UnixNow()
{
    return std::int64_t(std::time(nullptr));
}

ObjectGuid PlayerGuid(std::uint32_t low)
{
    return ObjectGuid::Create<HighGuid::Player>(low);
}

// One pool character as the pass sees it: the registry's identity and the ladder's level, the world's answer while the bot
// is in it and the character cache's otherwise.
struct PoolBot
{
    std::uint32_t guid = 0;
    std::uint8_t race = 0;
    std::uint8_t klass = 0;
    std::uint32_t level = 1;
    bool online = false;
    bool bound = false;             // took a master: out of the pool's count, never a lineage parent
    std::int64_t lastLogout = 0;
    std::int64_t created = 0;
};

std::uint32_t LevelOf(ObjectGuid const& guid)
{
    if (BotMgr::Instance().IsPoolBot(guid))
        if (Player* player = BotMgr::Instance().FindBot(guid))
            return player->GetLevel();
    return sCharacterCache->GetCharacterLevelByGuid(guid);
}

std::vector<PoolBot> SnapshotBots(std::uint32_t maxLevel)
{
    std::vector<PoolBot> bots;
    std::vector<Character> const& characters = Characters();
    bots.reserve(characters.size());
    for (Character const& character : characters)
    {
        if (!character.guid)
            continue;
        ObjectGuid const guid = PlayerGuid(std::uint32_t(character.guid));
        PoolBot bot;
        bot.guid = std::uint32_t(character.guid);
        bot.race = character.race;
        bot.klass = character.klass;
        bot.level = std::max<std::uint32_t>(1, LevelOf(guid));
        bot.online = BotMgr::Instance().IsPoolBot(guid);
        bot.bound = bot.online && !BotMgr::Instance().MasterOf(guid).IsEmpty();
        bot.lastLogout = character.lastLogout;
        bot.created = character.created;
        bots.push_back(bot);
        if (bot.level >= maxLevel && store::IsAlt(bot.guid))
            store::NoteLevel(bot.guid, bot.level, maxLevel, UnixNow());
    }
    return bots;
}

void FillHealth(Health& health, PoolScheduler::LadderSettings const& ladder, std::vector<PoolBot> const& bots, int64_t now)
{
    std::uint32_t const bands = world::PoolLadderBandCount(ladder.maxLevel, ladder.bandSize);
    health.on = sPlayerbotAIConfig.randomBotLineage;
    health.perHour = sPlayerbotAIConfig.lineagePerHour;
    health.bands.assign(bands, Band());
    std::uint64_t lowTarget = 0;
    for (std::uint32_t band = 0; band < bands; ++band)
    {
        health.bands[band].name = world::PoolLadderBandName(band, ladder.maxLevel, ladder.bandSize);
        health.bands[band].target = world::PoolLadderBandTarget(band, ladder.targetOnline, ladder.maxLevel, ladder.bandSize,
            ladder.maxLevelSharePct);
        if (band + 1 < bands)
            lowTarget += health.bands[band].target;
    }
    health.total = std::uint32_t(bots.size());
    for (PoolBot const& bot : bots)
    {
        std::uint32_t const band = world::PoolLadderBandOf(bot.level, ladder.maxLevel, ladder.bandSize);
        ++health.bands[band].pool;
        if (bot.online && !bot.bound)
            ++health.bands[band].online;
        if (bot.level < ladder.maxLevel)
        {
            ++health.lowPool;
            continue;
        }
        ++health.sixty;
        if (!bot.online)
        {
            std::int64_t const since = bot.lastLogout ? bot.lastLogout : bot.created;
            if (since > 0 && now > since)
                health.oldestSixtyUnseenSec = std::max(health.oldestSixtyUnseenSec, now - since);
        }
    }
    health.lowWanted = LineageLowBandWanted(std::uint32_t(lowTarget), sPlayerbotAIConfig.lineageLowBandReserve);
    // The lineages never grow the pool past its hard cap either: the lower of LineagePoolCeiling times the online target
    // and TortoiseBots.Pool.MaxCharacters is the ceiling the roll and the panel use.
    std::uint64_t const wanted = LineagePoolCeiling(ladder.targetOnline, sPlayerbotAIConfig.lineagePoolCeiling);
    health.ceiling = std::min<std::uint64_t>(wanted, MaxCharacters());
    health.ceilingReached = health.on && health.total >= health.ceiling;
    // A level 60's turn through the ladder: every 60 in the pool times the average session, over the slots the cap's band
    // gets (TB's estimate, with this pool's session lengths instead of MaxRandomBotInWorldTime).
    std::uint32_t const sixtySlots = health.bands.empty() ? 0 : health.bands.back().target;
    if (sixtySlots)
    {
        std::int64_t const sessionSec = std::max<std::int64_t>(0, (ladder.sessionMinMs + ladder.sessionMaxMs) / 2000);
        health.sixtyCycleSec = std::int64_t(health.sixty) * sessionSec / sixtySlots;
    }
    store::Totals const totals = store::Count(now);
    health.alts = totals.alts;
    health.alts24h = totals.last24h;
    health.altsAlliance = totals.alliance;
    health.altsHorde = totals.horde;
    health.valid = true;
}

// The class the line does not have yet: the founder's own class plus every alt's class are taken.
std::uint32_t TakenClasses(std::uint32_t founderGuid, std::vector<PoolBot> const& bots)
{
    std::uint32_t taken = store::AltClassMask(founderGuid);
    std::uint8_t founderClass = 0;
    for (PoolBot const& bot : bots)
        if (bot.guid == founderGuid)
        {
            founderClass = bot.klass;
            break;
        }
    if (!founderClass)
    {
        std::string name;
        sCharacterCache->GetCharacterNameAndClassByGUID(PlayerGuid(founderGuid), name, founderClass);
    }
    if (founderClass)
        taken |= 1u << (founderClass - 1);
    return taken;
}

// The level 60 whose line is smallest rolls one alt. False = nothing to do (no eligible 60, no class left, a refused job).
bool Roll(int64_t now, PoolScheduler::LadderSettings const& ladder, std::vector<PoolBot> const& bots)
{
    std::vector<LineageParentOption> options;
    for (PoolBot const& bot : bots)
    {
        if (bot.level < ladder.maxLevel || bot.bound || ClaimLifecycle::Instance().IsClaimed(bot.guid))
            continue;
        options.push_back({ bot.guid, store::LineageSize(store::FounderOf(bot.guid)) });
    }
    std::uint32_t const parentGuid = PickLineageParent(options, urand(0, 0x7FFFFFFF));
    if (!parentGuid)
        return false;
    auto const parent = std::find_if(bots.begin(), bots.end(), [&](PoolBot const& bot) { return bot.guid == parentGuid; });
    if (parent == bots.end())
        return false;

    std::uint32_t const founderGuid = store::FounderOf(parentGuid);
    std::uint32_t const taken = TakenClasses(founderGuid, bots);
    std::uint8_t const faction = world::IsAllianceRace(parent->race) ? 0 : 1;
    std::vector<std::uint8_t> classes;
    std::uint16_t const mask = world::CensusFactionClassMask(faction);
    for (std::uint8_t klass = 1; klass <= 11; ++klass)
        if (mask & (1u << klass))
            classes.push_back(klass);
    std::uint8_t const klass = PickLineageClass(taken, classes, urand(0, 0x7FFFFFFF));
    if (!klass)
        return false;

    LineageCreate request;
    request.parentGuid = parentGuid;
    request.founderGuid = founderGuid;
    request.faction = faction;
    request.klass = klass;
    CreateStart const start = StartLineage(request);
    State& s = Get();
    if (!start.started)
    {
        // One line per distinct reason: the gate rolls again next minute and the attempt's backoff below keeps a broken
        // realm from writing a line a minute.
        if (s.refusalLogged != start.message)
        {
            s.refusalLogged = start.message;
            TC_LOG_INFO("tortoisebots", "TortoiseBots: lineage: no alt this pass: {}", start.message);
        }
        return false;
    }
    s.refusalLogged.clear();
    s.lastAttemptAt = now;
    std::string parentName;
    if (!sCharacterCache->GetCharacterNameByGuid(PlayerGuid(parentGuid), parentName))
        parentName = std::to_string(parentGuid);
    TC_LOG_INFO("tortoisebots", "TortoiseBots: lineage: {} (level {}, line of #{} with {} character(s)) rolls a level 1 class {} alt",
        parentName, parent->level, founderGuid, store::LineageSize(founderGuid), unsigned(klass));
    return true;
}

// The alts recorded since the last pass join their parent's guild, when that guild is a bot guild (every member a pool
// character) below AiPlayerbot.GuildMaxBotLimit. A real player's guild is never joined unasked.
void JoinPendingGuilds()
{
    std::vector<store::Alt> pending = store::TakePendingGuildJoins();
    if (!sPlayerbotAIConfig.lineageJoinParentGuild)
        return;
    for (store::Alt const& alt : pending)
    {
        ObjectGuid const parentGuid = PlayerGuid(alt.parentGuid);
        std::uint64_t guildId = 0;
        if (Player* parent = ObjectAccessor::FindConnectedPlayer(parentGuid))
            guildId = parent->GetGuildId();
        else
            guildId = sCharacterCache->GetCharacterGuildIdByGuid(parentGuid);
        if (!guildId)
            continue;
        Guild* guild = sGuildMgr->GetGuildById(guildId);
        if (!guild || guild->GetMembersCount() >= sPlayerbotAIConfig.guildMaxBotLimit)
            continue;
        bool botGuild = true;
        for (auto const& [memberGuid, member] : guild->GetMembers())
        {
            (void)member;
            if (!tbhost::guild::IsPoolCharacter(memberGuid))
            {
                botGuild = false;
                break;
            }
        }
        if (!botGuild)
            continue;
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        if (!guild->AddMember(trans, PlayerGuid(alt.guid)))
        {
            TC_LOG_WARN("tortoisebots", "TortoiseBots: lineage alt {} could not join its parent's guild #{}", alt.name, guildId);
            continue;
        }
        CharacterDatabase.CommitTransaction(trans);
        TC_LOG_INFO("tortoisebots", "TortoiseBots: lineage alt {} joined its parent's guild #{}", alt.name, guildId);
    }
}

} // namespace

void Load()
{
    store::Load();
    if (!store::Ready())
        return;
    store::Totals const totals = store::Count(UnixNow());
    TC_LOG_INFO("tortoisebots", "TortoiseBots: pool lineages: {} alt(s) in {}", totals.alts, store::kTableName);
}

void Update(std::uint32_t diff)
{
    if (!BotMgr::Instance().Enabled())
        return;
    State& s = Get();
    s.elapsedMs += diff;
    if (s.elapsedMs < kPassMs)
        return;
    s.elapsedMs = 0;

    if (!engine::ConfigReady())
    {
        if (!s.configTried)
        {
            s.configTried = true;
            (void)engine::EnsureConfig();
        }
        if (!engine::ConfigReady())
            return;
    }
    if (!Enabled())
    {
        s.health = Health();
        return;
    }

    PoolScheduler::LadderSettings const ladder = PoolScheduler::LadderConfig();
    int64_t const now = UnixNow();
    // The characters database's size, every tenth pass (ten minutes): one information_schema read, TB's cadence.
    if (s.passes++ % 10 == 0)
        (void)TbCharStore::DatabaseBytes(s.characterDbBytes);
    std::vector<PoolBot> const bots = SnapshotBots(ladder.maxLevel);
    Health health;
    FillHealth(health, ladder, bots, now);
    health.characterDbBytes = s.characterDbBytes;
    s.health = health;

    JoinPendingGuilds();

    if (!health.on || !ladder.targetOnline || sWorld->IsShuttingDown())
        return;
    LineageRollGate const gate = CheckLineageRoll(health.lowPool, health.lowWanted, health.total, health.ceiling, now,
        store::LastCreatedAt(), sPlayerbotAIConfig.lineagePerHour);
    if (gate == LineageRollGate::Ceiling)
    {
        if (!s.ceilingLogged)
            TC_LOG_ERROR("tortoisebots", "TortoiseBots: lineages stopped: the pool holds {} characters, its ceiling is {} "
                "(AiPlayerbot.LineagePoolCeiling times the online target, or TortoiseBots.Pool.MaxCharacters). No character is deleted.", health.total, health.ceiling);
        s.ceilingLogged = true;
        return;
    }
    s.ceilingLogged = false;
    if (gate != LineageRollGate::Roll)
        return;
    // An attempt that left no row behind (a creation that failed) waits: the store's last row is the rate limiter only
    // once something was actually created.
    if (s.lastAttemptAt && store::LastCreatedAt() < s.lastAttemptAt && now - s.lastAttemptAt < kRetryAfterFailedMs)
        return;
    Roll(now, ladder, bots);
}

Health Snapshot()
{
    return Get().health;
}

std::string StatusLine()
{
    Health const health = Snapshot();
    if (!health.valid)
        return "lineages: no pass yet (the pool is off, or its first minute has not passed)";
    if (!health.on)
        return "lineages off (AiPlayerbot.RandomBotLineage = 0)";
    return Trinity::StringFormat("lineages on: {} alt(s) ({} in 24 h, {} alliance / {} horde), below the cap {} of {} wanted, pool {} of ceiling {}, {} per hour",
        health.alts, health.alts24h, health.altsAlliance, health.altsHorde, health.lowPool, health.lowWanted, health.total,
        health.ceiling, health.perHour);
}

} // namespace lineage
} // namespace pool
} // namespace TortoiseBots

#else

namespace TortoiseBots
{
namespace pool
{
namespace lineage
{

void Load() {}

void Update(std::uint32_t /*diff*/) {}

Health Snapshot()
{
    return Health();
}

std::string StatusLine()
{
    return "lineages: the bot engine is not built in (TORTOISEBOTS_SLICE1 is off)";
}

} // namespace lineage
} // namespace pool
} // namespace TortoiseBots

#endif
