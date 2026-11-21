// Issue #15: `place`, `rally here` and `fall back` (see host/cmd/TbPlace.h for the surface and TbPlacePure.h for the geometry). Built with
// TORTOISEBOTS_SLICE1 only: without the engine nothing can be placed, and `.tb cmd` already answers `engine-not-built` (TbH3Off.cpp answers for the whole
// command, shift-click included).
//
// One command = one judgement: the binding is read with the commander's own check (`cmd::ResolveBinding` + `cmd::IsCommandedBy`), every slot is snapped to
// the floor with GetHeightCompat and checked with the same PathGenerator the move judge reads, and nothing is queued unless that bot's slot survived.
// The bots then run the module's own `come` order (TbOrders.cpp): stay position written at the slot, stay movement, a fresh ordered walk and the AI reset,
// so the order also drops the bot's target. The hold is kept here so a bot that lost its slot (combat dragged it past the engine's stay reach, a knockback)
// is walked back without being told again.
#include "host/cmd/TbPlace.h"

#include "Chat.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "compat/botpch_forever.h"

#include "compat/TbCompat_Unit.h"
#include "host/TbH3.h"
#include "host/TbOrdersApi.h"
#include "host/cmd/TbCmdBinding.h"
#include "host/run/TbRun.h"
#include "host/cmd/TbPlacePure.h"

#include "GameTime.h"
#include "GridDefines.h"
#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "MoveSpline.h"
#include "ObjectAccessor.h"
#include "PathGenerator.h"
#include "Player.h"
#include "Unit.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include "playerbot/PlayerbotAI.h"
#include "PlayerbotAIStorage.h"

namespace TortoiseBots
{
namespace place
{
namespace
{
using h3::Rec;      // the reply record builder (TbH3.h): every line here is a `cmd` record

// How often a bot that lost its slot outside combat is walked back, at the most. The engine's own stay walk handles the small drift; this is the net
// under the cases it gives up in (`return to stay position` drops a stay point past reactDistance; a knockback lands a bot on another ledge).
constexpr uint32 kWalkBackEveryMs = 5000;
// The floor search under a slot: wide enough for a ledge or a stair, narrow enough never to find another floor of the map.
constexpr float kGroundSearchYd = 25.0f;
// A path that ends farther than this from the slot did not reach it.
constexpr float kPathReachYd = 3.0f;
// `fall back` forms in the normal gap.
constexpr Gap kFallbackGap = Gap::Normal;
// A commander farther than this from a stored rally point forms the group towards the point instead of by its own facing.
constexpr float kRallyNearYd = 5.0f;

struct Row
{
    ObjectGuid bot;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    uint32 map = 0;
    uint32 instance = 0;
    int slot = 0;
    uint32 seq = 0;         // the `come` order that put the bot on the slot (a newer order that left it off stay releases the row)
    Rank rank = Rank::Melee;
    uint32 walkMs = 0;      // when the walk back was last queued for this row
};

struct Hold
{
    ObjectGuid commander;
    bool fallback = false;
    std::vector<Row> rows;
};

struct RallyPoint
{
    bool set = false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    uint32 map = 0;
    uint32 instance = 0;
};

struct Pending
{
    ObjectGuid commander;
    uint32 deadline = 0;
    Shape shape = Shape::Close;
    Gap gap = Gap::Normal;
    std::vector<WhoToken> who;
    h3::Words args;         // the command's words and token: the completion and the timeout answer with the same `#token`
};

std::map<uint32, Hold>& Holds()
{
    static std::map<uint32, Hold> holds;
    return holds;
}

std::map<uint32, RallyPoint>& Rallies()
{
    static std::map<uint32, RallyPoint> rallies;
    return rallies;
}

std::map<uint32, Pending>& Pendings()
{
    static std::map<uint32, Pending> pendings;
    return pendings;
}

uint32 NowMs() { return GameTime::GetGameTimeMS(); }

bool Due(uint32 now, uint32 deadline) { return int32(now - deadline) >= 0; }

char const* ClassWord(uint8 cls)
{
    switch (cls)
    {
        case CLASS_WARRIOR: return "warrior";
        case CLASS_PALADIN: return "paladin";
        case CLASS_HUNTER: return "hunter";
        case CLASS_ROGUE: return "rogue";
        case CLASS_PRIEST: return "priest";
        case CLASS_SHAMAN: return "shaman";
        case CLASS_MAGE: return "mage";
        case CLASS_WARLOCK: return "warlock";
        case CLASS_DRUID: return "druid";
    }
    return "";
}

// A bot's place in the slot order. The tank and healer roles come from the engine's own reads; a damage bot is melee or ranged by its kit (the engine's
// IsRanged, which itself falls back to the class table when the bot has no brain yet).
Rank RankOf(Player* bot)
{
    if (PlayerbotAI::IsTank(bot))
        return Rank::Tank;
    if (PlayerbotAI::IsHeal(bot))
        return Rank::Healer;
    if (PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot))
        if (ai->IsRanged(bot))
            return Rank::Ranged;
    switch (bot->GetClass())
    {
        case CLASS_PALADIN:
        case CLASS_WARRIOR:
        case CLASS_ROGUE:
        case CLASS_DRUID:       // no brain: no form to read, so it stands in the melee row
            return Rank::Melee;
    }
    return Rank::Ranged;
}

BotInfo InfoOf(Player* bot)
{
    BotInfo info;
    info.name = bot->GetName();
    info.className = Lower(ClassWord(bot->GetClass()));
    info.rank = RankOf(bot);
    info.group = uint32(bot->GetSubGroup()) + 1;
    return info;
}

// The bot can walk to the point: the same PathGenerator the move judge reads, a path of at least two points that reaches the slot.
bool Reachable(Player* bot, float x, float y, float z)
{
    float const dx = bot->GetPositionX() - x, dy = bot->GetPositionY() - y, dz = bot->GetPositionZ() - z;
    if (dx * dx + dy * dy < 1.0f && std::fabs(dz) < 2.0f)
        return true;
    PathFinder path(bot);
    PathCalculateCompat(path, G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()), G3D::Vector3(x, y, z), false);
    uint32 const type = PathTypeCompat(path);
    if (type & PATHFIND_NOPATH)
        return false;
    if (PathPointsCompat(path).size() < 2)
        return false;
    G3D::Vector3 const end = PathActualEndCompat(path);
    float const ex = end.x - x, ey = end.y - y, ez = end.z - z;
    return std::sqrt(ex * ex + ey * ey + ez * ez) <= kPathReachYd;
}

// A bot a dungeon run drives: the run's leader or one of the members it bound. `.tb run` owns their movement, so a place hold never walks them (its `come`
// would read as an outside order and pause the run).
bool InRun(Player* bot)
{
    for (run::RunRec* rec : run::All())
    {
        if (!rec || rec->stopped || rec->run.state == DungeonRun::State::Done)
            continue;
        if (rec->leader == bot->GetGUID() || rec->bound.count(bot->GetGUID()) != 0)
            return true;
    }
    return false;
}

// The commander's binding: every bot it commands, the binding's lead first.
struct Binding
{
    ObjectGuid lead;
    std::vector<ObjectGuid> bots;
};

bool ReadBinding(ObjectGuid commander, Binding& binding)
{
    std::vector<ObjectGuid> members;
    if (!cmd::ResolveBinding(commander, binding.lead, members) || binding.lead.IsEmpty())
        return false;
    binding.bots = std::move(members);
    if (std::find(binding.bots.begin(), binding.bots.end(), binding.lead) == binding.bots.end())
        binding.bots.insert(binding.bots.begin(), binding.lead);
    return true;
}

// The anchor of a shape: the four points the pure FrameFor needs, plus the map and the floor to search from.
struct AnchorFacts
{
    Anchor kind = Anchor::Here;
    Vec2 player;
    Vec2 playerFront{ 0.0f, 1.0f };
    Vec2 target;
    float targetHalf = 0.0f;
    Vec2 cursor;
    float z = 0.0f;
    uint32 map = 0;
    uint32 instance = 0;
};

bool ResolveAnchor(Player* commander, Anchor kind, bool haveCursor, Vec2 cursor, AnchorFacts& facts, std::string& code, std::string& detail)
{
    if (!commander->IsInWorld() || commander->IsBeingTeleported() || !commander->FindMap())
    {
        code = "teleporting";
        detail = "the commander is between maps";
        return false;
    }
    facts.kind = kind;
    facts.map = commander->GetMapId();
    facts.instance = commander->GetInstanceId();
    facts.player = { commander->GetPositionX(), commander->GetPositionY() };
    facts.z = commander->GetPositionZ();
    float const ori = commander->GetOrientation();
    facts.playerFront = { std::sin(ori), std::cos(ori) };      // the core's own facing: 0 = north, forward = (sin, cos)
    switch (kind)
    {
        case Anchor::Here:
            return true;
        case Anchor::Cursor:
            if (!haveCursor)
            {
                code = "bad-argument";
                detail = "the cursor anchor needs the player's minimap ping";
                return false;
            }
            facts.cursor = cursor;
            return true;
        case Anchor::Target:
        {
            ObjectGuid const guid = commander->GetTarget();
            if (guid.IsEmpty())
            {
                code = "no-selection";
                detail = "the target anchor needs the commander's target (a creature)";
                return false;
            }
            Unit* unit = ObjectAccessor::GetUnit(*commander, guid);
            if (!unit || !unit->IsInWorld())
            {
                code = "no-selection";
                detail = "the commander's target is not in the world";
                return false;
            }
            if (unit == commander || unit->IsPlayer())
            {
                code = "bad-target";
                detail = "the target anchor needs a creature: a player or a bot has no size to stand round";
                return false;
            }
            if (unit->GetMapId() != facts.map || unit->GetInstanceId() != facts.instance)
            {
                code = "other-map";
                detail = unit->GetName() + " is not on the commander's map and instance";
                return false;
            }
            facts.target = { unit->GetPositionX(), unit->GetPositionY() };
            facts.targetHalf = std::max(0.0f, unit->GetCombatReach());
            facts.z = unit->GetPositionZ();
            return true;
        }
    }
    return false;
}

bool QueueCome(Player* bot, float x, float y, float z, uint32& seq, std::string& code, std::string& detail)
{
    h3::OrderSpec spec;
    spec.verb = "come";
    spec.x = x;
    spec.y = y;
    spec.z = z;
    spec.map = bot->GetMapId();
    return h3::QueueOrder(bot, spec, code, detail, seq);
}

bool QueueFollow(Player* bot, uint32& seq, std::string& code, std::string& detail)
{
    h3::OrderSpec spec;
    spec.verb = "follow";
    return h3::QueueOrder(bot, spec, code, detail, seq);
}

// The bots a command moves, in the slot order, and the rows that cannot take a slot at all.
struct Picked
{
    std::vector<Player*> bots;
    std::vector<BotInfo> info;
    std::vector<Rec> refused;
};

// Resolves the who words against the commander's own bots. A word that names no bot and no filter is a typed error (a typo never places nobody
// silently); a bound bot that cannot be placed is a refused row, never a whole-command refusal.
bool PickBots(Player* commander, Binding const& binding, std::vector<WhoToken> const& who, std::string const& verb, Picked& picked,
    std::string& code, std::string& detail)
{
    std::vector<std::pair<Player*, BotInfo>> candidates;
    for (ObjectGuid guid : binding.bots)
    {
        Player* bot = ObjectAccessor::FindPlayer(guid);
        if (!bot || !bot->IsInWorld())
        {
            Rec rec("cmd");
            rec.S("bot", h3::GuidText(guid)).S("verb", verb).S("status", "refused")
                .S("code", "no-character").T("msg", "the bound bot is not in the world");
            picked.refused.push_back(std::move(rec));
            continue;
        }
        if (!cmd::IsCommandedBy(commander, bot))
        {
            Rec rec("cmd");
            rec.S("bot", bot->GetName()).S("verb", verb).S("status", "refused")
                .S("code", "not-in-group").T("msg", "the bot does not answer to this commander any more (.tb master)");
            picked.refused.push_back(std::move(rec));
            continue;
        }
        candidates.emplace_back(bot, InfoOf(bot));
    }
    for (WhoToken const& token : who)
    {
        if (token.kind != WhoKind::Name)
            continue;
        bool found = false;
        for (auto const& [bot, info] : candidates)
            if (Lower(bot->GetName()) == Lower(token.word))
            {
                found = true;
                break;
            }
        if (!found)
        {
            code = "bad-target";
            detail = token.word + " is not one of the bots you command";
            return false;
        }
    }
    std::vector<size_t> order;
    for (size_t i = 0; i < candidates.size(); ++i)
        if (Selected(who, candidates[i].second))
            order.push_back(i);
    if (order.empty())
    {
        code = "no-bots";
        detail = "none of the bots you command matches that selection";
        return false;
    }
    // The slot order: tanks first, then melee, ranged, healers; the name breaks a tie so one command always builds the same slots.
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b)
    {
        return RankBefore(candidates[a].second.rank, candidates[a].second.name, candidates[b].second.rank, candidates[b].second.name);
    });
    for (size_t index : order)
    {
        picked.bots.push_back(candidates[index].first);
        picked.info.push_back(candidates[index].second);
    }
    return true;
}

void StoreHold(ObjectGuid commander, bool fallback, std::vector<Row> rows)
{
    Hold& hold = Holds()[commander.GetCounter()];
    hold.commander = commander;
    hold.fallback = fallback;
    hold.rows = std::move(rows);
    if (hold.rows.empty())
        Holds().erase(commander.GetCounter());
}

void DropRows(uint32 commander, std::vector<ObjectGuid> const& bots)
{
    auto it = Holds().find(commander);
    if (it == Holds().end())
        return;
    for (ObjectGuid guid : bots)
        it->second.rows.erase(std::remove_if(it->second.rows.begin(), it->second.rows.end(),
            [guid](Row const& row) { return row.bot == guid; }), it->second.rows.end());
    if (it->second.rows.empty())
        Holds().erase(it);
}

// Queues one `come` per bot and fills the per-bot records. Returns how many were queued.
uint32 PlaceRows(h3::Reply& reply, Player* commander, std::string const& verb, Picked& picked, std::vector<Slot> const& slots,
    Frame const& frame, AnchorFacts const& anchor, std::vector<Row>& rows, uint32& refused)
{
    Map* map = commander->FindMap();
    uint32 const now = NowMs();
    uint32 placed = 0;
    for (size_t i = 0; i < picked.bots.size() && i < slots.size(); ++i)
    {
        Player* bot = picked.bots[i];
        Rec rec("cmd");
        rec.S("bot", bot->GetName()).S("verb", verb).S("role", RankWord(picked.info[i].rank)).N("slot", int64(i));
        auto const refuse = [&](std::string const& code, std::string const& message)
        {
            rec.S("status", "refused").S("code", code).T("msg", message);
            reply.Line(rec);
            ++refused;
        };
        if (!bot->IsAlive())
        {
            refuse("dead", "a dead bot cannot walk to its slot");
            continue;
        }
        if (bot->GetMapId() != anchor.map || bot->GetInstanceId() != anchor.instance)
        {
            refuse("other-map", "the bot is not on the commander's map and instance");
            continue;
        }
        Vec2 const point = Place(frame, slots[i]);
        if (!Trinity::IsValidMapCoord(point.x, point.y))
        {
            refuse("no-ground", "the slot falls outside the map");
            continue;
        }
        float const dx = point.x - frame.centre.x, dy = point.y - frame.centre.y;
        if (std::sqrt(dx * dx + dy * dy) > kMaxRadiusYd)
        {
            refuse("too-far", "the slot is past the 35 yd ceiling");
            continue;
        }
        float const z = GetHeightCompat(map, point.x, point.y, anchor.z, true, kGroundSearchYd);
        if (!(z > INVALID_HEIGHT))
        {
            refuse("no-ground", "no floor under the slot");
            continue;
        }
        if (!Reachable(bot, point.x, point.y, z))
        {
            refuse("unreachable", "no walkable path to the slot");
            continue;
        }
        uint32 seq = 0;
        std::string code, message;
        if (!QueueCome(bot, point.x, point.y, z, seq, code, message))
        {
            refuse(code.empty() ? std::string("failed") : code, message);
            continue;
        }
        rec.S("status", "queued").Coord("pos", point.x, point.y, z).N("seq", int64(seq));
        reply.Line(rec);
        Row row;
        row.bot = bot->GetGUID();
        row.x = point.x;
        row.y = point.y;
        row.z = z;
        row.map = anchor.map;
        row.instance = anchor.instance;
        row.slot = int(i);
        row.seq = seq;
        row.rank = picked.info[i].rank;
        row.walkMs = now;
        rows.push_back(row);
        ++placed;
    }
    return placed;
}

void NoteOrder(Binding const& binding, std::string const& order, std::string const& result)
{
    cmd::NoteRunOrder(binding.lead, order, true, "", result);
}

// The reply of one shape placement. `anchorName` is the word the caller typed (`here`, `target`, `cursor`).
bool RunPlace(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding, Shape shape, Gap gap,
    AnchorFacts const& anchor, std::string const& anchorName, std::vector<WhoToken> const& who)
{
    Picked picked;
    std::string code, detail;
    if (!PickBots(commander, binding, who, "place", picked, code, detail))
        return h3::Fail(handler, args, "cmd", code, detail);

    Layout const layout = LayoutShape(shape, gap, int(picked.bots.size()), anchor.targetHalf);
    if (layout.tooFar)
        return h3::Fail(handler, args, "cmd", "too-far",
            "the ring for " + std::to_string(picked.bots.size()) + " bots (or round a target that size) would be wider than 35 yd: use a smaller gap or a row shape");

    Frame const frame = FrameFor(anchor.kind, layout, GapYd(gap), anchor.player, anchor.playerFront, anchor.target, anchor.targetHalf, anchor.cursor);

    h3::Reply reply(handler, args, "cmd");
    reply.Begin();
    Rec head("cmd");
    head.S("verb", "place").S("status", "accepted").N("bots", int64(picked.bots.size()))
        .S("shape", ShapeWord(shape)).S("gap", GapWord(gap)).S("anchor", anchorName);
    if (IsRing(shape))
        head.F("radius", layout.radius, 1);
    head.N("slots", int64(layout.slots.size()));
    reply.Line(head);

    uint32 refused = uint32(picked.refused.size());
    for (Rec const& rec : picked.refused)
        reply.Line(rec);
    std::vector<Row> rows;
    uint32 const placed = PlaceRows(reply, commander, "place", picked, layout.slots, frame, anchor, rows, refused);
    StoreHold(commander->GetGUID(), false, std::move(rows));
    NoteOrder(binding, "place " + std::string(ShapeWord(shape)) + " " + GapWord(gap) + " " + anchorName, "placed " + std::to_string(placed));

    Player* lead = ObjectAccessor::FindPlayer(binding.lead);
    Rec end("cmd");
    end.S("verb", "place").S("lead", lead ? lead->GetName() : h3::GuidText(binding.lead))
        .N("bots", int64(picked.bots.size())).N("placed", int64(placed)).N("refused", int64(refused));
    reply.End(end);
    return true;
}

// `place follow [who...]`: the selected bots go back to following and their slot is released.
bool RunPlaceFollow(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding, std::vector<WhoToken> const& who)
{
    Picked picked;
    std::string code, detail;
    if (!PickBots(commander, binding, who, "place", picked, code, detail))
        return h3::Fail(handler, args, "cmd", code, detail);

    h3::Reply reply(handler, args, "cmd");
    reply.Begin();
    Rec head("cmd");
    head.S("verb", "place").S("status", "accepted").B("follow", true).N("bots", int64(picked.bots.size()));
    reply.Line(head);
    uint32 released = 0, refused = uint32(picked.refused.size());
    std::vector<ObjectGuid> freed;
    for (Rec const& rec : picked.refused)
        reply.Line(rec);
    for (Player* bot : picked.bots)
    {
        Rec rec("cmd");
        rec.S("bot", bot->GetName()).S("verb", "place").B("follow", true);
        uint32 seq = 0;
        std::string fail, message;
        if (!QueueFollow(bot, seq, fail, message))
        {
            rec.S("status", "refused").S("code", fail.empty() ? std::string("failed") : fail).T("msg", message);
            reply.Line(rec);
            ++refused;
            continue;
        }
        rec.S("status", "queued").N("seq", int64(seq));
        reply.Line(rec);
        freed.push_back(bot->GetGUID());
        ++released;
    }
    DropRows(commander->GetGUID().GetCounter(), freed);
    NoteOrder(binding, "place follow", "released " + std::to_string(released));

    Player* lead = ObjectAccessor::FindPlayer(binding.lead);
    Rec end("cmd");
    end.S("verb", "place").S("lead", lead ? lead->GetName() : h3::GuidText(binding.lead))
        .N("bots", int64(picked.bots.size())).N("released", int64(released)).N("refused", int64(refused));
    reply.End(end);
    return true;
}

// `place <shape> ...`: parse the words, resolve the anchor, and (cursor) park the request for the player's ping.
bool HandlePlace(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding)
{
    static char const* const usage =
        "place <close|circle|arc|spread|line|column|spear|arrow> [tight|normal|wide] [here|target|cursor] [who...] | place follow [who...]";
    if (args.w.size() <= 1)
        return h3::Fail(handler, args, "cmd", "missing-argument", usage);

    Shape shape = Shape::Close;
    Gap gap = Gap::Normal;
    Anchor anchor = Anchor::Here;
    std::vector<WhoToken> who;
    size_t pos = 1;
    if (Lower(args.w[pos]) == "follow")
    {
        ++pos;
        for (; pos < args.w.size(); ++pos)
        {
            WhoToken token;
            ParseWho(args.w[pos], token);
            who.push_back(token);
        }
        return RunPlaceFollow(handler, args, commander, binding, who);
    }
    if (!ParseShape(args.w[pos], shape))
        return h3::Fail(handler, args, "cmd", "bad-argument",
            args.w[pos] + " is not a shape: " + std::string("close, circle, arc, spread, line, column, spear, arrow, or follow"));
    ++pos;
    bool haveGap = false, haveAnchor = false;
    for (; pos < args.w.size(); ++pos)
    {
        Gap parsedGap;
        Anchor parsedAnchor;
        if (ParseGap(args.w[pos], parsedGap))
        {
            if (haveGap)
                return h3::Fail(handler, args, "cmd", "duplicate", "the gap is given twice");
            gap = parsedGap;
            haveGap = true;
            continue;
        }
        if (ParseAnchor(args.w[pos], parsedAnchor))
        {
            if (haveAnchor)
                return h3::Fail(handler, args, "cmd", "duplicate", "the anchor is given twice");
            anchor = parsedAnchor;
            haveAnchor = true;
            continue;
        }
        break;      // the who list starts here
    }
    for (; pos < args.w.size(); ++pos)
    {
        WhoToken token;
        ParseWho(args.w[pos], token);
        who.push_back(token);
    }

    if (anchor == Anchor::Cursor)
    {
        // The slots cannot be known before the ping: park the request and answer `pending=yes`; the packet hook (or the timeout) answers again.
        Pending pending;
        pending.commander = commander->GetGUID();
        pending.deadline = NowMs() + uint32(kCursorWaitSeconds) * 1000u;
        pending.shape = shape;
        pending.gap = gap;
        pending.who = who;
        pending.args = args;
        Pendings()[commander->GetGUID().GetCounter()] = pending;

        h3::Reply reply(handler, args, "cmd");
        reply.Begin();
        Rec head("cmd");
        head.S("verb", "place").S("status", "waiting").S("anchor", "cursor")
            .S("shape", ShapeWord(shape)).S("gap", GapWord(gap)).N("wait", int64(kCursorWaitSeconds));
        reply.Line(head);
        Player* lead = ObjectAccessor::FindPlayer(binding.lead);
        Rec end("cmd");
        end.S("verb", "place").S("lead", lead ? lead->GetName() : h3::GuidText(binding.lead)).B("pending", true);
        reply.End(end);
        return true;
    }

    AnchorFacts facts;
    std::string code, detail;
    if (!ResolveAnchor(commander, anchor, false, {}, facts, code, detail))
        return h3::Fail(handler, args, "cmd", code, detail);
    return RunPlace(handler, args, commander, binding, shape, gap, facts, AnchorWord(anchor), who);
}

// `fallback` / `fall back` / `back`: every bot drops its target, runs to the rally point (or the commander) and forms up there.
bool HandleFallback(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding)
{
    if (args.w.size() > 1)
        return h3::Fail(handler, args, "cmd", "unexpected-argument", args.w[1]);
    AnchorFacts facts;
    std::string code, detail;
    if (!ResolveAnchor(commander, Anchor::Here, false, {}, facts, code, detail))
        return h3::Fail(handler, args, "cmd", code, detail);

    // The rally point the commander named, while it is on the same map and instance; else where the commander stands now.
    Vec2 centre{ facts.player.x, facts.player.y };
    float z = facts.z;
    bool stored = false;
    if (auto it = Rallies().find(commander->GetGUID().GetCounter()); it != Rallies().end())
    {
        RallyPoint const& rally = it->second;
        if (rally.set && rally.map == facts.map && rally.instance == facts.instance)
        {
            centre = { rally.x, rally.y };
            z = rally.z;
            stored = true;
        }
    }
    facts.z = z;

    Picked picked;
    if (!PickBots(commander, binding, {}, "fallback", picked, code, detail))
        return h3::Fail(handler, args, "cmd", code, detail);

    FallbackCounts counts;
    for (BotInfo const& info : picked.info)
    {
        switch (info.rank)
        {
            case Rank::Tank: ++counts.tanks; break;
            case Rank::Melee: ++counts.melee; break;
            case Rank::Ranged: ++counts.ranged; break;
            case Rank::Healer: ++counts.healers; break;
        }
    }
    std::vector<Slot> const slots = FallbackSlots(counts, kFallbackGap);

    // Tanks face the threat: the commander's facing when it stands on the point, else the way it is looking from behind (towards the point).
    float const dx = centre.x - facts.player.x, dy = centre.y - facts.player.y;
    Frame frame;
    frame.centre = centre;
    frame.front = std::sqrt(dx * dx + dy * dy) > kRallyNearYd ? Normalized({ dx, dy }, facts.playerFront) : Normalized(facts.playerFront, { 0.0f, 1.0f });

    h3::Reply reply(handler, args, "cmd");
    reply.Begin();
    Rec head("cmd");
    head.S("verb", "fallback").S("status", "accepted").N("bots", int64(picked.bots.size()))
        .S("gap", GapWord(kFallbackGap)).S("from", stored ? "memory" : "commander")
        .Coord("rally", centre.x, centre.y, z).N("slots", int64(slots.size()));
    reply.Line(head);
    uint32 refused = uint32(picked.refused.size());
    for (Rec const& rec : picked.refused)
        reply.Line(rec);
    std::vector<Row> rows;
    uint32 const placed = PlaceRows(reply, commander, "fallback", picked, slots, frame, facts, rows, refused);
    StoreHold(commander->GetGUID(), true, std::move(rows));
    NoteOrder(binding, "fallback", "formed " + std::to_string(placed) + " of " + std::to_string(picked.bots.size()));

    Player* lead = ObjectAccessor::FindPlayer(binding.lead);
    Rec end("cmd");
    end.S("verb", "fallback").S("lead", lead ? lead->GetName() : h3::GuidText(binding.lead))
        .N("bots", int64(picked.bots.size())).N("placed", int64(placed)).N("refused", int64(refused));
    reply.End(end);
    return true;
}

// `rally here`: the fall-back point is where the commander stands. Memory only; nothing moves.
bool HandleRally(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding)
{
    if (args.w.size() <= 1)
        return h3::Fail(handler, args, "cmd", "missing-argument", "rally here");
    if (Lower(args.w[1]) != "here")
        return h3::Fail(handler, args, "cmd", "bad-argument", "the only rally point is `here` (where you stand)");
    if (args.w.size() > 2)
        return h3::Fail(handler, args, "cmd", "unexpected-argument", args.w[2]);
    AnchorFacts facts;
    std::string code, detail;
    if (!ResolveAnchor(commander, Anchor::Here, false, {}, facts, code, detail))
        return h3::Fail(handler, args, "cmd", code, detail);
    RallyPoint& rally = Rallies()[commander->GetGUID().GetCounter()];
    rally.set = true;
    rally.x = facts.player.x;
    rally.y = facts.player.y;
    rally.z = facts.z;
    rally.map = facts.map;
    rally.instance = facts.instance;
    NoteOrder(binding, "rally here", "rally point set");

    h3::Reply reply(handler, args, "cmd");
    reply.Begin();
    Rec rec("cmd");
    rec.S("verb", "rally").S("status", "accepted").S("lead", commander->GetName())
        .Coord("pos", rally.x, rally.y, rally.z).N("map", int64(rally.map)).N("inst", int64(rally.instance));
    reply.Line(rec);
    Rec end("cmd");
    end.S("verb", "rally").N("set", int64(1));
    reply.End(end);
    return true;
}

// `resume`: end a fall back and put the bots that formed up back on follow. A place hold is not touched (that is `place follow` / `follow`).
bool HandleResume(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding)
{
    if (args.w.size() > 1)
        return h3::Fail(handler, args, "cmd", "unexpected-argument", args.w[1]);
    uint32 const key = commander->GetGUID().GetCounter();
    auto it = Holds().find(key);
    if (it == Holds().end() || !it->second.fallback || it->second.rows.empty())
        return h3::Fail(handler, args, "cmd", "no-fallback", "the bots are not holding a fall back (the command never formed one, or an order already ended it)");

    h3::Reply reply(handler, args, "cmd");
    reply.Begin();
    Rec head("cmd");
    head.S("verb", "resume").S("status", "accepted").N("bots", int64(it->second.rows.size()));
    reply.Line(head);
    uint32 released = 0, refused = 0;
    std::vector<ObjectGuid> freed;
    std::vector<Row> const rows = it->second.rows;
    for (Row const& row : rows)
    {
        Player* bot = ObjectAccessor::FindPlayer(row.bot);
        if (!bot || !bot->IsInWorld())
        {
            freed.push_back(row.bot);
            continue;
        }
        Rec rec("cmd");
        rec.S("bot", bot->GetName()).S("verb", "resume").S("role", RankWord(row.rank)).N("slot", int64(row.slot));
        uint32 seq = 0;
        std::string code, detail;
        if (!QueueFollow(bot, seq, code, detail))
        {
            rec.S("status", "refused").S("code", code.empty() ? std::string("failed") : code).T("msg", detail);
            reply.Line(rec);
            ++refused;
            continue;
        }
        rec.S("status", "queued").N("seq", int64(seq));
        reply.Line(rec);
        freed.push_back(row.bot);
        ++released;
    }
    DropRows(key, freed);
    NoteOrder(binding, "resume", "released " + std::to_string(released));

    Rec end("cmd");
    end.S("verb", "resume").N("bots", int64(rows.size())).N("released", int64(released)).N("refused", int64(refused));
    reply.End(end);
    return true;
}

bool IsPlaceVerb(std::string const& word)
{
    return word == "place" || word == "rally" || word == "fallback" || word == "back" || word == "resume" || word == "fall";
}

// The chat form only takes the bare aliases when the whole message is the command: a commander saying "back" or "rally" in party chat means the word,
// and an ordinary sentence must never become an order. `place ...` is unambiguous, so a malformed one answers with a typed error.
bool ChatWordsAreCommand(h3::Words const& args)
{
    if (args.w.empty())
        return false;
    std::string const verb = Lower(args.w[0]);
    if (verb == "place")
        return true;
    if (verb == "fall")
        return args.w.size() == 2 && Lower(args.w[1]) == "back";
    if (verb == "rally")
        return args.w.size() == 2 && Lower(args.w[1]) == "here";
    return (verb == "fallback" || verb == "back" || verb == "resume") && args.w.size() == 1;
}

// The pending cursor request completes: the point is known now, the command runs with it and answers with the same `#token`.
void CompleteCursor(ChatHandler* handler, Player* commander, Pending const& pending, Vec2 cursor)
{
    Binding binding;
    if (!ReadBinding(commander->GetGUID(), binding))
    {
        h3::Fail(handler, pending.args, "cmd", "not-bound", "the binding ended while the command waited for the ping: no bot was moved");
        return;
    }
    AnchorFacts facts;
    std::string code, detail;
    if (!ResolveAnchor(commander, Anchor::Cursor, true, cursor, facts, code, detail))
    {
        h3::Fail(handler, pending.args, "cmd", code, detail);
        return;
    }
    RunPlace(handler, pending.args, commander, binding, pending.shape, pending.gap, facts, "cursor", pending.who);
}
}

bool Handle(ChatHandler* handler, h3::Words const& args)
{
    if (args.w.empty() || !IsPlaceVerb(Lower(args.w[0])))
        return false;
    if (args.badToken)
        return h3::Fail(handler, args, "cmd", "bad-token", "a token starts with # and holds 1-32 characters of [A-Za-z0-9_.:-]");

    Player* commander = h3::SenderPlayer(handler);
    if (!commander)
        return h3::Fail(handler, args, "cmd", "needs-player-sender",
            "place, rally and fall back address the caller's own bots; run them from a player character");
    Binding binding;
    if (!ReadBinding(commander->GetGUID(), binding))
        return h3::Fail(handler, args, "cmd", "not-bound", "you have no bound bots (`.tb master <bot|party> <commander>`)");

    std::string const verb = Lower(args.w[0]);
    if (verb == "place")
        return HandlePlace(handler, args, commander, binding);
    if (verb == "fall" || verb == "fallback" || verb == "back")
    {
        // `fall back`: drop the second word and run the one verb.
        h3::Words rest = args;
        if (verb == "fall")
        {
            if (rest.w.size() < 2)
                return h3::Fail(handler, args, "cmd", "missing-argument", "fall back");
            rest.w.erase(rest.w.begin() + 1);
        }
        rest.w[0] = "fallback";
        return HandleFallback(handler, rest, commander, binding);
    }
    if (verb == "rally")
        return HandleRally(handler, args, commander, binding);
    return HandleResume(handler, args, commander, binding);
}

bool IsPlaceText(std::string const& text)
{
    h3::Words const args = h3::Split(text);
    if (args.w.empty() || !IsPlaceVerb(Lower(args.w[0])))
        return false;
    return ChatWordsAreCommand(args);
}

bool HandleChat(Player* sender, std::string const& text)
{
    if (!sender || !sender->GetSession() || !IsPlaceText(text))
        return false;
    // Only a commander's chat is an order: anybody else's "back" or "place ..." is ordinary conversation and is left alone.
    ObjectGuid lead;
    std::vector<ObjectGuid> members;
    if (!cmd::ResolveBinding(sender->GetGUID(), lead, members) || lead.IsEmpty())
        return false;
    h3::Words const args = h3::Split(text);
    ChatHandler handler(sender->GetSession());
    return Handle(&handler, args);
}

void OnPacket(WorldSession* session, WorldPacket& packet)
{
    if (!session || packet.GetOpcode() != CMSG_MINIMAP_PING)
        return;
    Player* commander = session->GetPlayer();
    if (!commander)
        return;
    auto it = Pendings().find(commander->GetGUID().GetCounter());
    if (it == Pendings().end())
        return;
    CursorPoint point;
    if (!ParseMinimapPing(packet.data(), packet.size(), point))
        return;
    if (!Trinity::IsValidMapCoord(point.x, point.y))
        return;
    Pending const pending = it->second;
    Pendings().erase(it);
    ChatHandler handler(session);
    CompleteCursor(&handler, commander, pending, { point.x, point.y });
}

void NoteOrdered(ObjectGuid commander, std::string const& verb)
{
    uint32 const key = commander.GetCounter();
    auto it = Holds().find(key);
    if (it == Holds().end())
        return;
    // `follow` releases every hold; the orders that end a fall back end only that one (a place hold survives an attack).
    if (verb == "follow")
        Holds().erase(it);
    else if (it->second.fallback && (verb == "attack" || verb == "pull" || verb == "pullback" || verb == "resume"))
        Holds().erase(it);
}

void Update()
{
    // The world tick (OnBeforeMapsUpdate) runs many times a second; the ping deadline and the walk back only need one pass a second, and a hold on
    // five bots would otherwise mean five player lookups every world update.
    static constexpr int64 kUpdateMs = 1000;
    static int64 nextMs = 0;
    int64 const wallMs = int64(NowMs());
    if (nextMs != 0 && wallMs < nextMs)
        return;
    nextMs = wallMs + kUpdateMs;

    uint32 const now = NowMs();
    // The cursor waits: a ping never came.
    for (auto it = Pendings().begin(); it != Pendings().end();)
    {
        if (!Due(now, it->second.deadline))
        {
            ++it;
            continue;
        }
        Player* commander = ObjectAccessor::FindPlayerByLowGUID(it->first);
        if (commander && commander->GetSession())
        {
            ChatHandler handler(commander->GetSession());
            h3::Fail(&handler, it->second.args, "cmd", "timeout",
                "no minimap ping within " + std::to_string(kCursorWaitSeconds) + " s: nothing was moved");
        }
        TC_LOG_INFO("tortoisebots", "TortoiseBots place: the cursor request timed out after %d s", kCursorWaitSeconds);
        it = Pendings().erase(it);
    }

    // The hold: walk a placed bot that lost its slot back, and forget the rows that can no longer be served.
    for (auto it = Holds().begin(); it != Holds().end();)
    {
        std::vector<Row>& rows = it->second.rows;
        for (auto row = rows.begin(); row != rows.end();)
        {
            Player* bot = ObjectAccessor::FindPlayer(row->bot);
            bool const keep = bot && bot->IsInWorld() && bot->IsAlive() && !bot->IsBeingTeleported() &&
                h3::CommanderGuid(bot->GetGUID()) == it->second.commander &&
                bot->GetMapId() == row->map && bot->GetInstanceId() == row->instance;
            if (!keep)
            {
                row = rows.erase(row);
                continue;
            }
            if (InRun(bot))
            {
                row = rows.erase(row);      // a run drives this bot: its hold is over
                continue;
            }
            // A newer order that left the bot off its stay (`.tb order ... follow`, a chat shortcut, `.tb action free`) releases the slot: the bot answers
            // to something else now, and walking it back would fight that order.
            h3::OrderStatus const last = h3::LastOrder(bot->GetGUID());
            PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
            if (last.seq > row->seq && ai && !ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT))
            {
                row = rows.erase(row);
                continue;
            }
            float const dx = bot->GetPositionX() - row->x, dy = bot->GetPositionY() - row->y;
            float const distance = std::sqrt(dx * dx + dy * dy);
            bool const idle = !bot->IsInCombat() && !bot->IsNonMeleeSpellCast(true, false, true) && bot->movespline->Finalized();
            if (distance > kSlotToleranceYd && idle && now - row->walkMs >= kWalkBackEveryMs)
            {
                uint32 seq = 0;
                std::string code, detail;
                if (QueueCome(bot, row->x, row->y, row->z, seq, code, detail))
                    row->walkMs = now;
            }
            ++row;
        }
        if (rows.empty())
            it = Holds().erase(it);
        else
            ++it;
    }
}
}
}

#else   // no engine: nothing to place, and `.tb cmd` already answers engine-not-built for the whole command

namespace TortoiseBots
{
namespace place
{
bool Handle(ChatHandler*, h3::Words const&) { return false; }
bool HandleChat(Player*, std::string const&) { return false; }
bool IsPlaceText(std::string const&) { return false; }
void OnPacket(WorldSession*, WorldPacket&) {}
void NoteOrdered(ObjectGuid, std::string const&) {}
void Update() {}
}
}

#endif
