// Standalone test of the pool's day rhythm decisions (ai/playerbot/policy/world/PoolDayRhythmPolicy.h) and the schedule
// policy's day-rhythm rules (ai/playerbot/policy/world/PoolSchedulePolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_pool_day_rhythm_policy.cpp -o /tmp/test_pool_day_rhythm_policy
//
// The cases:
//   1. a bot already walking out is not excess again (today's pass plans it twice);
//   2. the busy guard only counts with the rhythm on;
//   3. a session end waits for a busy bot;
//   4. the excess order follows the rhythm (soonest end first) and is today's order when off;
//   5. the curve: interpolation between the hours and the string parser;
//   6. the goal: the curve is a ceiling under the configured target, floored at MinOnline;
//   7. the ramp: whole bots toward the goal at RampPerMinute, never overshooting;
//   8. the start stagger;
//   9. the departure choices and their step order, the arrival gate and the hide-point pick;
//  10. off identity: the new fields change nothing when the switch is off.
//  11. a dead or teleporting bot never starts a walk;
//  12. a target-driven walk is cancelled when the day's target recovers (newest first);
//  13. one 5-per-second logout budget shared by the drain, the target cut and a walk's end;
//  14. a target-driven walk whose session clock ran out still needs a slot of that budget;
//  15. a shutdown ends every walk where it stands, and a target-driven walk still leaves inside the allowance;
//  16. a recovered target counts an interrupted walker's slot before it gives walks back.
//  17. a grouped bot (the host's `busy` fact) is never logged out by the rhythm, at its session's end or a target cut.
#include "ai/playerbot/policy/world/PoolDayRhythmPolicy.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace w = TortoiseBots::world;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{

constexpr std::int64_t kSecond = 1000;
constexpr std::int64_t kMinute = w::kPoolMinuteMs;

// The schedule test's simulator, trimmed to what these cases need: a login becomes Loading and a logout Leaving.
struct Sim
{
    std::vector<w::PoolBotState> bots;
    w::PoolScheduleSettings settings;
    std::vector<std::int64_t> logins;
    std::vector<std::int64_t> logouts;
    w::PoolFaction next = w::PoolFaction::Alliance;
    std::int64_t now = 0;
    std::uint32_t roll = 1;

    w::PoolPass Pass(bool stopping = false, bool shuttingDown = false)
    {
        w::PoolPassInput in;
        in.bots = &bots;
        in.settings = settings;
        in.nowMs = now;
        in.stopping = stopping;
        in.shuttingDown = shuttingDown;
        in.nextFaction = next;
        in.recentLoginsMs = &logins;
        in.recentLogoutsMs = &logouts;
        w::PoolPass pass = w::PlanPoolPass(in);
        next = pass.nextFaction;
        return pass;
    }

    w::PoolBotState* Find(std::uint64_t guid)
    {
        for (w::PoolBotState& bot : bots)
            if (bot.guid == guid)
                return &bot;
        return nullptr;
    }

    void Sync()
    {
        for (w::PoolBotState& bot : bots)
            if (bot.phase == w::PoolPhase::Loading)
                bot.phase = w::PoolPhase::Online;
    }

    void Apply(w::PoolPass const& pass)
    {
        for (std::uint64_t const guid : pass.logins)
        {
            w::PoolBotState* bot = Find(guid);
            CHECK(bot != nullptr);
            if (!bot)
                continue;
            bot->phase = w::PoolPhase::Loading;
            bot->sessionStartMs = now;
            bot->sessionEndsMs = now + w::PoolSessionLengthMs(settings, roll++);
            bot->offlineUntilMs = 0;
            logins.push_back(now);
        }
        for (std::uint64_t const guid : pass.logouts)
        {
            w::PoolBotState* bot = Find(guid);
            CHECK(bot != nullptr);
            if (!bot)
                continue;
            bot->phase = w::PoolPhase::Leaving;
            logouts.push_back(now);
        }
    }
};

w::PoolBotState OnlineBot(std::uint64_t guid, std::uint8_t race, std::int64_t sessionStartMs, std::int64_t sessionEndsMs)
{
    w::PoolBotState bot;
    bot.guid = guid;
    bot.faction = w::PoolFactionOfRace(race);
    bot.phase = w::PoolPhase::Online;
    bot.sessionStartMs = sessionStartMs;
    bot.sessionEndsMs = sessionEndsMs;
    bot.alive = true;
    return bot;
}

char const* const kCurveText = "55,45,35,30,30,30,35,45,55,60,65,70,75,75,75,80,85,90,95,100,100,100,90,70";

} // namespace

int main()
{
    // (1) FAILING FIRST: 12 online, target 10, two of them already walking out. They free their slot like Leaving, so the pass
    // plans no excess logout. Today's policy counts them and plans two more.
    {
        Sim sim;
        sim.settings.targetOnline = 10;
        sim.now = 100 * kMinute;
        for (std::uint64_t i = 0; i < 12; ++i)
            sim.bots.push_back(OnlineBot(i + 1, std::uint8_t(1 + i % 8), 0, sim.now + 30 * kMinute));
        sim.bots[0].departingSinceMs = sim.now - 5 * kSecond;
        sim.bots[1].departingSinceMs = sim.now - 5 * kSecond;
        CHECK(sim.Pass().logouts.empty());
        // Held for comparison: the same pool without the two departures is excess by two.
        sim.bots[0].departingSinceMs = 0;
        sim.bots[1].departingSinceMs = 0;
        CHECK(sim.Pass().logouts.size() == 2);
    }

    // (2) the busy guard only counts with the rhythm on: target lowered 10 -> 5 with every bot busy.
    {
        Sim sim;
        sim.settings.targetOnline = 5;
        sim.settings.dayRhythm = true;
        sim.now = 100 * kMinute;
        for (std::uint64_t i = 0; i < 10; ++i)
        {
            w::PoolBotState bot = OnlineBot(i + 1, std::uint8_t(1 + i % 8), 0, sim.now + 30 * kMinute);
            bot.busy = true;
            sim.bots.push_back(bot);
        }
        CHECK(sim.Pass().logouts.empty());
        sim.settings.dayRhythm = false;
        CHECK(sim.Pass().logouts.size() == 5);                 // off: the busy fact is not read at all
    }

    // (3) a session's end waits for a busy bot (rhythm on): not planned while it is busy, planned once it is free.
    {
        Sim sim;
        sim.settings.targetOnline = 10;
        sim.settings.dayRhythm = true;
        sim.now = 100 * kMinute;
        w::PoolBotState bot = OnlineBot(1, 1, 0, sim.now - kMinute);
        bot.busy = true;
        sim.bots.push_back(bot);
        CHECK(sim.Pass().logouts.empty());
        sim.bots[0].busy = false;
        w::PoolPass const after = sim.Pass();
        CHECK(after.logouts.size() == 1 && after.logouts[0] == 1);
        // Off, the same ended session logs out though its bot is busy.
        sim.bots[0].busy = true;
        sim.settings.dayRhythm = false;
        CHECK(sim.Pass().logouts.size() == 1);
    }

    // (4) the excess order: with the rhythm the sessions due soonest end early; off it is today's newest-session-first.
    {
        Sim sim;
        sim.settings.targetOnline = 2;
        sim.now = 100 * kMinute;
        sim.bots.push_back(OnlineBot(1, 1, 1000, sim.now + 800000));
        sim.bots.push_back(OnlineBot(2, 3, 3000, sim.now + 100000));
        sim.bots.push_back(OnlineBot(3, 4, 5000, sim.now + 900000));
        sim.bots.push_back(OnlineBot(4, 7, 4000, sim.now + 200000));
        sim.settings.dayRhythm = false;
        w::PoolPass const today = sim.Pass();
        CHECK(today.logouts.size() == 2);
        CHECK(today.logouts.size() == 2 && today.logouts[0] == 3 && today.logouts[1] == 4);
        sim.settings.dayRhythm = true;
        w::PoolPass const rhythm = sim.Pass();
        CHECK(rhythm.logouts.size() == 2);
        CHECK(rhythm.logouts.size() == 2 && rhythm.logouts[0] == 2 && rhythm.logouts[1] == 4);
    }

    // (5) the curve: linear between the hours, floored; the parser takes exactly 24 values in 0..100.
    {
        std::array<std::uint8_t, 24> curve = w::kDayRhythmDefaultCurve;
        CHECK(w::DayRhythmPercent(curve, 3, 30) == 30);
        CHECK(w::DayRhythmPercent(curve, 18, 30) == 97);       // 95 -> 100
        CHECK(w::DayRhythmPercent(curve, 23, 30) == 62);       // 70 -> 55
        CHECK(w::DayRhythmPercent(curve, 19, 0) == 100);
        CHECK(w::DayRhythmPercent(curve, 0, 0) == 55);
        CHECK(w::DayRhythmPercent(curve, 12, 59) == 75);       // 75 -> 75

        std::array<std::uint8_t, 24> out{};
        CHECK(w::ParseDayRhythmCurve(kCurveText, out));
        CHECK(out == w::kDayRhythmDefaultCurve);
        std::array<std::uint8_t, 24> spaced{};
        CHECK(w::ParseDayRhythmCurve(" 55 , 45 ,35, 30,30,30,35,45,55,60,65,70,75,75,75,80,85,90,95,100,100,100,90,70 ", spaced));
        CHECK(spaced == w::kDayRhythmDefaultCurve);

        std::array<std::uint8_t, 24> before{};
        before.fill(7);
        std::array<std::uint8_t, 24> shortCurve = before;
        CHECK(!w::ParseDayRhythmCurve("55,45,35,30,30,30,35,45,55,60,65,70,75,75,75,80,85,90,95,100,100,100,90", shortCurve));
        CHECK(shortCurve == before);                            // a refused string leaves the output alone
        std::array<std::uint8_t, 24> over = before;
        CHECK(!w::ParseDayRhythmCurve("55,45,35,30,30,30,35,45,55,60,65,70,75,75,75,80,85,90,95,100,100,100,90,101", over));
        CHECK(over == before);
        std::array<std::uint8_t, 24> words = before;
        CHECK(!w::ParseDayRhythmCurve("a,b", words));
        CHECK(words == before);
        std::array<std::uint8_t, 24> empty = before;
        CHECK(!w::ParseDayRhythmCurve("", empty));
        CHECK(empty == before);
        std::array<std::uint8_t, 24> negative = before;
        CHECK(!w::ParseDayRhythmCurve("55,45,35,30,30,30,35,45,55,60,65,70,75,75,75,80,85,90,95,100,100,100,90,-1", negative));
        CHECK(negative == before);
    }

    // (6) the goal: the curve is a ceiling under the configured target and MinOnline is a floor, capped at the target itself.
    {
        CHECK(w::DayRhythmGoal(50, 0, 5) == 5);
        CHECK(w::DayRhythmGoal(3, 0, 5) == 3);
        CHECK(w::DayRhythmGoal(50, 100, 5) == 50);
        CHECK(w::DayRhythmGoal(0, 50, 5) == 0);
        CHECK(w::DayRhythmGoal(50, 30, 5) == 15);
        CHECK(w::DayRhythmGoal(50, 55, 5) == 27);              // floor
        CHECK(w::DayRhythmGoal(0, 0, 0) == 0);
    }

    // (7) the ramp: one bot per 60000/RampPerMinute ms, both ways, never past the goal, and the carry is accumulate-and-spend.
    {
        std::int64_t carry = 0;
        std::uint32_t v = w::DayRhythmRamp(50, 20, 60000, 3, carry);
        CHECK(v == 47);
        v = w::DayRhythmRamp(v, 20, 540000, 3, carry);         // 600 s in one step: the ten bots left
        CHECK(v == 20);
        CHECK(carry == 0);                                     // at the goal the carry is reset
        CHECK(w::DayRhythmRamp(v, 20, 600000, 3, carry) == 20);   // never below the goal

        std::int64_t up = 0;
        CHECK(w::DayRhythmRamp(20, 50, 60000, 3, up) == 23);
        CHECK(w::DayRhythmRamp(23, 50, 540000, 3, up) == 50);

        std::int64_t single = 0;
        std::uint32_t const one = w::DayRhythmRamp(50, 20, 60000, 3, single);
        std::int64_t steps = 0;
        std::uint32_t many = 50;
        for (int i = 0; i < 10; ++i)
            many = w::DayRhythmRamp(many, 20, 6000, 3, steps);
        CHECK(many == one);                                    // ten 6 s steps are one 60 s step
        CHECK(many == 47);

        std::int64_t small = 0;
        CHECK(w::DayRhythmRamp(50, 20, 19999, 3, small) == 50);   // a partial step moves nobody ...
        CHECK(w::DayRhythmRamp(50, 20, 1, 3, small) == 49);       // ... and the 1 ms that completes it moves one bot
    }

    // (8) the start stagger: 25..100 percent of the rolled length, but never under five minutes.
    {
        for (std::int64_t const full : { 10 * kMinute, 30 * kMinute, 90 * kMinute })
            for (std::uint32_t roll = 0; roll <= 1000; ++roll)
            {
                std::int64_t const len = w::DayRhythmStaggeredLengthMs(full, roll);
                std::int64_t const lowest = std::max<std::int64_t>(5 * kMinute, full * 25 / 100);
                CHECK(len >= lowest);
                CHECK(len <= full);
            }
    }

    // (9) the departure pick, its step order, the arrival gate and the hide-point pick.
    {
        CHECK(w::ChooseDeparture(false, false, false, 0.0f, 200.0f) == w::DepartureKind::LogoutNow);
        CHECK(w::ChooseDeparture(true, true, true, 50.0f, 200.0f) == w::DepartureKind::LogoutNow);
        CHECK(w::ChooseDeparture(true, false, true, 50.0f, 200.0f) == w::DepartureKind::WalkToInn);
        CHECK(w::ChooseDeparture(true, false, false, 0.0f, 200.0f) == w::DepartureKind::WalkOutOfSight);
        CHECK(w::ChooseDeparture(true, false, true, 300.0f, 200.0f) == w::DepartureKind::WalkOutOfSight);

        std::int64_t const started = 100000;
        std::int64_t const walk = 90000;
        // Abort beats everything.
        CHECK(w::StepDeparture(true, 0.0f, false, false, started + walk * 2, started, walk, 0.0f) == w::DepartureStep::Abort);
        // Arrived beats the timeout.
        CHECK(w::StepDeparture(false, 3.0f, false, false, started + walk, started, walk, 0.0f) == w::DepartureStep::Arrived);
        CHECK(w::StepDeparture(false, 50.0f, true, true, started + walk, started, walk, 0.0f) == w::DepartureStep::Arrived);
        // Timeout after WalkSeconds, and it wins over stuck.
        CHECK(w::StepDeparture(false, 50.0f, false, false, started + walk, started, walk, 0.0f) == w::DepartureStep::Timeout);
        // Stuck only after ten seconds of moving less than two yards.
        CHECK(w::StepDeparture(false, 50.0f, false, false, started + 5000, started, walk, 0.0f) == w::DepartureStep::Continue);
        CHECK(w::StepDeparture(false, 50.0f, false, false, started + 10000, started, walk, 0.0f) == w::DepartureStep::Stuck);
        CHECK(w::StepDeparture(false, 50.0f, false, false, started + 10000, started, walk, 10.0f) == w::DepartureStep::Continue);
        CHECK(w::StepDeparture(false, 50.0f, false, false, started + 1000, started, walk, 0.0f) == w::DepartureStep::Continue);

        CHECK(w::ArrivalAllowed(false, false, -1.0f, 100.0f));
        CHECK(w::ArrivalAllowed(true, true, 50.0f, 100.0f));
        CHECK(w::ArrivalAllowed(true, false, -1.0f, 100.0f));
        CHECK(!w::ArrivalAllowed(true, false, 50.0f, 100.0f));
        CHECK(w::ArrivalAllowed(true, false, 150.0f, 100.0f));

        // One watcher, eight candidates: the first good one wins.
        std::vector<float> dist(8, 100.0f);
        std::vector<std::uint8_t> los(8, 0);
        CHECK(w::PickHidePoint(dist, los, 1) == 0);
        los[0] = 1;                                            // a watcher sees candidate 0
        CHECK(w::PickHidePoint(dist, los, 1) == 1);
        los[0] = 0;
        dist[0] = 10.0f;                                       // too close to the watcher
        CHECK(w::PickHidePoint(dist, los, 1) == 1);
        // Two watchers: one distance and LOS row per watcher, row-major by candidate.
        std::vector<float> two(16, 100.0f);
        std::vector<std::uint8_t> seen(16, 0);
        seen[1 * 2 + 1] = 1;                                   // watcher 1 sees candidate 1
        CHECK(w::PickHidePoint(two, seen, 2) == 0);
        seen[1 * 2 + 1] = 0;
        seen[0 * 2 + 1] = 1;
        CHECK(w::PickHidePoint(two, seen, 2) == 1);
        two[1 * 2 + 0] = 40.0f;                                // candidate 1 too close to watcher 0
        two[0 * 2 + 0] = 10.0f;                                // and candidate 0 too close to it
        seen[0 * 2 + 1] = 0;
        CHECK(w::PickHidePoint(two, seen, 2) == 2);
        // Nothing good: -1.
        std::vector<float> bad(8, 10.0f);
        CHECK(w::PickHidePoint(bad, std::vector<std::uint8_t>(8, 0), 1) == -1);
        // No watchers: the first candidate.
        CHECK(w::PickHidePoint({}, {}, 0) == 0);
        CHECK(w::PickHidePoint(std::vector<float>(8, 10.0f), std::vector<std::uint8_t>(8, 0), 0) == 0);
    }

    // (10) off identity: a 200-bot day with the switch off plans the same logins and logouts whether every bot is marked busy
    // or none is (the new fields are inert), and the departures field alone changes nothing either.
    {
        auto build = [](bool busy) {
            Sim sim;
            sim.settings.targetOnline = 90;
            sim.settings.loginsPerMinute = 20;
            sim.now = 500 * kMinute;
            for (std::uint64_t i = 0; i < 200; ++i)
            {
                w::PoolBotState bot = i % 3 == 0
                    ? OnlineBot(i + 1, std::uint8_t(1 + i % 8), sim.now - std::int64_t(i) * kSecond,
                                sim.now + std::int64_t(i % 400) * kSecond)
                    : w::PoolBotState{};
                if (i % 3 != 0)
                {
                    bot.guid = i + 1;
                    bot.faction = w::PoolFactionOfRace(std::uint8_t(1 + i % 8));
                    bot.lastLogoutMs = sim.now - std::int64_t(i % 300) * kSecond;
                    bot.offlineUntilMs = bot.lastLogoutMs;
                }
                bot.busy = busy;
                bot.level = std::uint8_t(1 + i % 60);
                sim.bots.push_back(bot);
            }
            return sim;
        };
        Sim quiet = build(false);
        Sim busy = build(true);
        CHECK(!quiet.settings.dayRhythm);
        for (int second = 0; second < 300; ++second)
        {
            quiet.now = 500 * kMinute + second * kSecond;
            busy.now = quiet.now;
            quiet.Sync();
            busy.Sync();
            w::PoolPass const a = quiet.Pass();
            w::PoolPass const b = busy.Pass();
            CHECK(a.logins == b.logins);
            CHECK(a.logouts == b.logouts);
            CHECK(a.counted == b.counted);
            quiet.Apply(a);
            busy.Apply(b);
        }
        // The departing skip is the field's rule, not the switch's: the host never sets it while the rhythm is off, and a pass
        // that finds one still frees the slot (a bot on its way out is not excess and is not picked for a second logout).
        Sim walkers;
        walkers.settings.targetOnline = 10;
        walkers.now = 100 * kMinute;
        for (std::uint64_t i = 0; i < 12; ++i)
            walkers.bots.push_back(OnlineBot(i + 1, std::uint8_t(1 + i % 8), 0, walkers.now + 30 * kMinute));
        CHECK(walkers.Pass().logouts.size() == 2);
        walkers.bots[0].departingSinceMs = walkers.now - kSecond;
        walkers.bots[1].departingSinceMs = walkers.now - kSecond;
        CHECK(walkers.Pass().logouts.empty());
    }

    // (11) only a living, non-teleporting bot starts a walk: a corpse past its ten-minute grace would abort on the next pass
    // and be handed a fresh walk every pass after that, so its caller logs it out where it lies.
    {
        CHECK(w::MayStartDeparture(true, false));
        CHECK(!w::MayStartDeparture(false, false));
        CHECK(!w::MayStartDeparture(true, true));
        CHECK(!w::MayStartDeparture(false, true));
    }

    // (12) a walk begun only to lower the population stops being a departure when the target recovers: it does so only for
    // the bots that would otherwise fall short of the target, and the newest walks are the ones cancelled.
    {
        std::vector<w::DayRhythmWalker> const walkers = { { 11, 1000 }, { 12, 3000 }, { 13, 2000 } };
        // 12 bots in the world besides the walkers, target 10: every walk is still useful down to the target.
        CHECK(w::DayRhythmCancelledDepartures(walkers, 12, 10).empty());
        // At the target none of them is needed either: they are the bots that bring the count down.
        CHECK(w::DayRhythmCancelledDepartures(walkers, 10, 10).empty());
        // 9 in the world, target 10: the walkers would take the pool below the target, so exactly one (the newest) comes back.
        std::vector<std::uint64_t> cancelled = w::DayRhythmCancelledDepartures(walkers, 9, 10);
        CHECK(cancelled.size() == 1);
        CHECK(!cancelled.empty() && cancelled[0] == 12);
        // 8 in the world: two come back, the walk started first stays.
        cancelled = w::DayRhythmCancelledDepartures(walkers, 8, 10);
        CHECK(cancelled.size() == 2);
        CHECK(cancelled[0] == 13);
        CHECK(cancelled[1] == 12);
        // Far short: every walk is cancelled, and an empty list is nothing to cancel.
        CHECK(w::DayRhythmCancelledDepartures(walkers, 0, 10).size() == 3);
        CHECK(w::DayRhythmCancelledDepartures({}, 0, 10).empty());
        CHECK(w::DayRhythmCancelledDepartures({ { 7, 500 } }, 9, 10).size() == 1);
        // A walker that took a master is not a candidate: the binding aborts its walk, so it must not use the slot that an
        // unbound walk still fills. 9 active, target 10, the newest walk bound: the older one comes back, the bound one not.
        std::vector<w::DayRhythmWalker> const boundWalkers = { { 11, 1000 }, { 12, 3000, true } };
        cancelled = w::DayRhythmCancelledDepartures(boundWalkers, 9, 10);
        CHECK(cancelled.size() == 1);
        CHECK(!cancelled.empty() && cancelled[0] == 11);
        // A bound walker alone cancels nothing: the target has no unbound walk to recover.
        CHECK(w::DayRhythmCancelledDepartures({ { 12, 3000, true } }, 9, 10).empty());
    }

    // (13) one budget for every logout the scheduler asks for: the drain, the target cut and the end of a target-driven walk.
    {
        std::vector<std::int64_t> recent;
        CHECK(w::PoolLogoutAllowance(recent, 10000) == w::kPoolLogoutsPerSecond);
        for (int i = 0; i < 3; ++i)
            recent.push_back(10000);
        CHECK(w::PoolLogoutAllowance(recent, 10000) == 2);
        for (int i = 0; i < 2; ++i)
            recent.push_back(10000);
        CHECK(w::PoolLogoutAllowance(recent, 10000) == 0);
        CHECK(w::PoolLogoutAllowance(recent, 10999) == 0);
        // The window is half-open: a stamp exactly one window old frees its slot again.
        CHECK(w::PoolLogoutAllowance(recent, 11000) == w::kPoolLogoutsPerSecond);
        recent.assign(5, 20000);
        CHECK(w::PoolLogoutAllowance(recent, 20000 + w::kPoolLogoutWindowMs) == w::kPoolLogoutsPerSecond);
    }

    // (14) a target-driven walk that becomes ready after its session clock ran out still needs a logout slot: six ready in
    // one pass put five out and leave the sixth waiting for the next, instead of the expiry letting all six commit.
    {
        std::uint32_t allowance = w::kPoolLogoutsPerSecond;
        int loggedOut = 0, waiting = 0;
        for (int i = 0; i < 6; ++i)
        {
            if (w::DayRhythmWalkWaitsForBudget(true, allowance))
            {
                ++waiting;
                continue;
            }
            ++loggedOut;
            if (allowance)
                --allowance;
        }
        CHECK(loggedOut == 5);
        CHECK(waiting == 1);
        // A walk that started because its session ended is not the target's: it never waits for the target's budget.
        CHECK(!w::DayRhythmWalkWaitsForBudget(false, 0));
        CHECK(!w::DayRhythmWalkWaitsForBudget(true, 3));
    }

    // (15) a shutdown ends every walk where it stands, and a walk that began for a target cut keeps that reason: six such
    // walkers leave inside the one shared allowance, five this pass and the sixth on the next, never all six at once.
    {
        std::vector<w::DayRhythmWalk> walks;
        for (std::uint64_t guid = 21; guid <= 26; ++guid)
        {
            w::DayRhythmWalk walk;
            walk.guid = guid;
            walk.startedMs = std::int64_t(guid) * 1000;
            walk.fromTarget = true;
            walk.cancellable = true;
            walk.step = w::DepartureStep::Continue;   // still walking when the shutdown begins
            walks.push_back(walk);
        }
        w::DayRhythmWalkPlan const plan = w::PlanDayRhythmWalks(walks, 0, 0, w::kPoolLogoutsPerSecond, true);
        CHECK(plan.aborted.empty());
        CHECK(plan.cancelled.empty());               // a shutdown gives no walk back to the plan
        CHECK(plan.logouts.size() == w::kPoolLogoutsPerSecond);
        CHECK(!plan.logouts.empty() && plan.logouts.front() == 21);   // the oldest walk leaves first
        CHECK(std::find(plan.logouts.begin(), plan.logouts.end(), 26) == plan.logouts.end());
        // A spent budget puts none of the six out: the shutdown's own end does not free a target walk's slot.
        CHECK(w::PlanDayRhythmWalks(walks, 0, 0, 0, true).logouts.empty());
        // A walk that began because its session ended is not the target's: no budget is needed for it.
        std::vector<w::DayRhythmWalk> sessionWalk(1);
        sessionWalk[0].guid = 31;
        sessionWalk[0].fromTarget = false;
        sessionWalk[0].step = w::DepartureStep::Continue;
        w::DayRhythmWalkPlan const sessionPlan = w::PlanDayRhythmWalks(sessionWalk, 0, 0, 0, true);
        CHECK(sessionPlan.logouts.size() == 1 && sessionPlan.logouts[0] == 31);
        // Outside a shutdown a walk that is still walking stays a walk: nothing ends it early.
        CHECK(w::PlanDayRhythmWalks(walks, 0, 0, w::kPoolLogoutsPerSecond, false).logouts.empty());
    }

    // (16) the cancellation counts its slots only after an interrupted walker is back in the pool: eight in the world, a
    // target recovered to ten, three walks with the oldest one interrupted and two ready. Its return is the ninth slot, so
    // the newest walk is the only one given back and one healthy walker still leaves; counting before the return would give
    // two walks back and then log out a bot the target had room for.
    {
        std::vector<w::DayRhythmWalk> walks(3);
        walks[0].guid = 41;
        walks[0].startedMs = 1000;
        walks[0].fromTarget = true;
        walks[0].cancellable = true;
        walks[0].step = w::DepartureStep::Abort;      // a mob attacked it: back in the pool
        walks[1].guid = 42;
        walks[1].startedMs = 2000;
        walks[1].fromTarget = true;
        walks[1].cancellable = true;
        walks[1].step = w::DepartureStep::Arrived;
        walks[2].guid = 43;
        walks[2].startedMs = 3000;
        walks[2].fromTarget = true;
        walks[2].cancellable = true;
        walks[2].step = w::DepartureStep::Arrived;
        w::DayRhythmWalkPlan const plan = w::PlanDayRhythmWalks(walks, 8, 10, w::kPoolLogoutsPerSecond, false);
        CHECK(plan.aborted.size() == 1 && plan.aborted[0] == 41);
        CHECK(plan.cancelled.size() == 1 && plan.cancelled[0] == 43);
        CHECK(plan.logouts.size() == 1 && plan.logouts[0] == 42);
        // The counterfactual: with nothing returning, eight in the world against a target of ten is a shortfall of two, so
        // both newest walks come back and the oldest still leaves — the count the interrupted walker's return corrects.
        std::vector<w::DayRhythmWalk> nothingReturns = walks;
        nothingReturns[0].step = w::DepartureStep::Arrived;
        w::DayRhythmWalkPlan const noReturn = w::PlanDayRhythmWalks(nothingReturns, 8, 10, w::kPoolLogoutsPerSecond, false);
        CHECK(noReturn.cancelled.size() == 2);
        CHECK(noReturn.logouts.size() == 1 && noReturn.logouts[0] == 41);
        // A bound walker's abort returns no slot (it never fills the target): the shortfall stays two, so both ready walks
        // come back instead of a walk the pool could keep leaving because a master's bot was counted.
        std::vector<w::DayRhythmWalk> boundAbort = walks;
        boundAbort[0].returns = false;
        w::DayRhythmWalkPlan const boundPlan = w::PlanDayRhythmWalks(boundAbort, 8, 10, w::kPoolLogoutsPerSecond, false);
        CHECK(boundPlan.aborted.size() == 1 && boundPlan.aborted[0] == 41);
        CHECK(boundPlan.cancelled.size() == 2);
        CHECK(boundPlan.logouts.empty());
    }

    // (17) a grouped bot is never logged out by the rhythm. The host's `busy` fact covers a bot a player grouped with (and a
    // trader, an instance, a queue, a flight or an errand): its ended session waits and a target cut passes it by, while the
    // same bot is planned once the group is gone. A walk the group interrupts is an abort, so its slot is back in the pool
    // before the target is read and it is never handed a fresh walk by the same pass.
    {
        Sim sim;
        sim.settings.targetOnline = 5;
        sim.settings.dayRhythm = true;
        sim.now = 100 * kMinute;
        w::PoolBotState grouped = OnlineBot(1, 1, sim.now - 40 * kMinute, sim.now - kMinute);
        grouped.busy = true;                                  // the player grouped with it
        sim.bots.push_back(grouped);
        for (std::uint64_t i = 2; i <= 6; ++i)
            sim.bots.push_back(OnlineBot(i, std::uint8_t(1 + i % 8), sim.now - 10 * kMinute, sim.now + 30 * kMinute));
        w::PoolPass const whileGrouped = sim.Pass();
        CHECK(whileGrouped.logouts.size() == 1);              // the target cut still takes one of the others
        CHECK(std::find(whileGrouped.logouts.begin(), whileGrouped.logouts.end(), 1) == whileGrouped.logouts.end());

        sim.bots[0].busy = false;                             // the group ended: its ended session is planned now
        w::PoolPass const after = sim.Pass();
        CHECK(after.logouts.size() == 1 && after.logouts[0] == 1);

        // The walk it was on when the group started: interrupted, so aborted, never logged out by the rhythm.
        std::vector<w::DayRhythmWalk> walk(1);
        walk[0].guid = 1;
        walk[0].fromTarget = true;
        walk[0].step = w::DepartureStep::Abort;
        w::DayRhythmWalkPlan const plan = w::PlanDayRhythmWalks(walk, 5, 5, w::kPoolLogoutsPerSecond, false);
        CHECK(plan.aborted.size() == 1 && plan.aborted[0] == 1);
        CHECK(plan.logouts.empty() && plan.cancelled.empty());
    }

    if (g_fail)
    {
        std::printf("RESULT: FAIL (%d of %d checks)\n", g_fail, g_checks);
        return 1;
    }
    std::printf("RESULT: PASS (%d checks)\n", g_checks);
    return 0;
}
