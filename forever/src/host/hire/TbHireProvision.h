// Additions to the hire contract (TbHire.h) that the module's startup wiring and the commands call. The
// contract's own functions stay as they are; this header only carries the add-on capability advertisement,
// which needs the engine config loaded (TbScripts.cpp, OnWorldInitialized) and therefore cannot run at script
// registration time, and the race picker both hire paths share. Built only with TORTOISEBOTS_SLICE1, like TbHire.cpp.
#pragma once

#include "Define.h"

#include <string>
#include <vector>

class Player;

namespace TortoiseBots
{
namespace hire
{

// Advertises `hiring` when hiring is enabled and `hire-anywhere` only when the fast path is allowed.
void AdvertiseAddonCaps();

// AiPlayerbot.ShamanTankEnabled, for the `.bot hire` parser without the engine config header.
bool ShamanTankEnabled();

// A race of the hirer's faction that can be the class, random among them (the class/race contract is the
// core's own sObjectMgr). False = no race of the faction can be the class; `race` is untouched then.
bool PickHireRace(Player* hirer, uint8 classId, uint8& race);

// The TBM:FEATURE rows of the hire switches (hiring, hire-max, hire-pvp, hire-anywhere, hire-tier), from the live
// engine config. TbAddonInfo.cpp appends them to `.bot features` / the add-on Info window.
std::vector<std::string> FeatureLines();

} // namespace hire
} // namespace TortoiseBots
