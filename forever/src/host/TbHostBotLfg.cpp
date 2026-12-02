// Server-owned bot LFG crews, see host/TbHostBotLfg.h.
//
// The service: the plans are proven dungeon clears (`ai_bot_lfg_plan`, TortoiseBots' own table so a plan
// re-export never clears it), the crew is four free pool bots of one faction in the plan's level band, and the fifth slot
// is held for a player. The pass runs every 5 s; a new crew forms at most once a minute (BotLfg::FormDue) while the
// per-hundred and maximum counts allow it. A player whispers the leader `inv`; the line is claimed by chatin::Resolve
// before the engine inbox, and the leader invites and keeps the group. The role bits are the core group's LFG roles
// (Group::SetLfgRoles, the write LFGMgr::MakeNewGroup makes) and the kit role is `.tb role`'s (h3::SetBotRole).
//
// Nothing here writes sLFGMgr: ForeverCore's dungeon finder cannot list dungeons to the 1.60 client (LFGHandler.cpp
// answers the dungeon list empty), so the queue and the crews are the module's own.
#include "host/TbHostBotLfg.h"
#include "host/TbBotLfgPure.h"
#include "host/TbEngineBrain.h"
#include "host/TbOrdersApi.h"

#include "DatabaseEnv.h"
#include "host/TbWorldQueryHelpers.h"

#include "Channel.h"
#include "ChannelMgr.h"
#include "Group.h"
#include "GroupMgr.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "PartyPackets.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "StringFormat.h"
#include "TbBotMgr.h"
#include "World.h"
#include "WorldSession.h"
#include "ai/playerbot/DungeonPlanMgr.h"
#include "playerbot/AiFactory.h"
#include "playerbot/PlayerbotAIConfig.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace botlfg
{
namespace
{
struct Member
{
    ObjectGuid guid;
    std::uint8_t role = 0;
};

struct Crew
{
    std::uint32_t id = 0;
    std::string plan;
    std::uint32_t mapId = 0;
    std::uint8_t team = 0;
    std::uint8_t minLevel = 0;
    std::uint8_t maxLevel = 0;
    ObjectGuid group;
    ObjectGuid leader;
    ObjectGuid player;
    std::uint8_t openRole = 0;
    State state = State::Forming;
    std::uint32_t stateSinceMs = 0;
    std::vector<Member> members;
    std::uint32_t posts = 0;
    std::uint32_t lastPostMs = 0;
    ObjectGuid invitee;
    std::uint32_t inviteAtMs = 0;
    std::map<std::uint64_t, std::uint32_t> repliedAtMs;
    std::map<std::uint64_t, std::uint32_t> hintedAtMs;
    std::map<std::uint64_t, std::uint32_t> invitesSent;
    std::map<std::uint64_t, std::uint32_t> missingSinceMs;
    bool hadPlayer = false;
    bool rolesApplied = false;
};

struct PlanRow
{
    std::string plan;
    std::uint32_t mapId = 0;
    std::uint8_t minLevel = 0;
    std::uint8_t maxLevel = 0;
    std::uint8_t teams = 0;
};

struct FormStamp
{
    std::uint32_t atMs = 0;
    bool formed = false;
};

struct RealPlayer
{
    std::uint8_t team = 0;
    std::uint32_t level = 0;
};

struct Service
{
    bool configured = false;
    bool enabled = false;
    bool chat = true;
    bool onlyWithPlayers = true;
    std::uint32_t fillAfterMs = 600000;
    std::uint32_t per100 = 1;
    std::uint32_t maxGroups = 5;
    std::uint32_t elapsedMs = 0;
    std::uint32_t nowMs = 0;
    std::uint32_t sinceFormMs = kFormIntervalMs;
    std::uint32_t formedCount = 0;
    std::uint32_t nextId = 1;
    bool plansLoaded = false;
    bool plansLogged = false;
    std::vector<PlanRow> plans;
    std::vector<Crew> crews;
    std::map<std::string, FormStamp> lastFormed;
    std::uint32_t channelPostMs[3] = { 0, 0, 0 };
    bool channelPosted[3] = { false, false, false };
    bool logged = false;
    bool loggedOn = false;
    std::uint32_t lastNoPlanLogMs = 0;
};

Service& S()
{
    static Service state;
    return state;
}

void LogLine(std::string const& text)
{
    sLog.outString("%s", ("TortoiseBots: bot LFG: " + text).c_str());
}

void CrewLog(Crew const& crew, std::string const& text)
{
    std::string const team = crew.team == kAlliance ? "alliance" : "horde";
    LogLine("group " + std::to_string(crew.id) + " (" + crew.plan + ", " + team + "): " + text);
}

std::string BotName(ObjectGuid guid)
{
    Player* bot = ObjectAccessor::FindPlayer(guid);
    return bot ? bot->GetName() : guid.ToString();
}

std::uint8_t TeamOf(Player* player)
{
    return player->GetTeam() == ALLIANCE ? kAlliance : kHorde;
}

std::vector<RealPlayer> RealPlayersOnline()
{
    std::vector<RealPlayer> out;
    for (auto const& entry : sWorld->GetAllSessions())
    {
        WorldSession* session = entry.second;
        if (!session || session->IsBot())
            continue;
        Player* player = session->GetPlayer();
        if (!player || !player->IsInWorld())
            continue;
        RealPlayer real;
        real.team = TeamOf(player);
        real.level = player->GetLevel();
        out.push_back(real);
    }
    return out;
}

bool ConfigReady()
{
    return engine::ConfigReady();
}

void LoadConfig()
{
    if (!ConfigReady())
        return;
    Service& s = S();
    s.configured = true;
    s.chat = sPlayerbotAIConfig.botLfgChat;
    s.onlyWithPlayers = sPlayerbotAIConfig.botLfgOnlyWithPlayersOnline;
    s.fillAfterMs = std::clamp<std::uint32_t>(sPlayerbotAIConfig.botLfgFillAfterMinutes, 1, 60) * 60000;
    s.per100 = std::clamp<std::uint32_t>(sPlayerbotAIConfig.botLfgGroupsPer100Bots, 0, 20);
    s.maxGroups = std::clamp<std::uint32_t>(sPlayerbotAIConfig.botLfgMaxGroups, 0, 20);
    s.enabled = sPlayerbotAIConfig.enabled && sPlayerbotAIConfig.botLfgGroups && sPlayerbotAIConfig.dungeonSelfClear;
    // The table may have been applied since the last load: read it again on a config reload.
    s.plansLoaded = false;
    s.plans.clear();
    if (!s.logged || s.loggedOn != s.enabled)
    {
        s.logged = true;
        s.loggedOn = s.enabled;
        if (s.enabled)
            LogLine(Trinity::StringFormat("enabled: {} groups per 100 bots, at most {}, hold {} min, chat {}, only with players {}",
                s.per100, s.maxGroups, sPlayerbotAIConfig.botLfgFillAfterMinutes, s.chat ? 1 : 0, s.onlyWithPlayers ? 1 : 0));
        else if (!sPlayerbotAIConfig.botLfgGroups)
            LogLine("disabled (AiPlayerbot.BotLfgGroups = 0)");
        else if (!sPlayerbotAIConfig.dungeonSelfClear)
            LogLine("disabled (AiPlayerbot.BotLfgGroups = 1 needs AiPlayerbot.DungeonSelfClear = 1)");
        else
            LogLine("disabled (the bot engine is off)");
    }
}

bool EnsureConfigured()
{
    Service& s = S();
    if (s.configured)
        return true;
    if (!engine::Built() || !ConfigReady())
        return false;
    LoadConfig();
    return s.configured;
}

// The proven plans the crews may use. `ai_bot_lfg_plan` is the module's own table (never a plan export's), so the rows
// survive a DELETE and INSERT of `ai_dungeon_plan`; the read is schema-guarded because a server without the migration
// must log one line, not abort on a missing table.
void LoadPlans()
{
    Service& s = S();
    if (s.plansLoaded)
        return;
    if (!ai::GetDungeonPlans().Sealed())
    {
        if (!s.plansLogged)
        {
            s.plansLogged = true;
            LogLine("dungeon plans are not loaded yet; no crew can form");
        }
        return;
    }
    QueryResult rows = WorldQueryCompat("SELECT `plan`, `min_level`, `max_level`, `teams` FROM `ai_bot_lfg_plan` ORDER BY `plan`");
    s.plansLoaded = true;
    if (!rows)
    {
        LogLine("no proven plans read (ai_bot_lfg_plan is missing or empty); no crew forms");
        return;
    }
    do
    {
        Field* fields = rows->Fetch();
        std::string const plan = FieldTextCompat(fields[0]);
        PlanRow row;
        row.plan = plan;
        row.minLevel = static_cast<std::uint8_t>(std::min<std::uint32_t>(fields[1].GetUInt32(), 60));
        row.maxLevel = static_cast<std::uint8_t>(std::min<std::uint32_t>(fields[2].GetUInt32(), 60));
        row.teams = static_cast<std::uint8_t>(std::min<std::uint32_t>(fields[3].GetUInt32(), 3));
        ai::DungeonPlan const* def = ai::GetDungeonPlans().Find(plan);
        if (!row.minLevel || !row.maxLevel || row.minLevel > row.maxLevel || !row.teams || !def)
        {
            LogLine("ai_bot_lfg_plan: plan '" + plan + "' skipped (bad band, no team or not a loaded plan)");
            continue;
        }
        row.mapId = def->map;
        s.plans.push_back(row);
    } while (rows->NextRow());
    LogLine(std::to_string(s.plans.size()) + " proven plan(s) can form a crew");
}

struct Scanned
{
    Player* bot = nullptr;
    std::uint32_t level = 0;
    std::uint8_t team = 0;
    std::uint8_t roles = 0;
};

CandidateFacts FactsOf(Player* bot)
{
    CandidateFacts facts;
    ObjectGuid const guid = bot->GetGUID();
    facts.inWorld = bot->IsInWorld();
    facts.free = BotMgr::Instance().IsFreePoolBot(guid);
    facts.grouped = bot->GetGroup() != nullptr;
    facts.hasMaster = !BotMgr::Instance().MasterOf(guid).IsEmpty();
    facts.hasBrain = BotMgr::Instance().HasBrain(guid);
    facts.inBattleground = bot->InBattleground();
    facts.inBattlegroundQueue = bot->InBattlegroundQueue();
    facts.teleporting = bot->IsBeingTeleported();
    facts.flying = bot->IsInFlight();
    facts.inCombat = bot->IsInCombat();
    facts.alive = bot->IsAlive();
    facts.onInstanceMap = bot->GetMap() && bot->GetMap()->Instanceable();
    facts.level = bot->GetLevel();
    return facts;
}

std::vector<Scanned> ScanCandidates()
{
    std::vector<Scanned> out;
    std::vector<ObjectGuid> guids = BotMgr::Instance().BotGuids();
    std::sort(guids.begin(), guids.end(), [](ObjectGuid const& left, ObjectGuid const& right)
    {
        return left.GetCounter() < right.GetCounter();
    });
    for (ObjectGuid const& guid : guids)
    {
        Player* bot = BotMgr::Instance().FindBot(guid);
        if (!bot || !bot->IsInWorld())
            continue;
        CandidateFacts const facts = FactsOf(bot);
        if (CheckCandidate(facts) != Skip::None)
            continue;
        std::uint8_t const roles = h3::BotNaturalRoles(bot);
        if (!roles)
            continue;
        Scanned scanned;
        scanned.bot = bot;
        scanned.level = facts.level;
        scanned.team = TeamOf(bot);
        scanned.roles = roles;
        out.push_back(scanned);
    }
    return out;
}

struct Pool
{
    std::vector<Candidate> candidates;
    std::vector<Player*> bots;
};

Pool CandidatesFor(std::vector<Scanned> const& scanned, PlanRow const& row, std::uint8_t team)
{
    Pool pool;
    for (Scanned const& bot : scanned)
    {
        if (bot.team != team || !InBand(bot.level, row.minLevel, row.maxLevel))
            continue;
        Candidate candidate;
        candidate.level = bot.level;
        candidate.team = bot.team;
        candidate.roles = bot.roles;
        pool.candidates.push_back(candidate);
        pool.bots.push_back(bot.bot);
    }
    return pool;
}

Group* GroupOf(Crew const& crew)
{
    return crew.group.IsEmpty() ? nullptr : sGroupMgr->GetGroupByGUID(crew.group);
}

bool RealPlayerInGroup(Crew const& crew, ObjectGuid& player)
{
    player = ObjectGuid::Empty;
    Group* group = GroupOf(crew);
    if (!group)
        return false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        if (BotMgr::Instance().IsBot(slot.guid))
            continue;
        player = slot.guid;
        return true;
    }
    return false;
}

bool InviteStillPending(Crew const& crew)
{
    if (crew.invitee.IsEmpty())
        return false;
    Player* invitee = ObjectAccessor::FindPlayer(crew.invitee);
    Group* pending = invitee ? invitee->GetGroupInvite() : nullptr;
    bool const stillInvited = pending && !crew.group.IsEmpty() && pending->GetGUID() == crew.group;
    return InvitePending(true, stillInvited, S().nowMs, crew.inviteAtMs);
}

void RemovePendingInvite(Crew& crew)
{
    if (crew.invitee.IsEmpty())
        return;
    Player* invitee = ObjectAccessor::FindPlayer(crew.invitee);
    if (invitee)
    {
        Group* pending = invitee->GetGroupInvite();
        if (pending && !crew.group.IsEmpty() && pending->GetGUID() == crew.group)
            pending->RemoveInvite(invitee);
    }
    crew.invitee = ObjectGuid::Empty;
    crew.inviteAtMs = 0;
}

void LeaveChannel(Crew const& crew)
{
    Player* leader = ObjectAccessor::FindPlayer(crew.leader);
    if (!leader || !leader->IsInWorld())
        return;
    ChannelMgr* manager = ChannelMgr::ForTeam(leader->GetTeam());
    if (!manager)
        return;
    Channel* channel = manager->GetCustomChannel(kChannel);
    if (channel && channel->HasMember(leader->GetGUID()))
        channel->LeaveChannel(leader, false);
}

void StopAdvertising(Crew& crew)
{
    RemovePendingInvite(crew);
    crew.repliedAtMs.clear();
    crew.hintedAtMs.clear();
    LeaveChannel(crew);
}

void ApplyRoles(Crew& crew)
{
    Group* group = GroupOf(crew);
    if (!group)
        return;
    for (Member const& member : crew.members)
    {
        std::uint8_t const bits = lfgfill::CoreRoleBits(member.role) |
            (member.guid == crew.leader ? lfgfill::CoreRoleLeader : 0);
        group->SetLfgRoles(member.guid, bits);
    }
    ObjectGuid player;
    if (RealPlayerInGroup(crew, player))
        group->SetLfgRoles(player, lfgfill::CoreRoleBits(crew.openRole));
    crew.rolesApplied = true;
}

// Clears the role and returns a bot the crew grouped to its free life. A bot that left the crew's group for another
// one is only stripped of the role we forced; its new party is none of this crew's business.
void ReleaseMember(ObjectGuid guid, ObjectGuid crewGroup, ObjectGuid crewLeader, ObjectGuid crewPlayer)
{
    Player* bot = ObjectAccessor::FindPlayer(guid);
    if (!bot || !bot->IsInWorld())
    {
        std::string how;
        h3::RestoreBotRole(guid, 0, how);
        return;
    }
    Group* group = bot->GetGroup();
    bool const inCrewGroup = group && !crewGroup.IsEmpty() && group->GetGUID() == crewGroup;
    auto const ownedMaster = [&](ObjectGuid master)
    {
        return !master.IsEmpty() && (master == crewLeader || master == crewPlayer);
    };
    if (!inCrewGroup)
    {
        std::string how;
        h3::RestoreBotRole(guid, 0, how);
        if (!group && ownedMaster(BotMgr::Instance().MasterOf(guid)))
        {
            BotMgr::Instance().SetMaster(guid, ObjectGuid::Empty);
            BotMgr::Instance().SetFree(guid, true);
        }
        return;
    }
    std::string code, detail;
    if (!h3::SetBotRole(bot, 0, code, detail))
    {
        std::string how;
        h3::RestoreBotRole(guid, 0, how);
    }
    BotMgr::Instance().Ungroup(guid);
    if (!bot->GetGroup() && ownedMaster(BotMgr::Instance().MasterOf(guid)))
        BotMgr::Instance().SetMaster(guid, ObjectGuid::Empty);
    std::string const refusal = BotMgr::Instance().SetFree(guid, true);
    if (refusal.empty())
        LogLine("released " + bot->GetName() + " (" + std::to_string(guid.GetCounter()) + ")");
    else
        LogLine("left " + bot->GetName() + " where it is (" + refusal + ")");
}

void ReleaseCrew(Crew& crew)
{
    // Followers first: removing the leader first would make the core promote one of them, and the release would then
    // work on the wrong group.
    for (bool leaderPass : { false, true })
    {
        std::vector<ObjectGuid> guids;
        for (Member const& member : crew.members)
            if ((member.guid == crew.leader) == leaderPass)
                guids.push_back(member.guid);
        for (ObjectGuid const& guid : guids)
            ReleaseMember(guid, crew.group, crew.leader, crew.player);
    }
    crew.members.clear();
}

void EndCrew(Crew& crew, EndReason reason)
{
    if (crew.state == State::Ended)
        return;
    StopAdvertising(crew);
    CrewLog(crew, std::string("ending: ") + EndText(reason) + " (" + EndCode(reason) + ")");
    ReleaseCrew(crew);
    crew.state = State::Ended;
    crew.rolesApplied = false;
}

void Transition(Crew& crew, State to)
{
    crew.state = to;
    crew.stateSinceMs = S().nowMs;
    CrewLog(crew, std::string("now ") + StateName(to));
}

// Removes a member the crew lost and sends it back to the free pool (it may be out of the world already). A member
// that left for another party keeps that party; only the role this crew forced is cleared.
void ForgetMember(Crew& crew, Member const& member)
{
    Group* group = GroupOf(crew);
    Player* bot = ObjectAccessor::FindPlayer(member.guid);
    bool const inCrewGroup = bot && bot->IsInWorld() && group && bot->GetGroup() == group;
    if (inCrewGroup)
        group->RemoveMember(member.guid, GROUP_REMOVEMETHOD_LEAVE);
    std::string how;
    h3::RestoreBotRole(member.guid, 0, how);
    if (bot && bot->IsInWorld() && (inCrewGroup || !bot->GetGroup()))
    {
        BotMgr::Instance().Ungroup(member.guid);
        ObjectGuid const master = BotMgr::Instance().MasterOf(member.guid);
        if (!bot->GetGroup() && !master.IsEmpty() && (master == crew.leader || master == crew.player))
            BotMgr::Instance().SetMaster(member.guid, ObjectGuid::Empty);
        BotMgr::Instance().SetFree(member.guid, true);
    }
}

bool MissingExpired(Crew& crew, ObjectGuid guid, bool inWorldButOutOfGroup)
{
    if (inWorldButOutOfGroup)
        return true;
    std::uint64_t const key = guid.GetCounter();
    auto const found = crew.missingSinceMs.find(key);
    if (found == crew.missingSinceMs.end())
    {
        crew.missingSinceMs.emplace(key, S().nowMs);
        return false;
    }
    return MissingGraceExpired(found->second, S().nowMs);
}

std::string AddMember(Crew& crew, Player* bot, std::uint8_t role)
{
    if (!bot)
        return "the bot is gone";
    if (!crew.group.IsEmpty())
    {
        Group* group = GroupOf(crew);
        if (!group)
            return "the crew has no group";
        if (group->GetMembersCount() >= MAX_GROUP_SIZE)
            return "the party already holds five";
    }
    std::string const joined = BotMgr::Instance().GroupWith(bot->GetGUID(), crew.leader);
    if (!joined.empty())
        return joined;
    std::string code, detail;
    if (!h3::SetBotRole(bot, role, code, detail))
    {
        BotMgr::Instance().Ungroup(bot->GetGUID());
        BotMgr::Instance().SetFree(bot->GetGUID(), true);
        return code + " (" + detail + ")";
    }
    if (crew.group.IsEmpty())
        if (Group* group = bot->GetGroup())
            crew.group = group->GetGUID();
    crew.members.push_back(Member{ bot->GetGUID(), role });
    crew.rolesApplied = false;
    if (Group* group = GroupOf(crew))
        group->SetLfgRoles(bot->GetGUID(), lfgfill::CoreRoleBits(role));
    return {};
}

void RollbackFormation(std::vector<Player*> const& bots)
{
    for (Player* bot : bots)
        if (bot)
            BotMgr::Instance().Ungroup(bot->GetGUID());
    for (Player* bot : bots)
    {
        if (!bot)
            continue;
        std::string code, detail;
        h3::SetBotRole(bot, 0, code, detail);
        BotMgr::Instance().SetFree(bot->GetGUID(), true);
    }
}

bool TryForm()
{
    Service& s = S();
    if (s.plans.empty() || s.maxGroups == 0 || s.crews.size() >= s.maxGroups)
        return false;
    std::vector<Scanned> const scanned = ScanCandidates();
    std::vector<RealPlayer> const players = RealPlayersOnline();
    std::vector<PlanOption> options;
    std::vector<Pool> pools;
    std::vector<PlanRow const*> rows;
    for (PlanRow const& row : s.plans)
    {
        for (std::uint8_t team = kAlliance; team <= kHorde; ++team)
        {
            if (!TeamAllowed(row.teams, team))
                continue;
            PlanOption option;
            option.plan = row.plan;
            option.team = team;
            for (Crew const& crew : s.crews)
                if (crew.plan == row.plan && crew.team == team)
                    option.busy = true;
            Pool pool = CandidatesFor(scanned, row, team);
            // The rotated role is preferred; a pool that cannot staff it leaves the next rotation's role open instead.
            Composition composition;
            for (std::uint8_t attempt = 0; attempt < 4; ++attempt)
            {
                std::uint8_t const candidateOpen = OpenRoleFor(s.formedCount + attempt);
                composition = ComposeFour(pool.candidates, candidateOpen);
                if (composition.ok)
                {
                    option.openRole = candidateOpen;
                    break;
                }
            }
            option.feasible = composition.ok;
            option.candidates = static_cast<std::uint32_t>(pool.candidates.size());
            for (RealPlayer const& player : players)
                if (player.team == team && InBand(player.level, row.minLevel, row.maxLevel))
                    option.playerInBand = true;
            std::string const key = row.plan + ":" + std::to_string(team);
            auto const formed = s.lastFormed.find(key);
            option.everFormed = formed != s.lastFormed.end() && formed->second.formed;
            option.sinceFormedMs = option.everFormed ? s.nowMs - formed->second.atMs : 0;
            options.push_back(option);
            pools.push_back(std::move(pool));
            rows.push_back(&row);
        }
    }
    int const best = PickPlan(options);
    if (best < 0)
    {
        bool allBusy = true;
        bool anyFeasible = false;
        for (PlanOption const& option : options)
        {
            anyFeasible = anyFeasible || option.feasible;
            allBusy = allBusy && (!option.feasible || option.busy);
        }
        if (s.nowMs - s.lastNoPlanLogMs >= 300000)
        {
            s.lastNoPlanLogMs = s.nowMs;
            if (allBusy && anyFeasible)
                LogLine("no crew formed: every feasible plan already has a crew of that faction");
            else
                LogLine("no crew formed: no plan has four free bots in its band right now");
        }
        return false;
    }
    PlanRow const& row = *rows[static_cast<std::size_t>(best)];
    std::uint8_t const team = options[static_cast<std::size_t>(best)].team;
    std::uint8_t const open = options[static_cast<std::size_t>(best)].openRole;
    Composition const composition = ComposeFour(pools[static_cast<std::size_t>(best)].candidates, open);
    if (!composition.ok || composition.leader < 0)
        return false;

    std::vector<Player*> bots;
    bots.reserve(composition.picks.size());
    for (Pick const& pick : composition.picks)
        bots.push_back(pools[static_cast<std::size_t>(best)].bots[pick.index]);

    // The roles first: a kit that refuses the role stops the crew before anything is grouped.
    std::size_t forced = 0;
    for (; forced < bots.size(); ++forced)
    {
        std::string code, detail;
        if (h3::SetBotRole(bots[forced], composition.picks[forced].role, code, detail))
            continue;
        for (std::size_t i = 0; i < forced; ++i)
        {
            std::string clear, why;
            h3::SetBotRole(bots[i], 0, clear, why);
        }
        LogLine("no crew formed: " + BotName(bots[forced]->GetGUID()) + " cannot play " +
            std::string(RoleName(composition.picks[forced].role)) + ": " + code);
        return false;
    }

    Player* leader = bots[static_cast<std::size_t>(composition.leader)];
    for (std::size_t i = 0; i < bots.size(); ++i)
    {
        if (i == static_cast<std::size_t>(composition.leader))
            continue;
        std::string const error = BotMgr::Instance().GroupWith(bots[i]->GetGUID(), leader->GetGUID());
        if (!error.empty())
        {
            RollbackFormation(bots);
            LogLine("no crew formed: a picked bot could not join (" + error + ")");
            return false;
        }
    }
    Group* group = leader->GetGroup();
    if (!group || group->GetMembersCount() != bots.size() || !group->IsLeader(leader->GetGUID()))
    {
        RollbackFormation(bots);
        LogLine("no crew formed: the group did not come together");
        return false;
    }

    Crew crew;
    crew.id = s.nextId++;
    crew.plan = row.plan;
    crew.mapId = row.mapId;
    crew.team = team;
    crew.minLevel = row.minLevel;
    crew.maxLevel = row.maxLevel;
    crew.group = group->GetGUID();
    crew.leader = leader->GetGUID();
    crew.openRole = open;
    crew.state = State::Waiting;
    crew.stateSinceMs = s.nowMs;
    for (std::size_t i = 0; i < bots.size(); ++i)
        crew.members.push_back(Member{ bots[i]->GetGUID(), composition.picks[i].role });
    ApplyRoles(crew);
    s.crews.push_back(crew);
    ++s.formedCount;
    s.lastFormed[row.plan + ":" + std::to_string(team)] = FormStamp{ s.nowMs, true };

    std::string roster = "formed: leader " + leader->GetName() + " (" +
        std::string(RoleName(composition.picks[static_cast<std::size_t>(composition.leader)].role)) + ")";
    for (std::size_t i = 0; i < bots.size(); ++i)
    {
        if (i == static_cast<std::size_t>(composition.leader))
            continue;
        roster += ", " + bots[i]->GetName() + " (" + std::string(RoleName(composition.picks[i].role)) + ")";
    }
    CrewLog(s.crews.back(), roster + "; open: " + RoleName(open) + "; band " + BandText(row.minLevel, row.maxLevel));
    return true;
}

void PostInChannel(Crew& crew, Player* leader)
{
    Service& s = S();
    std::string const text = PostText(crew.posts, DungeonName(crew.plan), crew.openRole, crew.minLevel, crew.maxLevel);
    ChannelMgr* manager = ChannelMgr::ForTeam(leader->GetTeam());
    if (!manager)
        return;
    Channel* channel = manager->GetCustomChannel(kChannel);
    if (!channel)
    {
        manager->CreateCustomChannel(kChannel);
        channel = manager->GetCustomChannel(kChannel);
    }
    if (!channel)
        return;
    channel->JoinChannel(leader);
    channel->Say(leader->GetGUID(), text, LANG_UNIVERSAL);
    ++crew.posts;
    crew.lastPostMs = s.nowMs;
    s.channelPostMs[crew.team] = s.nowMs;
    s.channelPosted[crew.team] = true;
    CrewLog(crew, "posted in " + std::string(kChannel) + ": " + text);
}

void Advertise(Crew& crew, std::vector<RealPlayer> const& players)
{
    Service& s = S();
    if (crew.state != State::Waiting || !s.chat)
        return;
    bool teamOnline = false;
    for (RealPlayer const& player : players)
        if (player.team == crew.team)
            teamOnline = true;
    if (!teamOnline)
        return;
    Player* leader = ObjectAccessor::FindPlayer(crew.leader);
    if (!leader || !leader->IsInWorld())
        return;
    if (!PostDue(s.nowMs, crew.posts > 0, crew.lastPostMs, s.channelPosted[crew.team], s.channelPostMs[crew.team]))
        return;
    PostInChannel(crew, leader);
}

void TickCrew(Crew& crew)
{
    Service& s = S();
    if (crew.state == State::Ended)
        return;
    if (!crew.invitee.IsEmpty() && !InviteStillPending(crew))
        RemovePendingInvite(crew);

    Group* group = GroupOf(crew);
    Player* leader = ObjectAccessor::FindPlayer(crew.leader);
    bool const leaderInWorld = leader && leader->IsInWorld();
    bool const leaderLeads = leaderInWorld && group && group->IsMember(crew.leader);
    if (!leaderLeads)
    {
        if (MissingExpired(crew, crew.leader, leaderInWorld))
        {
            EndCrew(crew, EndReason::LeaderLost);
            return;
        }
        return;
    }
    crew.missingSinceMs.erase(crew.leader.GetCounter());

    ObjectGuid playerGuid;
    bool const realPlayer = RealPlayerInGroup(crew, playerGuid);
    if (realPlayer)
    {
        if (crew.state == State::Ready)
            crew.hadPlayer = true;
        crew.player = playerGuid;
    }

    std::vector<Member> lost;
    for (Member const& member : crew.members)
    {
        if (member.guid == crew.leader)
            continue;
        Player* bot = ObjectAccessor::FindPlayer(member.guid);
        bool const inWorld = bot && bot->IsInWorld();
        bool const inGroup = inWorld && group && bot->GetGroup() == group;
        if (inGroup)
        {
            crew.missingSinceMs.erase(member.guid.GetCounter());
            continue;
        }
        if (MissingExpired(crew, member.guid, inWorld))
            lost.push_back(member);
    }

    CrewFacts facts;
    facts.state = crew.state;
    facts.elapsedMs = s.nowMs - crew.stateSinceMs;
    facts.fillAfterMs = s.fillAfterMs;
    facts.enabled = s.enabled;
    facts.realPlayerInGroup = realPlayer;
    facts.hadPlayer = crew.hadPlayer;
    facts.lostMembers = static_cast<std::uint32_t>(lost.size());
    facts.invitePending = InviteStillPending(crew);

    Player* replacement = nullptr;
    Member const* lostMember = lost.empty() ? nullptr : &lost.front();
    if (lostMember)
    {
        std::vector<Scanned> const scanned = ScanCandidates();
        Pool pool = CandidatesFor(scanned, PlanRow{ crew.plan, crew.mapId, crew.minLevel, crew.maxLevel, crew.team }, crew.team);
        std::vector<bool> taken(pool.candidates.size(), false);
        int const at = PickForRole(pool.candidates, lostMember->role, taken);
        if (at >= 0)
        {
            replacement = pool.bots[static_cast<std::size_t>(at)];
            facts.replacementFound = true;
        }
    }

    Player* fillBot = nullptr;
    bool const fillDue = FillDue(crew.state, facts.elapsedMs, facts.fillAfterMs);
    if (!realPlayer && !lostMember && fillDue && !facts.invitePending)
    {
        std::vector<Scanned> const scanned = ScanCandidates();
        Pool pool = CandidatesFor(scanned, PlanRow{ crew.plan, crew.mapId, crew.minLevel, crew.maxLevel, crew.team }, crew.team);
        std::vector<bool> taken(pool.candidates.size(), false);
        int const at = PickForRole(pool.candidates, crew.openRole, taken);
        if (at >= 0)
        {
            fillBot = pool.bots[static_cast<std::size_t>(at)];
            facts.fillCandidateFound = true;
        }
    }

    Decision const decision = DecideStep(facts);
    switch (decision.step)
    {
        case Step::ToWaiting:
            Transition(crew, State::Waiting);
            break;
        case Step::ToReady:
            Transition(crew, State::Ready);
            crew.hadPlayer = true;
            // The player leads the run: the bots follow him and answer his orders, not the free leader's wandering.
            for (Member const& member : crew.members)
                BotMgr::Instance().SetMaster(member.guid, playerGuid);
            StopAdvertising(crew);
            crew.rolesApplied = false;
            CrewLog(crew, "a player joined: " + BotName(playerGuid));
            break;
        case Step::FillWithBot:
        {
            std::string const error = fillBot ? AddMember(crew, fillBot, crew.openRole) : "no free bot";
            if (!error.empty())
            {
                CrewLog(crew, "fill with a bot failed: " + error);
                EndCrew(crew, EndReason::NoFill);
                return;
            }
            Transition(crew, State::Ready);
            StopAdvertising(crew);
            CrewLog(crew, "filled by a bot: " + fillBot->GetName() + " (" + RoleName(crew.openRole) + ")");
            break;
        }
        case Step::Replace:
        {
            Member const lostCopy = *lostMember;
            ForgetMember(crew, lostCopy);
            for (auto itr = crew.members.begin(); itr != crew.members.end(); ++itr)
                if (itr->guid == lostCopy.guid)
                {
                    crew.members.erase(itr);
                    break;
                }
            std::string const error = replacement ? AddMember(crew, replacement, lostCopy.role) : "no free bot";
            if (!error.empty())
            {
                CrewLog(crew, "replacement failed: " + error);
                EndCrew(crew, EndReason::MemberLost);
                return;
            }
            if (crew.hadPlayer && !crew.player.IsEmpty())
                BotMgr::Instance().SetMaster(replacement->GetGUID(), crew.player);
            CrewLog(crew, "replaced " + BotName(lostCopy.guid) + " with " + replacement->GetName() + " (" +
                RoleName(lostCopy.role) + ")");
            break;
        }
        case Step::End:
            EndCrew(crew, decision.reason);
            return;
        case Step::None:
            break;
    }

    if (crew.state == State::Ready && !crew.rolesApplied)
        ApplyRoles(crew);
}

void Update(uint32 diff)
{
    if (!EnsureConfigured())
        return;
    Service& s = S();
    if (!s.enabled)
    {
        for (Crew& crew : s.crews)
            if (crew.state != State::Ended)
                EndCrew(crew, EndReason::SwitchedOff);
        s.crews.clear();
        s.elapsedMs = 0;
        return;
    }
    LoadPlans();
    s.elapsedMs += diff;
    if (s.elapsedMs < 5000)
        return;
    s.nowMs += s.elapsedMs;
    s.sinceFormMs += s.elapsedMs;
    s.elapsedMs = 0;

    for (Crew& crew : s.crews)
        TickCrew(crew);
    s.crews.erase(std::remove_if(s.crews.begin(), s.crews.end(), [](Crew const& crew)
    {
        return crew.state == State::Ended;
    }), s.crews.end());

    std::vector<RealPlayer> const players = RealPlayersOnline();
    for (Crew& crew : s.crews)
        Advertise(crew, players);

    if (s.plans.empty() || s.maxGroups == 0)
        return;
    std::uint32_t const target = TargetGroups(BotMgr::Instance().Count(), s.per100, s.maxGroups,
        static_cast<std::uint32_t>(players.size()), s.onlyWithPlayers);
    if (!FormDue(static_cast<std::uint32_t>(s.crews.size()), target, s.sinceFormMs))
        return;
    s.sinceFormMs = 0;
    TryForm();
}

class BotLfgWorldScript : public WorldScript
{
public:
    BotLfgWorldScript() : WorldScript("tortoisebots_bot_lfg") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        LoadConfig();
    }

    void OnWorldInitialized() override
    {
        if (!engine::Built() || !BotMgr::Instance().Enabled())
            return;
        if (!engine::ConfigReady())
            sLog.outError("%s", "TortoiseBots: bot LFG: the engine configuration is not loaded; no crew forms until it is");
        else
            LoadConfig();
    }

    void OnUpdate(uint32 diff) override
    {
        Update(diff);
    }

    void OnShutdown() override
    {
        for (Crew& crew : S().crews)
            if (crew.state != State::Ended)
                EndCrew(crew, EndReason::Shutdown);
        S().crews.clear();
    }
};
} // namespace

void RegisterScripts()
{
    new BotLfgWorldScript();
}

static Crew* FindByLeader(ObjectGuid leader)
{
    for (Crew& crew : S().crews)
    {
        if (crew.state == State::Ended)
            continue;
        if (crew.leader == leader)
            return &crew;
    }
    return nullptr;
}

bool HandleWhisper(Player* leader, Player* sender, std::string const& text)
{
    if (!leader || !sender)
        return false;
    if (!sender->GetSession() || sender->GetSession()->IsBot())
        return false;
    Crew* crew = FindByLeader(leader->GetGUID());
    if (!crew)
        return false;
    Service& s = S();
    // A crew that is not advertising is not a chat entry point: its whispers stay with the engine's commands.
    if (!s.enabled || !s.chat || crew->state != State::Waiting)
        return false;
    if (!crew->invitee.IsEmpty() && !InviteStillPending(*crew))
        RemovePendingInvite(*crew);

    WhisperFacts facts;
    facts.sameTeam = TeamOf(sender) == crew->team;
    std::uint64_t const key = sender->GetGUID().GetCounter();
    auto const replied = crew->repliedAtMs.find(key);
    facts.repliedRecently = replied != crew->repliedAtMs.end() && s.nowMs - replied->second < kReplyGapMs;
    auto const hinted = crew->hintedAtMs.find(key);
    facts.hintedRecently = hinted != crew->hintedAtMs.end() && s.nowMs - hinted->second < kHintGapMs;
    facts.inviteRequest = IsInviteRequest(text);
    facts.waiting = crew->state == State::Waiting && s.chat;
    facts.senderInvited = crew->invitee == sender->GetGUID();
    facts.invitePending = InviteStillPending(*crew);
    auto const sent = crew->invitesSent.find(key);
    facts.senderRefusedResend = sent != crew->invitesSent.end() && sent->second >= kMaxInvitesPerGroup;
    facts.grouped = sender->GetGroup() != nullptr;
    facts.level = sender->GetLevel();
    facts.minLevel = crew->minLevel;
    facts.maxLevel = crew->maxLevel;
    std::map<std::uint32_t, std::int32_t> const tabs = AiFactory::GetPlayerSpecTabs(sender);
    std::uint32_t talentPoints = 0;
    for (auto const& tab : tabs)
        if (tab.second > 0)
            talentPoints += static_cast<std::uint32_t>(tab.second);
    std::uint8_t const talentRoleMask = static_cast<std::uint8_t>(AiFactory::GetPlayerRoles(sender));
    facts.fitsRole = PlayerFitsRole(sender->GetClass(), talentRoleMask, talentPoints, crew->openRole);

    Answer answer = DecideWhisper(facts);
    if (answer == Answer::Invite)
    {
        if (sender->GetGroupInvite() || !crew->invitee.IsEmpty())
        {
            answer = Answer::InviteFailed;
        }
        else
        {
            Group* group = GroupOf(*crew);
            if (!group || !group->AddInvite(sender))
            {
                answer = Answer::InviteFailed;
            }
            else
            {
                WorldPackets::Party::PartyInvite invite;
                invite.Initialize(leader, 0, true);
                sender->SendDirectMessage(invite.Write());
                crew->invitee = sender->GetGUID();
                crew->inviteAtMs = s.nowMs;
                ++crew->invitesSent[key];
                CrewLog(*crew, "invited " + sender->GetName() + " (whisper)");
            }
        }
    }
    std::string const reply = ReplyText(answer, DungeonName(crew->plan), crew->openRole, crew->minLevel, crew->maxLevel);
    if (!reply.empty())
    {
        leader->Whisper(reply, LANG_UNIVERSAL, sender);
        crew->repliedAtMs[key] = s.nowMs;
        if (answer == Answer::Hint)
            crew->hintedAtMs[key] = s.nowMs;
    }
    CrewLog(*crew, "whisper from " + sender->GetName() + ": " + AnswerCode(answer));
    return true;
}

bool IsCrewMember(ObjectGuid const& guid)
{
    if (guid.IsEmpty())
        return false;
    for (Crew const& crew : S().crews)
    {
        for (Member const& member : crew.members)
        {
            if (member.guid == guid)
                return true;
        }
    }
    return false;
}

} // namespace botlfg
} // namespace TortoiseBots
