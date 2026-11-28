#pragma once

// The class trainer search (issue #302), ONE function for both askers: the trainer need's reach probe
// (NamedPurposeNeeded, host/TbHostTravelPurposes.cpp) and the chooser's "trainer class" branch
// (RequestNamedTravelTargetAction::Execute). Review of 52f8f6b34 (high): the probe used GetDestinations(onlyPossible=true),
// whose area rule is RpgTravelDestination::IsPossible (area level <= bot level + 5), while the chooser's GetPartitions
// applies TravelMgr::IsLocationLevelValid (area ceiling = bot level for a trainer). Capitals are rated 10 and starter
// zones 6-8, so a level 5-9 bot near one passed the need, got an empty search and parked, every minute. Both now run
// this, so they cannot disagree again.

#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/values/TravelValues.h"

#include <vector>

namespace tbhost
{
namespace travel
{

// sTravelMgr.GetPartitions(center, the chooser's travelPartitions, info, Trainer, entries, onlyPossible=false, window).
// Safe off the world thread (the chooser runs it in its std::async).
ai::PartitionedTravelList ClassTrainerSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    std::vector<int32> const& entries, float window);

} // namespace travel
} // namespace tbhost
