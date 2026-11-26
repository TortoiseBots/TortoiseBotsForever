
#include "playerbot/playerbot.h"
#include "GridDefines.h"
#include "Map.h"
#include "PhasingHandler.h"
#include "RogueActions.h"
#include "RogueTriggers.h"
#include "Maps/PathFinder.h"

using namespace ai;

namespace
{
    // Ground under a point, probed from 4 yd above the reference (the caller's
    // 2 yd slack plus the search's own 2), with one 10 km retry when the static
    // map carries no floor there.
    float SapGroundZ(Map* map, float x, float y, float refZ)
    {
        float const probe = refZ + 4.0f;
        PhaseShift const& phases = PhasingHandler::GetEmptyPhaseShift();
        float z = map->GetHeight(phases, x, y, probe, true, DEFAULT_HEIGHT_SEARCH);
        if (z <= INVALID_HEIGHT)
            z = map->GetHeight(phases, x, y, probe, true, 10000.0f);
        return z > INVALID_HEIGHT ? z : refZ;
    }
}

bool ReachSapAction::ApproachAroundPack(Unit* target, float standDist)
{
    using namespace TortoiseBots;

    // Never walk in visible: the trigger's Stealth runs first; with Stealth on
    // cooldown the rogue waits for it.
    if (!bot->HasAuraType(SPELL_AURA_MOD_STEALTH))
        return false;

    Map* map = bot->GetMap();
    uint32 const now = WorldTimer::getMSTime();
    SapPoint const here{bot->GetPositionX(), bot->GetPositionY()};
    SapPoint const targetAt{target->GetPositionX(), target->GetPositionY()};

    int32 const stealthSkill = bot->GetTotalAuraModifier(SPELL_AURA_MOD_STEALTH) +
        bot->GetTotalAuraModifier(SPELL_AURA_MOD_STEALTH_LEVEL);

    std::vector<SapPackMate> mates;
    float widest = 0.0f;
    for (Unit* unit : ai->GetAllHostileNPCNonPetUnitsAroundWO(target, kSapPackRadius))
    {
        if (unit == target || !unit->IsAlive())
            continue;
        // A stunned unit (a Sapped mate) detects nothing (CanDetectStealthOf).
        if (unit->HasUnitState(UNIT_STATE_STUNNED))
            continue;

        int32 const detectorLevel = static_cast<int32>(unit->GetLevelForTarget(bot));
        int32 const levelDiff = detectorLevel - static_cast<int32>(bot->GetLevelForTarget(unit));
        float const detect = SapStealthDetectRange(detectorLevel,
            unit->GetTotalAuraModifierByMiscValue(SPELL_AURA_MOD_STEALTH_DETECT, 0), stealthSkill, levelDiff);
        SapPackMate mate;
        mate.x = unit->GetPositionX();
        mate.y = unit->GetPositionY();
        mate.clearance = SapStealthClearance(detect,
            unit->GetBoundingRadius() + bot->GetBoundingRadius());
        widest = std::max(widest, mate.clearance + SapDist(SapPoint{mate.x, mate.y}, targetAt));
        mates.push_back(mate);
    }

    float const botZ = bot->GetPositionZ();
    float const targetZ = target->GetPositionZ();
    auto pathFn = [&](SapPoint const& from, SapPoint const& to, SapPath& out)
    {
        bool const fromBot = SapDist(from, here) < 0.01f;
        float const fromZ = fromBot ? botZ : SapGroundZ(map, from.x, from.y, targetZ);
        PathGenerator path(bot);
        WorldPosition::ExcludeSteepSlopes(path);
        G3D::Vector3 const to3(to.x, to.y, SapGroundZ(map, to.x, to.y, targetZ));
        path.CalculatePath(from.x, from.y, fromZ, to3.x, to3.y, to3.z, false);
        if (path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE))
            return false;
        for (G3D::Vector3 const& p : path.GetPath())
            out.push_back(SapPoint{p.x, p.y});
        return !out.empty();
    };

    // The detour ring runs outside the widest clearance of the pack.
    float const waypointRadius = std::max(standDist, widest) + kSapClearanceMargin;
    bool replanned = false;
    SapApproachPlan const& plan = SapPlanFor(planCache, target->GetGUID().GetCounter(), here, targetAt,
        standDist, waypointRadius, mates, now, pathFn, &replanned);

    if (!plan.found)
    {
        if (replanned)
            sLog.outBasic("TortoiseBots: %s skips Sap on %s (entry %u): no approach stays clear of its %u pack-mates",
                bot->GetName().c_str(), target->GetName().c_str(), target->GetEntry(), static_cast<uint32>(mates.size()));
        context->GetValue<int32>("manual int", kSapSkipTargetKey)->Set(static_cast<int32>(target->GetGUID().GetCounter()));
        context->GetValue<int32>("manual int", kSapSkipUntilKey)->Set(static_cast<int32>(now + kSapSkipMs));
        return false;
    }

    SapPoint const dest = plan.viaWaypoint ? plan.waypoint : plan.stand;
    return MoveTo(bot->GetMapId(), dest.x, dest.y, SapGroundZ(map, dest.x, dest.y, target->GetPositionZ()));
}

bool ChoicePoisonAction::LoadOrder()
{
    std::string const word = OrderedPoisonWord(ai, mainHand);
    poisonItemIds = ChoicePoisonItemIds(word);
    return !poisonItemIds.empty();
}
