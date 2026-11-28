// The listeners behind AiPlayerbot.RaidReactions (ReactionRowsPolicy.h): the trigger and action objects the five
// universal raid rows name. They live here, not in the legacy engine's DungeonActions.cpp/DungeonTriggers.cpp, so the
// ForeverCore-only module owns them: geometry, spell ids and creature type only, no per-boss branch and no Turtle id.
#pragma once

class PlayerbotAI;

namespace TortoiseBots::raidreactions
{
// Registers the row names on the bot's object context. Called once per new engine, next to the other host installs.
// The rows themselves are still gated by AiPlayerbot.RaidReactions: with the key off the `react` strategy adds no
// row, so installing the listeners changes nothing.
void InstallRaidReactions(PlayerbotAI* ai);
}
