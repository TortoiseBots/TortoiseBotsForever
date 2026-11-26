#pragma once

#include <cstdint>
#include <string_view>

class Player;

namespace TortoiseBots
{
namespace player { struct OwnerScope; }
namespace autogear
{

bool HandleBotAutogear(Player* caller, bool callerGm, player::OwnerScope const& scope, std::string_view tail);
// `.bot regear <bot|all>`: a fresh varied draw over the companion's kit, with the same strength guards.
bool HandleBotRegear(Player* caller, bool callerGm, player::OwnerScope const& scope, std::string_view tail);
void AddScripts();

} // namespace autogear
} // namespace TortoiseBots
