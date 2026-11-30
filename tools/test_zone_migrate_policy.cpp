#include "../ai/playerbot/policy/rpg/ZoneMigratePolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::OUTGROWN_GATHER_NEXT_TIER_SKILL;
using ai::OutgrownZoneRefusesPoint;
using ai::ZoneMigrationExcludeZone;
using ai::TargetlessLeaveDue;
using ai::TargetlessLeaveTripStarts;
using ai::TargetlessSinceAfterReset;
using ai::LevelFittingTeleportAllowsZone;
using ai::DecideOutgrownLeave;
using ai::OutgrownLeaveFacts;
using ai::OutgrownLeaveReason;
int main()
{
    std::cout << "Starting TortoiseBots zone migration policy tests...\n";

    // Outgrown-zone leave: the search must not re-pick home. Night2 case:
    // Galwurth fired LeaveOutgrownZone 3x at level 10.59 in Durotar (zone
    // 14) and re-picked Durotar grind every time, never the Barrens.
    CHECK(ZoneMigrationExcludeZone(14, false) == 14);
    CHECK(ZoneMigrationExcludeZone(12, false) == 12);
    CHECK(ZoneMigrationExcludeZone(85, false) == 85);
    std::cout << "  [PASS] outgrown zone excluded from its own leave search\n";

    // Capital-idle leave: no zone is excluded. The bot leaves for services
    // (trainer/AH/bank), not away from a zone, and the service gate keeps
    // capital vendors for outleveled bots - excluding the capital's zone
    // would fight that. Night2 case: Zarortharur fired 4x idling in
    // Ironforge and kept picking Dun Morogh, correctly. The capital itself
    // stays searchable on purpose; Grind points inside it are refused by the
    // SetBestTarget "capital" gate in ChooseTravelTargetAction instead, so a
    // capital-idle leave (e.g. Orgrimmar) can no longer land back inside the
    // same capital.
    CHECK(ZoneMigrationExcludeZone(1, true) == 0);
    CHECK(ZoneMigrationExcludeZone(14, true) == 0);
    std::cout << "  [PASS] capital-idle leave excludes nothing\n";

    // Unknown bot zone (id 0: unresolvable area) excludes nothing - fail
    // open, like today's behaviour.
    CHECK(ZoneMigrationExcludeZone(0, false) == 0);
    std::cout << "  [PASS] unknown zone fails open\n";

    // Ordinary Grind/Gather floor (task E): same +5 shape as the leave
    // rule, pool bots 11+ only. Dun Morogh (zone level 7) refuses a level
    // 13 pool bot and keeps a level 11 one (11 < 7 + 5 + 1, i.e. fits);
    // levels 1-10 never refuse, so starter behaviour is unchanged, and
    // owned/hired bots keep player control.
    CHECK(OutgrownZoneRefusesPoint(7, 13, true));
    CHECK(OutgrownZoneRefusesPoint(7, 16, true));
    CHECK(!OutgrownZoneRefusesPoint(7, 12, true));
    CHECK(!OutgrownZoneRefusesPoint(7, 11, true));
    CHECK(!OutgrownZoneRefusesPoint(7, 10, true));
    CHECK(!OutgrownZoneRefusesPoint(7, 5, true));
    CHECK(!OutgrownZoneRefusesPoint(7, 13, false));
    CHECK(!OutgrownZoneRefusesPoint(13, 13, true));
    CHECK(!OutgrownZoneRefusesPoint(14, 13, true));
    CHECK(OutgrownZoneRefusesPoint(6, 12, true));
    CHECK(!OutgrownZoneRefusesPoint(6, 11, true));
    std::cout << "  [PASS] outgrown zone floor refuses pool 11+ only\n";

    // Unknown/unvalidated zone levels fail open: a point whose zone level
    // never resolved must stay walkable, like today.
    CHECK(!OutgrownZoneRefusesPoint(0, 16, true));
    CHECK(!OutgrownZoneRefusesPoint(-1, 16, true));
    CHECK(!OutgrownZoneRefusesPoint(-2, 16, true));
    std::cout << "  [PASS] unknown zone level fails open\n";

    // Gather next-tier skill guard: starter Copper/Earthroot (req 1) stay
    // while the bot cannot gather next-zone Tin/Briarthorn (req 65).
    CHECK(OUTGROWN_GATHER_NEXT_TIER_SKILL == 65);
    std::cout << "  [PASS] gather next-tier skill threshold\n";

    // Targetless leave: back-to-back resets (< 60 s apart) extend one
    // stretch; a longer gap, an unset stamp or a clock step back start a
    // new one at `now`.
    CHECK(TargetlessSinceAfterReset(0, 0, 1000) == 1000);
    CHECK(TargetlessSinceAfterReset(0, 990, 1000) == 1000);
    CHECK(TargetlessSinceAfterReset(900, 0, 1000) == 1000);
    CHECK(TargetlessSinceAfterReset(900, 990, 1000) == 900);
    CHECK(TargetlessSinceAfterReset(900, 940, 1000) == 900);
    CHECK(TargetlessSinceAfterReset(900, 939, 1000) == 1000);
    CHECK(TargetlessSinceAfterReset(1100, 990, 1000) == 1000);
    std::cout << "  [PASS] targetless stretch survives resets under a minute apart\n";

    // The leave fires after two minutes of the stretch, never on an unset
    // or future stamp; the latch covers a 10 min trip.
    CHECK(!TargetlessLeaveDue(0, 1000));
    CHECK(!TargetlessLeaveDue(1000, 1000));
    CHECK(!TargetlessLeaveDue(1000, 1119));
    CHECK(TargetlessLeaveDue(1000, 1120));
    CHECK(TargetlessLeaveDue(1000, 1700));
    CHECK(!TargetlessLeaveDue(1200, 1000));
    CHECK(ai::TARGETLESS_LEAVE_AFTER_SECONDS == 120);
    CHECK(ai::TARGETLESS_RESET_GAP_SECONDS == 60);
    CHECK(ai::TARGETLESS_LEAVE_LATCH_SECONDS == 600);
    std::cout << "  [PASS] targetless leave after two minutes\n";

    // Only the leave rule's own Grind pick, made while the leave is pending,
    // starts a trip that keeps the rule on.
    CHECK(TargetlessLeaveTripStarts(false, true, true, true));
    CHECK(!TargetlessLeaveTripStarts(true, true, true, true));
    CHECK(!TargetlessLeaveTripStarts(false, false, true, true));
    CHECK(!TargetlessLeaveTripStarts(false, true, false, true));
    CHECK(!TargetlessLeaveTripStarts(false, true, true, false));
    std::cout << "  [PASS] targetless leave trip starts only on its own Grind pick\n";

    // The leave decision: a finished, hand-in-able quest holds an outgrown bot for ten minutes, then lets it go.
    {
        OutgrownLeaveFacts f;
        f.outgrown = true;
        f.handInAbleQuest = true;
        f.now = 100000;
        f.outgrownSince = f.now;                    // just became outgrown
        CHECK(DecideOutgrownLeave(f) == OutgrownLeaveReason::Stay);
        f.outgrownSince = f.now - 601;              // more than ten minutes outgrown
        CHECK(DecideOutgrownLeave(f) == OutgrownLeaveReason::Outgrown);
        // The grace is not a trigger: an outgrown bot without a quest leaves at once.
        f.outgrownSince = f.now;
        f.handInAbleQuest = false;
        CHECK(DecideOutgrownLeave(f) == OutgrownLeaveReason::Outgrown);
        // Nor is it a hold outside an outgrown zone.
        f.outgrown = false;
        f.handInAbleQuest = true;
        CHECK(DecideOutgrownLeave(f) == OutgrownLeaveReason::Stay);
        std::cout << "  [PASS] hand-in quest holds an outgrown bot for ten minutes\n";

        // A capital holds a bot with a service errand and lets one without go; the quest hold comes first.
        OutgrownLeaveFacts c;
        c.now = 100000;
        c.capital = true;
        c.capitalErrand = true;
        CHECK(DecideOutgrownLeave(c) == OutgrownLeaveReason::Stay);
        c.capitalErrand = false;
        CHECK(DecideOutgrownLeave(c) == OutgrownLeaveReason::CapitalIdle);
        c.handInAbleQuest = true;
        CHECK(DecideOutgrownLeave(c) == OutgrownLeaveReason::Stay);
        std::cout << "  [PASS] capital holds only a bot with an errand\n";

        // The targetless trip and its latch outrank every hold, including a capital errand.
        OutgrownLeaveFacts t;
        t.now = 100000;
        t.capital = true;
        t.capitalErrand = true;
        t.handInAbleQuest = true;
        t.targetlessTrip = true;
        CHECK(DecideOutgrownLeave(t) == OutgrownLeaveReason::TargetlessTrip);
        t.targetlessTrip = false;
        t.targetlessLatchUntil = t.now + 1;
        CHECK(DecideOutgrownLeave(t) == OutgrownLeaveReason::TargetlessLatch);
        t.targetlessLatchUntil = t.now;             // expired
        CHECK(DecideOutgrownLeave(t) == OutgrownLeaveReason::Stay);
        std::cout << "  [PASS] targetless trip and latch outrank the holds\n";

        // A zone that even fits is left after two empty Grind searches inside ten minutes.
        OutgrownLeaveFacts d;
        d.now = 100000;
        d.grindEmptyStreak = 2;
        d.grindEmptyAt = d.now - 599;
        CHECK(DecideOutgrownLeave(d) == OutgrownLeaveReason::GrindDry);
        d.grindEmptyAt = d.now - 600;               // exactly ten minutes: window closed
        CHECK(DecideOutgrownLeave(d) == OutgrownLeaveReason::Stay);
        // A stamp ahead of the clock (a clock step back) still counts while it is inside the window, as on Turtle.
        d.grindEmptyAt = d.now + 1;
        CHECK(DecideOutgrownLeave(d) == OutgrownLeaveReason::GrindDry);
        d.grindEmptyAt = d.now - 10;
        d.grindEmptyStreak = 1;
        CHECK(DecideOutgrownLeave(d) == OutgrownLeaveReason::Stay);
        std::cout << "  [PASS] grind dry streak leaves a fitting zone\n";

        // A dry streak inside an outgrown zone reports the outgrown reason only when the streak window closed.
        OutgrownLeaveFacts o;
        o.now = 100000;
        o.outgrown = true;
        o.outgrownSince = o.now - 601;
        o.grindEmptyStreak = 2;
        o.grindEmptyAt = o.now - 10;
        CHECK(DecideOutgrownLeave(o) == OutgrownLeaveReason::GrindDry);
        std::cout << "  [PASS] outgrown leave decision order\n";
    }

    // Level-fitting teleport: +-5 window clamped to 1..60, capitals never.
    CHECK(LevelFittingTeleportAllowsZone(10, 12, false));
    CHECK(!LevelFittingTeleportAllowsZone(10, 12, true));
    CHECK(!LevelFittingTeleportAllowsZone(10, 15, true));
    CHECK(LevelFittingTeleportAllowsZone(7, 12, false));
    CHECK(!LevelFittingTeleportAllowsZone(6, 12, false));
    CHECK(LevelFittingTeleportAllowsZone(17, 12, false));
    CHECK(!LevelFittingTeleportAllowsZone(18, 12, false));
    CHECK(LevelFittingTeleportAllowsZone(1, 3, false));
    CHECK(!LevelFittingTeleportAllowsZone(0, 3, false));
    CHECK(LevelFittingTeleportAllowsZone(60, 58, false));
    CHECK(!LevelFittingTeleportAllowsZone(61, 58, false));
    CHECK(ai::IsNoLevellingZone(493));  // Moonglade
    CHECK(!ai::IsNoLevellingZone(12));  // Elwynn Forest
    CHECK(!ai::IsNoLevellingZone(148)); // Darkshore
    std::cout << "  [PASS] level-fitting teleport window skips capitals\n";

    std::cout << "TortoiseBots zone migration policy tests passed.\n";
    return 0;
}
