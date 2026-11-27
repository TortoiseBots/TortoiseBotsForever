// The player raid tactics verbs (TBF #357): `.bot raid status|tankface|douse` and the addon's `action raid ...`.
// One-shot host code on the world thread: a status read, one step away from the raid for a tank the boss holds, or one
// item cast on a rune the table names. Nothing here runs per tick, and the raid facts live in forever/data/raid/douse.csv.
#pragma once

#include <string>

class Player;
class Unit;

namespace TortoiseBots
{
namespace raidtactics
{
// Startup (world thread, once): keeps the douse rows whose item and object exist in the core's stores and whose item has
// an on-use effect; a dropped row is logged, never guessed at.
void BuildIndex();

struct Outcome
{
    bool ok = false;
    std::string code;     // no-tank | no-target | no-anchor | no-path | no-item | no-rune | cast-failed | unsupported | busy
    std::string detail;   // the refusal's own words; empty when the code says enough
};

// The `raid status` detail of one bot: the raid work it runs, else the map answer. Empty when the bot has no engine.
std::string StatusDetail(Player* bot);

// One step straight away from the raid's centre, so the boss the tank holds turns its front off the raid. `enemy` is the
// requester's selection (may be null: the bot's own victim is used then).
Outcome TankFace(Player* bot, Unit* enemy);

// One item cast on the nearest rune object of the table the instance does not already record as doused, from where the
// bot already stands (no walking). The bot counts only when the instance's own record for that rune turns to done; a
// consumed item, a started cast or a rune button that re-armed is not success.
Outcome Douse(Player* bot);
} // namespace raidtactics
} // namespace TortoiseBots
