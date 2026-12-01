// Standalone check for the Molten Core raid rules as the shipped rows drive them:
//   g++ -std=c++17 -Wall -Wextra tools/test_molten_core_tactics.cpp -o /tmp/test_molten_core_tactics
//   /tmp/test_molten_core_tactics
//
// The rows themselves are guarded against the Forever data by forever/tools/test_boss_tactics_molten_core.py. This
// test feeds the same rows through the pure decisions the slice runs: the table accepts them, the fight switch arms
// for all five bosses, the spread and potion rows answer, Living Bomb moves the carrier out, the Lava Bomb trap circle
// is stepped out of, and the Golemagg and Inferno seats land on the shipped points. Inferno is followed wherever Geddon
// stands: the radial `aura` blast, the reach hold, and the seat filter measured from his current position, at and beyond
// the anchor's 8 yd, displaced toward a seat, and with seven melee a side.
#include "../ai/playerbot/AvoidAoePolicy.h"
#include "../ai/playerbot/BombRunoutPolicy.h"
#include "../ai/playerbot/BossStandReaderPolicy.h"
#include "../ai/playerbot/BossTacticsPolicy.h"
#include "../ai/playerbot/ProtectionPotionPolicy.h"
#include "../ai/playerbot/RaidStrategyPolicy.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

static constexpr std::uint32_t kMap = 409;
static constexpr std::uint32_t kMagmadar = 11982;
static constexpr std::uint32_t kGarr = 12057;
static constexpr std::uint32_t kShazzrah = 12264;
static constexpr std::uint32_t kGolemagg = 11988;
static constexpr std::uint32_t kGeddon = 12056;
static constexpr std::uint32_t kFiresworn = 12099;
static constexpr std::uint32_t kLavaBomb = 19411;
static constexpr std::uint32_t kLavaBombTrapSpell = 19428;
static constexpr std::uint32_t kArcaneExplosion = 19712;
static constexpr std::uint32_t kMagmaSplash = 13880;
static constexpr std::uint32_t kLivingBomb = 20475;
static constexpr std::uint32_t kInfernoAura = 19695;

static BossTacticRow Tactic(std::uint32_t boss, BossTacticKind kind, std::uint32_t target = 0,
                            std::uint32_t spell = 0, std::uint8_t priority = 0, float param = 0.0f,
                            TacticMode mode = TacticMode::Default)
{
    BossTacticRow row;
    row.map = kMap;
    row.bossEntry = boss;
    row.kind = kind;
    row.targetEntry = target;
    row.spellId = spell;
    row.priority = priority;
    row.param = param;
    row.mode = mode;
    return row;
}

static BossStandRow Stand(std::uint32_t boss, float anchorX, float anchorY, StandRole role, float x, float y, float z,
                          std::uint8_t side = 0, std::uint8_t seq = 0, std::uint8_t slots = 3,
                          std::uint32_t aura = 0, std::uint32_t holdMs = 8000, float dx = 0.0f, float dy = 0.0f)
{
    BossStandRow row;
    row.map = kMap;
    row.bossEntry = boss;
    row.anchor = 1;
    row.anchorX = anchorX;
    row.anchorY = anchorY;
    row.anchorR = 8.0f;
    row.role = role;
    row.side = side;
    row.seq = seq;
    row.x = x;
    row.y = y;
    row.z = z;
    row.slots = slots;
    row.aura = aura;
    row.holdMs = holdMs;
    row.dx = dx;
    row.dy = dy;
    return row;
}

static StandCandidate Candidate(std::uint64_t id, float x, float y)
{
    StandCandidate candidate;
    candidate.id = id;
    candidate.x = x;
    candidate.y = y;
    candidate.engaged = true;
    candidate.holdsSameAnchor = false;
    return candidate;
}

static bool NoAura(std::uint32_t) { return false; }
static bool InfernoAura(std::uint32_t aura) { return aura == kInfernoAura; }

static void AddShippedRows(BossTacticTable& table)
{
    // The tactic rows of 2026_11_30_00_tortoisebots_boss_tactics_molten_core.sql.
    CHECK(table.Add(Tactic(kMagmadar, BossTacticKind::Spread, 0, kLavaBomb, 0, 10.0f)));
    CHECK(table.Add(Tactic(kGarr, BossTacticKind::HoldKill, kFiresworn, 0, 0, 0.0f)));
    CHECK(table.Add(Tactic(kFiresworn, BossTacticKind::OneAtATime)));
    CHECK(table.Add(Tactic(kShazzrah, BossTacticKind::Interrupt, 0, kArcaneExplosion)));
    CHECK(table.Add(Tactic(kShazzrah, BossTacticKind::Spread, 0, kArcaneExplosion, 0, 26.0f)));
    CHECK(table.Add(Tactic(kGolemagg, BossTacticKind::Spread, 0, kMagmaSplash, 15, 20.0f)));
    CHECK(table.Add(Tactic(kGeddon, BossTacticKind::Spread, 0, kLivingBomb, 15, 20.0f)));
    CHECK(table.Add(Tactic(kGeddon, BossTacticKind::FleeOnAura, 0, kLivingBomb, 0, 10.0f, TacticMode::Away)));
    CHECK(table.Add(Tactic(kGeddon, BossTacticKind::AvoidCast, 0, kInfernoAura, 0, 20.0f, TacticMode::Aura)));
    table.Seal();
}

static std::vector<BossStandRow> GolemaggStandRows()
{
    std::vector<BossStandRow> rows;
    rows.push_back(Stand(kGolemagg, 793.248f, -998.265f, StandRole::Tank, 795.731f, -994.885f, -207.187f, 0, 0, 1));
    rows.push_back(Stand(kGolemagg, 793.248f, -998.265f, StandRole::Healer, 821.2f, -1007.0f, -203.0f, 0, 0, 3, 0,
                         8000, 0.298f, 0.954f));
    rows.push_back(Stand(kGolemagg, 793.248f, -998.265f, StandRole::Healer, 814.438f, -973.453f, -208.881f, 1, 0, 3, 0,
                         8000, -0.76f, 0.649f));
    rows.push_back(Stand(kGolemagg, 793.248f, -998.265f, StandRole::Ranged, 783.448f, -1017.07f, -205.389f, 0, 0, 3, 0,
                         8000, 0.887f, -0.462f));
    rows.push_back(Stand(kGolemagg, 793.248f, -998.265f, StandRole::Ranged, 785.579f, -974.27f, -207.111f, 1, 0, 3, 0,
                         8000, 0.952f, 0.305f));
    return rows;
}

static std::vector<BossStandRow> GeddonStandRows()
{
    std::vector<BossStandRow> rows;
    for (std::uint8_t side = 0; side <= 1; ++side)
    {
        float const x = side == 0 ? 636.585f : 598.65f;
        float const y = side == 0 ? -798.426f : -775.852f;
        float const z = side == 0 ? -208.449f : -207.261f;
        // The shipped slot lines (dx, dy of the SQL rows).
        float const dx = side == 0 ? -0.329f : 0.892f;
        float const dy = side == 0 ? 0.944f : 0.451f;
        for (StandRole role : {StandRole::Melee, StandRole::Ranged, StandRole::Healer})
            rows.push_back(Stand(kGeddon, 614.043f, -806.284f, role, x, y, z, side, 0, 3, kInfernoAura, 1000, dx, dy));
    }
    return rows;
}

static void TableAcceptsTheShippedRows()
{
    BossTacticTable table;
    AddShippedRows(table);
    CHECK(table.Size() == 9);
    CHECK(table.HasMap(kMap));
    CHECK(table.HasAvoidCastMap(kMap));
    CHECK(table.HasSpreadMap(kMap));
    CHECK(table.HasHoldMap(kMap));
    CHECK(table.HasAuraTacticMap(kMap));
    for (std::uint32_t boss : {kMagmadar, kGarr, kShazzrah, kGolemagg, kGeddon})
        CHECK(table.Rows(kMap, boss) != nullptr);
    CHECK(table.Rows(kMap, 11502) == nullptr);   // Ragnaros is outside this ticket
}

static void FightStrategyArms()
{
    RaidStrategyEntry const* raid = RaidStrategyForMap(kMap);
    CHECK(raid != nullptr);
    CHECK(std::string(raid->strategy) == "molten core");
    CHECK(RaidStrategyEnterDue(true, false, false, kMap, kMap));
    CHECK(!RaidStrategyEnterDue(true, false, true, kMap, kMap));
    CHECK(RaidStrategyLeaveDue(true, false, true, 0, kMap));
    // A boss of the table is the raid-boss unit the fight switch waits on (RaidBossUnit).
    BossTacticTable table;
    AddShippedRows(table);
    for (std::uint32_t boss : {kMagmadar, kGarr, kShazzrah, kGolemagg, kGeddon})
        CHECK(RaidBossFightEnterDue(true, false, false, table.Rows(kMap, boss) != nullptr));
    CHECK(RaidBossFightLeaveDue(true, false, true, false));
}

static void SpreadAndPotion()
{
    CHECK(WidestSpreadYd({20.0f, 26.0f}, 0.0f) == 26.0f);
    CHECK(WidestSpreadYd({}, 0.0f) == 0.0f);

    // Priority 15 is every role; the school index is Spell.db2 SchoolMask 4 -> fire (index 2).
    CHECK(SpreadRowPotion(true, 2, 15, PotionRoleBit(true, false, false)).itemId == kFireProtectionPotion.itemId);
    CHECK(SpreadRowPotion(true, 2, 15, PotionRoleBit(false, true, true)).itemId == kFireProtectionPotion.itemId);
    CHECK(SpreadRowPotion(true, 2, 15, PotionRoleBit(false, false, true)).itemId == kFireProtectionPotion.itemId);
    // Shazzrah's row has no mask (arcane, no potion).
    CHECK(SpreadRowPotion(true, 6, 0, PotionRoleBit(false, false, true)).itemId == 0);
    CHECK(BossRowPotionDue(kFireProtectionPotion, false, 80, 35, 60));
    CHECK(!BossRowPotionDue(kFireProtectionPotion, false, 80, 35, 47));
    CHECK(!BossRowPotionDue(kFireProtectionPotion, true, 80, 35, 60));
}

static void LivingBombRunsOut()
{
    BossTacticTable table;
    AddShippedRows(table);
    BossTacticRow const* flee = nullptr;
    for (BossTacticRow const& row : *table.Rows(kMap, kGeddon))
        if (row.kind == BossTacticKind::FleeOnAura)
            flee = &row;
    CHECK(flee != nullptr);
    CHECK(flee->spellId == kLivingBomb);
    CHECK(flee->param == 10.0f);
    CHECK(flee->mode == TacticMode::Away);

    DebuffAnchor group[] = {{0.0f, 0.0f}};
    CHECK(ShouldBombRunout(5.0f, 0.0f, group, 1, flee->param));
    CHECK(!ShouldBombRunout(11.0f, 0.0f, group, 1, flee->param));
    float const step = BombRunoutStep(5.0f, 0.0f, 0.0f, 5.0f, flee->param, group, 1);
    CHECK(step >= 7.0f);
    CHECK(std::hypot(5.0f + step, 0.0f) >= flee->param + kBombRunoutMarginYd);
}

static void LavaBombTrapStepsOut()
{
    // Game object 177704: a 5 yd trap whose spell 19428 is a 1 s periodic fire aura. The generic damaging-trap reader
    // sizes its circle from the spell radius plus the margin; a bot inside it walks to a landing outside it.
    float const radius = TrapHazardRadius(5.0f, 5.0f);
    CHECK(radius == 7.0f);
    AoeHazardCircle const bomb{0.0f, 0.0f, 0.0f, radius};
    CHECK(InsideAoeHazard(bomb, 4.0f, 0.0f, 0.0f));
    CHECK(!InsideAoeHazard(bomb, 8.0f, 0.0f, 0.0f));
    AoeLanding landings[] = {{8.0f, 0.0f, 0.0f}, {0.0f, 8.0f, 0.0f}};
    CHECK(ChooseClearAoeLanding({}, bomb, landings, 2) == 0);
    std::vector<AoeHazardCircle> second = {{0.0f, 8.0f, 0.0f, 7.0f}};
    CHECK(ChooseClearAoeLanding(second, bomb, landings, 2) == 0);
}

static void GolemaggSeats()
{
    std::vector<BossStandRow> rows = GolemaggStandRows();
    std::vector<StandCandidate> tank = {Candidate(1, 795.7f, -994.9f)};
    StandHold hold;
    StandReadSeat seat = ReadStandSeat(rows, StandRole::Tank, 793.248f, -998.265f, 0, NoAura, false, hold, 1000, tank, 1);
    CHECK(seat.valid);
    CHECK(std::fabs(seat.x - 795.731f) < 0.01f);
    CHECK(std::fabs(seat.y + 994.885f) < 0.01f);

    std::vector<StandCandidate> healers = {Candidate(2, 821.2f, -1007.0f)};
    StandHold healerHold;
    seat = ReadStandSeat(rows, StandRole::Healer, 793.248f, -998.265f, 0, NoAura, false, healerHold, 1000, healers, 2);
    CHECK(seat.valid);
    CHECK(std::hypot(seat.x - 821.2f, seat.y + 1007.0f) < 1.0f);

    // Two ranged bots take the two sides, and neither seat is the other's.
    std::vector<StandCandidate> ranged = {Candidate(3, 783.4f, -1017.0f), Candidate(4, 785.6f, -974.3f)};
    StandHold rangedHold;
    StandReadSeat first = ReadStandSeat(rows, StandRole::Ranged, 793.248f, -998.265f, 0, NoAura, false, rangedHold,
                                        1000, ranged, 3);
    StandReadSeat second = ReadStandSeat(rows, StandRole::Ranged, 793.248f, -998.265f, 0, NoAura, false, rangedHold,
                                         1000, ranged, 4);
    CHECK(first.valid && second.valid);
    CHECK(std::hypot(first.x - second.x, first.y - second.y) > 1.0f);
}

static void GeddonInfernoSeats()
{
    std::vector<BossStandRow> rows = GeddonStandRows();
    std::vector<StandCandidate> member = {Candidate(1, 614.043f, -806.284f)};
    StandHold hold;
    // Outside the 8 s Inferno aura the seats are closed.
    CHECK(!ReadStandSeat(rows, StandRole::Ranged, 614.043f, -806.284f, 0, NoAura, false, hold, 1000, member, 1).valid);
    // While the boss wears 19695 the ranged bots walk to the far points.
    StandReadSeat seat = ReadStandSeat(rows, StandRole::Ranged, 614.043f, -806.284f, 0, InfernoAura, false, hold,
                                       1000, member, 1);
    CHECK(seat.valid);
    CHECK(std::hypot(seat.x - 614.043f, seat.y + 806.284f) > 20.0f);
    // The 1 s hold outlives the aura and then releases; the bot returns to its ordinary reach.
    StandReadSeat held = ReadStandSeat(rows, StandRole::Ranged, 614.043f, -806.284f, 0, NoAura, false, hold, 1800,
                                       member, 1);
    CHECK(held.valid);
    StandReadSeat released = ReadStandSeat(rows, StandRole::Ranged, 614.043f, -806.284f, 0, NoAura, false, hold, 2200,
                                           member, 1);
    CHECK(!released.valid);
}

// Geddon's spawn (the Inferno rows' anchor) and the 20 yd Inferno blast.
static constexpr float kGeddonX = 614.043f;
static constexpr float kGeddonY = -806.284f;
static constexpr float kInfernoYd = 20.0f;

// A straight two-point route, as RouteTo falls back to.
static std::vector<BlastPoint> Line(float fromX, float fromY, float toX, float toY)
{
    return { { fromX, fromY }, { toX, toY } };
}

static bool ReachHeld(float bx, float by, float radius, float botX, float botY, float targetX, float targetY,
                      float stopDistance, bool inSight = true)
{
    return AuraBlastHoldsReach(bx, by, radius, Line(botX, botY, targetX, targetY), stopDistance, inSight);
}

static ActiveBossRows GeddonActive(BossTacticTable const& table)
{
    ActiveBossRows active;
    for (BossTacticRow const& row : *table.Rows(kMap, kGeddon))
        active.push_back(&row);
    return active;
}

// The Inferno row is a worn blast: it is up while Geddon wears 19695 and nowhere else, a cast of the id is not it, and
// its radius has no anchor (the slice centres it on his current position).
static void InfernoBlastIsTheWornAura()
{
    CHECK(ParseTacticMode(BossTacticKind::AvoidCast, "aura") == TacticMode::Aura);
    CHECK(ParseTacticMode(BossTacticKind::AvoidCast, "all") == TacticMode::All);
    CHECK(ParseTacticMode(BossTacticKind::FleeOnAura, "aura") == TacticMode::Invalid);
    BossTacticTable table;
    AddShippedRows(table);
    ActiveBossRows const active = GeddonActive(table);
    CHECK(AvoidAuraRadius(active, kGeddon, InfernoAura) == kInfernoYd);
    CHECK(AvoidAuraRadius(active, kGeddon, NoAura) == 0.0f);
    CHECK(AvoidAuraRadius(active, kGolemagg, InfernoAura) == 0.0f);
    // Not a cast row: the cast slots never open it, and the `all` lookup (the cast one) does not list it either.
    CHECK(ListedCastRadius(active, kGeddon, kInfernoAura, 0) == 0.0f);
    CHECK(!AvoidCastAllRow(active, kGeddon, kInfernoAura, 0));
    // The slice passes the worn blast as an `all` cast: the tank Geddon is on does not hold him through it.
    CHECK(!HoldsCaster(true, true, false, true, false, true));
}

// No reach walks into the blast, wherever he stands: on his spawn, on the anchor's 8 yd edge, beyond it, and far from
// the spawn (pulled away). The whole way to the target is judged, so a reach to him waits the 8 s out, melee or ranged;
// a reach to someone clear of him still runs.
static void InfernoHoldsReachWhereverHeStands()
{
    float const places[][2] = {
        {kGeddonX, kGeddonY},
        {kGeddonX + 8.0f, kGeddonY},
        {kGeddonX + 8.5f, kGeddonY},
        {kGeddonX - 40.0f, kGeddonY + 25.0f},
    };
    for (auto const& place : places)
    {
        float const bx = place[0];
        float const by = place[1];
        // A melee bot walked out to 23 yd: its reach back to him is held.
        CHECK(ReachHeld(bx, by, kInfernoYd, bx + 23.0f, by, bx, by, 5.0f));
        // A mage 40 yd out with a 30 yd reach: the mover could stop nearer to regain sight, so the reach waits too.
        CHECK(ReachHeld(bx, by, kInfernoYd, bx - 40.0f, by, bx, by, 30.0f));
        // A mage already at 25 yd, within its 30 yd and in sight: nothing to walk, nothing held.
        CHECK(!ReachHeld(bx, by, kInfernoYd, bx - 25.0f, by, bx, by, 30.0f));
        // The same mage behind terrain (fourth review): it would walk to regain sight, maybe inside the blast. Held.
        CHECK(ReachHeld(bx, by, kInfernoYd, bx - 25.0f, by, bx, by, 30.0f, false));
        // A healer reaching a member who stands clear of him, by a route that stays clear: runs.
        CHECK(!ReachHeld(bx, by, kInfernoYd, bx, by + 50.0f, bx + 10.0f, by + 40.0f, 30.0f));
        // Charge/Intercept (stop distance 0) lands on him: held.
        CHECK(ReachHeld(bx, by, kInfernoYd, bx + 23.0f, by, bx, by, 0.0f));
        // No aura, no hold.
        CHECK(!ReachHeld(bx, by, 0.0f, bx + 23.0f, by, bx, by, 5.0f));
    }
}

// Every seat `members` get with Geddon wearing Inferno at (bx, by): each valid one is at least the blast plus the margin
// from HIM (not from the anchor), and no two bots share one. Returns how many were seated.
static std::size_t CheckInfernoSeats(StandRole role, float bx, float by, std::vector<StandCandidate> const& members)
{
    std::vector<BossStandRow> rows = GeddonStandRows();
    std::size_t seated = 0;
    std::vector<StandReadSeat> seats;
    for (StandCandidate const& member : members)
    {
        StandHold hold;
        StandReadSeat seat = ReadStandSeat(rows, role, bx, by, 0, InfernoAura, false, hold, 1000, members, member.id,
                                           kInfernoYd);
        if (!seat.valid)
            continue;
        ++seated;
        CHECK(std::hypot(seat.x - bx, seat.y - by) >= kInfernoYd + kBossStandBlastMargin - 0.01f);
        // Still outside the walk-out's circle when it stops anywhere it counts as arrived.
        CHECK(std::hypot(seat.x - bx, seat.y - by) - kBossStandArrived >= kInfernoYd + kAvoidBlastMargin - 0.01f);
        for (StandReadSeat const& other : seats)
            CHECK(std::hypot(seat.x - other.x, seat.y - other.y) > 1.0f);
        seats.push_back(seat);
    }
    return seated;
}

// The seats are validated against his CURRENT position: on his spawn the 24 yd point's first slot (23.9 yd) is no
// seat, so the bot nearest it takes a clear slot; on the 8 yd edge displaced toward that point no slot of its side is
// clear and its bots are unseated (the radial walk-out covers them) while the far side still seats; beyond 8 yd no row
// applies at all and only the radial blast is left.
static void InfernoSeatsFollowHisPosition()
{
    // The near point's own spot, the slot a lone bot standing on it would otherwise take.
    std::vector<StandCandidate> one = {Candidate(1, 636.585f, -798.426f)};
    CHECK(CheckInfernoSeats(StandRole::Ranged, kGeddonX, kGeddonY, one) == 1);
    StandHold hold;
    StandReadSeat seat = ReadStandSeat(GeddonStandRows(), StandRole::Ranged, kGeddonX, kGeddonY, 0, InfernoAura, false,
                                       hold, 1000, one, 1, kInfernoYd);
    CHECK(seat.valid);
    CHECK(std::hypot(seat.x - 636.585f, seat.y + 798.426f) > 1.0f);
    // Without the blast the plan is the old one (the anchor-only seat at 23.9 yd).
    StandHold oldHold;
    StandReadSeat old = ReadStandSeat(GeddonStandRows(), StandRole::Ranged, kGeddonX, kGeddonY, 0, InfernoAura, false,
                                      oldHold, 1000, one, 1);
    CHECK(old.valid && std::hypot(old.x - 636.585f, old.y + 798.426f) < 0.01f);

    // Displaced 7.9 yd toward the near point (inside the anchor's 8 yd, so the rows still apply): the 7.9 yd the review
    // measured put that seat 16 yd from him. Now its first two slots are no seats; only the outer slot (24.06 yd from
    // him) is left, and CheckInfernoSeats holds it to the clear distance from his current position.
    float const ux = (636.585f - kGeddonX) / 23.87f;
    float const uy = (-798.426f - kGeddonY) / 23.87f;
    float const nx = kGeddonX + 7.9f * ux;
    float const ny = kGeddonY + 7.9f * uy;
    std::vector<StandCandidate> nearSide;
    for (std::uint64_t i = 1; i <= 3; ++i)
        nearSide.push_back(Candidate(i, nx + (3.0f + float(i)) * ux, ny + (3.0f + float(i)) * uy));
    CHECK(CheckInfernoSeats(StandRole::Melee, nx, ny, nearSide) == 1);
    // Without the blast all three would be seated, the first 16 yd from him: the review's unsafe seat.
    for (StandCandidate const& member : nearSide)
    {
        StandHold oldNear;
        StandReadSeat unsafe = ReadStandSeat(GeddonStandRows(), StandRole::Melee, nx, ny, 0, InfernoAura, false,
                                             oldNear, 1000, nearSide, member.id);
        CHECK(unsafe.valid);
    }
    std::vector<StandCandidate> farSide = {Candidate(2, 600.0f, -785.0f)};
    CHECK(CheckInfernoSeats(StandRole::Melee, nx, ny, farSide) == 1);

    // On the 8 yd edge (7.99 yd: the rows still apply; float rounding decides exactly 8.0) and 8.5 yd out (no row
    // applies).
    float const ex = kGeddonX + 7.99f * ux;
    float const ey = kGeddonY + 7.99f * uy;
    CHECK(CheckInfernoSeats(StandRole::Melee, ex, ey, farSide) == 1);
    float const fx = kGeddonX + 8.5f * ux;
    float const fy = kGeddonY + 8.5f * uy;
    CHECK(CheckInfernoSeats(StandRole::Melee, fx, fy, farSide) == 0);
    // Beyond the anchor the blast still holds every melee reach (InfernoHoldsReachWhereverHeStands): nobody attacks
    // through it.
    CHECK(ReachHeld(fx, fy, kInfernoYd, fx + 23.0f, fy, fx, fy, 5.0f));
}

// Seven melee a side against three slots a side: each side seats only the clear slots it has, every seated bot is
// clear of him, and the rest are unseated, so the radial walk-out takes them out to radius + 3 and the reach hold keeps
// them there. No melee is left attacking inside the blast.
static void InfernoSevenMeleeASide()
{
    std::vector<StandCandidate> melee;
    float const side0x = (636.585f - kGeddonX) / 23.87f;
    float const side0y = (-798.426f - kGeddonY) / 23.87f;
    float const side1x = (598.65f - kGeddonX) / 34.1f;
    float const side1y = (-775.852f - kGeddonY) / 34.1f;
    for (std::uint64_t i = 0; i < 7; ++i)
    {
        float const spread = 0.3f * float(i) - 0.9f;
        melee.push_back(Candidate(10 + i, kGeddonX + 4.0f * side0x + spread * side0y,
                                  kGeddonY + 4.0f * side0y - spread * side0x));
        melee.push_back(Candidate(20 + i, kGeddonX + 4.0f * side1x + spread * side1y,
                                  kGeddonY + 4.0f * side1y - spread * side1x));
    }
    // In melee range every bot is nearer the 24 yd point than the 34 yd one, so all fourteen take side 0 (the side
    // rule with no lane: the nearest point). On his spawn that side has two clear slots (25.5 and 29.9 yd; the 23.9 yd
    // slot is no seat), so two are seated and twelve are not: the uneven crowd the review described.
    std::size_t const seated = CheckInfernoSeats(StandRole::Melee, kGeddonX, kGeddonY, melee);
    CHECK(seated == 2);
    std::size_t const unseated = melee.size() - seated;
    CHECK(unseated == 12);
    // Every unseated melee is inside radius + 2 of him (in melee), so the walk-out fires for it, and the walk-out's
    // ring (radius + 3, the slice's step) is outside that circle: it does not fire again once out.
    for (StandCandidate const& member : melee)
        CHECK(std::hypot(member.x - kGeddonX, member.y - kGeddonY) < kInfernoYd + kAvoidBlastMargin);
    CHECK(kInfernoYd + 3.0f >= kInfernoYd + kAvoidBlastMargin);
    // Out there, its reach back to him stays held while he wears the aura.
    CHECK(ReachHeld(kGeddonX, kGeddonY, kInfernoYd, kGeddonX + 23.0f, kGeddonY, kGeddonX, kGeddonY, 5.0f));

    // The same seven a side with him displaced 7.9 yd toward the near seat: one near-side slot is left (24.06 yd), and
    // it is clear of where he stands; the other thirteen walk out radially.
    float const nx = kGeddonX + 7.9f * side0x;
    float const ny = kGeddonY + 7.9f * side0y;
    CHECK(CheckInfernoSeats(StandRole::Melee, nx, ny, melee) == 1);
    // Ranged bots spread on both sides keep the far side's three clear slots as well.
    std::vector<StandCandidate> ranged = {Candidate(31, 640.0f, -790.0f), Candidate(32, 600.0f, -778.0f),
                                          Candidate(33, 605.0f, -772.0f), Candidate(34, 612.0f, -768.0f)};
    CHECK(CheckInfernoSeats(StandRole::Ranged, nx, ny, ranged) == 4);
}

// The walk-out breaks off what the bot was doing and keeps an escape already under way; no spread or seat walk takes an
// escaped bot back through the blast.
static void InfernoMovesStayOut()
{
    // The review's case, Geddon at (0, 0): an escaped bot at (23, 0) whose nearest member is at (25, 0) would spread to
    // 25 - (20 + 2) = (3, 0), inside the blast. Held.
    CHECK(AuraBlastHoldsMove(0.0f, 0.0f, kInfernoYd, 23.0f, 0.0f, 3.0f, 0.0f));
    // A step that ends outside but walks through the blast (one side to the other): held.
    CHECK(AuraBlastHoldsMove(0.0f, 0.0f, kInfernoYd, 23.0f, 0.0f, -23.0f, 1.0f));
    // A step along the outside of the ring: free.
    CHECK(!AuraBlastHoldsMove(0.0f, 0.0f, kInfernoYd, 23.0f, 0.0f, 25.0f, 10.0f));
    // A move that starts inside is judged by its end: the walk out to 23 yd runs, a walk to another spot inside does not.
    CHECK(!AuraBlastHoldsMove(0.0f, 0.0f, kInfernoYd, 5.0f, 0.0f, 23.0f, 0.0f));
    CHECK(AuraBlastHoldsMove(0.0f, 0.0f, kInfernoYd, 5.0f, 0.0f, 10.0f, 5.0f));
    // No aura, no hold.
    CHECK(!AuraBlastHoldsMove(0.0f, 0.0f, 0.0f, 23.0f, 0.0f, 3.0f, 0.0f));

    // Ranked exits (review of 9415daea2, high): only a route that ends outside counts, and the least length inside the
    // blast wins. Off his spawn, pulled against terrain: straight out is walled off (no route), and the only exit needs a
    // short turn inward around the rock before it heads out. It is taken, not refused.
    std::vector<std::vector<BlastPoint>> onlyInward = {
        {{5.0f, 0.0f}, {3.0f, 4.0f}, {0.0f, 23.0f}},           // a short turn inward, then out to the north
    };
    CHECK(PickBlastExit(0.0f, 0.0f, kInfernoYd, onlyInward) == 0);
    // Of several, the one with the least walk inside: straight out (17 yd inside) beats the far side (27 yd inside).
    std::vector<std::vector<BlastPoint>> choice = {
        Line(5.0f, 0.0f, -23.0f, 0.0f),
        Line(5.0f, 0.0f, 23.0f, 0.0f),
        Line(5.0f, 0.0f, 21.0f, 0.0f),                         // ends inside: never an exit
    };
    CHECK(PickBlastExit(0.0f, 0.0f, kInfernoYd, choice) == 1);
    CHECK(std::fabs(BlastRouteInsideLength(0.0f, 0.0f, kInfernoYd, choice[1]) - 17.0f) < 0.01f);
    CHECK(std::fabs(BlastRouteInsideLength(0.0f, 0.0f, kInfernoYd, choice[0]) - 27.0f) < 0.01f);
    // A walk wholly outside has nothing inside; none ending outside picks nothing (the next ring is planned).
    CHECK(BlastRouteInsideLength(0.0f, 0.0f, kInfernoYd, Line(23.0f, 0.0f, 23.0f, 30.0f)) == 0.0f);
    CHECK(PickBlastExit(0.0f, 0.0f, kInfernoYd, { Line(5.0f, 0.0f, 21.0f, 0.0f) }) == -1);
    CHECK(PickBlastExit(0.0f, 0.0f, kInfernoYd, {}) == -1);
    // Equal time inside: the shorter walk.
    CHECK(PickBlastExit(0.0f, 0.0f, kInfernoYd, { {{5.0f, 0.0f}, {23.0f, 0.0f}, {23.0f, 20.0f}}, Line(5.0f, 0.0f, 23.0f, 0.0f) }) == 1);
    // The rings are nearest first, and the directions go all the way round.
    CHECK(kBlastExitRingsYd[0] < kBlastExitRingsYd[1] && kBlastExitRingsYd[1] < kBlastExitRingsYd[2]);
    CHECK(kBlastExitRingsYd[0] + kInfernoYd >= kInfernoYd + kAvoidBlastMargin);
    CHECK(kBlastExitDirections == 12);
    // No exit at all: a walk whose next leg goes nearer him is stopped; one heading out is left alone.
    CHECK(LegHeadsDeeper(0.0f, 0.0f, 10.0f, 0.0f, 6.0f, 0.0f));
    CHECK(!LegHeadsDeeper(0.0f, 0.0f, 10.0f, 0.0f, 14.0f, 0.0f));
    // Review of 3aab9a25e (medium 3): a leg from (10, 0) to (-15, 0) ends farther away but goes straight through him.
    CHECK(LegHeadsDeeper(0.0f, 0.0f, 10.0f, 0.0f, -15.0f, 0.0f));
    CHECK(!LegHeadsDeeper(0.0f, 0.0f, 10.0f, 0.0f, 10.0f, 8.0f));     // sideways along the ring: not deeper
    // Review of 3aab9a25e (medium 1): a failed search waits a second, unless the bot or the caster moved 2 yd.
    CHECK(BlastExitSearchDue(false, 0, 0, 0.0f, 0.0f));
    CHECK(!BlastExitSearchDue(true, 1000, 1500, 0.5f, 0.0f));
    CHECK(BlastExitSearchDue(true, 1000, 2000, 0.0f, 0.0f));
    CHECK(BlastExitSearchDue(true, 1000, 1100, 2.0f, 0.0f));
    CHECK(BlastExitSearchDue(true, 1000, 1100, 0.0f, 2.5f));
    CHECK(BlastExitSearchDue(true, 0xFFFFFF00u, 0x00000400u, 0.0f, 0.0f));   // wrap-safe

    // Review of 3aab9a25e (medium 2): kept only as the very spline launched, and only while its end is outside the
    // blast where he stands now; a later walk to the old escape point, or one he has since moved onto, is not.
    CHECK(EscapeWalkKept(true, true, true));
    CHECK(!EscapeWalkKept(true, false, true));     // another walk that happens to end at the old point
    CHECK(!EscapeWalkKept(true, true, false));     // he moved: the old exit is inside the blast now
    CHECK(!EscapeWalkKept(false, true, true));

    // A path judged leg by leg: a navmesh route around his far side ends outside but passes within 22 yd: held. The
    // same start and end by a wide route: free.
    CHECK(AuraBlastHoldsPath(0.0f, 0.0f, kInfernoYd, {{23.0f, 0.0f}, {10.0f, 15.0f}, {-23.0f, 1.0f}}));
    CHECK(!AuraBlastHoldsPath(0.0f, 0.0f, kInfernoYd, {{23.0f, 0.0f}, {23.0f, 30.0f}, {-23.0f, 30.0f}, {-23.0f, 1.0f}}));

    // The reach toward that enemy across him is held, by the straight line or by the path that goes through him.
    CHECK(ReachHeld(0.0f, 0.0f, kInfernoYd, 23.0f, 0.0f, -30.0f, 0.0f, 5.0f));
    // A reach to an enemy beside the bot, outside the blast and not across it, still runs.
    CHECK(!ReachHeld(0.0f, 0.0f, kInfernoYd, 23.0f, 0.0f, 24.0f, 20.0f, 5.0f));

    // The Living Bomb runout's step (third review): a carrier at (23, 0) whose group is at (28, 0) steps 7 yd toward
    // negative X, to (16, 0): the runout asks the same move hold and tries the next angle.
    CHECK(AuraBlastHoldsMove(0.0f, 0.0f, kInfernoYd, 23.0f, 0.0f, 16.0f, 0.0f));
    // Turned 1 rad away from the group's pull, the step outward along the ring is free.
    CHECK(!AuraBlastHoldsMove(0.0f, 0.0f, kInfernoYd, 23.0f, 0.0f, 24.0f, 7.0f));

    // A runout already under way when Inferno lands (fourth review): the reaction ends when the bot stands in the blast,
    // or its walk heads into it; a walk along the outside, or a bot standing clear, keeps it.
    CHECK(BlastBreaksWalk(0.0f, 0.0f, kInfernoYd, 15.0f, 0.0f, Line(15.0f, 0.0f, 30.0f, 0.0f)));
    CHECK(BlastBreaksWalk(0.0f, 0.0f, kInfernoYd, 30.0f, 0.0f, Line(30.0f, 0.0f, 16.0f, 0.0f)));
    CHECK(BlastBreaksWalk(0.0f, 0.0f, kInfernoYd, 30.0f, 0.0f, {{30.0f, 0.0f}, {30.0f, 5.0f}, {-30.0f, 5.0f}}));
    CHECK(!BlastBreaksWalk(0.0f, 0.0f, kInfernoYd, 30.0f, 0.0f, {{30.0f, 0.0f}, {30.0f, 10.0f}, {28.0f, 20.0f}}));
    CHECK(!BlastBreaksWalk(0.0f, 0.0f, kInfernoYd, 30.0f, 0.0f, {}));
    CHECK(!BlastBreaksWalk(0.0f, 0.0f, 0.0f, 15.0f, 0.0f, Line(15.0f, 0.0f, 0.0f, 0.0f)));
    // The sixth review's bent route around him, (23, 0) -> (23, 5) -> (23, 23) -> (5, 23): the monitor reads one real
    // leg at a time, as each becomes current, and none of them enters 22 yd, so the walk is never stopped.
    float const bent[][2] = {{23.0f, 0.0f}, {23.0f, 5.0f}, {23.0f, 23.0f}, {5.0f, 23.0f}};
    for (int leg = 0; leg < 3; ++leg)
        CHECK(!BlastBreaksWalk(0.0f, 0.0f, kInfernoYd, bent[leg][0], bent[leg][1],
                               Line(bent[leg][0], bent[leg][1], bent[leg + 1][0], bent[leg + 1][1])));
    // A rewritten spline whose next leg bends in toward him (seventh review) is stopped at that leg's outside start.
    CHECK(BlastBreaksWalk(0.0f, 0.0f, kInfernoYd, 23.0f, 5.0f, Line(23.0f, 5.0f, 12.0f, 12.0f)));
}

int main()
{
    TableAcceptsTheShippedRows();
    FightStrategyArms();
    SpreadAndPotion();
    LivingBombRunsOut();
    LavaBombTrapStepsOut();
    GolemaggSeats();
    GeddonInfernoSeats();
    InfernoBlastIsTheWornAura();
    InfernoHoldsReachWhereverHeStands();
    InfernoSeatsFollowHisPosition();
    InfernoSevenMeleeASide();
    InfernoMovesStayOut();
    std::cout << "PASS: Molten Core rows load, the fight switch arms, and the five rules answer\n";
    return 0;
}
