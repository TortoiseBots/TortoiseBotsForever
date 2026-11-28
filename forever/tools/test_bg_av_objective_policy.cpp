// Standalone test of round R2's Alterac Valley objective rules (ai/playerbot/policy/bg/AvObjectivePolicy.h) and of the shared
// objective layer's kept walk (host/bg/TbBgObjective.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_bg_av_objective_policy.cpp -o /tmp/test_bg_av_objective_policy && /tmp/test_bg_av_objective_policy
//
// The spec's cases (SPEC-tbf-303-av-and-random-bg.md, R2 "Tests"): a Horde attacker at the initial state goes to node 10, not 7;
// an Alliance attacker with Iceblood Tower destroyed goes to node 4; a defender with Stonehearth Graveyard assaulted by the Horde
// defends node 2; the Frostwolf towers down sends the Alliance to Drek'Thar; before the start the objective is Hold; the decode
// reads world state 1326 = 1 as "node 0, Alliance assaulted". Plus every rule edge: both attack orders, the assault hold and the
// five-minute hold window, Snowfall for an even guid (only while neutral or enemy-held), a bound bot, the neutral Snowfall node,
// and a failed step to one objective leaving the walk to another one alone.
#include "ai/playerbot/policy/bg/AvObjectivePolicy.h"
#include "host/bg/TbBgObjective.h"

#include <cmath>
#include <cstdio>

namespace bg = TortoiseBots::bg;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b) do { ++g_checks; if (std::fabs((a) - (b)) > 0.01f) { ++g_fail; \
    std::printf("FAIL %s:%d: %.3f != %.3f\n", __FILE__, __LINE__, double(a), double(b)); } } while (0)

static bg::AvNodeState g_initial[bg::kAvNodeCount];

static bg::AvObjectiveFacts Facts(bg::BgSide side)
{
    bg::AvObjectiveFacts f;
    f.side = side;
    f.inProgress = true;
    f.attacker = true;
    f.snowfallFirst = false;
    f.position = { 0.0f, 0.0f, 0.0f };
    f.start = { 1.0f, 2.0f, 3.0f };
    for (std::int32_t node = 0; node < std::int32_t(bg::kAvNodeCount); ++node)
    {
        f.nodes[std::size_t(node)] = g_initial[node];
        f.nodePoints[std::size_t(node)] = { float(node) * 100.0f, 0.0f, 0.0f };
    }
    f.generals[0] = { -500.0f, 0.0f, 0.0f };    // Vanndar (the Alliance's general)
    f.generals[1] = { -600.0f, 0.0f, 0.0f };    // Drek'Thar (the Horde's general)
    return f;
}

static float Dist(bg::AvPoint const& a, bg::AvPoint const& b)
{
    float const dx = a.x - b.x;
    float const dy = a.y - b.y;
    float const dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

int main()
{
    // The initial state of a fresh match, as the classic script sets it up: 0-2 Alliance, 3 neutral, 4-6 Horde, 7-10 Alliance
    // towers, 11-14 Horde towers (InitNode in battleground_alterac_valley.cpp).
    for (std::int32_t node = 0; node < std::int32_t(bg::kAvNodeCount); ++node)
        g_initial[node] = bg::AvNodeState::Neutral;
    for (std::int32_t node : { 0, 1, 2, 7, 8, 9, 10 })
        g_initial[node] = bg::AvNodeState::AllianceControlled;
    for (std::int32_t node : { 4, 5, 6, 11, 12, 13, 14 })
        g_initial[node] = bg::AvNodeState::HordeControlled;

    // ---- the world state decode ----
    // NodeWorldStates[0] is { 1326, 1325, 1328, 1327 } (alliance assaulted, alliance controlled, horde assaulted, horde controlled).
    bg::AvDecodedWorldState decoded = bg::AvDecodeNodeWorldState(1326, 1);
    CHECK(decoded.node == 0);
    CHECK(decoded.state == bg::AvNodeState::AllianceAssaulted);
    CHECK(bg::AvDecodeNodeWorldState(1325, 1).state == bg::AvNodeState::AllianceControlled);
    CHECK(bg::AvDecodeNodeWorldState(1328, 1).state == bg::AvNodeState::HordeAssaulted);
    CHECK(bg::AvDecodeNodeWorldState(1327, 1).state == bg::AvNodeState::HordeControlled);
    CHECK(bg::AvDecodeNodeWorldState(1326, 0).state == bg::AvNodeState::Neutral);
    CHECK(bg::AvDecodeNodeWorldState(1385, 1).node == 11);      // Iceblood Tower, horde controlled
    CHECK(bg::AvDecodeNodeWorldState(1382, 1).node == 14);      // West Frostwolf Tower, horde controlled
    CHECK(bg::AvDecodeNodeWorldState(1341, 1).node == 3);        // Snowfall Graveyard, alliance controlled
    CHECK(bg::AvDecodeNodeWorldState(999, 1).node == -1);
    CHECK(bg::AvDecodeNodeWorldState(999, 0).node == -1);

    // A batch of the sixty values: the active column names the state, no active column means neutral, and two active columns read
    // the table's first one (the table is the only order the core writes).
    std::array<std::int32_t, bg::kAvNodeCount * 4> values{};
    std::array<bg::AvNodeState, bg::kAvNodeCount> nodes = bg::AvDecodeNodes(values);
    for (bg::AvNodeState state : nodes)
        CHECK(state == bg::AvNodeState::Neutral);
    values[3 * 4 + 3] = 1;                                      // node 3, horde controlled
    values[7 * 4 + 0] = 1;                                      // node 7, alliance assaulted
    nodes = bg::AvDecodeNodes(values);
    CHECK(nodes[3] == bg::AvNodeState::HordeControlled);
    CHECK(nodes[7] == bg::AvNodeState::AllianceAssaulted);
    values[7 * 4 + 1] = 1;
    CHECK(bg::AvDecodeNodes(values)[7] == bg::AvNodeState::AllianceAssaulted);

    // ---- the role split (spec rule 2) and the Snowfall split (rule 4) ----
    CHECK(bg::AvDefends(0));
    CHECK(bg::AvDefends(5));
    CHECK(bg::AvDefends(10));
    CHECK(!bg::AvDefends(1));
    CHECK(!bg::AvDefends(4));
    CHECK(!bg::AvDefends(9));
    CHECK(bg::AvSnowfallFirst(0));
    CHECK(bg::AvSnowfallFirst(2));
    CHECK(!bg::AvSnowfallFirst(1));

    // The general each side walks to: the Alliance's enemy is Drek'Thar (11946, index 1), the Horde's is Vanndar (11948, index 0).
    CHECK(bg::AvEnemyGeneralIndex(bg::BgSide::Alliance) == 1);
    CHECK(bg::AvEnemyGeneralIndex(bg::BgSide::Horde) == 0);

    // Which side of the map a node stands on, and which nodes are towers.
    for (std::int32_t node : { 0, 1, 2, 7, 8, 9, 10 })
        CHECK(bg::AvOwnNode(node, bg::BgSide::Alliance) && !bg::AvOwnNode(node, bg::BgSide::Horde));
    for (std::int32_t node : { 4, 5, 6, 11, 12, 13, 14 })
        CHECK(bg::AvOwnNode(node, bg::BgSide::Horde) && !bg::AvOwnNode(node, bg::BgSide::Alliance));
    CHECK(!bg::AvOwnNode(3, bg::BgSide::Alliance) && !bg::AvOwnNode(3, bg::BgSide::Horde));
    for (std::int32_t node : { 7, 8, 9, 10, 11, 12, 13, 14 })
        CHECK(bg::AvTowerNode(node));
    for (std::int32_t node : { 0, 1, 2, 3, 4, 5, 6 })
        CHECK(!bg::AvTowerNode(node));

    // ---- rule 1: before the match starts, hold at the start location ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Horde);
        f.inProgress = false;
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == -1);
        CHECK_NEAR(objective.point.x, f.start.x);
        CHECK_NEAR(objective.point.z, f.start.z);

        f = Facts(bg::BgSide::Alliance);
        f.inProgress = false;
        f.attacker = false;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK_NEAR(objective.point.y, f.start.y);
    }

    // ---- rule 1: a bound bot has no objective, before the start or inside the match (it escorts its human) ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        f.bound = true;
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::None);
        CHECK(objective.node == -1);

        f.inProgress = false;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::None);
        CHECK(objective.node == -1);
    }

    // ---- rule 3 (defender): the nearest own node an enemy assaulted ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        f.attacker = false;
        f.nodes[2] = bg::AvNodeState::HordeAssaulted;            // Stonehearth Graveyard, assaulted by the Horde
        f.position = { 180.0f, 0.0f, 0.0f };                     // nearest to node 2
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 2);
        CHECK_NEAR(objective.point.x, f.nodePoints[2].x);

        // Two of our nodes assaulted: the nearer one wins.
        f.nodes[1] = bg::AvNodeState::HordeAssaulted;
        f.position = { 130.0f, 0.0f, 0.0f };
        objective = bg::AvChooseObjective(f);
        CHECK(objective.node == 1);

        // An enemy assault on a node that is not our side of the map is not ours to defend.
        bg::AvObjectiveFacts enemy = Facts(bg::BgSide::Alliance);
        enemy.attacker = false;
        enemy.nodes[4] = bg::AvNodeState::HordeAssaulted;        // Iceblood Graveyard, the Horde's own node
        objective = bg::AvChooseObjective(enemy);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 7);
    }

    // ---- rule 3 (defender): otherwise hold 10 yd from the nearest own standing tower ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        f.attacker = false;
        f.position = { 650.0f, 0.0f, 0.0f };                     // 50 yd from node 7
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 7);
        CHECK_NEAR(Dist(objective.point, f.nodePoints[7]), bg::kAvDefendStandYd);
        CHECK_NEAR(objective.point.x, 690.0f);

        // A tower already taken by the enemy is no place to stand: the next own tower answers.
        f.nodes[7] = bg::AvNodeState::HordeControlled;
        f.position = { 850.0f, 0.0f, 0.0f };
        objective = bg::AvChooseObjective(f);
        CHECK(objective.node == 8);
        CHECK_NEAR(Dist(objective.point, f.nodePoints[8]), bg::kAvDefendStandYd);

        // All four towers gone: the defender waits at the start.
        for (std::int32_t node : { 7, 8, 9, 10 })
            f.nodes[node] = bg::AvNodeState::HordeControlled;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == -1);
        CHECK_NEAR(objective.point.x, f.start.x);
    }

    // ---- rule 3 (defender, Horde): the mirrored side, so an inverted own/enemy predicate cannot pass ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Horde);
        f.attacker = false;
        f.nodes[4] = bg::AvNodeState::AllianceAssaulted;         // Iceblood Graveyard, assaulted by the Alliance
        f.position = { 380.0f, 0.0f, 0.0f };                     // nearest to node 4
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 4);
        CHECK_NEAR(objective.point.x, f.nodePoints[4].x);

        // An Alliance assault on an Alliance node (node 2) is not the Horde's to defend.
        f.nodes[4] = bg::AvNodeState::HordeControlled;
        f.nodes[2] = bg::AvNodeState::AllianceAssaulted;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 11);                             // the nearest Horde tower

        // The Horde tower hold is the Horde's own towers (11-14), 10 yd out.
        f = Facts(bg::BgSide::Horde);
        f.attacker = false;
        f.position = { 1150.0f, 0.0f, 0.0f };                    // 50 yd from node 11
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 11);
        CHECK_NEAR(Dist(objective.point, f.nodePoints[11]), bg::kAvDefendStandYd);
        CHECK_NEAR(objective.point.x, 1110.0f);
    }

    // ---- rule 4 (attacker): first node of the side's list that our team neither holds nor assaulted ----
    // The spec's case: a Horde attacker at the initial state goes to node 10, not 7 (both are Alliance towers, and the list's
    // order decides).
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Horde);
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 10);
        CHECK_NEAR(objective.point.x, f.nodePoints[10].x);
    }

    // The spec's case: an Alliance attacker with Iceblood Tower already destroyed (owned by the Alliance) goes to node 4.
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        f.nodes[11] = bg::AvNodeState::AllianceControlled;
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.node == 4);
    }

    // Both attack orders, walked until the general opens: the node list is TB's order, in classic indices. The four towers of
    // the list are all the Alliance's before the last graveyard (6) is reached, so rule 5 answers first.
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        std::int32_t const expected[] = { 11, 4, 12, 5, 13, 14 };
        for (std::int32_t node : expected)
        {
            bg::AvObjective objective = bg::AvChooseObjective(f);
            if (objective.node != node)
                std::printf("FAIL alliance order: expected %d, got %d\n", node, objective.node);
            ++g_checks;
            g_fail += objective.node != node;
            CHECK(objective.action == bg::AvAction::Click);
            f.nodes[node] = bg::AvNodeState::AllianceControlled;
        }
        // Every Iceblood / Frostwolf tower is the Alliance's: the general opens (Drek'Thar, index 1).
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::General);
        CHECK(objective.node == -1);
        CHECK_NEAR(objective.point.x, f.generals[1].x);
    }
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Horde);
        std::int32_t const expected[] = { 10, 2, 9, 1, 7, 8 };
        for (std::int32_t node : expected)
        {
            bg::AvObjective objective = bg::AvChooseObjective(f);
            if (objective.node != node)
                std::printf("FAIL horde order: expected %d, got %d\n", node, objective.node);
            ++g_checks;
            g_fail += objective.node != node;
            f.nodes[node] = bg::AvNodeState::HordeControlled;
        }
        // The last four are Dun Baldar South/North, Icewing and Stonehearth bunkers: all the Horde's, so Vanndar (index 0).
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::General);
        CHECK_NEAR(objective.point.x, f.generals[0].x);
    }

    // One enemy tower short of the general: the walk keeps to the list.
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Horde);
        f.nodes[10] = f.nodes[9] = f.nodes[8] = bg::AvNodeState::HordeControlled;
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 2);                              // 10 is ours; 2 is the next entry
    }

    // ---- routeBlocked: a node the host cannot route to is skipped for the next objective of the step ----
    {
        // An attacker whose first list entry has no walkable route takes the next entry instead of standing off it.
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Horde);
        f.routeBlocked[10] = true;                               // Stonehearth Bunker is unreachable from here
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 2);                              // Stonehearth Graveyard, the list's next entry

        // The Snowfall step is skipped the same way when its route is refused.
        f = Facts(bg::BgSide::Alliance);
        f.snowfallFirst = true;
        f.routeBlocked[3] = true;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 11);                             // the list's first entry, not Snowfall

        // A blocked entry is skipped wherever it sits in the list, including our own assault on it.
        f = Facts(bg::BgSide::Horde);
        f.nodes[10] = bg::AvNodeState::HordeAssaulted;
        f.routeBlocked[10] = true;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 2);

        // Every entry blocked: no objective at all, never a walk to one of the blocked nodes.
        f = Facts(bg::BgSide::Horde);
        for (std::int32_t node : bg::kAvHordeAttackOrder)
            f.routeBlocked[std::size_t(node)] = true;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::None);
        CHECK(objective.node == -1);
    }

    // ---- routeBlocked (defender): the nearest assaulted node, or the tower to stand by, is skipped when it cannot be reached ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        f.attacker = false;
        f.nodes[2] = bg::AvNodeState::HordeAssaulted;            // 20 yd away
        f.nodes[1] = bg::AvNodeState::HordeAssaulted;            // 80 yd away
        f.position = { 180.0f, 0.0f, 0.0f };
        CHECK(bg::AvChooseObjective(f).node == 2);
        f.routeBlocked[2] = true;
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 1);

        // Nothing to save but the nearest own tower has no route: the next own tower answers.
        f = Facts(bg::BgSide::Alliance);
        f.attacker = false;
        f.position = { 650.0f, 0.0f, 0.0f };
        CHECK(bg::AvChooseObjective(f).node == 7);
        f.routeBlocked[7] = true;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 8);
    }

    // ---- rule 4: a node our team assaulted is held 15 yd from it ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Horde);
        f.nodes[10] = bg::AvNodeState::HordeAssaulted;
        f.position = { 900.0f, 0.0f, 0.0f };                     // 100 yd from node 10
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 10);
        CHECK_NEAR(Dist(objective.point, f.nodePoints[10]), bg::kAvAssaultHoldYd);
        CHECK_NEAR(objective.point.x, 985.0f);

        // Closer than the hold radius: the bot stays where it is (the point is its own position).
        f.position = { 990.0f, 0.0f, 0.0f };
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK_NEAR(objective.point.x, 990.0f);
    }

    // ---- rule 4: Snowfall first for an attacker with an even guid, while it is neutral or the enemy holds it ----
    CHECK(bg::kAvAssaultHoldMs == 300000);                       // the core's CaptureTime, in milliseconds
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        f.snowfallFirst = true;
        CHECK(bg::AvChooseObjective(f).node == 3);               // neutral
        f.nodes[3] = bg::AvNodeState::HordeControlled;
        CHECK(bg::AvChooseObjective(f).node == 3);               // held by the enemy
        f.nodes[3] = bg::AvNodeState::HordeAssaulted;
        CHECK(bg::AvChooseObjective(f).node == 11);              // the enemy is taking ours: the list's first entry
        f.nodes[3] = bg::AvNodeState::AllianceAssaulted;
        CHECK(bg::AvChooseObjective(f).node == 11);              // our own assault: the list
        f.nodes[3] = bg::AvNodeState::AllianceControlled;
        CHECK(bg::AvChooseObjective(f).node == 11);

        // An odd guid never goes to Snowfall first.
        f.snowfallFirst = false;
        f.nodes[3] = bg::AvNodeState::Neutral;
        CHECK(bg::AvChooseObjective(f).node == 11);
    }

    // ---- rule 4: the hold window ends an assault that did not flip ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Horde);
        f.nodes[10] = bg::AvNodeState::HordeAssaulted;
        f.holdExpired[10] = true;
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 2);                              // 10 gave up its window; 2 is next

        // The window names one node: another node's expiry does not release this assault.
        f = Facts(bg::BgSide::Horde);
        f.nodes[10] = bg::AvNodeState::HordeAssaulted;
        f.holdExpired[9] = true;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 10);

        // Expiry says nothing about a node another team holds: it is taken as usual.
        f = Facts(bg::BgSide::Horde);
        f.holdExpired[10] = true;
        objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Click);
        CHECK(objective.node == 10);
    }

    // ---- an enemy assault on Snowfall does not send a defender there (it is not its side's node) ----
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        f.attacker = false;
        f.nodes[3] = bg::AvNodeState::HordeAssaulted;
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 7);
    }

    // A defender never goes to the general, even with every enemy tower its own.
    {
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);
        f.attacker = false;
        for (std::int32_t node : { 11, 12, 13, 14 })
            f.nodes[node] = bg::AvNodeState::AllianceControlled;
        bg::AvObjective objective = bg::AvChooseObjective(f);
        CHECK(objective.action == bg::AvAction::Hold);
        CHECK(objective.node == 7);
    }

    // ---- finding 1: world-state template scoping & concurrent instance isolation ----
    {
        // All 60 AV node world states scoped to map 30 pass validation (returns 0).
        CHECK(bg::AvFirstUnscopedNodeWorldState([](std::int32_t) { return true; }) == 0);
        // Any missing or unscoped node world state fails validation and names the offending id.
        CHECK(bg::AvFirstUnscopedNodeWorldState([](std::int32_t id) { return id != 1385; }) == 1385);
        CHECK(bg::AvFirstUnscopedNodeWorldState([](std::int32_t id) { return id != 1326; }) == 1326);

        // Concurrent AV matches: capturing node 11 in match A changes match A's attacker objective without
        // altering match B's attacker objective.
        bg::AvObjectiveFacts matchA = Facts(bg::BgSide::Alliance);
        bg::AvObjectiveFacts matchB = Facts(bg::BgSide::Alliance);
        matchA.nodes[11] = bg::AvNodeState::AllianceAssaulted;
        bg::AvObjective objA = bg::AvChooseObjective(matchA);
        bg::AvObjective objB = bg::AvChooseObjective(matchB);
        CHECK(objA.action == bg::AvAction::Hold);
        CHECK(objA.node == 11);
        CHECK(objB.action == bg::AvAction::Click);
        CHECK(objB.node == 11);
    }

    // ---- finding 2: node-state confirmation and bounded click retries ----
    {
        bg::AvClickState click;
        bg::AvObjectiveFacts f = Facts(bg::BgSide::Alliance);

        // Walking far from the node (atNode=false, clickSent=false) must not burn attempts.
        for (int tick = 0; tick < 20; ++tick)
        {
            bg::AvPrepareClickFacts(click, f.nodes, std::uint32_t(tick * 1000), f);
            bg::AvObjective obj = bg::AvChooseObjective(f);
            CHECK(obj.action == bg::AvAction::Click);
            CHECK(obj.node == 11);
            bg::AvRecordClickAttempt(click, obj.node, f.nodes, /*atNode*/ false, /*clickSent*/ false,
                std::uint32_t(tick * 1000));
        }
        CHECK(!click.blocked[11]);

        // Even when clickSent=true, success is NOT confirmed while nodes[11] stays HordeControlled;
        // after kAvMaxClickAttempts ticks at the node without state change, node 11 is blocked and
        // the attacker advances to node 4 (Iceblood Graveyard).
        for (std::uint8_t attempt = 0; attempt < bg::kAvMaxClickAttempts; ++attempt)
        {
            std::uint32_t const now = 30000 + std::uint32_t(attempt) * 1000;
            bg::AvPrepareClickFacts(click, f.nodes, now, f);
            bg::AvObjective obj = bg::AvChooseObjective(f);
            CHECK(obj.action == bg::AvAction::Click);
            CHECK(obj.node == 11);
            bg::AvRecordClickAttempt(click, obj.node, f.nodes, /*atNode*/ true, /*clickSent*/ true, now);
        }
        CHECK(click.blocked[11]);
        bg::AvPrepareClickFacts(click, f.nodes, 40000, f);
        bg::AvObjective advanced = bg::AvChooseObjective(f);
        CHECK(advanced.action == bg::AvAction::Click);
        CHECK(advanced.node == 4);

        // If node 4 is also unreachable at the node (atNode=true, clickSent=false), bounded retries advance again.
        for (std::uint8_t attempt = 0; attempt < bg::kAvMaxClickAttempts; ++attempt)
        {
            std::uint32_t const now = 41000 + std::uint32_t(attempt) * 1000;
            bg::AvPrepareClickFacts(click, f.nodes, now, f);
            bg::AvObjective obj = bg::AvChooseObjective(f);
            CHECK(obj.node == 4);
            bg::AvRecordClickAttempt(click, obj.node, f.nodes, /*atNode*/ true, /*clickSent*/ false, now);
        }
        bg::AvPrepareClickFacts(click, f.nodes, 50000, f);
        CHECK(bg::AvChooseObjective(f).node == 12);

        // A real state change on node 11 clears its block (e.g. another player assaulted/flipped it).
        f.nodes[11] = bg::AvNodeState::AllianceAssaulted;
        bg::AvPrepareClickFacts(click, f.nodes, 51000, f);
        CHECK(!click.blocked[11]);
        CHECK(bg::AvChooseObjective(f).action == bg::AvAction::Hold);
        CHECK(bg::AvChooseObjective(f).node == 11);

        // Cooldown expiry also clears a block after kAvClickRetryCooldownMs.
        bg::AvPrepareClickFacts(click, f.nodes, 50000 + bg::kAvClickRetryCooldownMs, f);
        CHECK(!click.blocked[4]);

        // Snowfall attacker skips Snowfall once node 3 is clickBlocked.
        bg::AvObjectiveFacts snow = Facts(bg::BgSide::Alliance);
        snow.snowfallFirst = true;
        snow.clickBlocked[3] = true;
        CHECK(bg::AvChooseObjective(snow).node == 11);

        // Defender skips a clickBlocked assaulted node and falls back to holding nearest own tower.
        bg::AvObjectiveFacts def = Facts(bg::BgSide::Alliance);
        def.attacker = false;
        def.nodes[2] = bg::AvNodeState::HordeAssaulted;
        def.clickBlocked[2] = true;
        bg::AvObjective defObj = bg::AvChooseObjective(def);
        CHECK(defObj.action == bg::AvAction::Hold);
        CHECK(defObj.node == 7);
    }

    // ---- the shared layer keeps the walk to another objective when a step's own route fails ----
    // A retried unreachable node must not cancel the bot's walk to the reachable node it is on: the failed step's point is not
    // that walk's objective, so the walk and its leash stay.
    {
        bg::BgPoint walk = { 100.0f, 100.0f, 0.0f };
        CHECK(!bg::BgStepKeepsObjectiveWalk(false, walk, { 200.0f, 100.0f, 0.0f }));  // no walk to keep
        CHECK(!bg::BgStepKeepsObjectiveWalk(true, walk, { 103.0f, 100.0f, 0.0f }));   // inside the walk's own objective
        CHECK(!bg::BgStepKeepsObjectiveWalk(true, walk, { 100.0f, 100.0f, 30.0f }));  // height alone is the same point
        CHECK(bg::BgStepKeepsObjectiveWalk(true, walk, { 100.0f, 108.0f, 0.0f }));    // another objective: the walk stays
        CHECK(bg::BgStepKeepsObjectiveWalk(true, walk, { 92.0f, 100.0f, 0.0f }));
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
