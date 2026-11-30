// Standalone check for ai/playerbot/BossStandReaderPolicy.h and the seat rules it composes:
//   g++ -std=c++17 -Wall -Wextra tools/test_boss_stand_reader.cpp -o /tmp/test_boss_stand_reader && /tmp/test_boss_stand_reader
#include "../ai/playerbot/BossStandReaderPolicy.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

static BossStandRow Row(std::uint32_t anchor, float ax, float ay, float ar, StandRole role, std::uint32_t window,
                        std::uint8_t side, std::uint8_t seq, float x, float y, std::uint8_t slots = 1)
{
    BossStandRow row;
    row.map = 36;
    row.bossEntry = 639;
    row.anchor = anchor;
    row.anchorX = ax;
    row.anchorY = ay;
    row.anchorR = ar;
    row.role = role;
    row.windowSpell = window;
    row.side = side;
    row.seq = seq;
    row.x = x;
    row.y = y;
    row.z = 39.0f;
    row.slots = slots;
    return row;
}

static StandCandidate Member(std::uint64_t id, float x, float y, bool engaged = true, bool holds = false)
{
    StandCandidate candidate;
    candidate.id = id;
    candidate.x = x;
    candidate.y = y;
    candidate.engaged = engaged;
    candidate.holdsSameAnchor = holds;
    return candidate;
}

static bool NoAura(std::uint32_t) { return false; }
static bool AllAuras(std::uint32_t) { return true; }

// Four ranged seats, two per side, one bot each: every bot of the group gets its own seat and no two share one.
static void MultiSeatSet()
{
    std::vector<BossStandRow> rows;
    rows.push_back(Row(1, 0, 0, 20, StandRole::Ranged, 0, 0, 0, 15, 20));
    rows.push_back(Row(1, 0, 0, 20, StandRole::Ranged, 0, 0, 1, 25, 20));
    rows.push_back(Row(1, 0, 0, 20, StandRole::Ranged, 0, 1, 0, 15, -20));
    rows.push_back(Row(1, 0, 0, 20, StandRole::Ranged, 0, 1, 1, 25, -20));
    std::vector<StandCandidate> members = {
        Member(1, 14, 21), Member(2, 26, 19), Member(3, 14, -19), Member(4, 26, -21) };
    StandHold hold;
    std::vector<StandReadSeat> seats;
    for (std::uint64_t id = 1; id <= 4; ++id)
        seats.push_back(ReadStandSeat(rows, StandRole::Ranged, 0, 0, 0, NoAura, false, hold, 1000, members, id));
    for (const StandReadSeat& seat : seats)
        CHECK(seat.valid);
    for (std::size_t a = 0; a < seats.size(); ++a)
        for (std::size_t b = a + 1; b < seats.size(); ++b)
            CHECK(std::hypot(seats[a].x - seats[b].x, seats[a].y - seats[b].y) > 1.0f);

    // A group one bot larger than the seats: exactly one bot is left unseated (it keeps the dodge).
    members.push_back(Member(5, 26, 20));
    unsigned seated = 0;
    for (std::uint64_t id = 1; id <= 5; ++id)
        seated += ReadStandSeat(rows, StandRole::Ranged, 0, 0, 0, NoAura, false, hold, 1000, members, id).valid ? 1 : 0;
    CHECK(seated == 4);
}

// One point with three slots seats three bots in a line 9 yd apart (kBossStandSpacing), the fourth bot unseated.
static void SlotSet()
{
    std::vector<BossStandRow> rows;
    rows.push_back(Row(1, 0, 0, 20, StandRole::Ranged, 0, 0, 0, 12, 10, 3));
    std::vector<StandCandidate> members = {
        Member(1, 12, 11), Member(2, 12, 12), Member(3, 12, 13), Member(4, 12, 14) };
    StandHold hold;
    std::vector<StandReadSeat> seats;
    for (std::uint64_t id = 1; id <= 4; ++id)
        seats.push_back(ReadStandSeat(rows, StandRole::Ranged, 0, 0, 0, NoAura, false, hold, 1000, members, id));
    unsigned seated = 0;
    std::vector<StandReadSeat> valid;
    for (const StandReadSeat& seat : seats)
        if (seat.valid)
        {
            ++seated;
            valid.push_back(seat);
        }
    CHECK(seated == 3);
    CHECK(std::fabs(std::hypot(valid[0].x - valid[1].x, valid[0].y - valid[1].y) - kBossStandSpacing) < 0.01f);
}

// A window row: closed before the cast, open while the boss casts it, held after the cast, released when the boss
// reaches the far anchor, and closed when the hold time runs out.
static void WindowHoldRelease()
{
    std::vector<BossStandRow> rows;
    BossStandRow window = Row(1, 0, 0, 20, StandRole::Ranged, 777, 0, 0, 15, 20);
    window.holdMs = 5000;
    window.releaseAnchor = 2;
    rows.push_back(window);
    rows.push_back(Row(2, 60, 0, 5, StandRole::Tank, 0, 0, 0, 60, 0));
    std::vector<StandCandidate> members = { Member(1, 14, 21) };
    StandHold hold;

    // Closed: the boss is not casting the window spell and the hold is not armed, so no seat.
    CHECK(!ReadStandSeat(rows, StandRole::Ranged, 0, 0, 0, NoAura, false, hold, 1000, members, 1).valid);
    CHECK(!hold.armed);

    // Open: the cast arms the hold and seats the bot.
    StandReadSeat open = ReadStandSeat(rows, StandRole::Ranged, 0, 0, 777, NoAura, false, hold, 2000, members, 1);
    CHECK(open.valid && open.anchor == 1 && hold.armed);

    // Held: the cast ended, the seat outlives it for holdMs.
    CHECK(ReadStandSeat(rows, StandRole::Ranged, 0, 0, 0, NoAura, false, hold, 6000, members, 1).valid);
    CHECK(hold.armed);

    // Released: the boss reached the lane's far anchor before the hold ran out.
    CHECK(!ReadStandSeat(rows, StandRole::Ranged, 60, 0, 0, NoAura, false, hold, 6500, members, 1).valid);
    CHECK(!hold.armed);

    // Open again, then the hold time runs out with the boss still at the anchor.
    CHECK(ReadStandSeat(rows, StandRole::Ranged, 0, 0, 777, NoAura, false, hold, 7000, members, 1).valid);
    CHECK(!ReadStandSeat(rows, StandRole::Ranged, 0, 0, 0, NoAura, false, hold, 13001, members, 1).valid);
    CHECK(!hold.armed);
}

// The aura predicate gates a row, and a bot that does not count (away from the anchor and not engaged) gets nothing.
static void AuraAndCounting()
{
    std::vector<BossStandRow> rows;
    BossStandRow row = Row(1, 0, 0, 20, StandRole::Healer, 0, 0, 0, 12, 20);
    row.aura = 17131;
    rows.push_back(row);
    StandHold hold;
    CHECK(!ReadStandSeat(rows, StandRole::Healer, 0, 0, 0, NoAura, false, hold, 1000, { Member(1, 12, 21) }, 1).valid);
    CHECK(ReadStandSeat(rows, StandRole::Healer, 0, 0, 0, AllAuras, false, hold, 1000, { Member(1, 12, 21) }, 1).valid);

    // The member list without this bot: it is not counted, so it is not seated.
    CHECK(!ReadStandSeat(rows, StandRole::Healer, 0, 0, 0, AllAuras, false, hold, 1000, { Member(2, 12, 21) }, 1).valid);
    // A bot far from the anchor and not engaged reserves no seat (StandMemberCounts).
    CHECK(!ReadStandSeat(rows, StandRole::Healer, 0, 0, 0, AllAuras, false, hold, 1000,
                         { Member(1, 200, 200, false) }, 1).valid);
}

// A healer row and a ranged row of the same boss seat their own bots on their own points.
static void RoleIsolation()
{
    std::vector<BossStandRow> rows;
    rows.push_back(Row(1, 0, 0, 20, StandRole::Healer, 0, 0, 0, 12, 20));
    rows.push_back(Row(1, 0, 0, 20, StandRole::Ranged, 0, 1, 0, 12, -20));
    StandHold hold;
    StandReadSeat healer = ReadStandSeat(rows, StandRole::Healer, 0, 0, 0, NoAura, false, hold, 1000,
                                         { Member(1, 12, 21), Member(2, 12, -21) }, 1);
    StandReadSeat ranged = ReadStandSeat(rows, StandRole::Ranged, 0, 0, 0, NoAura, false, hold, 1000,
                                         { Member(1, 12, 21), Member(2, 12, -21) }, 2);
    CHECK(healer.valid && ranged.valid);
    CHECK(healer.y > 0.0f && ranged.y < 0.0f);
}

int main()
{
    MultiSeatSet();
    SlotSet();
    WindowHoldRelease();
    AuraAndCounting();
    RoleIsolation();
    std::cout << "test_boss_stand_reader: ok\n";
    return 0;
}
