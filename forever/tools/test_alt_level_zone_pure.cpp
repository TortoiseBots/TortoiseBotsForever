// Pure checks for the alt level-zone move (host/TbAltLevelZonePure.h).
//
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_alt_level_zone_pure.cpp -o /tmp/t && /tmp/t
//
// Case 1 compares the window rule with the engine's shared policy (ai/playerbot/policy/rpg/ZoneMigratePolicy.h); that
// include is the test's own, the pure header itself stays core- and engine-free.
#include "host/TbAltLevelZonePure.h"

#include "ai/playerbot/policy/rpg/ZoneMigratePolicy.h"

#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace pure = tbhost::altlevelzone::pure;

namespace
{
int g_checks = 0;
int g_failed = 0;

void Check(bool ok, char const* what, int a = 0, int b = 0, int c = 0)
{
    ++g_checks;
    if (ok)
        return;
    ++g_failed;
    std::printf("FAIL: %s (%d, %d, %d)\n", what, a, b, c);
}

pure::Spot MakeSpot(std::uint32_t safeLoc, std::uint32_t zone, std::int32_t level, std::uint8_t homeMask,
    bool capital, float x = 0.0f)
{
    pure::Spot spot;
    spot.safeLoc = safeLoc;
    spot.zone = zone;
    spot.level = level;
    spot.map = 0;
    spot.x = x;
    spot.y = 0.0f;
    spot.z = 0.0f;
    spot.homeMask = homeMask;
    spot.capital = capital;
    spot.name = "zone";
    return spot;
}

// rnd(n) from a script: each call returns the next value, and a value >= n wraps.
struct ScriptedRnd
{
    std::vector<std::size_t> values;
    std::size_t next = 0;
    std::size_t operator()(std::size_t n)
    {
        std::size_t const v = next < values.size() ? values[next++] : 0;
        return n ? v % n : 0;
    }
};

void InWindowMatchesTheSharedRule()
{
    for (std::int32_t bot = 1; bot <= 60; ++bot)
        for (std::int32_t zone = -1; zone <= 70; ++zone)
            for (int capital = 0; capital <= 1; ++capital)
                Check(pure::InWindow(zone, bot, pure::kNearWindow, capital != 0) ==
                          ai::LevelFittingTeleportAllowsZone(zone, bot, capital != 0),
                    "InWindow matches LevelFittingTeleportAllowsZone", bot, zone, capital);
}

void WhySkip()
{
    Check(pure::WhySkip(9, 6, false) == pure::Skip::BelowMinLevel, "level 9 is below the minimum");
    Check(pure::WhySkip(30, 0, false) == pure::Skip::UnknownZoneLevel, "zone 0 is unknown");
    Check(pure::WhySkip(30, -1, false) == pure::Skip::UnknownZoneLevel, "zone -1 is unknown");
    Check(pure::WhySkip(30, 28, false) == pure::Skip::InBand, "level 30 in a level 28 zone is in band");
    Check(pure::WhySkip(30, 28, true) == pure::Skip::None, "a capital never fits");
    Check(pure::WhySkip(30, 6, false) == pure::Skip::None, "level 30 in a level 6 zone moves");
    Check(pure::WhySkip(10, 15, false) == pure::Skip::InBand, "level 10 at the window edge is in band");
}

void EnemyHome()
{
    Check(pure::EnemyHome(pure::kAreaTeamAlly, pure::Team::Horde), "ally home is enemy to Horde");
    Check(!pure::EnemyHome(pure::kAreaTeamAlly, pure::Team::Alliance), "ally home is not enemy to Alliance");
    Check(pure::EnemyHome(pure::kAreaTeamHorde, pure::Team::Alliance), "horde home is enemy to Alliance");
    Check(!pure::EnemyHome(pure::kAreaTeamHorde, pure::Team::Horde), "horde home is not enemy to Horde");
    Check(!pure::EnemyHome(0, pure::Team::Horde), "no home mask is never enemy");
    Check(!pure::EnemyHome(pure::kAreaTeamAlly | pure::kAreaTeamHorde, pure::Team::Horde), "any mask is never enemy");
    Check(!pure::EnemyHome(pure::kAreaTeamAlly | pure::kAreaTeamHorde, pure::Team::Alliance), "any mask is never enemy");
}

void Improves()
{
    Check(pure::Improves(28, 30, 6, false), "level 28 improves on zone 6 for a level 30 bot");
    Check(!pure::Improves(5, 30, 6, false), "level 5 is further from 30 than zone 6");
    Check(!pure::Improves(54, 30, 6, false), "equal distance is no improvement");
    Check(pure::Improves(5, 30, 6, true), "a capital is infinitely far");
}

void Candidates()
{
    std::vector<pure::Spot> spots{
        MakeSpot(100, 11, 20, pure::kAreaTeamAlly, false),   // own faction home
        MakeSpot(101, 21, 20, pure::kAreaTeamHorde, false),  // enemy home
        MakeSpot(102, 31, 20, 0, true),                      // capital
        MakeSpot(103, 41, 45, 0, false),                     // out of the near window
        MakeSpot(104, 51, 22, 0, false),                     // fits
    };
    std::vector<std::size_t> const ally = pure::Candidates(spots, 20, pure::kNearWindow, pure::Team::Alliance);
    Check(ally.size() == 2, "Alliance level 20 gets the ally home and the fitting spot only", int(ally.size()));
    Check(ally.size() == 2 && ally[0] == 0 && ally[1] == 4, "candidate order is table order");
    std::vector<std::size_t> const horde = pure::Candidates(spots, 20, pure::kNearWindow, pure::Team::Horde);
    Check(horde.size() == 2, "Horde level 20 gets the horde home and the fitting spot only", int(horde.size()));
    Check(horde.size() == 2 && horde[0] == 1 && horde[1] == 4, "horde candidate order is table order");
}

void AttemptPlan()
{
    // Two graveyards of one zone and one of another: every spot is planned, so a guarded or refused first pick of a
    // zone cannot shadow that zone's other graveyard.
    std::vector<pure::Spot> spots{
        MakeSpot(100, 11, 20, 0, false), MakeSpot(101, 11, 20, 0, false), MakeSpot(102, 21, 20, 0, false)};
    ScriptedRnd rnd;
    std::vector<std::size_t> const plan = pure::AttemptPlan(spots, {0, 1, 2}, {}, rnd);
    Check(plan.size() == 3, "every near spot is planned", int(plan.size()));
    Check(std::set<std::size_t>(plan.begin(), plan.end()) == std::set<std::size_t>{0, 1, 2},
        "the plan holds each spot once");
    Check(std::set<std::size_t>(plan.begin(), plan.end()).size() == plan.size(), "no spot repeats in the plan");

    // Twelve near-band zones and three wider-band spots: the near band takes kMaxAttempts - kWideReserve, so the
    // second look keeps its share of the budget even when the first has zones to spare.
    std::vector<pure::Spot> many;
    for (std::uint32_t zone = 0; zone < 12; ++zone)
        many.push_back(MakeSpot(zone, 200 + zone, 20, 0, false));
    for (std::uint32_t zone = 0; zone < 3; ++zone)
        many.push_back(MakeSpot(90 + zone, 400 + zone, 26, 0, false));
    std::vector<std::size_t> near;
    for (std::size_t i = 0; i < 12; ++i)
        near.push_back(i);
    ScriptedRnd zero;
    std::vector<std::size_t> const budget = pure::AttemptPlan(many, near, {12, 13, 14}, zero);
    Check(budget.size() == pure::kMaxAttempts, "at most kMaxAttempts attempts", int(budget.size()));
    std::size_t nearCount = 0;
    std::size_t wideCount = 0;
    for (std::size_t const index : budget)
    {
        if (index < 12)
            ++nearCount;
        else
            ++wideCount;
    }
    Check(nearCount == pure::kMaxAttempts - pure::kWideReserve, "the near band leaves the wider band its reserve",
        int(nearCount));
    Check(wideCount == pure::kWideReserve, "the wider band uses its whole reserve", int(wideCount));

    // With no wider-band spot the near band may use the whole budget.
    std::vector<std::size_t> const all = pure::AttemptPlan(many, near, {}, zero);
    Check(all.size() == pure::kMaxAttempts, "the whole budget goes to the near band", int(all.size()));

    // A spot that fits both bands is planned once.
    ScriptedRnd again;
    std::vector<std::size_t> const both = pure::AttemptPlan(spots, {0, 1}, {1, 2}, again);
    Check(both.size() == 3, "an overlapping spot is planned once", int(both.size()));

    Check(pure::AttemptPlan(spots, {}, {}, zero).empty(), "no candidates give no attempts");
}

void WideWindowPass()
{
    std::vector<pure::Spot> spots{MakeSpot(100, 11, 37, 0, false)};
    Check(pure::Candidates(spots, 30, pure::kNearWindow, pure::Team::Alliance).empty(), "distance 7 is outside +-5");
    std::vector<std::size_t> const wide = pure::Candidates(spots, 30, pure::kWideWindow, pure::Team::Alliance);
    Check(wide.size() == 1 && wide[0] == 0, "distance 7 is inside +-8");
}

void UncoveredLevels()
{
    std::vector<pure::Spot> spots{MakeSpot(100, 11, 10, 0, false), MakeSpot(101, 21, 20, 0, false),
        MakeSpot(102, 31, 30, 0, false), MakeSpot(103, 41, 40, 0, false)};
    std::vector<int> const uncovered = pure::UncoveredLevels(spots, pure::Team::Alliance);
    std::vector<int> expected;
    for (int level = 46; level <= 60; ++level)
        expected.push_back(level);
    Check(uncovered == expected, "levels 46..60 are uncovered when the highest spot is 40");
    Check(std::set<int>(uncovered.begin(), uncovered.end()).count(45) == 0, "level 45 is covered by the level 40 spot");
}

void ReasonText()
{
    pure::Reason const all[] = {pure::Reason::Ok, pure::Reason::Disabled, pure::Reason::BelowMinLevel,
        pure::Reason::Dead, pure::Reason::Teleporting, pure::Reason::InCombat, pure::Reason::InFlight,
        pure::Reason::GroupedWithPlayer, pure::Reason::Instance, pure::Reason::UnknownZoneLevel, pure::Reason::InBand,
        pure::Reason::NoSpot, pure::Reason::TeleportFailed};
    char const* expected[] = {"ok", "disabled", "below-min-level", "dead", "teleporting", "in-combat", "in-flight",
        "grouped-with-player", "instance", "unknown-zone-level", "in-band", "no-spot", "teleport-failed"};
    Check(sizeof(all) / sizeof(all[0]) == 13 && sizeof(expected) / sizeof(expected[0]) == 13, "13 reasons");
    std::set<std::string> words;
    for (std::size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i)
    {
        std::string const text = pure::ReasonText(all[i]);
        Check(text == expected[i], "reason word", int(i));
        words.insert(text);
    }
    Check(words.size() == 13, "every reason word is unique");
}

void DropText()
{
    pure::Drop const all[] = {pure::Drop::None, pure::Drop::NoSafeLoc, pure::Drop::Elsewhere, pure::Drop::NoMap,
        pure::Drop::NotContinent, pure::Drop::NoZone, pure::Drop::PointUnplaced, pure::Drop::ZoneMismatch,
        pure::Drop::NoLevel};
    char const* expected[] = {"kept", "no such safe loc", "the safe loc is elsewhere", "no such map",
        "the map is not a continent", "no such zone", "the terrain data cannot place its point",
        "its point lies in another zone", "the world rates its zone no level"};
    Check(sizeof(all) / sizeof(all[0]) == 9 && sizeof(expected) / sizeof(expected[0]) == 9, "9 drops");
    std::set<std::string> words;
    for (std::size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i)
    {
        std::string const text = pure::DropText(all[i]);
        Check(text == expected[i], "drop word", int(i));
        words.insert(text);
    }
    Check(words.size() == 9, "every drop word is unique");
}

// A complete, agreeing row: only the answers named at the call change from case to case.
pure::Placement At(std::uint32_t zone, std::uint32_t area)
{
    pure::Placement placement;
    placement.zone = zone;
    placement.area = area;
    return placement;
}

pure::Drop Drop(bool safeLocKnown, bool samePoint, bool mapKnown, bool continent, bool zoneKnown,
    pure::Placement const& cold, pure::Placement const& loaded, bool levelKnown)
{
    return pure::WhyDropSpot(safeLocKnown, samePoint, mapKnown, continent, zoneKnown, cold, loaded, 10, levelKnown);
}

// The core answers an unloaded tile from the grid file alone, so the host asks for the placement twice and the loaded
// answer decides. These cases are the rule a cold-only read would have broken: a row whose grid answer names its zone
// but whose loaded answer places the point in a capital is dropped instead of kept and rated as the zone it names.
void LoadedPlacement()
{
    pure::Placement const here = At(10, 10);
    pure::Placement const capital = At(1638, 1638);
    Check(Drop(true, true, true, true, true, here, capital, true) == pure::Drop::ZoneMismatch,
        "a cold read the loaded terrain corrects drops the row");
    Check(Drop(true, true, true, true, true, capital, here, true) == pure::Drop::None,
        "the loaded terrain's answer keeps the row");
    Check(Drop(true, true, true, true, true, here, At(0, 0), true) == pure::Drop::PointUnplaced,
        "a point only the cold read placed drops");
    Check(Drop(true, true, true, true, true, At(0, 0), here, true) == pure::Drop::PointUnplaced,
        "a point the cold read could not place drops");
    Check(Drop(true, true, true, true, true, here, here, true) == pure::Drop::None,
        "an unchanged answer keeps the row");
    Check(pure::PlacementChanged(At(10, 10), capital), "a changed zone is seen");
    Check(pure::PlacementChanged(At(10, 10), At(10, 11)), "a changed area is seen");
    Check(!pure::PlacementChanged(here, here), "the same answer is not a change");
}

void WhyDropSpot()
{
    pure::Placement const here = At(10, 10);
    pure::Drop const kept = Drop(true, true, true, true, true, here, here, true);
    Check(kept == pure::Drop::None, "an agreeing row is kept", int(kept));
    Check(Drop(false, true, true, true, true, here, here, true) == pure::Drop::NoSafeLoc, "an unknown safe loc drops");
    Check(Drop(true, false, true, true, true, here, here, true) == pure::Drop::Elsewhere, "a moved safe loc drops");
    Check(Drop(true, true, false, true, true, here, here, true) == pure::Drop::NoMap, "an unknown map drops");
    Check(Drop(true, true, true, false, true, here, here, true) == pure::Drop::NotContinent, "an instance map drops");
    Check(Drop(true, true, true, true, false, here, here, true) == pure::Drop::NoZone, "an unknown zone drops");
    Check(Drop(true, true, true, true, true, At(0, 0), At(0, 0), true) == pure::Drop::PointUnplaced,
        "a point the terrain cannot place drops");
    Check(Drop(true, true, true, true, true, here, At(0, 0), true) == pure::Drop::PointUnplaced,
        "a point that resolves to no zone drops");
    // The finding this rule answers: a row named Mulgore whose point the core places in Thunder Bluff, or a Duskwood
    // row that lands in Westfall, is refused instead of rated and filtered as the zone it names.
    Check(Drop(true, true, true, true, true, here, At(1638, 1638), true) == pure::Drop::ZoneMismatch,
        "a point in the capital the row does not name drops");
    Check(Drop(true, true, true, true, true, here, At(40, 40), true) == pure::Drop::ZoneMismatch,
        "a point in a neighbour zone drops");
    // The row's shipped level is evidence: only the world's own answer makes a spot usable.
    Check(Drop(true, true, true, true, true, here, here, false) == pure::Drop::NoLevel,
        "a zone the world rates no level drops");
    // The first missing answer is the one the log names.
    Check(Drop(false, false, false, false, false, At(0, 0), At(0, 0), false) == pure::Drop::NoSafeLoc,
        "the order starts at the safe loc");
    Check(Drop(true, true, true, true, true, here, At(1638, 1638), false) == pure::Drop::ZoneMismatch,
        "the zone is checked before the level");
}

} // namespace

int main()
{
    InWindowMatchesTheSharedRule();
    WhySkip();
    EnemyHome();
    Improves();
    Candidates();
    AttemptPlan();
    WideWindowPass();
    UncoveredLevels();
    ReasonText();
    DropText();
    WhyDropSpot();
    LoadedPlacement();
    std::printf("test_alt_level_zone_pure: %d checks passed\n", g_checks - g_failed);
    return g_failed ? 1 : 0;
}
