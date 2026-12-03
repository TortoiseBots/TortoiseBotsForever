// Reassign harness stand-in: the rollback test moves top-level rows only, so
// no order bot knows a recipe. Declared inline so the fake store links alone.
#pragma once

#include <cstdint>

class Player;

namespace tbhost
{
namespace prof
{
inline uint32_t FindCraftRecipeForItem(Player*, uint32_t) { return 0; }
} // namespace prof
} // namespace tbhost
