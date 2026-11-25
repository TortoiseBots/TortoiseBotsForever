// The <Mercenary Hire> recruiter NPCs on ForeverCore (issue #298, package P3): world SQL rows, the CreatureAI
// registered for them, and the gossip front page. Built only with TORTOISEBOTS_SLICE1; the option-OFF build
// gets empty stubs (CMake globs forever/src/host/hire/*.cpp in both builds).
#pragma once

#include "Define.h"

class Creature;
class Player;

namespace TortoiseBots::hire
{
// Registers the recruiter AI from AddSC_tortoisebots. The SQL sets ScriptName to the same name.
void RegisterRecruiterScripts();

// The recruiter's front page: the hire wizard at every inn, with "World buffs" and "Mercenary contracts" on
// top when those pages are visible. The contracts and world-buff pages call this for their "< Back".
void ShowRecruiterRoot(Player* player, Creature* recruiter);
}
