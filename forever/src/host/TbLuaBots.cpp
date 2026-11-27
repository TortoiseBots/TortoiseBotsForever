// TBF-B1 + TBF-B2: the module's provider for the ForeverLua bot API (SPEC-forever-lua-bot-api.md section 7, items 2 and 4). B1 fills
// the engine's snapshot once per world tick (the bots in the world, their owner/group/role/spec/master/order/run and the group
// members the WIPE edge reads) and reports the run ring's step/done/stop events; B2 hands the scripts' orders to the SAME module
// entry points the `.tb` commands use (h3::QueueOrder, tactics::PickInterruptBot, h8::ApplyCcOrder/ClearCcOrder, place::HandleChat, and for the
// run verbs `.tb run`'s own shared preflight: run::PreflightStart/PreflightRunControl then StartRun/StopRun/PauseRun/ResumeRun) and answers the
// per-seq outcome from h3::OrderOutcome's ring. A script has the server console's authority, not a player's: the run preflight is called with no
// handler, so a script gets the console's checks and codes (TbRun.cpp).
//
// Compiled only when both modules are built (TBF_WITH_FOREVER_LUA from BUILD_FOREVER_LUA) and only in the slice build that
// owns the bot engine (the CMake filter compiles this file for TORTOISEBOTS_SLICE1 only). Registered once by
// AddSC_tortoisebots, static lifetime, never unregistered; available() follows TortoiseBots.Enable (set at every config load)
// and answers false for good after TBF's OnShutdown, once the bots have been logged out.
//
// Threading: available() and g_shutdown are read from map threads, so they are atomic words the world thread writes (no
// game read). snapshot(), takeRunEvents(), Flush() and the run stream/cursor they own run on the world thread only
// (ForeverLua's WorldScript::OnUpdate, and the world loop's OnShutdown on the main thread).
#include "compat/forever-compat-shim.h"
#include "host/TbLuaBots.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1 && defined(TBF_WITH_FOREVER_LUA) && TBF_WITH_FOREVER_LUA

#include "TbBotMgr.h"
#include "host/TbCc.h"
#include "host/TbH3.h"
#include "host/TbLuaBotsOrdersPure.h"
#include "host/TbLuaBotsPure.h"
#include "host/TbOrdersApi.h"
#include "host/TbTactics.h"
#include "host/cmd/TbPlace.h"
#include "host/run/TbRun.h"


#include "GameTime.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "Timer.h"
#include "Unit.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "PlayerbotAIStorage.h"

#include "engine/BotProvider.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <map>
#include <mutex>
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
static_assert(fl::kBotApiVersion == 2, "ForeverLua bot API version changed: TbLuaBots.cpp must be updated");
static_assert(static_cast<uint8_t>(OrderWord::None) == static_cast<uint8_t>(fl::OrderState::None) &&
                  static_cast<uint8_t>(OrderWord::Pending) == static_cast<uint8_t>(fl::OrderState::Pending) &&
                  static_cast<uint8_t>(OrderWord::Done) == static_cast<uint8_t>(fl::OrderState::Done) &&
                  static_cast<uint8_t>(OrderWord::Failed) == static_cast<uint8_t>(fl::OrderState::Failed),
              "OrderWord and fl::OrderState must name the same states in the same order");
static_assert(RunKindStep == static_cast<int>(fl::RunEventKind::Step) &&
                  RunKindDone == static_cast<int>(fl::RunEventKind::Done) &&
                  RunKindStop == static_cast<int>(fl::RunEventKind::Stop) &&
                  RunKindLost == static_cast<int>(fl::RunEventKind::Lost),
              "RunKind and fl::RunEventKind must name the same kinds in the same order");

std::atomic<bool> g_available{false};
std::atomic<bool> g_shutdown{false};   // finding 8: a shutdown is final, later config loads cannot re-enable the provider
std::atomic<bool> g_registered{false};
// The spec and role words per bot (finding 1: recomputing them scans the talents, so the snapshot reads them here).
// World thread only (readSnapshot); the player script's level/talent hooks reach it through the guarded g_invalid queue below.
SpecRoleCache g_specRole;
// The level/talent hooks fire on whichever thread changed the bot (a map worker when MapUpdate.Threads > 1), so they never touch
// g_specRole: Invalidate() only queues the guid here, and the snapshot (world thread) applies the queue before it reads the cache.
// Bounded by the number of distinct bot guids, and only filled while the API is available.
std::mutex g_invalidMutex;
std::set<GuidHalves> g_invalid;

GuidHalves halves(ObjectGuid const& guid)
{
    return GuidHalves{guid.GetRawValue(1), guid.GetRawValue(0)};
}

fl::Guid engineGuid(HandleRow const& handle)
{
    return fl::Guid{handle.guid.hi, handle.guid.lo};
}

// A player handle: the guid plus where the character is in the world now (the engine's access rule compares both). A character that
// is offline or out of the world has no place, so the handle is EMPTY (finding 4: a guid at map 0 read as Eastern Kingdoms).
HandleRow playerAt(ObjectGuid const& guid)
{
    if (guid.IsEmpty())
        return HandleRow{};
    Player* player = ObjectAccessor::FindPlayer(guid);
    return PlayerHandle(halves(guid), player != nullptr, player && player->IsInWorld(), player ? player->GetMapId() : 0,
                        player ? player->GetInstanceId() : 0);
}

// The commander the API shows (finding 4): a run binds every follower to the tank BOT, so a bot's bound commander can itself be a
// bot; the handle is the human commander behind it (one hop, h3::CheckBotAccess's rule, TbH3.cpp:472-478). The bound guid is
// returned unchanged for a real player, and an empty binding stays empty.
ObjectGuid commanderGuid(ObjectGuid const& botGuid)
{
    ObjectGuid const bound = h3::CommanderGuid(botGuid);
    if (bound.IsEmpty() || !BotMgr::Instance().IsBot(bound))
        return bound;
    return h3::CommanderGuid(bound);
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

void toEngine(RunEventRow const& in, fl::RunEventInfo& out)
{
    out.kind = static_cast<fl::RunEventKind>(in.kind);   // Step/Done/Stop/Lost
    out.leader = toHandle(in.leader, fl::ObjKind::Player);
    out.plan = in.plan;
    out.step = in.step;
    out.leg = in.leg;
    out.why = in.why;
    out.lost = in.lost;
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
    {
        std::set<GuidHalves> queued;
        {
            std::lock_guard<std::mutex> lock(g_invalidMutex);
            queued.swap(g_invalid);
        }
        for (GuidHalves const& key : queued)
            specRole.Invalidate(key);
    }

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
        // Finding 1: in the world OR on a far teleport, and no logout asked: a cross-map teleport leaves IsInWorld() false for a
        // tick, and the bot must not leave the snapshot (a BOT_REMOVED/BOT_ADDED pair for a teleport).
        Player* bot = bots.SnapshotBot(guid);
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
        state.commander = playerAt(commanderGuid(guid));
        state.owner = bots.OwnerBnetOf(guid);

        // Finding 2: one unread order transition per snapshot (queued, then ok/fail), so an order overwritten by a newer one still
        // reaches the engine with its own outcome; with none left, the record's newest word is what `GetLastOrder` reads.
        h3::OrderStatus order;
        if (!h3::PollOrderEvent(guid, order))
            order = h3::LastOrder(guid);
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
        if (runRec != runs.end() && runRec->second->run.plan && !run::Ended(*runRec->second))
        {
            // Finding 7: an ENDED run is not reported as active (its terminal event already went out through the run ring), so a
            // relogged bot does not come back carrying the run it finished.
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

// ---- TBF-B2: orders (SPEC section 3's B2 row) ----
// submit() runs on the world thread inside flh::pumpBots(), before the maps update: h3::QueueOrder only queues (the bot's own engine
// tick runs the order at BeforeEngineTick), and the synchronous routes (cc, place, the run verbs) act now, as their `.tb` command
// does. No route does more than that command does, and the same refusal codes travel to the script unchanged.
ObjectGuid coreGuid(fl::Guid const& guid)
{
    ObjectGuid out;
    out.SetRawValue(guid.hi, guid.lo);   // GuidText's order: raw value 1 first
    return out;
}

fl::HandleData botHandle(ObjectGuid const& guid, Player const* bot)
{
    fl::HandleData handle;
    handle.kind = fl::ObjKind::Bot;
    handle.guid = fl::Guid{guid.GetRawValue(1), guid.GetRawValue(0)};
    if (bot)
    {
        handle.mapId = bot->GetMapId();
        handle.instanceId = bot->GetInstanceId();
    }
    return handle;
}

void refuseVerdict(fl::OrderVerdict& verdict, std::string const& code, std::string message)
{
    verdict.accepted = false;
    verdict.seq = 0;
    verdict.code = code.empty() ? "failed" : code;
    verdict.message = std::move(message);
}

void queuedVerdict(fl::OrderVerdict& verdict, uint32 seq)
{
    verdict.accepted = true;
    verdict.seq = int64_t(seq);
}

void syncVerdict(fl::OrderVerdict& verdict)
{
    verdict.accepted = true;
    verdict.seq = 0;   // a synchronous verb ran inside submit(): ORDER_GIVEN/DONE follow at once
}

// A stop that came in a fight has NOT happened: the run ends it when the fight does. Its ticket must stay GIVEN until then, so it gets a
// sequence from the queue's counter and the sweep below publishes the terminal word when the run is really over (or the record is gone).
struct PendingStop
{
    ObjectGuid leader;
    uint32 seq;
};
std::vector<PendingStop> g_pendingStops;   // world thread only

void pendingStopVerdict(fl::OrderVerdict& verdict, ObjectGuid const& leader)
{
    uint32 const seq = h3::ReserveOrderSeq();
    g_pendingStops.push_back(PendingStop{leader, seq});
    verdict.accepted = true;
    verdict.seq = int64_t(seq);
}

// One pass over the stops that waited: a run that ended (or whose record a new start or a logout removed) answers `ok`; the others stay open.
void sweepPendingStops()
{
    for (auto it = g_pendingStops.begin(); it != g_pendingStops.end();)
    {
        run::RunRec* rec = run::Find(it->leader);
        if (rec && !run::Ended(*rec))
        {
            ++it;
            continue;
        }
        h3::PublishOrderOutcome(it->leader, it->seq, "stoprun", "ok");
        it = g_pendingStops.erase(it);
    }
}

// The bot a verb acts on: a bot of the world now (the script's handle may be a tick old; a relogged or gone bot is not one).
Player* botOf(fl::Guid const& guid)
{
    return guid.hi == 0 && guid.lo == 0 ? nullptr : BotMgr::Instance().SnapshotBot(coreGuid(guid));
}

// The member a follow/assist names: in the world now, another member of the bot's party (the `.tb order` rule, luabots::MemberEligible).
Player* memberOf(Player* bot, ObjectGuid const& guid, std::string& detail)
{
    Player* member = ObjectAccessor::FindPlayer(guid);
    bool inGroup = false;
    if (member)
        if (Group* group = bot->GetGroup())
            inGroup = group->IsMember(member->GetGUID());
    if (!luabots::MemberEligible(member != nullptr, member && member->IsInWorld(), inGroup, member == bot))
    {
        detail = (member ? std::string(member->GetName()) : std::string(h3::GuidText(guid))) + " is not another member of the bot's party";
        return nullptr;
    }
    return member;
}

// The bot's party leader, as the `.tb cc` command resolves it (the group's leader when it is in the world, else none: TbCc's
// ChangedBy then names the bot itself).
Player* partyLeaderOf(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    Player* leader = ObjectAccessor::FindPlayer(group->GetLeaderGUID());
    return leader && leader->IsInWorld() ? leader : nullptr;
}

// The player a run verb names: in the world now, as `.tb run`'s FindOnline requires. The handle may name a bot that left the world,
// or a character that is not a bot at all; the shared preflight answers the console's refusal for both.
Player* playerInWorld(fl::Guid const& guid)
{
    if (guid.hi == 0 && guid.lo == 0)
        return nullptr;
    Player* player = ObjectAccessor::FindPlayer(coreGuid(guid));
    return player && player->IsInWorld() ? player : nullptr;
}

// The label a run refusal names: the player's name while it is in the world, else the guid (a run record survives a logout, and the
// console can stop it by name all the same).
std::string runLabel(fl::Guid const& guid)
{
    if (Player* player = playerInWorld(guid))
        return player->GetName();
    return h3::GuidText(coreGuid(guid));
}

// `h3::QueueOrder`: the `.tb order` queue, pre-flight and all.
void submitQueue(fl::OrderRequest const& order, luabots::OrderPlan const& plan, fl::OrderVerdict& verdict)
{
    Player* bot = botOf(order.bot.guid);
    if (!bot)
        return refuseVerdict(verdict, "not-a-bot", "no bot of the world has that guid now");

    h3::OrderSpec spec;
    spec.verb = order.verb;
    spec.arg = plan.arg;
    if (order.verb == "follow" && !order.arg.empty())
    {
        ObjectGuid memberGuid;
        h3::ParseGuidText(order.arg, memberGuid);
        std::string detail;
        Player* member = memberOf(bot, memberGuid, detail);
        if (!member)
            return refuseVerdict(verdict, "not-in-group", detail);
        spec.arg = h3::Lower(member->GetName());   // the `.tb order follow <member>` form: the action takes the name
    }
    else if (order.verb == "assist")
    {
        ObjectGuid memberGuid;
        h3::ParseGuidText(order.arg, memberGuid);
        std::string detail;
        Player* member = memberOf(bot, memberGuid, detail);
        if (!member)
            return refuseVerdict(verdict, "not-in-group", detail);
        Unit* victim = member->GetVictim();
        if (!victim)
            victim = ObjectAccessor::GetUnit(*bot, member->GetTarget());
        if (!victim || !victim->IsAlive() || !bot->IsValidAttackTarget(victim))
            return refuseVerdict(verdict, "nothing-to-assist", std::string(member->GetName()) + " has no attackable victim or target now");
        spec.who = memberGuid;
    }
    else if (order.verb == "attack" || order.verb == "pull")
    {
        if (!h3::ParseGuidText(order.arg, spec.unit))
            return refuseVerdict(verdict, "bad-argument", order.verb + ": a target guid (32 hex digits)");
    }
    else if (order.verb == "come")
    {
        // The point travels on the bot's own map (the engine resolves no Player); the `.tb order come` distance rule stands, so a
        // stay position the engine would drop is refused here and not queued.
        spec.x = plan.x;
        spec.y = plan.y;
        spec.z = plan.z;
        spec.map = bot->GetMapId();
        spec.instance = bot->GetInstanceId();
        if (bot->GetDistance(plan.x, plan.y, plan.z) > sPlayerbotAIConfig.reactDistance)
            return refuseVerdict(verdict, "too-far", "the spot is further than the engine's react distance (" +
                std::to_string(int(sPlayerbotAIConfig.reactDistance)) + " yd): the stay position would be dropped");
    }

    std::string code, detail;
    uint32 seq = 0;
    if (!h3::QueueOrder(bot, spec, code, detail, seq))
        return refuseVerdict(verdict, code, detail);
    h3::AfterOrderQueued(bot, spec.verb, spec.unit);   // the console's own post-queue rule (an Onyxia ground watch, a pull's)
    queuedVerdict(verdict, seq);
}

// `interrupt`: the `.tb order interrupt` checks, the executor pick, then h3::QueueOrder for the bot it picked (the verdict names it).
void submitInterrupt(fl::OrderRequest const& order, fl::OrderVerdict& verdict)
{
    std::vector<Player*> bots;
    bots.reserve(order.words.size());
    for (std::string const& word : order.words)
    {
        ObjectGuid guid;
        if (!h3::ParseGuidText(word, guid))
            continue;
        if (Player* bot = BotMgr::Instance().SnapshotBot(guid))
            bots.push_back(bot);
    }
    if (bots.empty())
        return refuseVerdict(verdict, "not-a-bot", "no candidate bot is in the world now");
    Player* probe = bots.front();
    ObjectGuid targetGuid;
    if (!h3::ParseGuidText(order.arg, targetGuid))
        return refuseVerdict(verdict, "bad-argument", "interrupt: a target guid (32 hex digits)");
    Unit* target = ObjectAccessor::GetUnit(*probe, targetGuid);
    if (!target || !target->IsInWorld())
        return refuseVerdict(verdict, "no-target", "no such unit on the bot's map");
    if (!target->IsAlive())
        return refuseVerdict(verdict, "dead-target", "the target is dead");
    if (!target->IsNonMeleeSpellCast(true))
        return refuseVerdict(verdict, "not-casting", "the target is not casting an interruptible spell");
    std::string action, reasons;
    Player* picked = tactics::PickInterruptBot(bots, target, action, reasons);
    if (!picked)
        return refuseVerdict(verdict, "no-interrupt", "no bot has a ready interrupt for this target" +
            (reasons.empty() ? std::string() : ": " + reasons));
    h3::OrderSpec spec;
    spec.verb = "interrupt";
    spec.arg = action;
    spec.unit = targetGuid;
    std::string code, detail;
    uint32 seq = 0;
    if (!h3::QueueOrder(picked, spec, code, detail, seq))
        return refuseVerdict(verdict, code, detail);
    verdict.bot = botHandle(picked->GetGUID(), picked);
    queuedVerdict(verdict, seq);
}

// `h8::ApplyCcOrder`: the `.tb cc` work, leader = the bot's party leader.
void submitCrowdControl(fl::OrderRequest const& order, fl::OrderVerdict& verdict)
{
    Player* bot = botOf(order.bot.guid);
    if (!bot)
        return refuseVerdict(verdict, "not-a-bot", "no bot of the world has that guid now");
    ObjectGuid unit;
    if (!h3::ParseGuidText(order.arg, unit))
        return refuseVerdict(verdict, "bad-argument", "crowd control: a target guid (32 hex digits)");
    std::string const mark = order.words.empty() ? std::string() : order.words[0];
    std::string const family = order.words.size() > 1 ? order.words[1] : std::string();
    std::string code, detail;
    if (!h8::ApplyCcOrder(partyLeaderOf(bot), bot, mark, unit, family, code, &detail))
        return refuseVerdict(verdict, code, detail);
    syncVerdict(verdict);
}

// `h8::ClearCcOrder`: with no mark and no unit it clears the bot's own crowd-control mark (the bare `.tb cc <bot> clear`).
void submitCrowdControlClear(fl::OrderRequest const& order, fl::OrderVerdict& verdict)
{
    Player* bot = botOf(order.bot.guid);
    if (!bot)
        return refuseVerdict(verdict, "not-a-bot", "no bot of the world has that guid now");
    std::string code, detail;
    if (!h8::ClearCcOrder(partyLeaderOf(bot), bot, std::string(), ObjectGuid(), code, &detail))
        return refuseVerdict(verdict, code, detail);
    syncVerdict(verdict);
}

// `place::HandleChat`: the chat form of `.tb cmd place|rally|fallback`, for the player's bots; the replies go to that player. The console's own
// refusal travels back (a script reads `code`/`detail` from the verdict, not from the player's chat), and a script cannot use the `cursor` anchor:
// it completes on the player's minimap ping, so the order would answer DONE before anything was placed.
void submitPlace(fl::OrderRequest const& order, luabots::OrderPlan const& plan, fl::OrderVerdict& verdict)
{
    ObjectGuid guid;
    if (!h3::ParseGuidText(order.arg, guid))
        return refuseVerdict(verdict, "bad-argument", "place: the commander's guid (32 hex digits)");
    Player* player = ObjectAccessor::FindPlayer(guid);
    if (!player || !player->IsInWorld())
        return refuseVerdict(verdict, "bad-argument", "the player is not in the world");
    place::Refusal refused;
    if (!place::HandleChat(player, plan.arg, nullptr, &refused))
    {
        // Text that is not a place command is answered false with no code; the parse and world refusals carry the console's own words.
        if (refused.code.empty())
            return refuseVerdict(verdict, "bad-argument", "the words are not a place command for that player's bots");
        return refuseVerdict(verdict, refused.code, refused.detail);
    }
    syncVerdict(verdict);
}

// `run::PreflightStart` + `run::StartRun`: the bot is the run's leader, as `.tb run start` makes it. The provider runs the console's
// own start preflight with no handler: a script has the server console's authority, not a player's, so the player-only access rules
// pass exactly as they do for the console while every check the console still makes applies and the same codes travel back. The step is
// resolved there through `facts::ResolvePlacedStart` too, so a start on an event's hold moves back to the step that sends the ritual.
void submitRunStart(fl::OrderRequest const& order, luabots::OrderPlan const& plan, fl::OrderVerdict& verdict)
{
    Player* leader = playerInWorld(order.bot.guid);
    run::StartPreflight const check = run::PreflightStart(
        nullptr, leader, runLabel(order.bot.guid), order.arg,
        plan.hasFromStep ? DungeonRun::StartFrom::Step : DungeonRun::StartFrom::Beginning,
        plan.hasFromStep ? std::to_string(plan.fromStep) : std::string());
    if (!check.code.empty())
        return refuseVerdict(verdict, check.code, check.detail);
    run::StartOutcome const started = run::StartRun(leader, check.plan, GameTime::GetGameTimeMS(), check.fromStep);
    if (!started.code.empty())
        return refuseVerdict(verdict, started.code, started.detail);
    syncVerdict(verdict);
}

void submitRunStop(fl::OrderRequest const& order, fl::OrderVerdict& verdict)
{
    run::RunRec* rec = run::Find(coreGuid(order.bot.guid));
    std::string code, detail;
    if (!run::PreflightRunControl(nullptr, rec, runLabel(order.bot.guid), code, detail))
        return refuseVerdict(verdict, code, detail);
    run::StopOutcome const stopped = run::StopRun(*rec, GameTime::GetGameTimeMS(), luabots::ScriptStopReason(order.arg));
    if (!stopped.code.empty())
        return refuseVerdict(verdict, stopped.code, stopped.detail);
    // A stop asked in a fight waits for the fight; the ticket stays GIVEN until the run has really stopped.
    if (stopped.pending)
        return pendingStopVerdict(verdict, rec->leader);
    syncVerdict(verdict);
}

void submitRunState(fl::OrderRequest const& order, fl::OrderVerdict& verdict, luabots::RunStateOp op)
{
    run::RunRec* rec = run::Find(coreGuid(order.bot.guid));
    std::string code, detail;
    if (!run::PreflightRunControl(nullptr, rec, runLabel(order.bot.guid), code, detail))
        return refuseVerdict(verdict, code, detail);
    run::StateOutcome const state = luabots::ApplyRunState(op, *rec, GameTime::GetGameTimeMS(), run::PauseRun, run::ResumeRun);
    if (!state.code.empty())
        return refuseVerdict(verdict, state.code, state.detail);
    syncVerdict(verdict);
}

// One request, one verdict: the kill switch, then the verb table's route, then the world.
void submitOne(fl::OrderRequest const& order, fl::OrderVerdict& verdict)
{
    if (!g_available.load(std::memory_order_relaxed))
        return refuseVerdict(verdict, "disabled", "the bot API is not available");
    // The kill switch FIRST, as `.tb order` reads it: no order of this surface runs while tactical orders are off.
    if (!tactics::Enabled())
        return refuseVerdict(verdict, "disabled", "TortoiseBots.Orders.Tactical is 0");
    luabots::OrderPlan const plan = luabots::PlanOrder(order.verb, order.arg, order.words);
    if (!plan.refusalCode.empty())
        return refuseVerdict(verdict, plan.refusalCode, plan.refusalMessage);
    switch (plan.route)
    {
    case luabots::OrderRoute::Queue:
        return submitQueue(order, plan, verdict);
    case luabots::OrderRoute::Interrupt:
        return submitInterrupt(order, verdict);
    case luabots::OrderRoute::CrowdControl:
        return submitCrowdControl(order, verdict);
    case luabots::OrderRoute::CrowdControlClear:
        return submitCrowdControlClear(order, verdict);
    case luabots::OrderRoute::Place:
        return submitPlace(order, plan, verdict);
    case luabots::OrderRoute::RunStart:
        return submitRunStart(order, plan, verdict);
    case luabots::OrderRoute::RunStop:
        return submitRunStop(order, verdict);
    case luabots::OrderRoute::RunPause:
    case luabots::OrderRoute::RunResume:
    {
        luabots::RunStateOp op = luabots::RunStateOp::Pause;
        if (!luabots::RunStateOpFor(plan.route, op))
            return refuseVerdict(verdict, "unknown-verb", order.verb);
        return submitRunState(order, verdict, op);
    }
    case luabots::OrderRoute::Unknown:
        break;
    }
    refuseVerdict(verdict, "unknown-verb", order.verb);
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
        // A config-disabled provider keeps nothing; a shut-down one walks once more, because the engine asks for what it
        // still holds after available() turned false (the world is exiting and no tick follows).
        if (TakeMode(available(), g_shutdown.load(std::memory_order_relaxed)) == RunTake::Discard)
        {
            _stream.Clear();
            return;
        }
        // The run table's ring is the user's (`.tb run events`), so it is read, not drained: the cursor holds the newest seq
        // taken per record (leader + RunRec::runId). Every tick walks the rings, whether a listener exists or not (the engine
        // drops what nobody listens for), so the cursors always catch up. A record whose newest event is already read costs
        // one keyed lookup, ended or not. Rows flushed from a removed record (a stop and a restart in the same tick, a logout)
        // are already in the stream, so they go out first and a stop can never be lost to a restart.
        std::set<RunKey> live;
        std::vector<run::RunRec*> const records = run::All();
        for (run::RunRec* rec : records)
        {
            RunKey const key{halves(rec->leader), rec->runId};
            live.insert(key);
            if (_cursor.Seen(key.leader, key.runId) == rec->eventSeq)
                continue;
            PushRecord(*rec);
        }
        _cursor.Prune(live);

        std::vector<RunEventRow> rows;
        _stream.Take(rows);
        out.reserve(out.size() + rows.size());
        for (RunEventRow const& row : rows)
            toEngine(row, out.emplace_back());
    }

    // B2: one verdict per request, in call order (the engine matches them by ticket). The routes live above; the verdict of a
    // synchronous verb is the answer (seq 0), of a queued one the queue's sequence number, and a refusal its pre-flight code.
    void submit(std::vector<fl::OrderRequest> const& orders, std::vector<fl::OrderVerdict>& verdicts) override
    {
        verdicts.reserve(verdicts.size() + orders.size());
        for (fl::OrderRequest const& order : orders)
        {
            fl::OrderVerdict& verdict = verdicts.emplace_back();
            verdict.ticket = order.ticket;
            submitOne(order, verdict);
        }
    }

    // B2: one outcome text per seq, in the order asked: "" while the order runs, `ok`, `fail:<code>[ msg]`. The ring is written
    // where BeforeEngineTick writes the order's result (queued, the run's word, a pending interrupt's retry, the run's cancel).
    void outcomes(std::vector<uint32_t> const& seqs, std::vector<std::string>& results) override
    {
        sweepPendingStops();
        results.reserve(results.size() + seqs.size());
        for (uint32_t seq : seqs)
        {
            std::string word;
            bool const known = h3::OrderOutcome(seq, word);
            results.push_back(luabots::OutcomeText(known, word));
        }
    }

private:
    // Pushes the record's ring entries the cursor has not seen, in ring order, onto the stream (which numbers them and
    // bounds itself). Skipped kinds still advance the cursor (the engine does not need them, and a later pass must not
    // re-read them).
    void PushRecord(run::RunRec const& rec)
    {
        GuidHalves const leader = halves(rec.leader);
        HandleRow leaderAt;
        bool haveLeader = false;
        for (run::RunEvent const& event : rec.events)
        {
            if (!_cursor.Admit(leader, rec.runId, event.seq))
                continue;
            int const kind = RunKind(event.kind);
            if (kind == RunKindSkip)
                continue;
            if (!haveLeader)
            {
                leaderAt = playerAt(rec.leader);
                haveLeader = true;
            }
            _stream.Push(kind, leaderAt, rec.planName, event.step, event.leg, event.why);
        }
    }

public:
    // The record is about to be removed (run::Remove calls the flush listener first). Its unread events are taken now,
    // while the record is whole, and handed out by the next takeRunEvents: nothing of the replaced or logged-out run is
    // lost. A config-disabled provider keeps nothing; the stream bounds itself and reports what it dropped.
    void Flush(run::RunRec const& rec)
    {
        if (!KeepFlushed(available(), g_shutdown.load(std::memory_order_relaxed)))
            return;
        PushRecord(rec);
    }

    size_t Pending() const { return _stream.Pending(); }   // the rows still waiting for a take (the shutdown log line)

private:
    RunCursor _cursor;
    RunEventStream _stream;   // the rows the engine has not taken yet (world thread only)
};

// The one provider (static lifetime, like the engine's registration: never unregistered, so it must outlive the world).
TbfBotProvider& Provider()
{
    static TbfBotProvider provider;
    return provider;
}

// The run module's flush listener (TbRun.h): the provider takes a removed record's unread events before the record dies.
void FlushRun(run::RunRec const& rec)
{
    Provider().Flush(rec);
}
}  // namespace

void Register()
{
    bool expected = false;
    if (g_registered.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
    {
        // Static lifetime, never unregistered (BotProvider.h / docs/BOT-API-NOTES.md): a server shutdown only makes
        // available() false, and the engine empties its snapshot on the next tick. available() itself follows
        // TortoiseBots.Enable, set on the world thread at config load (SetEnabled): a disabled module has no bot API.
        fl::registerBotProvider(&Provider());
        run::SetFlushListener(&FlushRun);
    }
}

void SetEnabled(bool enabled)
{
    // Finding 8: one atomic word, read from map threads; the world thread writes it after every config load. A shutdown is
    // final: a later config load never makes the API available again.
    if (g_shutdown.load(std::memory_order_relaxed))
        return;
    g_available.store(enabled, std::memory_order_relaxed);
}

void Shutdown()
{
    sLog.outString("TortoiseBots: Lua provider shutdown, %zu run events held for the engine's final take", Provider().Pending());
    g_shutdown.store(true, std::memory_order_relaxed);
    g_available.store(false, std::memory_order_release);
}

void Invalidate(ObjectGuid const& bot)
{
    if (!g_available.load(std::memory_order_relaxed))
        return;   // nothing reads the cache while the API is off
    std::lock_guard<std::mutex> lock(g_invalidMutex);
    g_invalid.insert(halves(bot));
}
}  // namespace luabots
}  // namespace TortoiseBots

#endif  // TORTOISEBOTS_SLICE1 && TBF_WITH_FOREVER_LUA
