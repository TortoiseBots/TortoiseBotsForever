// TBF-B1: the module's provider for the ForeverLua bot API (SPEC-forever-lua-bot-api.md section 7, item 2). It fills the
// engine's snapshot once per world tick (the bots in the world, their owner/group/role/spec/master/order/run and the group
// members the WIPE edge reads) and reports the run ring's step/done/stop events. Nothing here gives orders: B2.
//
// Compiled only when both modules are built (TBF_WITH_FOREVER_LUA from BUILD_FOREVER_LUA) and only in the slice build that
// owns the bot engine (the CMake filter compiles this file for TORTOISEBOTS_SLICE1 only). Registered once by
// AddSC_tortoisebots, static lifetime, never unregistered; available() answers false after TBF's OnShutdown.
//
// Threading: available() is read from map threads, so it is one atomic set at start and cleared for good at shutdown, with
// no game read. snapshot()/takeRunEvents() run on the world thread only (ForeverLua's WorldScript::OnUpdate).
#include "host/TbLuaBots.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1 && defined(TBF_WITH_FOREVER_LUA) && TBF_WITH_FOREVER_LUA

#include "TbBotMgr.h"
#include "host/TbH3.h"
#include "host/TbLuaBotsPure.h"
#include "host/run/TbRun.h"

#include "compat/botpch_forever.h"

#include "Group.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "Timer.h"
#include "playerbot/PlayerbotAI.h"
#include "PlayerbotAIStorage.h"

#include "engine/BotProvider.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace luabots
{
namespace
{
// Static assert: the engine's interface the module was written against (BotProvider.h says the provider checks the
// version once at register time; both come from one tree, so a mismatch is a build mistake).
static_assert(fl::kBotApiVersion == 1, "ForeverLua bot API version changed: TbLuaBots.cpp must be updated");
static_assert(static_cast<uint8_t>(OrderWord::None) == static_cast<uint8_t>(fl::OrderState::None) &&
                  static_cast<uint8_t>(OrderWord::Pending) == static_cast<uint8_t>(fl::OrderState::Pending) &&
                  static_cast<uint8_t>(OrderWord::Done) == static_cast<uint8_t>(fl::OrderState::Done) &&
                  static_cast<uint8_t>(OrderWord::Failed) == static_cast<uint8_t>(fl::OrderState::Failed),
              "OrderWord and fl::OrderState must name the same states in the same order");
static_assert(RunKindStep == static_cast<int>(fl::RunEventKind::Step) &&
                  RunKindDone == static_cast<int>(fl::RunEventKind::Done) &&
                  RunKindStop == static_cast<int>(fl::RunEventKind::Stop),
              "RunKind and fl::RunEventKind must name the same kinds in the same order");

std::atomic<bool> g_available{false};
std::atomic<bool> g_registered{false};
// The spec and role words per bot (finding 1: recomputing them scans the talents, so the snapshot reads them here).
// World thread only: readSnapshot, and luabots::Invalidate from the player script's level/talent hooks.
SpecRoleCache g_specRole;

GuidHalves halves(ObjectGuid const& guid)
{
    return GuidHalves{guid.GetRawValue(1), guid.GetRawValue(0)};
}

fl::Guid engineGuid(HandleRow const& handle)
{
    return fl::Guid{handle.guid.hi, handle.guid.lo};
}

// A player handle: the guid plus where the character is in the world now (the engine's access rule compares both; an
// offline character keeps an empty map and answers "no longer exists").
HandleRow playerAt(ObjectGuid const& guid)
{
    HandleRow row;
    row.guid = halves(guid);
    if (Player* player = ObjectAccessor::FindPlayer(guid))
    {
        row.mapId = player->GetMapId();
        row.instanceId = player->GetInstanceId();
    }
    return row;
}

fl::HandleData toHandle(HandleRow const& row, fl::ObjKind kind)
{
    fl::HandleData handle;
    handle.kind = kind;
    handle.guid = engineGuid(row);
    handle.mapId = row.mapId;
    handle.instanceId = row.instanceId;
    return handle;
}

void toEngine(OrderRow const& in, fl::OrderInfo& out)
{
    out.seq = in.seq;
    out.verb = in.verb;
    out.result = in.result;
    out.state = static_cast<fl::OrderState>(static_cast<uint8_t>(in.state));
    out.code = in.code;
    out.message = in.message;
}

void toEngine(RunRow const& in, fl::RunInfo& out)
{
    out.leader = toHandle(in.leader, fl::ObjKind::Player);
    out.plan = in.plan;
    out.state = in.state;
    out.step = in.step;
    out.steps = in.steps;
    out.why = in.why;
}

void toEngine(BotRow const& in, fl::BotInfo& out)
{
    out.player = toHandle(in.player, fl::ObjKind::Player);
    out.name = in.name;
    out.level = in.level;
    out.cls = in.cls;
    out.role = in.role;
    out.roleForced = in.roleForced;
    out.spec = in.spec;
    out.hasEngine = in.hasEngine;
    out.engineState = in.engineState;
    out.alive = in.alive;
    out.inCombat = in.inCombat;
    out.master = toHandle(in.master, fl::ObjKind::Player);
    out.commander = toHandle(in.commander, fl::ObjKind::Player);
    out.group = toHandle(in.group, fl::ObjKind::Group);
    out.owner = in.owner;
    toEngine(in.lastOrder, out.lastOrder);
    out.hasRun = in.hasRun;
    if (in.hasRun)
        toEngine(in.run, out.run);
}

void toEngine(GroupRow const& in, fl::GroupInfo& out)
{
    out.group = toHandle(in.group, fl::ObjKind::Group);
    out.members.reserve(in.members.size());
    for (MemberRow const& member : in.members)
    {
        fl::GroupMemberInfo info;
        info.guid = fl::Guid{member.guid.hi, member.guid.lo};
        info.isBot = member.isBot;
        info.alive = member.alive;
        info.inWorld = member.inWorld;
        out.members.push_back(info);
    }
}

// The bots in the world now, their groups (only groups that hold a bot, every member with both flags) and the run each
// bot leads. World thread, from the host tables only: no database, no Lua. The role/spec words come from `specRole`: a
// bot's entry is refreshed at most once a second here (the hooks invalidate it sooner), so the per-tick cost per bot is
// one map lookup instead of a talent scan.
SnapshotRows readSnapshot(SpecRoleCache& specRole)
{
    BotMgr& bots = BotMgr::Instance();
    uint32 const nowMs = getMSTime();

    std::set<ObjectGuid> groupGuids;
    std::vector<GroupState> groups;
    std::map<ObjectGuid, run::RunRec const*> runs;
    for (run::RunRec* rec : run::All())
        runs[rec->leader] = rec;

    std::vector<BotFacts> rows;
    std::vector<GuidHalves> liveBots;
    std::vector<ObjectGuid> const guids = bots.BotGuids();
    rows.reserve(guids.size());
    liveBots.reserve(guids.size());
    for (ObjectGuid const& guid : guids)
    {
        Player* bot = bots.FindBot(guid);   // in the world only: a loading bot is not in the snapshot
        if (!bot)
            continue;

        GuidHalves const key = halves(guid);
        liveBots.push_back(key);
        PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
        if (!specRole.Fresh(key, nowMs))
            specRole.Store(key, h3::RoleText(bot, ai), h3::SpecText(bot), nowMs);
        SpecRoleEntry const& cached = *specRole.Find(key);

        BotFacts state;
        state.player = HandleRow{halves(guid), bot->GetMapId(), bot->GetInstanceId()};
        state.name = bot->GetName();
        state.level = bot->GetLevel();
        state.cls = uint32_t(bot->GetClass());
        state.hasEngine = ai != nullptr;
        state.role = cached.role;
        state.roleForced = h3::RoleForced(guid);
        state.spec = cached.spec;
        state.engineState = h3::EngineStateText(bot, ai);
        state.alive = bot->IsAlive();
        state.inCombat = bot->IsInCombat();
        state.master = playerAt(bots.MasterOf(guid));
        state.commander = playerAt(h3::CommanderGuid(guid));
        state.owner = bots.OwnerBnetOf(guid);

        h3::OrderStatus const order = h3::LastOrder(guid);
        state.orderSeq = order.seq;
        state.orderVerb = order.seq ? order.verb : std::string();
        state.orderResult = order.result;

        if (Group* group = bot->GetGroup())
        {
            state.group = HandleRow{halves(group->GetGUID()), 0, 0};
            if (groupGuids.insert(group->GetGUID()).second)
            {
                GroupState members;
                members.guid = halves(group->GetGUID());
                for (Group::MemberSlot const& slot : group->GetMemberSlots())
                {
                    Player* online = ObjectAccessor::FindPlayer(slot.guid);
                    members.members.push_back(MemberFrom(halves(slot.guid), bots.IsBot(slot.guid), online != nullptr,
                                                         online && online->IsInWorld(), online && online->IsAlive()));
                }
                groups.push_back(std::move(members));
            }
        }

        auto const runRec = runs.find(guid);
        if (runRec != runs.end() && runRec->second->run.plan)
        {
            run::RunRec const& rec = *runRec->second;
            state.hasRun = true;
            state.run.leader = playerAt(rec.leader);
            state.run.plan = rec.planName;
            state.run.state = run::StateName(rec);
            size_t const steps = rec.run.plan->steps.size();
            state.run.steps = uint32_t(steps);
            state.run.step = uint32_t(std::min<size_t>(rec.run.step, steps));
            state.run.stopReason = rec.stopReason;
            state.run.note = rec.run.note;
        }
        rows.push_back(std::move(state));
    }
    specRole.Retain(liveBots);   // a bot that left the world keeps no entry
    return BuildSnapshot(rows, groups);
}

class TbfBotProvider final : public fl::BotProvider
{
public:
    bool available() override { return g_available.load(std::memory_order_relaxed); }

    void snapshot(fl::BotSnapshot& out) override
    {
        out.bots.clear();
        out.groups.clear();
        if (!available())
            return;
        SnapshotRows const rows = readSnapshot(g_specRole);
        out.bots.reserve(rows.bots.size());
        for (BotRow const& bot : rows.bots)
            toEngine(bot, out.bots.emplace_back());
        out.groups.reserve(rows.groups.size());
        for (GroupRow const& group : rows.groups)
            toEngine(group, out.groups.emplace_back());
    }

    void takeRunEvents(std::vector<fl::RunEventInfo>& out) override
    {
        if (!available())
            return;
        // The run table's ring is the user's (`.tb run events`), so it is read, not drained: the cursor holds the newest
        // seq taken per run. Every tick walks the rings, whether a listener exists or not (the engine drops what nobody
        // listens for), so the cursors always catch up.
        std::vector<std::pair<GuidHalves, uint32_t>> live;
        std::vector<run::RunRec*> const records = run::All();
        live.reserve(records.size());
        for (run::RunRec* rec : records)
        {
            GuidHalves const leader = halves(rec->leader);
            live.emplace_back(leader, rec->startedMs);
            HandleRow leaderAt;
            bool haveLeader = false;
            for (run::RunEvent const& event : rec->events)
            {
                if (!_cursor.Admit(leader, rec->startedMs, event.seq, rec->eventSeq))
                    continue;
                int const kind = RunKind(event.kind);
                if (kind == RunKindSkip)
                    continue;
                if (!haveLeader)
                {
                    leaderAt = playerAt(rec->leader);
                    haveLeader = true;
                }
                fl::RunEventInfo info;
                info.kind = static_cast<fl::RunEventKind>(kind);
                info.leader = toHandle(leaderAt, fl::ObjKind::Player);
                info.plan = rec->planName;
                info.step = event.step;
                info.leg = event.leg;
                info.why = event.why;
                out.push_back(std::move(info));
            }
        }
        _cursor.Prune(live);
    }

private:
    RunCursor _cursor;
};
}  // namespace

void Register()
{
    g_available.store(true, std::memory_order_relaxed);
    bool expected = false;
    if (g_registered.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
    {
        // Static lifetime, never unregistered (BotProvider.h / docs/BOT-API-NOTES.md): a server shutdown only makes
        // available() false, and the engine empties its snapshot on the next tick.
        fl::registerBotProvider(new TbfBotProvider());
    }
}

void Shutdown()
{
    g_available.store(false, std::memory_order_release);
}

void Invalidate(ObjectGuid const& bot)
{
    g_specRole.Invalidate(halves(bot));
}
}  // namespace luabots
}  // namespace TortoiseBots

#endif  // TORTOISEBOTS_SLICE1 && TBF_WITH_FOREVER_LUA
