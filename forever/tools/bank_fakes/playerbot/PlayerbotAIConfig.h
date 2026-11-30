#pragma once
#include <string>

// AiPlayerbot.SightDistance: the engine's "nearest NPC" range, which the bank scan uses so a refusal can name how far
// the nearest banker was. 60 yd is the shipped default.
struct PlayerbotAIConfig
{
    float sightDistance = 60.0f;
    std::string commandSeparator;
};

inline PlayerbotAIConfig sPlayerbotAIConfig;
