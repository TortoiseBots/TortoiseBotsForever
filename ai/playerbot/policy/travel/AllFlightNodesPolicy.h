#pragma once

#include "ai/playerbot/policy/travel/TaxiChoicePolicy.h"

#include <cstdint>

namespace ai
{

// Whether a bot of `alliance` may use this taxi node: a node of a classic continent (the travel
// code's own map rule) with a mount creature for the bot's team. A bot learns every such node at
// login, because many travel checks read the taxi mask directly and never ask the taxi cheat.
inline bool TeamMayUseNode(std::uint32_t nodeId, std::uint32_t mapId, bool allianceMount, bool hordeMount, bool alliance)
{
    if (!nodeId || !IsClassicContinentMap(mapId))
        return false;
    return alliance ? allianceMount : hordeMount;
}

} // namespace ai
