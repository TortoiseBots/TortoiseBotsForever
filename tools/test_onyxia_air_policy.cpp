// Standalone check for ai/playerbot/policy/raid/OnyxiaAirPolicy.h and the Onyxia world rows:
//   g++ -std=c++17 -Wall -Wextra tools/test_onyxia_air_policy.cpp -o /tmp/test_onyxia_air_policy && /tmp/test_onyxia_air_policy
#include "../ai/playerbot/policy/raid/OnyxiaAirPolicy.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

static std::string ReadFile(std::string const& path)
{
    std::ifstream in(path);
    if (!in)
        return {};
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

static std::string SqlPath()
{
    std::string const source = __FILE__;
    std::string const marker = "tools/";
    std::size_t const at = source.rfind(marker);
    std::string const root = at == std::string::npos ? std::string() : source.substr(0, at);
    return root + "forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_onyxia.sql";
}

int main()
{
    // The fight switch: an airborne Onyxia is the air phase, a landed one the ground phase, and a dead or out-of-combat
    // one neither. This is the whole phase decision the air rows hang on.
    CHECK(OnyxiaPhaseOf(false, false, false, false, false) == OnyxiaPhase::Idle);
    CHECK(OnyxiaPhaseOf(true, false, true, false, false) == OnyxiaPhase::Dead);
    CHECK(OnyxiaPhaseOf(true, true, false, true, true) == OnyxiaPhase::Idle);
    CHECK(OnyxiaPhaseOf(true, true, true, false, false) == OnyxiaPhase::Ground);
    CHECK(OnyxiaPhaseOf(true, true, true, true, false) == OnyxiaPhase::Air);   // Hover 17131
    CHECK(OnyxiaPhaseOf(true, true, true, false, true) == OnyxiaPhase::Air);   // transition frames
    // Landing removes the Hover aura and stops the flight: the air behaviour stands down.
    CHECK(OnyxiaPhaseOf(true, true, true, false, false) == OnyxiaPhase::Ground);

    CHECK(IsOnyxiaAirborne(true, false));
    CHECK(IsOnyxiaAirborne(false, true));
    CHECK(!IsOnyxiaAirborne(false, false));

    // The eight directional Deep Breath spells, their lane axes and the facing fallback.
    for (std::uint32_t id : {17086u, 18351u, 18576u, 18609u, 18564u, 18584u, 18596u, 18617u})
        CHECK(IsOnyxiaBreathSpell(id));
    CHECK(!IsOnyxiaBreathSpell(18435));  // Flame Breath is not a Deep Breath
    CHECK(BreathAxisFromSpell(17086) == 0 && BreathAxisFromSpell(18351) == 0);
    CHECK(BreathAxisFromSpell(18576) == 1 && BreathAxisFromSpell(18609) == 1);
    CHECK(BreathAxisFromSpell(18564) == 2 && BreathAxisFromSpell(18584) == 2);
    CHECK(BreathAxisFromSpell(18596) == 3 && BreathAxisFromSpell(18617) == 3);
    CHECK(BreathAxisFromSpell(18435) == -1);
    CHECK(BreathAxisFromFacing(0.0f) == 0);
    CHECK(BreathAxisFromFacing(3.1415926536f) == 0);
    CHECK(BreathAxisFromFacing(1.5707963268f) == 1);
    CHECK(BreathAxisFromFacing(4.7123889804f) == 1);
    CHECK(BreathAxisFromFacing(2.3561944902f) == 3);
    CHECK(BreathAxisFromFacing(5.4977871438f) == 3);
    CHECK(BreathAxisFromFacing(3.9269908170f) == 2);
    CHECK(BreathAxisFromFacing(0.7853981634f) == 2);
    CHECK(BreathAxisFromFacing(6.2831853072f) == 0);
    // The eight air stop points of `classic_boss_onyxia.cpp`: the script faces each point at the one opposite it before
    // the breath, so the facing selects the lane its own breath spell runs along.
    CHECK(BreathAxisFromFacing(2.431256f) == 3);   // MoveData 0, NE towards SW (18617)
    CHECK(BreathAxisFromFacing(1.601329f) == 1);   // MoveData 1, E towards W (18576)
    CHECK(BreathAxisFromFacing(0.704502f) == 2);   // MoveData 2, SE towards NW (18564)
    CHECK(BreathAxisFromFacing(-0.037662f) == 0);  // MoveData 3, S towards N (18351)
    CHECK(BreathAxisFromFacing(-0.710336f) == 3);  // MoveData 4, SW towards NE (18596)
    CHECK(BreathAxisFromFacing(-1.540264f) == 1);  // MoveData 5, W towards E (18609)
    CHECK(BreathAxisFromFacing(-2.437091f) == 2);  // MoveData 6, NW towards SE (18584)
    CHECK(BreathAxisFromFacing(3.103930f) == 0);   // MoveData 7, N towards S (17086)

    // The warning is the stopped, targetless hover (the 5 s cast) or the cast itself.
    CHECK(OnyxiaBreathWarning(true, true, 0));
    CHECK(OnyxiaBreathWarning(true, false, 17086));
    CHECK(!OnyxiaBreathWarning(false, true, 17086));
    CHECK(!OnyxiaBreathWarning(true, false, 0));

    // Lane along X at (0, -215): a bot north of the lane takes the north pocket, a bot south the south one. Both
    // pockets are 5 yd holds.
    CHECK(OnyxiaInBreathSafeZone(0, -10.0f, -180.0f));
    CHECK(OnyxiaInBreathSafeZone(0, -20.0f, -250.0f));
    CHECK(!OnyxiaInBreathSafeZone(0, -10.0f, -215.0f));
    CHECK(!OnyxiaInBreathSafeZone(-1, -10.0f, -180.0f));
    OnyxiaBreathPick north = PickOnyxiaBreathSafeSpot(0, 0.0f, -215.0f, 0.0f, -25.0f, -200.0f);
    CHECK(north.valid);
    CHECK(north.spot.x == -10.0f && north.spot.y == -180.0f);
    OnyxiaBreathPick south = PickOnyxiaBreathSafeSpot(0, 0.0f, -215.0f, 0.0f, -25.0f, -230.0f);
    CHECK(south.valid);
    CHECK(south.spot.x == -20.0f && south.spot.y == -250.0f);
    // A bot on the lane line takes the nearest pocket; the pick is always one of the lane's pair.
    OnyxiaBreathPick mid = PickOnyxiaBreathSafeSpot(0, 0.0f, -215.0f, 0.0f, -12.0f, -215.0f);
    CHECK(mid.valid);
    CHECK(mid.spot.y == -180.0f);
    CHECK(PickOnyxiaBreathSafeSpot(-1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f).valid == false);
    CHECK(PickOnyxiaBreathSafeSpot(4, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f).valid == false);
    CHECK(ShouldMoveToBreathSafeZone(true, false));
    CHECK(!ShouldMoveToBreathSafeZone(true, true));
    CHECK(!ShouldMoveToBreathSafeZone(false, false));

    // Whelp crew: AoE-capable ranged DPS only.
    for (std::uint8_t classId : {3, 7, 8, 9, 11})
        CHECK(IsOnyxiaWhelpHunterClass(classId));
    for (std::uint8_t classId : {1, 2, 4, 5, 6, 10})
        CHECK(!IsOnyxiaWhelpHunterClass(classId));
    CHECK(IsOnyxiaWhelpHunter(8, false, false, true));
    CHECK(!IsOnyxiaWhelpHunter(8, true, false, true));    // a tank is never crew
    CHECK(!IsOnyxiaWhelpHunter(8, false, true, true));    // nor a healer
    CHECK(!IsOnyxiaWhelpHunter(8, false, false, false));  // nor melee
    CHECK(IsOnyxiaWhelpPickable(true, 40.0f, false));
    CHECK(!IsOnyxiaWhelpPickable(true, 40.1f, false));
    CHECK(!IsOnyxiaWhelpPickable(true, 10.0f, true));    // near an egg: leave it
    CHECK(!IsOnyxiaWhelpPickable(false, 10.0f, false));
    CHECK(ShouldHuntOnyxiaWhelps(true, true, true, true, false, false, true));
    CHECK(!ShouldHuntOnyxiaWhelps(false, true, true, true, false, false, true));  // key off
    CHECK(!ShouldHuntOnyxiaWhelps(true, false, true, true, false, false, true));  // other map
    CHECK(!ShouldHuntOnyxiaWhelps(true, true, false, true, false, false, true));  // grounded
    CHECK(!ShouldHuntOnyxiaWhelps(true, true, true, false, false, false, true));  // not crew
    CHECK(!ShouldHuntOnyxiaWhelps(true, true, true, true, true, false, true));    // explicit order
    CHECK(!ShouldHuntOnyxiaWhelps(true, true, true, true, false, true, true));    // already on a whelp
    CHECK(!ShouldHuntOnyxiaWhelps(true, true, true, true, false, false, false));  // no whelp
    CHECK(ShouldHoldOnyxiaWhelpTarget(true, true, true, true, false, true));
    CHECK(!ShouldHoldOnyxiaWhelpTarget(true, true, false, true, false, true));

    // Boss duty: ranged damage dealers that are not on the whelp crew keep attacking her; an explicit order wins.
    CHECK(IsOnyxiaBossDuty(false, false, true, false));
    CHECK(!IsOnyxiaBossDuty(false, false, true, true));  // on the whelp crew
    CHECK(!IsOnyxiaBossDuty(true, false, true, false));
    CHECK(!IsOnyxiaBossDuty(false, true, true, false));
    CHECK(!IsOnyxiaBossDuty(false, false, false, false));
    CHECK(ShouldKeepOnyxiaBossTarget(true, true, true, false, true, false));
    CHECK(!ShouldKeepOnyxiaBossTarget(true, true, true, false, true, true));   // already on her
    CHECK(!ShouldKeepOnyxiaBossTarget(true, true, true, true, true, false));    // explicit order
    CHECK(!ShouldKeepOnyxiaBossTarget(true, false, true, false, true, false));  // grounded
    CHECK(!ShouldKeepOnyxiaBossTarget(true, true, false, false, true, false));  // not the duty
    CHECK(!ShouldKeepOnyxiaBossTarget(true, true, true, false, false, false));  // invalid boss

    // Eggs: the padded field, the trap circle (12 yd with margin) and the two cave-mouth exits.
    CHECK(IsInOnyxiaEggZone(-100.0f, -200.0f));
    CHECK(IsInOnyxiaEggZone(-128.0f, -290.0f));
    CHECK(IsInOnyxiaEggZone(-16.0f, -137.0f));
    CHECK(!IsInOnyxiaEggZone(0.0f, -200.0f));
    CHECK(!IsInOnyxiaEggZone(-100.0f, -100.0f));
    CHECK(IsInsideOnyxiaEggDanger(11.99f));
    CHECK(!IsInsideOnyxiaEggDanger(12.0f));
    CHECK(NearestOnyxiaEggExit(-10.0f, -180.0f) == 0);
    CHECK(NearestOnyxiaEggExit(-16.0f, -250.0f) == 1);
    CHECK(ShouldAvoidOnyxiaEggs(true, true, true, true));
    CHECK(!ShouldAvoidOnyxiaEggs(false, true, true, true));
    CHECK(!ShouldAvoidOnyxiaEggs(true, false, true, true));
    CHECK(!ShouldAvoidOnyxiaEggs(true, true, false, true));
    CHECK(!ShouldAvoidOnyxiaEggs(true, true, true, false));

    // The world rows: the two shared kinds, both keyed on Onyxia, and no stand row (the breath pockets are chosen
    // from the lane at cast time). Idempotent delete first.
    std::string const sql = ReadFile(SqlPath());
    CHECK(!sql.empty());
    CHECK(sql.find("DELETE FROM `ai_boss_tactic` WHERE `map` = 249") != std::string::npos);
    CHECK(sql.find("INSERT INTO `ai_boss_tactic`") != std::string::npos);
    CHECK(sql.find("(249, 10184, 'spread', 0, 0, 0, 9,") != std::string::npos);
    CHECK(sql.find("(249, 10184, 'ranged_only', 0, 0, 0, 10,") != std::string::npos);
    CHECK(sql.find("INSERT INTO `ai_boss_stand`") == std::string::npos);

    std::cout << "onyxia air policy: ok\n";
    return 0;
}
