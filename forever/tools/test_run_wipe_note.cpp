// Standalone check of the wipe-return refusal note (forever/src/host/run/TbRunWipeNotePure.h): no game types, no server.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_wipe_note.cpp -o /tmp/test_run_wipe_note && /tmp/test_run_wipe_note
//
// What it pins: the text of one candidate (the live unit with its entry, guid low, health and distance and the clear
// radius the check used; no unit; no read; the plan's own pack), the newest-first order, and the cut at a whole
// candidate when the line outgrows its cap.
#include "forever/src/host/run/TbRunWipeNotePure.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace TortoiseBots::run;

namespace
{
int failures = 0;
int checks = 0;

void Check(bool ok, std::string const& what)
{
    ++checks;
    if (!ok)
    {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

wipenote::Candidate Live(std::size_t step, float y, std::uint32_t entry, std::uint64_t guid, std::uint32_t hp,
    float distance, float clear)
{
    wipenote::Candidate c;
    c.step = step;
    c.x = 10.0f;
    c.y = y;
    c.z = -5.0f;
    c.liveRead = true;
    c.hasUnit = true;
    c.entry = entry;
    c.guidLow = guid;
    c.hpPct = hp;
    c.liveDistanceYd = distance;
    c.liveClearYd = clear;
    c.readRangeYd = 80.0f;
    return c;
}
} // namespace

int main()
{
    // One candidate held by a live unit: entry, guid low, health, its distance, and the radius the check used.
    {
        std::vector<wipenote::Candidate> rows = {Live(270, 120.0f, 1234, 5678, 78, 14.25f, 33.9f)};
        std::string const detail = wipenote::Detail(rows);
        Check(detail == " (tried, newest first: step 271 at 10.0 120.0 -5.0: entry 1234 guid 5678 hp 78% at 14.2 yd, "
                        "clear 33.9 yd)",
            "live unit text");
    }
    // A live unit that stands in a live pack's footprint: the pack is named by the unit's own position, never by
    // the entry it shares with a far-away step.
    {
        wipenote::Candidate c = Live(236, 2112.0f, 3851, 5, 100, 8.0f, 22.0f);
        c.unitPacked = true;
        c.unitStep = 243;
        std::string const detail = wipenote::Detail({c});
        Check(detail == " (tried, newest first: step 237 at 10.0 2112.0 -5.0: entry 3851 guid 5 hp 100% at 8.0 yd, "
                        "clear 22.0 yd, in the pack of step 244 by its position)",
            "unit's pack by position");
    }
    // No live unit in the read, the plan's own pack holds it: both are said.
    {
        wipenote::Candidate c;
        c.step = 269;
        c.x = 1.0f;
        c.y = 2.0f;
        c.z = 3.0f;
        c.liveRead = true;
        c.readRangeYd = 80.0f;
        c.planHeld = true;
        c.planStep = 272;
        c.planClearYd = 55.0f;
        std::string const detail = wipenote::Detail({c});
        Check(detail == " (tried, newest first: step 270 at 1.0 2.0 3.0: no live unit within 80.0 yd; plan pack of "
                        "step 273, clear 55.0 yd)",
            "plan-held text");
    }
    // The point was not read at all.
    {
        wipenote::Candidate c;
        c.step = 4;
        c.planHeld = true;
        c.planStep = 9;
        c.planClearYd = 20.0f;
        Check(wipenote::Detail({c}).find("live read none; plan pack of step 10, clear 20.0 yd") != std::string::npos,
            "no read text");
    }
    // Newest first, in the order given; every candidate kept when they fit.
    {
        std::vector<wipenote::Candidate> rows = {Live(271, 0.0f, 11, 111, 90, 1.0f, 30.0f),
            Live(270, 10.0f, 22, 222, 80, 2.0f, 30.0f), Live(269, 20.0f, 33, 333, 70, 3.0f, 30.0f)};
        std::string const detail = wipenote::Detail(rows);
        std::size_t const first = detail.find("step 272 ");
        std::size_t const second = detail.find("step 271 ");
        std::size_t const third = detail.find("step 270 ");
        Check(first != std::string::npos && second != std::string::npos && third != std::string::npos &&
                first < second && second < third,
            "newest first");
        Check(detail.back() == ')' && detail.find("...") == std::string::npos, "all kept when they fit");
    }
    // Over its cap: whole candidates only, then a clean ellipsis.
    {
        std::vector<wipenote::Candidate> rows;
        for (std::size_t i = 0; i < 6; ++i)
            rows.push_back(Live(270 + i, static_cast<float>(i), 1000 + static_cast<std::uint32_t>(i), 50 + i, 50, 9.0f, 40.0f));
        std::string const detail = wipenote::Detail(rows, 140);
        Check(detail.size() <= 140 + std::string(" (tried, newest first: ").size() + 3, "cap respected");
        Check(detail.find("yd; ...)") != std::string::npos, "cut after a whole candidate");
        Check(detail.find("step 271 ") != std::string::npos, "the newest is kept");
    }
    // Nothing tried: no appendix at all.
    Check(wipenote::Detail({}).empty(), "empty list, empty appendix");

    // The live read's unit, as the search judged the point: the nearer unit with a short reach does not hide the
    // farther one that really held the landing.
    {
        std::vector<wipenote::LiveUnit> units = {{16.0f, 6.0f}, {25.0f, 30.0f}};
        Check(wipenote::NearestHoldingUnit(units) == 1, "the holder over the nearer short reach");
        units = {{10.0f, 30.0f}, {25.0f, 6.0f}};
        Check(wipenote::NearestHoldingUnit(units) == 0, "the nearest holder when several hold");
        units = {{10.0f, 6.0f}, {25.0f, 6.0f}};
        Check(wipenote::NearestHoldingUnit(units) == 0, "no holder: the nearest unit is still named");
        Check(wipenote::NearestHoldingUnit({}) == wipenote::kNoUnit, "no unit read");
    }

    if (failures == 0)
    {
        std::printf("wipe note: %d checks passed\n", checks);
        return 0;
    }
    std::printf("wipe note: %d of %d checks failed\n", failures, checks);
    return 1;
}
