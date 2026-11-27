// Autonomous profession grants, level-appropriate skill/rank growth, and Classic trainer recipe
// catch-up for pool bots reaching level 5 (two primary professions + First Aid + Cooking).
// Pure selection and scaling rules live in host/TbAutoProfsPure.h; this file applies them on the world thread.
#pragma once

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace autoprofs
{

// TortoiseBots.AutoProfessions (default 1), read by OnConfigLoad.
void LoadConfig();
bool Enabled();

// Grants missing primary pair + First Aid + Cooking, raises held professions' skill/ranks to fit
// the bot's level, and teaches eligible Classic tradeskill trainer recipes.
// Returns count of skills/recipes updated or taught.
std::uint32_t Sync(Player* bot, char const* why);

} // namespace autoprofs
} // namespace TortoiseBots
