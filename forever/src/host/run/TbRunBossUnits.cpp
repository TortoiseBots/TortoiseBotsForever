// The host half of the boss-step group rule (issue #873): see host/run/TbRunBossUnits.h. Built with TORTOISEBOTS_SLICE1 only.
#include "host/TbCoreGlue.h"
#include "host/run/TbRunBossUnits.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1


#include "host/run/TbRun.h"
#include "host/run/TbPlanUnits.h"

#include "Creature.h"
#include "GameTime.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"

namespace TortoiseBots
{
namespace run
{
namespace bossunitshost
{
namespace
{
// One spawn row as the map reads it now: a loaded creature alive or a corpse; not loaded but with a future respawn time (dead, body gone); anything
// else is not readable (not spawned yet, a grid the map does not hold).
enum class SpawnState : uint8
{
    Alive,
    Dead,
    Unknown,
};

SpawnState ReadSpawn(Map* map, uint32 spawnId)
{
    if (Creature* creature = map->GetCreatureBySpawnId(spawnId))
        return creature->IsAlive() ? SpawnState::Alive : SpawnState::Dead;
    if (map->GetCreatureRespawnTime(spawnId) > GameTime::GetGameTime())
        return SpawnState::Dead;
    return SpawnState::Unknown;
}
}

bossunits::Facts ReadStepUnits(RunRec& rec)
{
    bossunits::Facts out;
    DungeonRun::Run const& run = rec.run;
    ai::DungeonPlan const* plan = run.plan;
    Player* lead = ObjectAccessor::FindPlayer(rec.leader);
    Map* map = lead && lead->IsInWorld() ? lead->GetMap() : nullptr;
    if (!plan || !map || map->GetId() != plan->map || run.step >= plan->steps.size())
        return out;
    ai::PlanStep const& step = plan->steps[run.step];
    if (step.kind != ai::PlanStepKind::Boss)
        return out;
    // The cached match of the plan's unit rows against this map's spawns (a shared copy): a row's spawn id is the spawn the run's own plan points at.
    std::shared_ptr<PlanCheck const> const check = CheckPlanOnMap(plan->name, map, false);
    if (!check)
        return out;
    for (UnitCheck const& unit : check->units)
    {
        if (unit.leg != step.leg || unit.seq != step.seq || !unit.spawnId)
            continue;
        SpawnState const state = ReadSpawn(map, unit.spawnId);
        if (unit.role == "boss")
        {
            out.bossRow = true;
            out.bossDead = state == SpawnState::Dead;
        }
        else if (unit.role == "first")
        {
            out.hasFirsts = true;
            if (state == SpawnState::Alive)
                ++out.firstsAlive;
            else if (state == SpawnState::Dead)
                ++out.firstsDead;
            else
                ++out.firstsUnknown;
        }
    }
    return out;
}

void HoldEvidence(DungeonRun::Facts& facts, bossunits::Facts const& units)
{
    if (!bossunits::HoldsEvidence(units))
        return;
    // The corpse of the boss is not the group's kill: every proof the policy reads of a dead boss goes, so the step cannot end on it. The spawn and
    // instance-search proofs go with it (the unit read covers the whole map, so a party that walked away is still read).
    facts.bossOwnDead = false;
    facts.bossOwnDeadEntry = 0;
    facts.bossDeadNearSpot = false;
    facts.bossDeadNearLead = false;
    facts.bossSearchOwnDead = false;
    facts.bossSearchDead = false;
    facts.bossCorpseGuid = 0;
}

bool FinishStepByUnits(RunRec& rec, std::size_t stepBefore, bossunits::Facts const& units)
{
    DungeonRun::Run& run = rec.run;
    ai::DungeonPlan const* plan = run.plan;
    if (!plan || run.state != DungeonRun::State::Running || run.escortWait || run.step != stepBefore || stepBefore >= plan->steps.size())
        return false;
    if (plan->steps[stepBefore].kind != ai::PlanStepKind::Boss || !bossunits::AllDead(units))
        return false;
    DungeonRun::NextStep(run, bossunits::DoneNote());
    return true;
}
}
}
}

#else

namespace TortoiseBots
{
namespace run
{
namespace bossunitshost
{
// Option OFF: the group rule is slice-only code (its caller is too); this object is empty.
}
}
}

#endif
