// The host half of the boss-step group rule (issue #873; the decisions are in host/run/TbRunBossUnitsPure.h): reads the current boss step's role
// "boss" and role "first" unit rows against the map's own spawns and, through the run tick, holds the boss's death evidence while a first unit of the
// group is alive, then ends the step by the units when they are all dead.
//
// Compiled with TORTOISEBOTS_SLICE1 only (the run tick is); world thread only.
#pragma once

#include "Define.h"
#include "host/run/TbRunBossUnitsPure.h"

#include <cstddef>

namespace TortoiseBots
{
namespace DungeonRun { struct Facts; }

namespace run
{
struct RunRec;

namespace bossunitshost
{
// The current step's required units, read from its unit rows and their spawns on the run's map. All false when the step is not a boss step, the lead
// or its map is gone, or the plan's unit rows were not matched (CheckPlanOnMap). The world read: a few spawn lookups of the cached plan check, once a
// run tick.
bossunits::Facts ReadStepUnits(RunRec& rec);

// Holds back the facts' boss-death evidence for a group boss: the policy then cannot end the step on the boss's corpse alone, and the step ends by the
// units (FinishStepByUnits). No-op for a step without the group rule.
void HoldEvidence(DungeonRun::Facts& facts, bossunits::Facts const& units);

// The step `stepBefore` is still the current one, still a boss step, and the group rule confirms the boss and every first unit dead: ends it with the
// units' note (the policy's evidence was held back). False when the policy already advanced the step on this tick.
bool FinishStepByUnits(RunRec& rec, std::size_t stepBefore, bossunits::Facts const& units);
}
}
}
