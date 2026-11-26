
#include "playerbot/playerbot.h"
#include "NearestGameObjects.h"

#include <algorithm>

#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/actions/BossTacticsActions.h"
#include "host/TbAreaTriggers.h"
#include "host/TbGridHelpers.h"
#include "AreaTrigger.h"
#include "DynamicObject.h"
#include "Map.h"
#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"
#include "Database/DBCStores.h"

using namespace ai;
using namespace MaNGOS;

bool AnyGameObjectInObjectRangeCheck::operator()(GameObject* u)
{
    if (u && i_obj->IsWithinDistInMap(u, i_range) && sServerFacade.isSpawned(u) && u->GetGOInfo())
        return true;

    return false;
}

bool GameObjectsInObjectRangeCheck::operator()(GameObject* u)
{
    if (u && i_obj->IsWithinDistInMap(u, i_range) && sServerFacade.isSpawned(u) && u->GetGOInfo() && u->GetEntry() == i_gameObjectID)
        return true;

    return false;
}

// Dynamic objects within `range` of a unit. WorldObjectListSearcher calls the
// check for every container type (player, creature, corpse, game object,
// dynamic object), so it takes a WorldObject* and filters by type id.
class DynamicObjectsInRangeCheck
{
public:
    DynamicObjectsInRangeCheck(WorldObject const* obj, float range) : i_obj(obj), i_range(range) {}
    WorldObject const& GetFocusObject() const { return *i_obj; }
    bool operator()(WorldObject* u)
    {
        return u && u->GetTypeId() == TYPEID_DYNAMICOBJECT && u->IsInWorld() && i_obj->IsWithinDistInMap(u, i_range);
    }

private:
    WorldObject const* i_obj;
    float i_range;
};

namespace
{
uint32 GameObjectTrapSpellId(GameObjectTemplate const* info) { return info->trap.spell; }
}

std::list<ObjectGuid> NearestGameObjects::Calculate()
{
    std::list<GameObject*> targets;

    if (!qualifier.empty())
    {
        uint32 gameObjectID = stoi(qualifier);
        GameObjectsInObjectRangeCheck u_check(bot, range, gameObjectID);
        TortoiseBots::units::VisitGameObjects(bot, targets, u_check, range);
    }
    else
    {
        AnyGameObjectInObjectRangeCheck u_check(bot, range);
        TortoiseBots::units::VisitGameObjects(bot, targets, u_check, range);
    }

    std::list<ObjectGuid> result;
    for(std::list<GameObject*>::iterator tIter = targets.begin(); tIter != targets.end(); ++tIter)
    {
		GameObject* go = *tIter;

        switch (lineOfSight)
        {
            case LOS_STATIC:
                if (!sServerFacade.IsWithinStaticLOSInMap(bot, go))
                {
                    continue;
                }
                break;
            case LOS_FULL:
                if (!sServerFacade.IsWithinLOSInMap(bot, go))
                {
                    continue;
                }
                break;
        }

        result.push_back(go->GetGUID());
    }

    return result;
}

std::list<ObjectGuid> NearestDynamicObjects::Calculate()
{
    std::list<WorldObject*> targets;
    DynamicObjectsInRangeCheck u_check(bot, range);
    // A dynamic object lives only in the grid container; the world containers
    // (players, creatures, corpses) never hold one, so visit the grid only.
    TortoiseBots::units::VisitGridObjects(bot, targets, u_check, range);

    std::list<ObjectGuid> result;
    for (std::list<WorldObject*>::iterator tIter = targets.begin(); tIter != targets.end(); ++tIter)
    {
        DynamicObject* go = static_cast<DynamicObject*>(*tIter);

        switch (lineOfSight)
        {
        case LOS_STATIC:
            if (!sServerFacade.IsWithinStaticLOSInMap(bot, go))
            {
                continue;
            }
            break;
        case LOS_FULL:
            if (!sServerFacade.IsWithinLOSInMap(bot, go))
            {
                continue;
            }
            break;
        }

        result.push_back(go->GetGUID());
    }

    return result;
}

std::list<ObjectGuid> NearestAreaTriggers::Calculate()
{
    // A live ground ring lives in the grid containers too; this is the
    // dynamic-object scan's twin.
    std::vector<TortoiseBots::hazards::LiveAreaTrigger> infos;
    TortoiseBots::hazards::CollectAreaTriggers(bot, range, infos);

    std::list<ObjectGuid> result;
    for (TortoiseBots::hazards::LiveAreaTrigger const& info : infos)
        result.push_back(info.guid);

    return result;
}

float ai::DamagingTrapHazardRadius(GameObject* go)
{
    if (!go)
        return 0.0f;
    GameObjectTemplate const* goInfo = go->GetGOInfo();
    if (!goInfo || goInfo->type != GAMEOBJECT_TYPE_TRAP)
        return 0.0f;
    float const trapRadius = (float)goInfo->trap.radius + go->GetCombatReach();
    SpellInfo const* spellProto = sSpellMgr->GetSpellInfo(GameObjectTrapSpellId(goInfo), DIFFICULTY_NONE);
    if (!spellProto)
        return trapRadius;
    for (size_t i = 0, n = std::min<size_t>(3, spellProto->GetEffects().size()); i < n; ++i)
    {
        SpellEffectInfo const& eff = spellProto->GetEffects()[i];
        bool const damaging = eff.Effect == SPELL_EFFECT_SCHOOL_DAMAGE ||
            (eff.Effect == SPELL_EFFECT_APPLY_AURA &&
                eff.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE);
        if (!damaging || eff.TargetA.GetTarget() != kAoeAtSourceTargetA ||
            eff.TargetB.GetTarget() != kAoeAtSourceTargetB)
            continue;
        SpellRadiusEntry const* radiusEntry = eff.TargetARadiusEntry;
        float const spellRadius = radiusEntry ? radiusEntry->Radius : 0.0f;
        if (spellRadius > 0.0f)
            return TrapHazardRadius(spellRadius, trapRadius);
    }
    return trapRadius;
}

namespace
{
// A trap GO that hurts: a non-positive spell with a school-damage or
// periodic-damage effect, not a hunter/snare trap owned by a friend of the bot.
bool IsDamagingTrap(GameObject* go, Player* bot)
{
    if (!go)
        return false;
    GameObjectTemplate const* goInfo = go->GetGOInfo();
    if (!goInfo || goInfo->type != GAMEOBJECT_TYPE_TRAP)
        return false;
    // Hunter/snare traps owned by a friendly stay; only ownerless (or
    // hostile-owned) damage traps mark a zone.
    if (!go->GetOwnerGUID().IsEmpty())
    {
        Unit* owner = go->GetOwner();
        if (owner && sServerFacade.IsFriendlyTo(owner, bot))
            return false;
    }
    uint32 const spellId = GameObjectTrapSpellId(goInfo);
    if (!spellId)
        return false;
    SpellInfo const* spellProto = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellProto || (!spellProto->GetEffects().empty() && spellProto->IsPositiveEffect(EFFECT_0)))
        return false;
    for (size_t i = 0, n = std::min<size_t>(3, spellProto->GetEffects().size()); i < n; ++i)
    {
        SpellEffectInfo const& eff = spellProto->GetEffects()[i];
        if (eff.Effect == SPELL_EFFECT_SCHOOL_DAMAGE)
            return true;
        if (eff.Effect == SPELL_EFFECT_APPLY_AURA &&
            eff.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE)
            return true;
    }
    return false;
}

// Trap GOs within `range` of a map point (one bounded visit; the grid is
// never loaded for it).
class TrapsNearPointCheck
{
public:
    TrapsNearPointCheck(uint32 mapId, float x, float y, float z, float range)
        : mapId(mapId), x(x), y(y), z(z), range(range) {}
    bool operator()(GameObject* u)
    {
        if (!u || u->GetMapId() != mapId || !sServerFacade.isSpawned(u) || !u->GetGOInfo())
            return false;
        float const dx = u->GetPositionX() - x;
        float const dy = u->GetPositionY() - y;
        float const dz = u->GetPositionZ() - z;
        return dx * dx + dy * dy + dz * dz <= range * range;
    }

private:
    uint32 mapId;
    float x, y, z, range;
};

// A dynamic object that marks a hazard (non-positive effect, within the dodge
// cap, caster not a friend when it is player-controlled): appended to `out` as
// a centre/radius circle. With `creatureCastersOnly`, a player-controlled
// caster's cloud (a player, its pet or its charm) is skipped: the proactive
// step-out and the melee hold serve PvE ground effects, the open world and PvP
// against players are unchanged.
void PushDynObjHazard(PlayerbotAI* ai, Player* bot, DynamicObject* dyn, std::vector<AoeHazardCircle>& out,
                      bool creatureCastersOnly)
{
    if (!dyn || !dyn->IsInWorld())
        return;
    // A seek_aura row's cloud is the one ground effect the raid stands in on purpose: the poison it carries is the
    // fight's dose, and every reader of this list (the step-out, the drag, the move hold, the landing tests) must let
    // the bots into it.
    if (IsSoughtCloudFor(ai, bot, dyn))
        return;
    SpellInfo const* spellProto = sSpellMgr->GetSpellInfo(dyn->GetSpellId(), DIFFICULTY_NONE);
    if (!spellProto)
        return;
    uint8 effIdx = TortoiseBots::hazards::DynamicObjectEffectIndex(dyn);
    // The legacy 3-slot view: an effect past the third is not a positive effect to it.
    bool const positive = effIdx < 3 && effIdx < spellProto->GetEffects().size() && spellProto->IsPositiveEffect(effIdx);
    WorldObject* caster = dyn->GetCaster();
    Unit* casterUnit = caster ? caster->ToUnit() : nullptr;
    bool const casterPlayerControlled = casterUnit && casterUnit->GetCharmerOrOwnerPlayerOrPlayerItself() != nullptr;
    if (creatureCastersOnly && casterPlayerControlled)
        return;
    bool const casterFriendly = caster && sServerFacade.IsFriendlyTo(caster, bot);
    float const radius = dyn->GetRadius();
    if (!DynObjIsHostileHazard(positive, casterPlayerControlled, casterFriendly, radius))
        return;
    AoeHazardCircle hazard;
    hazard.x = dyn->GetPositionX();
    hazard.y = dyn->GetPositionY();
    hazard.z = dyn->GetPositionZ();
    hazard.radius = radius;
    out.push_back(hazard);
}
// A live ground ring that marks a hazard (a hurting, non-positive spell effect,
// within the dodge cap, caster not a friend when it is player-controlled):
// appended to `out` as a centre/radius circle. Same rules as the cloud above:
// with `creatureCastersOnly` a player-controlled caster's ring is skipped, so
// the open world and PvP against players are unchanged. (No seek_aura
// exemption: no listed seek cloud is an area trigger today.)
void PushAreaTriggerHazard(PlayerbotAI* ai, Player* bot, TortoiseBots::hazards::LiveAreaTrigger const& info,
                      std::vector<AoeHazardCircle>& out, bool creatureCastersOnly)
{
    if (info.spellId == 0)
        return;
    // The ring's damage search is reach-inclusive (the core applies the ticks
    // past the trigger's own bounds): the hazard circle is the bounds plus the
    // caster's reach, or ticks land on bots the sensor calls safe.
    float const hazardRadius = info.radius + (info.caster ? info.caster->GetCombatReach() : 0.0f);
    if (!IsAvoidableAoeRadius(hazardRadius))
        return;
    SpellInfo const* spellProto = sSpellMgr->GetSpellInfo(info.spellId, DIFFICULTY_NONE);
    if (!spellProto)
        return;
    bool hurting = false;
    for (size_t i = 0, n = std::min<size_t>(3, spellProto->GetEffects().size()); i < n; ++i)
    {
        SpellEffectInfo const& eff = spellProto->GetEffects()[i];
        if (DamagingAreaTriggerEffect(int(eff.Effect), int(eff.ApplyAuraName),
                spellProto->IsPositiveEffect(uint8(i))))
        {
            hurting = true;
            break;
        }
    }
    if (!hurting)
        return;
    Unit* casterUnit = info.caster;
    bool const casterPlayerControlled = casterUnit && casterUnit->GetCharmerOrOwnerPlayerOrPlayerItself() != nullptr;
    if (creatureCastersOnly && casterPlayerControlled)
        return;
    // A ring with no caster left (a laid trap's ring) hurts everyone: only a
    // player-controlled caster's friendly ring is left alone, the cloud rule.
    bool const casterFriendly = info.caster && sServerFacade.IsFriendlyTo(info.caster, bot);
    if (!DynObjIsHostileHazard(false, casterPlayerControlled, casterFriendly, hazardRadius))
        return;
    AoeHazardCircle hazard;
    hazard.x = info.x;
    hazard.y = info.y;
    hazard.z = info.z;
    hazard.radius = hazardRadius;
    out.push_back(hazard);
}

// Dynamic objects within `range` of a map point (one bounded visit; the grid
// is never loaded per bot tick).
class DynObjsNearPointCheck
{
public:
    DynObjsNearPointCheck(uint32 mapId, float x, float y, float z, float range)
        : mapId(mapId), x(x), y(y), z(z), range(range) {}
    bool operator()(WorldObject* u)
    {
        if (!u || u->GetTypeId() != TYPEID_DYNAMICOBJECT || u->GetMapId() != mapId || !u->IsInWorld())
            return false;
        float const dx = u->GetPositionX() - x;
        float const dy = u->GetPositionY() - y;
        float const dz = u->GetPositionZ() - z;
        return dx * dx + dy * dy + dz * dz <= range * range;
    }

private:
    uint32 mapId;
    float x, y, z, range;
};
}

void ai::CollectDamagingTrapHazards(PlayerbotAI* ai, Player* bot, std::vector<AoeHazardCircle>& out)
{
    out.clear();
    if (!ai || !bot)
        return;
    AiObjectContext* context = ai->GetAiObjectContext();
    for (ObjectGuid const& guid : AI_VALUE(std::list<ObjectGuid>, "nearest damaging traps"))
    {
        GameObject* go = ai->GetGameObject(guid);
        if (!go || !go->IsInWorld())
            continue;
        float const radius = DamagingTrapHazardRadius(go);
        if (radius <= 0.0f)
            continue;
        AoeHazardCircle hazard;
        hazard.x = go->GetPositionX();
        hazard.y = go->GetPositionY();
        hazard.z = go->GetPositionZ();
        hazard.radius = radius;
        out.push_back(hazard);
    }
}

// The largest hazard reach a destination check allows for past the cached list's edge.
static constexpr float kTrapDestMarginYd = 15.0f;

void ai::CollectDamagingTrapHazardsAt(PlayerbotAI* ai, Player* bot, float x, float y, float z,
    std::vector<AoeHazardCircle>& out)
{
    out.clear();
    if (!ai || !bot)
        return;
    float const dx = bot->GetPositionX() - x;
    float const dy = bot->GetPositionY() - y;
    float const dz = bot->GetPositionZ() - z;
    // The cached list spans every fire that can reach a point only while the
    // point is a hazard's reach inside the list's edge (a 7 yd fire 31 yd from
    // the bot can cover a point 25 yd away); farther points get their own query.
    float const cachedYd = kTrapScanRangeYd - kTrapDestMarginYd;
    if (dx * dx + dy * dy + dz * dz <= cachedYd * cachedYd)
    {
        CollectDamagingTrapHazards(ai, bot, out);
        return;
    }
    // A held destination beyond the list gets its own query: a fire beside it
    // is not in the bot's list, and walking to it would be walking into fire.
    Map* map = bot->GetMap();
    if (!map)
        return;
    std::list<GameObject*> targets;
    TrapsNearPointCheck u_check(bot->GetMapId(), x, y, z, kTrapScanRangeYd);
    TortoiseBots::units::VisitGameObjectsAt(x, y, map, targets, u_check, kTrapScanRangeYd);
    for (GameObject* go : targets)
    {
        if (!go->IsInWorld() || !IsDamagingTrap(go, bot))
            continue;
        float const radius = DamagingTrapHazardRadius(go);
        if (radius <= 0.0f)
            continue;
        AoeHazardCircle hazard;
        hazard.x = go->GetPositionX();
        hazard.y = go->GetPositionY();
        hazard.z = go->GetPositionZ();
        hazard.radius = radius;
        out.push_back(hazard);
    }
}

void ai::CollectDamagingDynObjHazards(PlayerbotAI* ai, Player* bot, std::vector<AoeHazardCircle>& out,
    bool creatureCastersOnly)
{
    out.clear();
    if (!ai || !bot)
        return;
    Map* map = bot->GetMap();
    if (!map)
        return;
    AiObjectContext* context = ai->GetAiObjectContext();
    for (ObjectGuid const& guid : AI_VALUE(std::list<ObjectGuid>, "nearest dynamic objects no los"))
        PushDynObjHazard(ai, bot, map->GetDynamicObject(guid), out, creatureCastersOnly);
    // Live ground rings (a CREATE_AREATRIGGER effect, e.g. Flamestrike 8422):
    // no DynamicObject marks them, so the same circle test runs over the
    // cached trigger list.
    for (ObjectGuid const& guid : AI_VALUE(std::list<ObjectGuid>, "nearest area triggers no los"))
    {
        TortoiseBots::hazards::LiveAreaTrigger info;
        if (TortoiseBots::hazards::AreaTriggerInfo(bot, guid, info))
            PushAreaTriggerHazard(ai, bot, info, out, creatureCastersOnly);
    }
}

void ai::CollectDamagingDynObjHazardsAt(PlayerbotAI* ai, Player* bot, float x, float y, float z,
    std::vector<AoeHazardCircle>& out, bool creatureCastersOnly)
{
    out.clear();
    if (!ai || !bot)
        return;
    float const dx = bot->GetPositionX() - x;
    float const dy = bot->GetPositionY() - y;
    float const dz = bot->GetPositionZ() - z;
    // Same rule as the trap search: the cached list covers a point in the
    // bot's neighbourhood, a farther destination gets its own bounded query.
    float const cachedYd = kTrapScanRangeYd - kTrapDestMarginYd;
    if (dx * dx + dy * dy + dz * dz <= cachedYd * cachedYd)
    {
        CollectDamagingDynObjHazards(ai, bot, out, creatureCastersOnly);
        return;
    }
    Map* map = bot->GetMap();
    if (!map)
        return;
    std::list<WorldObject*> targets;
    DynObjsNearPointCheck u_check(bot->GetMapId(), x, y, z, kTrapScanRangeYd);
    TortoiseBots::units::VisitGridObjectsAt(x, y, map, targets, u_check, kTrapScanRangeYd);
    for (WorldObject* wo : targets)
        PushDynObjHazard(ai, bot, static_cast<DynamicObject*>(wo), out, creatureCastersOnly);
    // The same far-point query for live ground rings (see above).
    std::vector<TortoiseBots::hazards::LiveAreaTrigger> ringInfos;
    TortoiseBots::hazards::CollectAreaTriggersAt(x, y, z, map, kTrapScanRangeYd, ringInfos);
    for (TortoiseBots::hazards::LiveAreaTrigger const& info : ringInfos)
        PushAreaTriggerHazard(ai, bot, info, out, creatureCastersOnly);
}

std::list<ObjectGuid> NearestDamagingTrapsValue::Calculate()
{
    std::list<GameObject*> targets;
    AnyGameObjectInObjectRangeCheck u_check(bot, kTrapScanRangeYd);
    TortoiseBots::units::VisitGameObjects(bot, targets, u_check, kTrapScanRangeYd);

    std::list<ObjectGuid> result;
    for (std::list<GameObject*>::iterator tIter = targets.begin(); tIter != targets.end(); ++tIter)
    {
        GameObject* go = *tIter;
        if (IsDamagingTrap(go, bot))
            result.push_back(go->GetGUID());
    }

    return result;
}
