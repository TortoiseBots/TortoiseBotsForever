#include "forever/src/host/TbPerfGuardPure.h"

#include <cstdlib>
#include <iostream>
#include <string>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace TortoiseBots::perfguard;

static Mark MakeMark()
{
    Mark mark;
    mark.guid = 4242;
    mark.mapId = 389;
    CopyField(mark.bot, kBotLen, "Bob");
    CopyField(mark.phase, kPhaseLen, "engine");
    CopyField(mark.step, kStepLen, "action");
    CopyField(mark.detail, kDetailLen, "reach melee");
    return mark;
}

int main()
{
    std::cout << "Starting TortoiseBots perf guard tests...\n";

    // The marker records the work a step is doing and reads it back: bot, guid, map, phase, step, detail.
    Cell cell;
    CHECK(Snapshot(cell).Empty());
    Publish(cell, MakeMark());
    Mark const read = Snapshot(cell);
    CHECK(read.guid == 4242);
    CHECK(read.mapId == 389);
    CHECK(std::string(read.bot) == "Bob");
    CHECK(std::string(read.phase) == "engine");
    CHECK(std::string(read.step) == "action");
    CHECK(std::string(read.detail) == "reach_melee");
    std::cout << "  [PASS] the marker records the step\n";

    // ... and clears it after the step: the published mark is empty again, so a later hang names nothing.
    Publish(cell, Mark());
    CHECK(Snapshot(cell).Empty());
    // A reader that catches the writer mid-publish (odd seq) gets no claim, not half a mark.
    cell.seq.store(7, std::memory_order_relaxed);
    CHECK(Snapshot(cell).Empty());
    std::cout << "  [PASS] the marker clears after the step\n";

    // Field copy: whitespace and '=' become '_' so one line stays `key=value`; a long name is cut and terminated.
    char small[6] = {};
    CopyField(small, sizeof(small), "reach melee");
    CHECK(std::string(small) == "reach");
    char eq[8] = {};
    CopyField(eq, sizeof(eq), "a=b c");
    CHECK(std::string(eq) == "a_b_c");
    char empty[4] = {};
    CopyField(empty, sizeof(empty), nullptr);
    CHECK(empty[0] == 0);
    std::cout << "  [PASS] names stay one key=value field\n";

    // The slow-step rule: over the threshold, not at it; at most one line per bot per 10 s; 0 = off.
    SlowStepRule slow;
    std::int64_t lastLogMs = 0;
    CHECK(!slow.ShouldLog(250, 1000, lastLogMs));
    CHECK(lastLogMs == 0);
    CHECK(slow.ShouldLog(251, 1000, lastLogMs));
    CHECK(lastLogMs == 1000);
    CHECK(!slow.ShouldLog(9000, 10999, lastLogMs));
    CHECK(slow.ShouldLog(9000, 11000, lastLogMs));
    CHECK(lastLogMs == 11000);
    SlowStepRule slowOff;
    slowOff.thresholdMs = 0;
    std::int64_t offLogMs = 0;
    CHECK(!slowOff.ShouldLog(60000, 1000, offLogMs));
    CHECK(offLogMs == 0);
    std::cout << "  [PASS] the slow-step rule fires above, rate-limits and stops at 0\n";

    // One step's spans: the slow work is named where it ends, not the cheap phase that followed it.
    SlowStepTracker tracker;
    tracker.rule.thresholdMs = 250;
    std::int64_t trackerLast = 0;
    std::uint32_t trackerMs = 0;
    tracker.Begin(1000);
    CHECK(!tracker.CloseSpan(1100, trackerLast, trackerMs));
    CHECK(tracker.CloseSpan(1400, trackerLast, trackerMs));
    CHECK(trackerMs == 300);
    CHECK(trackerLast == 1400);
    CHECK(!tracker.CloseSpan(1450, trackerLast, trackerMs));      // the cheap phase after it is not named
    CHECK(!tracker.End(1500, trackerLast, trackerMs));
    std::cout << "  [PASS] a slow piece of work is named before a later cheap one\n";

    // A long final span writes at the step's end; so does a step whose parts each stayed under the threshold.
    SlowStepTracker tail;
    tail.rule.thresholdMs = 250;
    std::int64_t tailLast = 0;
    std::uint32_t tailMs = 0;
    tail.Begin(0);
    CHECK(!tail.CloseSpan(100, tailLast, tailMs));
    CHECK(tail.End(600, tailLast, tailMs));
    CHECK(tailMs == 500);
    SlowStepTracker sum;
    sum.rule.thresholdMs = 250;
    std::int64_t sumLast = 0;
    std::uint32_t sumMs = 0;
    sum.Begin(0);
    CHECK(!sum.CloseSpan(100, sumLast, sumMs));
    CHECK(!sum.CloseSpan(200, sumLast, sumMs));
    CHECK(sum.End(300, sumLast, sumMs));
    CHECK(sumMs == 300);
    std::cout << "  [PASS] the step's long tail and summed pieces still write one line\n";

    // A quick nested call (a path query inside an action) does not hide the slow caller's span.
    SlowStepTracker nested;
    nested.rule.thresholdMs = 250;
    std::int64_t nestedLast = 0;
    std::uint32_t nestedMs = 0;
    nested.Begin(0);
    CHECK(!nested.CloseSpan(200, nestedLast, nestedMs));   // the caller's first span, 200 ms
    CHECK(!nested.CloseSpan(210, nestedLast, nestedMs));   // the nested call, 10 ms
    CHECK(nested.CloseSpan(600, nestedLast, nestedMs));    // the caller again, 390 ms: this is the one named
    CHECK(nestedMs == 390);
    std::cout << "  [PASS] a quick nested call leaves the caller's slow span to be named\n";

    // The rate limit is per bot, not per step: two slow spans in one step, 10 s apart, both name themselves.
    SlowStepTracker multi;
    multi.rule.thresholdMs = 250;
    std::int64_t multiLast = 0;
    std::uint32_t multiMs = 0;
    multi.Begin(0);
    CHECK(multi.CloseSpan(400, multiLast, multiMs));
    CHECK(multiMs == 400);
    CHECK(multi.CloseSpan(15000, multiLast, multiMs));
    CHECK(multiMs == 14600);
    CHECK(multiLast == 15000);
    CHECK(!multi.End(15050, multiLast, multiMs));          // the fallback never adds another line
    std::cout << "  [PASS] a long step names each slow span it is allowed to\n";

    // A rate-limited slow piece does not let a later cheap phase name the step.
    SlowStepTracker limited;
    limited.rule.thresholdMs = 250;
    std::int64_t limitedLast = 10000;
    std::uint32_t limitedMs = 0;
    limited.Begin(10500);
    CHECK(!limited.CloseSpan(10900, limitedLast, limitedMs));   // 400 ms, but the bot wrote 0.9 s ago
    CHECK(!limited.End(11400, limitedLast, limitedMs));
    std::cout << "  [PASS] a rate-limited slow piece keeps the step silent\n";

    // The watchdog rule: a pass over the threshold reports, then again every 5 s while it lasts; 0 = off.
    WatchdogRule watch;
    std::int64_t nextReportMs = 0;
    CHECK(!watch.ShouldReport(5000, 10000, nextReportMs));
    CHECK(nextReportMs == 0);
    CHECK(watch.ShouldReport(5001, 10000, nextReportMs));
    CHECK(nextReportMs == 15000);
    CHECK(!watch.ShouldReport(9000, 14999, nextReportMs));
    CHECK(watch.ShouldReport(15001, 15000, nextReportMs));
    CHECK(nextReportMs == 20000);
    // The end of a pass clears the schedule: the next pass reports at its own threshold again.
    nextReportMs = 0;
    CHECK(!watch.ShouldReport(100, 30000, nextReportMs));
    CHECK(watch.ShouldReport(6000, 31000, nextReportMs));
    WatchdogRule watchOff;
    watchOff.thresholdMs = 0;
    std::int64_t offNext = 0;
    CHECK(!watchOff.ShouldReport(120000, 1000, offNext));
    CHECK(offNext == 0);
    std::cout << "  [PASS] the watchdog reports after the threshold, repeats every 5 s and stops at 0\n";

    // The line names the bot, the map, the phase, the step and the elapsed time; missing fields read '-'.
    std::string const line = Line("BOTSLOW", MakeMark(), 812);
    CHECK(line.rfind("TortoiseBots: BOTSLOW ", 0) == 0);
    CHECK(line.find(" ms=812 ") != std::string::npos);
    CHECK(line.find(" bot=Bob ") != std::string::npos);
    CHECK(line.find(" guid=4242 ") != std::string::npos);
    CHECK(line.find(" map=389 ") != std::string::npos);
    CHECK(line.find(" phase=engine ") != std::string::npos);
    CHECK(line.find(" step=action ") != std::string::npos);
    CHECK(line.find(" detail=reach_melee") != std::string::npos);
    // Map 0 is Eastern Kingdoms: a named bot on it must not read as "no map".
    Mark mapZero = MakeMark();
    mapZero.mapId = 0;
    std::string const mapZeroLine = Line("BOTSLOW", mapZero, 500);
    CHECK(mapZeroLine.find(" map=0 ") != std::string::npos);
    std::string const emptyLine = Line("BOTHANG", Mark(), 6000);
    CHECK(emptyLine.find(" bot=- ") != std::string::npos);
    CHECK(emptyLine.find(" guid=- ") != std::string::npos);
    CHECK(emptyLine.find(" map=- ") != std::string::npos);
    CHECK(emptyLine.find(" phase=- ") != std::string::npos);
    CHECK(emptyLine.find(" step=- ") != std::string::npos);
    CHECK(emptyLine.find(" detail=-") != std::string::npos);
    std::cout << "  [PASS] the line carries every field\n";

    std::cout << "RESULT: PASS (test_perf_guard_pure)\n";
    return 0;
}
