// Standalone check for the Molten Core raid rules as the shipped rows drive them:
//   g++ -std=c++17 -Wall -Wextra tools/test_molten_core_tactics.cpp -o /tmp/test_molten_core_tactics
//   /tmp/test_molten_core_tactics
//
// The rows themselves are guarded against the Forever data by forever/tools/test_boss_tactics_molten_core.py. This
// test feeds the same rows through the pure decisions the slice runs: the table accepts them, the fight switch arms
// for all five bosses, the spread and potion rows answer, Living Bomb moves the carrier out, the Lava Bomb trap circle
// is stepped out of, and the Golemagg and Inferno seats land on the shipped points.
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
static constexpr std::uint32_t kLavaBreath = 19272;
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
    CHECK(table.Add(Tactic(kMagmadar, BossTacticKind::Spread, 0, kLavaBreath, 15, 20.0f)));
    CHECK(table.Add(Tactic(kGarr, BossTacticKind::HoldKill, kFiresworn, 0, 0, 0.0f)));
    CHECK(table.Add(Tactic(kFiresworn, BossTacticKind::OneAtATime)));
    CHECK(table.Add(Tactic(kShazzrah, BossTacticKind::Interrupt, 0, kArcaneExplosion)));
    CHECK(table.Add(Tactic(kShazzrah, BossTacticKind::Spread, 0, kArcaneExplosion, 0, 26.0f)));
    CHECK(table.Add(Tactic(kGolemagg, BossTacticKind::Spread, 0, kMagmaSplash, 15, 20.0f)));
    CHECK(table.Add(Tactic(kGeddon, BossTacticKind::Spread, 0, kLivingBomb, 15, 20.0f)));
    CHECK(table.Add(Tactic(kGeddon, BossTacticKind::FleeOnAura, 0, kLivingBomb, 0, 10.0f, TacticMode::Away)));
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
        rows.push_back(Stand(kGeddon, 614.043f, -806.284f, StandRole::Melee, x, y, z, side, 0, 3, kInfernoAura, 1000));
        rows.push_back(Stand(kGeddon, 614.043f, -806.284f, StandRole::Ranged, x, y, z, side, 0, 3, kInfernoAura, 1000));
        rows.push_back(Stand(kGeddon, 614.043f, -806.284f, StandRole::Healer, x, y, z, side, 0, 3, kInfernoAura, 1000));
    }
    return rows;
}

static void TableAcceptsTheShippedRows()
{
    BossTacticTable table;
    AddShippedRows(table);
    CHECK(table.Size() == 8);
    CHECK(table.HasMap(kMap));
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

int main()
{
    TableAcceptsTheShippedRows();
    FightStrategyArms();
    SpreadAndPotion();
    LivingBombRunsOut();
    LavaBombTrapStepsOut();
    GolemaggSeats();
    GeddonInfernoSeats();
    std::cout << "PASS: Molten Core rows load, the fight switch arms, and the five rules answer\n";
    return 0;
}
