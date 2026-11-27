// The player raid tactics verbs (TBF #357): see host/TbHostRaidTactics.h.
//
// Everything here is one-shot world-thread work: the status read asks the bot's own strategy graph, the two orders move or
// cast once and return. No strategy is changed, no threat is touched and nothing runs on a later tick.
#include "host/TbHostRaidTactics.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "Creature.h"
#include "GameObject.h"
#include "GridDefines.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Item.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PathGenerator.h"
#include "Player.h"
#include "Spell.h"
#include "Unit.h"

#include "TbBotSession.h"
#include "host/TbRaidTacticsPure.h"
#include "host/TbTactics.h"
#include "host/data/TbDouseData.gen.h"

#include <algorithm>
#include <cmath>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

namespace TortoiseBots
{
namespace raidtactics
{
namespace
{
// The douse rows the startup check kept, in file order.
std::vector<pure::DouseRow> keptRows;

// The live, same-map group members around the tank: the raid the boss is being turned away from. A member farther than
// kAnchorRadiusYd is not that raid (in a large room, the far corner is a different fight).
std::vector<pure::Pt> Anchors(Player* bot)
{
    std::vector<pure::Pt> anchors;
    Group* group = bot->GetGroup();
    if (!group)
        return anchors;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        if (slot.guid == bot->GetGUID())
            continue;
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (!member || !member->IsInWorld() || !member->IsAlive() || member->GetMap() != bot->GetMap())
            continue;
        if (bot->GetDistance(member) > pure::kAnchorRadiusYd)
            continue;
        anchors.push_back({ member->GetPositionX(), member->GetPositionY() });
    }
    return anchors;
}

bool ItemHasOnUse(ItemTemplate const* item)
{
    if (!item)
        return false;
    for (ItemEffectEntry const* effect : item->Effects)
        if (effect && effect->SpellID > 0 && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE)
            return true;
    return false;
}
} // namespace

void BuildIndex()
{
    keptRows.clear();
    std::string dropped;
    for (std::size_t i = 0; i < tbdata::douse::kDouseRowCount; ++i)
    {
        tbdata::douse::DouseRow const& row = tbdata::douse::kDouseRows[i];
        ItemTemplate const* item = sObjectMgr->GetItemTemplate(row.item);
        GameObjectTemplate const* object = sObjectMgr->GetGameObjectTemplate(row.object);
        if (!item || !object || !ItemHasOnUse(item))
        {
            if (!dropped.empty())
                dropped += ' ';
            dropped += std::to_string(row.item) + "/" + std::to_string(row.object);
            continue;
        }
        pure::DouseRow kept;
        kept.item = row.item;
        kept.object = row.object;
        kept.range = row.range;
        kept.runeData = row.runeData;
        keptRows.push_back(kept);
    }
    std::string line = "TortoiseBots: raid douse rows kept " + std::to_string(keptRows.size()) + " of " +
        std::to_string(tbdata::douse::kDouseRowCount);
    if (!dropped.empty())
        line += "; dropped: " + dropped;
    TC_LOG_INFO("server.loading", "{}", line);
}

std::string StatusDetail(Player* bot)
{
    if (!bot)
        return {};
    bool boss = false, reactions = false, consumables = false, resist = false;
    if (!tactics::RaidStatusFacts(bot, boss, reactions, consumables, resist))
        return {};
    Map* map = bot->GetMap();
    return pure::StatusText(boss, reactions, consumables, resist, map && map->IsDungeon(), bot->GetMapId());
}

Outcome TankFace(Player* bot, Unit* enemy)
{
    Outcome out;
    // A feared, charmed, confused, stunned, possessed or rooted tank does not own its movement, and the step below is a
    // charge the core adds at the top: it would replace the fear's own movement generator and steer the tank while the
    // fear still runs. Refuse the bot instead, and say which state stopped it.
    pure::TankFaceState gate;
    if (bot)
    {
        gate.tank = tactics::IsTankBot(bot);
        gate.alive = bot->IsAlive();
        gate.lossOfControl = bot->HasUnitState(UNIT_STATE_CONTROLLED) || bot->IsCharmed() || bot->isPossessed();
        gate.rooted = bot->HasUnitState(UNIT_STATE_ROOT);
        gate.casting = bot->IsNonMeleeSpellCast(false);
    }
    if (!bot || !bot->IsInWorld() || !pure::TankFaceAllowed(gate))
    {
        out.code = "no-tank";
        out.detail = pure::TankFaceBlocker(gate);
        return out;
    }

    // Only the tank the boss is attacking moves: the tank holding nothing, or holding a mob that is on somebody else,
    // would walk out of a fight it is not the front of.
    Unit* boss = enemy ? enemy : bot->GetVictim();
    if (!boss || !boss->IsAlive() || !boss->ToCreature() || boss->IsFriendlyTo(bot) || boss->GetVictim() != bot)
    {
        out.code = "no-target";
        return out;
    }

    std::vector<pure::Pt> anchors = Anchors(bot);
    pure::Pt landing;
    if (anchors.empty() || !pure::TankFacePoint({ bot->GetPositionX(), bot->GetPositionY() },
                                 { boss->GetPositionX(), boss->GetPositionY() }, anchors, landing))
    {
        out.code = "no-anchor";
        return out;
    }

    Map* map = bot->GetMap();
    if (!map)
    {
        out.code = "no-path";
        return out;
    }
    float const botZ = bot->GetPositionZ();
    float const landZ = map->GetHeight(bot->GetPhaseShift(), landing.x, landing.y, botZ + 2.0f);
    bool const found = landZ > INVALID_HEIGHT + 1.0f;
    if (!pure::FloorOk(botZ, landZ, found))
    {
        out.code = "no-path";
        return out;
    }
    if (!bot->IsWithinLOS(landing.x, landing.y, landZ + bot->GetCollisionHeight()))
    {
        out.code = "no-path";
        return out;
    }

    float const dx = landing.x - bot->GetPositionX();
    float const dy = landing.y - bot->GetPositionY();
    float const dz = landZ - botZ;
    float const straight = std::sqrt(dx * dx + dy * dy + dz * dz);
    PathGenerator path(bot);
    bool const calculated = path.CalculatePath(landing.x, landing.y, landZ);
    // A missing navmesh tile or an endpoint without a polygon comes back as PATHFIND_NORMAL | PATHFIND_NOT_USING_PATH
    // with a straight two-point line. Only a plain PATHFIND_NORMAL is a route the tank can actually walk: the fallback
    // would send it across a gap, and a shortcut or a partial route does not reach the landing either.
    bool const navigable = calculated && path.GetPathType() == PATHFIND_NORMAL;
    if (!pure::PathOk(path.GetPathLength(), straight, navigable))
    {
        out.code = "no-path";
        return out;
    }

    // The route the checks accepted is the route the tank walks. MovePoint would path again at launch and again after an
    // interrupt, and that generator accepts the straight-line fallback a missing navmesh tile returns; the charge
    // generator replays exactly these points and ends when the spline is interrupted instead of re-pathing across a gap.
    bot->GetMotionMaster()->MoveCharge(path, bot->GetSpeed(MOVE_RUN));
    out.ok = true;
    return out;
}

Outcome Douse(Player* bot)
{
    Outcome out;
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsCharmed() || bot->HasUnitState(UNIT_STATE_STUNNED) ||
        bot->HasUnitState(UNIT_STATE_FLEEING) || bot->GetCurrentSpell(CURRENT_GENERIC_SPELL) ||
        bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
    {
        out.code = "cast-failed";
        out.detail = "busy";
        return out;
    }
    if (keptRows.empty())
    {
        out.code = "unsupported";
        out.detail = "no rune object for the douse table exists in this ForeverCore's data";
        return out;
    }

    // The rune ids are one instance script's own data: in another instance script the same ids mean something else, so
    // the order can neither read nor count the rune there.
    Map* map = bot->GetMap();
    InstanceMap* instance = map ? map->ToInstanceMap() : nullptr;
    InstanceScript* script = instance ? instance->GetInstanceScript() : nullptr;
    if (!script || script->GetHeader() != tbdata::douse::kDouseInstanceHeader)
    {
        out.code = "unsupported";
        out.detail = "this map's instance does not track the douse table's runes";
        return out;
    }
    std::unordered_map<std::uint32_t, std::uint32_t> runeRecord;
    for (pure::DouseRow const& row : keptRows)
        runeRecord[row.object] = row.runeData;
    // The instance's record is the only proof a rune is out: the game object is a button that re-arms after its
    // auto-close timer, and its ready/active state then says nothing about the raid's progress.
    auto done = [script, &runeRecord](std::uint32_t entry)
    {
        auto const found = runeRecord.find(entry);
        return found != runeRecord.end() && script->GetData(found->second) == DONE;
    };

    // One scan per object entry, at the row's own reach; a scan is made only when the pick asks about that entry, and
    // never on a tick.
    std::unordered_map<std::uint32_t, std::vector<GameObject*>> scanned;
    auto scanEntry = [&](std::uint32_t entry) -> std::vector<GameObject*>&
    {
        auto found = scanned.find(entry);
        if (found != scanned.end())
            return found->second;
        float reach = 0.0f;
        for (pure::DouseRow const& row : keptRows)
            if (row.object == entry)
                reach = std::max(reach, row.range);
        std::list<GameObject*> objects;
        bot->GetGameObjectListWithEntryInGrid(objects, entry, reach);
        std::vector<GameObject*>& list = scanned[entry];
        list.assign(objects.begin(), objects.end());
        return list;
    };
    // The nearest rune of an entry a douse can still act on. A rune the instance already records as done is skipped, and
    // `dousedInReach` lets a refusal say so instead of "stand closer".
    bool dousedInReach = false;
    auto nearest = [&](std::uint32_t entry, float range) -> GameObject*
    {
        bool const eligible = pure::RuneEligible(done(entry));
        GameObject* best = nullptr;
        float bestDistance = 0.0f;
        for (GameObject* object : scanEntry(entry))
        {
            if (!object || !object->IsInWorld())
                continue;
            float const distance = bot->GetDistance(object);
            if (distance > range)
                continue;
            if (!eligible)
            {
                dousedInReach = true;
                continue;
            }
            if (best && distance >= bestDistance)
                continue;
            best = object;
            bestDistance = distance;
        }
        return best;
    };

    pure::DousePick const pick = pure::PickDouse(keptRows,
        [bot](std::uint32_t item) { return bot->GetItemCount(item, false); },
        [&nearest, bot](std::uint32_t entry, float range)
        {
            GameObject* object = nearest(entry, range);
            return object ? bot->GetDistance(object) : -1.0f;
        });
    if (!pick.ok)
    {
        out.code = pick.reason;
        if (out.code == "no-rune")
            out.detail = dousedInReach ? "the rune in reach is already doused" : "stand within 5 yards of the rune";
        return out;
    }

    float range = 0.0f;
    for (pure::DouseRow const& row : keptRows)
        if (row.item == pick.item && row.object == pick.object)
        {
            range = row.range;
            break;
        }
    GameObject* rune = nearest(pick.object, range);
    if (!rune)
    {
        out.code = "no-rune";
        out.detail = dousedInReach ? "the rune in reach is already doused" : "stand within 5 yards of the rune";
        return out;
    }
    Item* item = bot->GetItemByEntry(pick.item);
    if (!item)
    {
        out.code = "no-item";
        return out;
    }
    std::uint32_t spellId = 0;
    for (ItemEffectEntry const* effect : item->GetEffects())
        if (effect && effect->SpellID > 0 && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE)
        {
            spellId = std::uint32_t(effect->SpellID);
            break;
        }
    if (!spellId)
    {
        out.code = "cast-failed";
        out.detail = "the item has no on-use spell";
        return out;
    }
    auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot->GetSession());
    if (!session)
    {
        out.code = "cast-failed";
        out.detail = "the bot has no bot session";
        return out;
    }

    // The core's item cast returns nothing and reports a refusal by sending SMSG_CAST_FAILED; inside the scope the session
    // treats it as this call's answer instead of queueing it for the bot's next engine tick, so the refusal can be read
    // here (the same slot itemcast::CastItemSpell reads).
    BotSession::EngineTickScope castScope(session);
    CastResult stale;
    session->TakeInTickRefusal(stale);
    // The pick, the cast and the re-read run on this thread without a gap, so this is the record the use starts from.
    bool const doneBefore = done(pick.object);
    SpellCastTargets targets;
    targets.SetGOTarget(rune);
    bot->CastItemUseSpell(item, spellId, targets, ObjectGuid::Empty, { 0, 0, 0 });

    CastResult refusal;
    if (session->TakeInTickRefusal(refusal) && refusal.spellId == spellId)
    {
        out.code = "cast-failed";
        out.detail = "the cast was refused (SpellCastResult " + std::to_string(refusal.reason) + ")";
        return out;
    }
    // The rune's own handler runs inside the use and writes the instance's completion record when it takes; a refused use
    // (its boss still alive), a re-armed button or a vanished object leaves the record alone. Count the bot only through
    // the record, never through the item being consumed or a cast starting: the consumable is spent either way, and only
    // a recorded douse opens the next boss.
    if (!pure::RuneDoused(doneBefore, done(pick.object)))
    {
        out.code = "cast-failed";
        out.detail = "the core did not record the rune as doused";
        return out;
    }
    out.ok = true;
    return out;
}
} // namespace raidtactics
} // namespace TortoiseBots

#endif
