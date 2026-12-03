// The post-revive rescue rules: ai/playerbot/policy/death/RelocationPolicy.h (eligibility, death count, town loop)
// and the level-fitting spot choice host/TbAltLevelZonePure.h (which zone a rescue may land in).
#include "../ai/playerbot/policy/death/RelocationPolicy.h"
#include "../forever/src/host/TbAltLevelZonePure.h"

#include <cstdlib>
#include <iostream>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::CheckHopeless;
using ai::CheckRescueScope;
using ai::HopelessFacts;
using ai::RelocateDeathMinimum;
using ai::RelocateDecision;
using ai::RelocateEligible;
using ai::RelocateRefusal;
using ai::RescueScope;

namespace pure = tbhost::altlevelzone::pure;

static RescueScope GoodScope()
{
    RescueScope scope;
    scope.switchOn = true;
    scope.headlessSession = true;
    scope.inWorld = true;
    scope.autonomous = true;
    return scope;
}

static HopelessFacts GoodFacts()
{
    HopelessFacts facts;
    facts.botLevel = 10;
    facts.areaLevel = 30;   // more than five above a level 10
    facts.deathCount = 2;
    return facts;
}

static pure::Spot MakeSpot(std::uint32_t zone, std::int32_t level, std::uint8_t homeMask, bool capital,
    std::uint32_t map = 0)
{
    pure::Spot spot;
    spot.zone = zone;
    spot.level = level;
    spot.homeMask = homeMask;
    spot.capital = capital;
    spot.map = map;
    spot.name = std::to_string(zone);
    return spot;
}

int main()
{
    std::cout << "Starting TortoiseBots relocation policy tests...\n";

    // The scope every rescue needs: switch on, a headless pool/alt bot playing alone, not mid-teleport, not in a
    // battleground, not in a group with a real player, no master, not pinned.
    CHECK(CheckRescueScope(GoodScope()) == RelocateRefusal::None);
    {
        RescueScope scope = GoodScope();
        scope.switchOn = false;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::Disabled);
        scope = GoodScope();
        scope.headlessSession = false;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::NoSession);
        scope = GoodScope();
        scope.inWorld = false;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::NotInWorld);
        scope = GoodScope();
        scope.beingTeleported = true;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::Teleporting);
        scope = GoodScope();
        scope.battleground = true;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::Battleground);
        scope = GoodScope();
        scope.groupedWithPlayer = true;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::GroupedWithPlayer);
        scope = GoodScope();
        scope.autonomous = false;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::NotAutonomous);
        scope = GoodScope();
        scope.hasMaster = true;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::HasMaster);
        scope = GoodScope();
        scope.pinned = true;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::Pinned);
        scope = GoodScope();
        scope.dungeonCrew = true;
        CHECK(CheckRescueScope(scope) == RelocateRefusal::DungeonCrew);
    }
    std::cout << "  [PASS] rescue scope refusals\n";

    // A bot dying where the area outlevels it is moved after two deaths, never after one.
    {
        CHECK(RelocateEligible(CheckHopeless(GoodScope(), GoodFacts())));
        HopelessFacts facts = GoodFacts();
        facts.deathCount = 1;
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::NotEnoughDeaths);
        facts.areaLevel = 15;   // 10 + 5 fits
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::Fits);
        facts.areaLevel = 16;
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::NotEnoughDeaths);
        facts.areaLevel = 0;    // unknown area level fails closed
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::NoAreaLevel);
        facts = GoodFacts();
        facts.inInstance = true;
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::Instance);
    }
    std::cout << "  [PASS] an outlevelled area needs two deaths\n";

    // A sub-10 bot in a 20+ area needs one death: it cannot fight back at all. An isolated start zone needs one at
    // any level (there is no walk out).
    {
        CHECK(RelocateDeathMinimum(9, 20, false, false) == 1);
        CHECK(RelocateDeathMinimum(9, 19, false, false) == 2);
        CHECK(RelocateDeathMinimum(10, 20, false, false) == 2);
        CHECK(RelocateDeathMinimum(1, 0, true, false) == 1);    // isolated custom start
        CHECK(RelocateDeathMinimum(40, 0, true, false) == 1);
        CHECK(RelocateDeathMinimum(1, 0, false, true) == 1);    // guarded hostile town
        CHECK(RelocateDeathMinimum(40, 0, false, true) == 2);
        HopelessFacts facts = GoodFacts();
        facts.botLevel = 9;
        facts.areaLevel = 20;
        facts.deathCount = 1;
        CHECK(RelocateEligible(CheckHopeless(GoodScope(), facts)));
        facts.areaLevel = 16;   // outlevelled, but not the 20+ shortcut: two deaths
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::NotEnoughDeaths);
        facts = GoodFacts();
        facts.botLevel = 40;
        facts.areaLevel = 0;
        facts.isolatedZone = true;
        facts.deathCount = 1;
        CHECK(RelocateEligible(CheckHopeless(GoodScope(), facts)));
    }
    std::cout << "  [PASS] a sub-10 bot in a 20+ area and any bot in an isolated zone move after one death\n";

    // A guarded hostile town is evidence of its own (it has no usable area level), and an isolated start zone is
    // moved whatever its area level.
    {
        HopelessFacts facts = GoodFacts();
        facts.areaLevel = 0;
        facts.avoidTowns = true;
        facts.hostileTown = true;
        facts.botLevel = 9;
        facts.deathCount = 1;
        CHECK(RelocateEligible(CheckHopeless(GoodScope(), facts)));
        facts.avoidTowns = false;    // the switch off: no town evidence
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::NoAreaLevel);
        facts = GoodFacts();
        facts.areaLevel = 0;
        facts.isolatedZone = true;
        CHECK(RelocateEligible(CheckHopeless(GoodScope(), facts)));
        facts.allowIsolatedZones = true;    // allowed starts are not a rescue cause
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::NoAreaLevel);
    }
    std::cout << "  [PASS] hostile town and isolated zone are evidence of their own\n";

    // The town death loop counts its own deaths: an XP tick between two guard deaths resets the engine count, not
    // the loop, so the loop moves the bot with no death count at all.
    {
        HopelessFacts facts = GoodFacts();
        facts.deathCount = 0;
        facts.areaLevel = 30;
        facts.avoidTowns = true;
        facts.townLoop = true;
        RelocateDecision const decision = CheckHopeless(GoodScope(), facts);
        CHECK(RelocateEligible(decision));
        CHECK(decision.townLoop);
        facts.avoidTowns = false;
        CHECK(CheckHopeless(GoodScope(), facts).refusal == RelocateRefusal::NotEnoughDeaths);
        // The bot revives at the spirit healer just outside the town, where the area fits (or rates nothing): the
        // loop itself is the evidence.
        facts.avoidTowns = true;
        facts.areaLevel = 12;
        RelocateDecision const outsideTown = CheckHopeless(GoodScope(), facts);
        CHECK(RelocateEligible(outsideTown));
        CHECK(outsideTown.townLoop);
        facts.areaLevel = 0;
        CHECK(RelocateEligible(CheckHopeless(GoodScope(), facts)));
    }
    std::cout << "  [PASS] the town death loop moves the bot without a death count\n";

    // The rescue lands in a level-fitting zone other than the one the bot stands in, never a capital or the other
    // team's home zone.
    {
        std::vector<pure::Spot> spots;
        spots.push_back(MakeSpot(12, 8, pure::kAreaTeamAlly, false, 0));   // Elwynn, Alliance home
        spots.push_back(MakeSpot(14, 12, 0, false, 1));                    // the bot's own zone (Durotar)
        spots.push_back(MakeSpot(85, 11, 0, true, 0));                     // a capital
        spots.push_back(MakeSpot(148, 13, 0, false, 1));                   // Darkshore
        spots.push_back(MakeSpot(215, 12, pure::kAreaTeamHorde, false, 1)); // Mulgore, Horde home
        spots.push_back(MakeSpot(400, 40, 0, false, 0));                   // out of the band

        std::vector<std::size_t> const found =
            pure::RelocationCandidates(spots, 12, pure::Team::Alliance, 14);
        CHECK(found.size() == 2);
        CHECK(spots[found[0]].zone == 12);
        CHECK(spots[found[1]].zone == 148);

        // An unknown current zone excludes nothing.
        CHECK(pure::RelocationCandidates(spots, 12, pure::Team::Alliance, 0).size() == 3);
        // Horde: Elwynn is the other team's home, Mulgore is not.
        std::vector<std::size_t> const horde = pure::RelocationCandidates(spots, 12, pure::Team::Horde, 0);
        CHECK(horde.size() == 3);
        CHECK(spots[horde[0]].zone == 14);
        CHECK(spots[horde[1]].zone == 148);
        CHECK(spots[horde[2]].zone == 215);

        // A bot working a guild order is rescued on its own continent only.
        std::vector<std::size_t> const sameOne = pure::RelocationCandidates(spots, 12, pure::Team::Alliance, 14, 1);
        CHECK(sameOne.size() == 1);
        CHECK(spots[sameOne[0]].zone == 148);
        std::vector<std::size_t> const sameZero = pure::RelocationCandidates(spots, 12, pure::Team::Alliance, 14, 0);
        CHECK(sameZero.size() == 1);
        CHECK(spots[sameZero[0]].zone == 12);
        // No fitting spot on that continent: the rescue stays put.
        spots.push_back(MakeSpot(500, 12, 0, false, 2));
        CHECK(pure::RelocationCandidates(spots, 12, pure::Team::Alliance, 0, 9).empty());
    }
    std::cout << "  [PASS] a rescue picks another fitting zone\n";

    std::cout << "TortoiseBots relocation policy tests passed.\n";
    return 0;
}
