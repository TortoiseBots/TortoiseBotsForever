// Standalone test of BG3's Warsong Gulch objective rules (ai/playerbot/policy/bg/WsgObjectivePolicy.h) and BG4's Arathi Basin
// objective rules (ai/playerbot/policy/bg/AbObjectivePolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_bg_wsg_ab_objective_policy.cpp -o /tmp/test_bg_wsg_ab_objective_policy && /tmp/test_bg_wsg_ab_objective_policy
//
// Cases: the WSG roster split (one bot still carries, ten split four/three/three), both sides' carrier, defender and midfielder
// steps, a carried, a dropped and a returned flag, and the AB role split, both attack orders, both sides' defence, a flipped node,
// the assault hold window and the bounded click retries.
#include "ai/playerbot/policy/bg/AbObjectivePolicy.h"
#include "ai/playerbot/policy/bg/WsgObjectivePolicy.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace bg = TortoiseBots::bg;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b) do { ++g_checks; if (std::fabs((a) - (b)) > 0.01f) { ++g_fail; \
    std::printf("FAIL %s:%d: %.3f != %.3f\n", __FILE__, __LINE__, double(a), double(b)); } } while (0)

static bg::WsgObjectiveFacts WsgFacts()
{
    bg::WsgObjectiveFacts f;
    f.inProgress = true;
    f.role = bg::WsgRole::Carrier;
    f.ownFlag = bg::WsgFlagState::InBase;
    f.enemyFlag = bg::WsgFlagState::InBase;
    f.position = { 100.0f, 0.0f, 0.0f };
    f.start = { 10.0f, 10.0f, 0.0f };
    f.ownFlagStand = { 0.0f, 0.0f, 0.0f };
    f.enemyFlagStand = { 500.0f, 0.0f, 0.0f };
    return f;
}

static float WsgDistance(bg::WsgPoint const& a, bg::WsgPoint const& b)
{
    float const dx = a.x - b.x;
    float const dy = a.y - b.y;
    float const dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static bg::AbObjectiveFacts AbFacts(bg::BgSide side, bool attacker)
{
    bg::AbObjectiveFacts f;
    f.side = side;
    f.inProgress = true;
    f.attacker = attacker;
    f.position = { -500.0f, 0.0f, 0.0f };
    f.start = { -600.0f, 0.0f, 0.0f };
    for (std::int32_t node = 0; node < std::int32_t(bg::kAbNodeBannerCount); ++node)
    {
        f.nodes[std::size_t(node)] = bg::AbNodeState::Neutral;
        f.nodePoints[std::size_t(node)] = { float(node) * 100.0f, 0.0f, 0.0f };
    }
    return f;
}

int main()
{
    // ---- WSG: the roster split ----
    {
        bg::WsgRoleCounts const one = bg::WsgRoleSplit(1);
        CHECK(one.carriers == 1 && one.defenders == 0);
        CHECK(bg::WsgRoleOf(1, 0) == bg::WsgRole::Carrier);

        bg::WsgRoleCounts const two = bg::WsgRoleSplit(2);
        CHECK(two.carriers == 1 && two.defenders == 1);
        CHECK(bg::WsgRoleOf(2, 0) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleOf(2, 1) == bg::WsgRole::Defender);

        bg::WsgRoleCounts const three = bg::WsgRoleSplit(3);
        CHECK(three.carriers == 1 && three.defenders == 1);
        CHECK(bg::WsgRoleOf(3, 0) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleOf(3, 1) == bg::WsgRole::Defender);
        CHECK(bg::WsgRoleOf(3, 2) == bg::WsgRole::Midfielder);

        bg::WsgRoleCounts const ten = bg::WsgRoleSplit(10);
        CHECK(ten.carriers == 4 && ten.defenders == 3);
        for (std::uint32_t rank = 0; rank < 10; ++rank)
            CHECK(bg::WsgRoleOf(10, rank) == (rank < 4 ? bg::WsgRole::Carrier
                : rank < 7 ? bg::WsgRole::Defender : bg::WsgRole::Midfielder));
    }

    // ---- WSG: flag state decode and world-state scoping ----
    {
        CHECK(bg::WsgDecodeFlagState(0) == bg::WsgFlagState::InBase);
        CHECK(bg::WsgDecodeFlagState(1) == bg::WsgFlagState::Carried);
        CHECK(bg::WsgDecodeFlagState(-1) == bg::WsgFlagState::Dropped);
        CHECK(bg::WsgDecodeFlagState(7) == bg::WsgFlagState::Carried);

        CHECK(bg::WsgFirstUnscopedWorldState([](std::int32_t) { return true; }) == 0);
        CHECK(bg::WsgFirstUnscopedWorldState([](std::int32_t id) { return id != bg::kWsgFlagTakenHorde; }) ==
            bg::kWsgFlagTakenHorde);
        // The score states are the status line's, not the round's: an unscoped score must not disable flag play.
        CHECK(bg::WsgFirstUnscopedWorldState([](std::int32_t id) { return id != bg::kWsgCapturesAlliance; }) == 0);
    }

    // ---- WSG: bound, before the start, and carrying the flag ----
    {
        bg::WsgObjectiveFacts f = WsgFacts();
        f.bound = true;
        CHECK(bg::WsgChooseObjective(f).action == bg::WsgAction::None);

        f = WsgFacts();
        f.inProgress = false;
        bg::WsgObjective const start = bg::WsgChooseObjective(f);
        CHECK(start.action == bg::WsgAction::Hold);
        CHECK(start.why == bg::WsgWhy::Start);
        CHECK(start.point.x == 10.0f && start.point.y == 10.0f);

        f = WsgFacts();
        f.carriesEnemyFlag = true;
        f.enemyFlag = bg::WsgFlagState::Carried;
        bg::WsgObjective const home = bg::WsgChooseObjective(f);
        CHECK(home.action == bg::WsgAction::Move);
        CHECK(home.why == bg::WsgWhy::CarryHome);
        CHECK(home.point.x == 0.0f && home.point.y == 0.0f);
    }

    // ---- WSG: the carrier role (the step follows the facts' points, which the host maps per side) ----
    {
        bg::WsgObjectiveFacts f = WsgFacts();
        bg::WsgObjective const take = bg::WsgChooseObjective(f);
        CHECK(take.action == bg::WsgAction::Click);
        CHECK(take.click == bg::WsgClick::EnemyFlag);
        CHECK(take.why == bg::WsgWhy::EnemyFlag);
        CHECK(take.point.x == 500.0f);

        // The host gives a Horde bot its own stand as flags[1] and the enemy stand as flags[0]; the step follows those points.
        f = WsgFacts();
        f.ownFlagStand = { 500.0f, 0.0f, 0.0f };
        f.enemyFlagStand = { 0.0f, 0.0f, 0.0f };
        bg::WsgObjective const takeHorde = bg::WsgChooseObjective(f);
        CHECK(takeHorde.click == bg::WsgClick::EnemyFlag);
        CHECK(takeHorde.point.x == 0.0f);

        f = WsgFacts();
        f.enemyFlag = bg::WsgFlagState::Dropped;
        f.enemyDroppedKnown = true;
        f.enemyDroppedPoint = { 250.0f, 10.0f, 0.0f };
        bg::WsgObjective const dropped = bg::WsgChooseObjective(f);
        CHECK(dropped.action == bg::WsgAction::Click);
        CHECK(dropped.click == bg::WsgClick::EnemyDroppedFlag);
        CHECK(dropped.why == bg::WsgWhy::EnemyDropped);
        CHECK(dropped.point.x == 250.0f);

        f = WsgFacts();
        f.enemyFlag = bg::WsgFlagState::Carried;
        f.teamCarrierKnown = true;
        f.teamCarrierPoint = { 300.0f, 50.0f, 0.0f };
        bg::WsgObjective const escort = bg::WsgChooseObjective(f);
        CHECK(escort.action == bg::WsgAction::Move);
        CHECK(escort.why == bg::WsgWhy::Escort);
        CHECK(escort.point.x == 300.0f && escort.point.y == 50.0f);

        f = WsgFacts();
        f.enemyFlag = bg::WsgFlagState::Carried;
        bg::WsgObjective const push = bg::WsgChooseObjective(f);
        CHECK(push.why == bg::WsgWhy::Push);
        CHECK(push.point.x == 500.0f);
    }

    // ---- WSG: defender returns a dropped flag, chases a carrier, holds the room ----
    {
        bg::WsgObjectiveFacts f = WsgFacts();
        f.role = bg::WsgRole::Defender;
        f.ownFlag = bg::WsgFlagState::Dropped;
        f.ownDroppedKnown = true;
        f.ownDroppedPoint = { 20.0f, 20.0f, 0.0f };
        bg::WsgObjective const returned = bg::WsgChooseObjective(f);
        CHECK(returned.action == bg::WsgAction::Click);
        CHECK(returned.click == bg::WsgClick::OwnDroppedFlag);
        CHECK(returned.why == bg::WsgWhy::ReturnFlag);

        f = WsgFacts();
        f.role = bg::WsgRole::Defender;
        f.ownFlag = bg::WsgFlagState::Carried;
        f.enemyCarrierKnown = true;
        f.enemyCarrierPoint = { 80.0f, -40.0f, 0.0f };
        bg::WsgObjective const chase = bg::WsgChooseObjective(f);
        CHECK(chase.action == bg::WsgAction::Move);
        CHECK(chase.why == bg::WsgWhy::Chase);
        CHECK(chase.point.x == 80.0f && chase.point.y == -40.0f);

        f = WsgFacts();
        f.role = bg::WsgRole::Defender;
        bg::WsgObjective const room = bg::WsgChooseObjective(f);
        CHECK(room.action == bg::WsgAction::Hold);
        CHECK(room.why == bg::WsgWhy::FlagRoom);
        CHECK_NEAR(WsgDistance(room.point, f.ownFlagStand), bg::kWsgDefendStandYd);
        CHECK_NEAR(room.point.x, bg::kWsgDefendStandYd);

        // Already at the stand: the hold point is the bot's own position, not a step past the flag.
        f.position = f.ownFlagStand;
        bg::WsgObjective const atStand = bg::WsgChooseObjective(f);
        CHECK(atStand.point.x == f.position.x && atStand.point.y == f.position.y);
    }

    // ---- WSG: midfield escorts, chases, helps underfoot, holds the middle ----
    {
        bg::WsgObjectiveFacts f = WsgFacts();
        f.role = bg::WsgRole::Midfielder;
        f.teamCarrierKnown = true;
        f.teamCarrierPoint = { 60.0f, 0.0f, 0.0f };
        bg::WsgObjective const escort = bg::WsgChooseObjective(f);
        CHECK(escort.why == bg::WsgWhy::Escort);
        CHECK(escort.point.x == 60.0f);

        f = WsgFacts();
        f.role = bg::WsgRole::Midfielder;
        f.enemyCarrierKnown = true;
        f.enemyCarrierPoint = { 120.0f, 0.0f, 0.0f };
        bg::WsgObjective const chase = bg::WsgChooseObjective(f);
        CHECK(chase.why == bg::WsgWhy::Chase);
        CHECK(chase.point.x == 120.0f);

        f = WsgFacts();
        f.role = bg::WsgRole::Midfielder;
        f.ownFlag = bg::WsgFlagState::Dropped;
        f.ownDroppedKnown = true;
        f.ownDroppedPoint = { 130.0f, 0.0f, 0.0f };
        bg::WsgObjective const nearby = bg::WsgChooseObjective(f);
        CHECK(nearby.action == bg::WsgAction::Click);
        CHECK(nearby.click == bg::WsgClick::OwnDroppedFlag);

        f.ownDroppedPoint = { 400.0f, 0.0f, 0.0f };   // beyond kWsgAssistYd: not a midfielder's walk
        bg::WsgObjective const far = bg::WsgChooseObjective(f);
        CHECK(far.why == bg::WsgWhy::Midfield);

        f = WsgFacts();
        f.role = bg::WsgRole::Midfielder;
        bg::WsgObjective const mid = bg::WsgChooseObjective(f);
        CHECK(mid.why == bg::WsgWhy::Midfield);
        CHECK_NEAR(mid.point.x, 250.0f);
    }

    // ---- AB: the role split ----
    {
        CHECK(bg::AbDefends(0));
        CHECK(!bg::AbDefends(1));
        CHECK(!bg::AbDefends(4));
        CHECK(bg::AbDefends(5));
        CHECK(bg::AbDefends(10));
    }

    // ---- AB: decode and world-state scoping ----
    {
        CHECK(bg::AbDecodeNodeWorldState(bg::kAbNodeStateWorldStates[2] + 1, 1).node == 2);
        CHECK(bg::AbDecodeNodeWorldState(bg::kAbNodeStateWorldStates[2] + 1, 1).state == bg::AbNodeState::HordeOccupied);
        CHECK(bg::AbDecodeNodeWorldState(bg::kAbNodeStateWorldStates[2] + 3, 1).state == bg::AbNodeState::HordeContested);
        CHECK(bg::AbDecodeNodeWorldState(1, 1).node == -1);

        std::array<std::int32_t, bg::kAbNodeBannerCount * 4> values{};
        values[1 * 4 + 2] = 1;   // Blacksmith, Alliance contested
        values[3 * 4 + 0] = 1;   // Lumber Mill, Alliance held
        std::array<bg::AbNodeState, bg::kAbNodeBannerCount> const nodes = bg::AbDecodeNodes(values);
        CHECK(nodes[0] == bg::AbNodeState::Neutral);
        CHECK(nodes[1] == bg::AbNodeState::AllianceContested);
        CHECK(nodes[2] == bg::AbNodeState::Neutral);
        CHECK(nodes[3] == bg::AbNodeState::AllianceOccupied);
        CHECK(nodes[4] == bg::AbNodeState::Neutral);

        CHECK(bg::AbFirstUnscopedNodeWorldState([](std::int32_t) { return true; }) == 0);
        CHECK(bg::AbFirstUnscopedNodeWorldState([](std::int32_t id) {
            return id != bg::kAbNodeStateWorldStates[4] + 3;
        }) == bg::kAbNodeStateWorldStates[4] + 3);
    }

    // ---- AB: bound, before the start, both attack orders, both sides ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.bound = true;
        CHECK(bg::AbChooseObjective(f).action == bg::AbAction::None);

        f = AbFacts(bg::BgSide::Alliance, true);
        f.inProgress = false;
        bg::AbObjective const start = bg::AbChooseObjective(f);
        CHECK(start.action == bg::AbAction::Hold);
        CHECK(start.why == bg::AbWhy::Start);
        CHECK(start.point.x == -600.0f);

        f = AbFacts(bg::BgSide::Alliance, true);
        bg::AbObjective const allianceFirst = bg::AbChooseObjective(f);
        CHECK(allianceFirst.action == bg::AbAction::Click);
        CHECK(allianceFirst.why == bg::AbWhy::Assault);
        CHECK(allianceFirst.node == 0);

        f = AbFacts(bg::BgSide::Horde, true);
        bg::AbObjective const hordeFirst = bg::AbChooseObjective(f);
        CHECK(hordeFirst.action == bg::AbAction::Click);
        CHECK(hordeFirst.node == 2);
    }

    // ---- AB: a flipped node moves the attack on, both sides ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::AllianceOccupied;              // Stables ours
        f.nodes[1] = bg::AbNodeState::HordeOccupied;                 // Blacksmith theirs
        bg::AbObjective const blacksmith = bg::AbChooseObjective(f);
        CHECK(blacksmith.node == 1);

        f.nodes[1] = bg::AbNodeState::AllianceOccupied;              // Blacksmith flipped
        bg::AbObjective const lumberMill = bg::AbChooseObjective(f);
        CHECK(lumberMill.node == 3);

        f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;                 // Farm ours
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;              // Blacksmith theirs
        bg::AbObjective const hordeNext = bg::AbChooseObjective(f);
        CHECK(hordeNext.node == 1);

        f.nodes[1] = bg::AbNodeState::HordeOccupied;                 // Blacksmith flipped
        bg::AbObjective const hordeGold = bg::AbChooseObjective(f);
        CHECK(hordeGold.node == 4);
    }

    // ---- AB: the assault hold, a blocked node, and the garrison ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::AllianceContested;
        f.nodePoints[0] = { -500.0f, 0.0f, 0.0f };
        f.position = { -520.0f, 0.0f, 0.0f };
        bg::AbObjective const hold = bg::AbChooseObjective(f);
        CHECK(hold.action == bg::AbAction::Hold);
        CHECK(hold.why == bg::AbWhy::AssaultHold);
        CHECK(hold.node == 0);
        CHECK_NEAR(hold.point.x, -500.0f - bg::kAbHoldYd);

        f.holdExpired[0] = true;
        CHECK(bg::AbChooseObjective(f).node != 0);

        f = AbFacts(bg::BgSide::Alliance, true);
        f.clickBlocked[0] = true;
        CHECK(bg::AbChooseObjective(f).node == 1);

        f = AbFacts(bg::BgSide::Alliance, true);
        for (std::int32_t node = 0; node < std::int32_t(bg::kAbNodeBannerCount); ++node)
            f.nodes[std::size_t(node)] = bg::AbNodeState::AllianceOccupied;
        bg::AbObjective const garrison = bg::AbChooseObjective(f);
        CHECK(garrison.action == bg::AbAction::Hold);
        CHECK(garrison.why == bg::AbWhy::Garrison);
        CHECK(garrison.node == 0);
    }

    // ---- AB: defence answers the nearest enemy-assaulted node, then garrisons, then takes home ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, false);
        f.nodes[3] = bg::AbNodeState::HordeContested;   // Lumber Mill assaulted
        f.nodes[4] = bg::AbNodeState::HordeContested;   // Gold Mine assaulted
        bg::AbObjective const defend = bg::AbChooseObjective(f);
        CHECK(defend.action == bg::AbAction::Click);
        CHECK(defend.why == bg::AbWhy::Defend);
        CHECK(defend.node == 3);                        // nearer the bot at -500 than node 4

        f.clickBlocked[3] = true;
        CHECK(bg::AbChooseObjective(f).node == 4);

        f = AbFacts(bg::BgSide::Alliance, false);
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;
        f.nodePoints[1] = { -500.0f, 0.0f, 0.0f };
        bg::AbObjective const hold = bg::AbChooseObjective(f);
        CHECK(hold.action == bg::AbAction::Hold);
        CHECK(hold.why == bg::AbWhy::Garrison);
        CHECK(hold.node == 1);

        f = AbFacts(bg::BgSide::Alliance, false);
        bg::AbObjective const home = bg::AbChooseObjective(f);
        CHECK(home.action == bg::AbAction::Click);
        CHECK(home.node == 0);                          // Stables: the Alliance home node

        // The home node is already ours contested (the defender just claimed it): hold it, never click our own contested banner.
        f = AbFacts(bg::BgSide::Alliance, false);
        f.nodes[0] = bg::AbNodeState::AllianceContested;
        bg::AbObjective const homeContested = bg::AbChooseObjective(f);
        CHECK(homeContested.action == bg::AbAction::Hold);
        CHECK(homeContested.why == bg::AbWhy::AssaultHold);
        CHECK(homeContested.node == 0);
        CHECK_NEAR(homeContested.point.x, -bg::kAbHoldYd);

        f = AbFacts(bg::BgSide::Horde, false);
        bg::AbObjective const hordeHome = bg::AbChooseObjective(f);
        CHECK(hordeHome.node == 2);                     // Farm: the Horde home node
    }

    // ---- AB: bounded click retries confirm on a state change and expire on the cooldown ----
    {
        std::array<bg::AbNodeState, bg::kAbNodeBannerCount> nodes{};
        bg::AbObjectiveFacts facts = AbFacts(bg::BgSide::Alliance, true);
        bg::AbClickState click;
        bg::AbPrepareClickFacts(click, nodes, 1000, facts);
        CHECK(!facts.clickBlocked[0]);

        for (std::uint8_t attempt = 0; attempt < bg::kAbMaxClickAttempts; ++attempt)
            bg::AbRecordClickAttempt(click, 0, nodes, true, false, 1000);
        CHECK(click.blocked[0]);

        bg::AbPrepareClickFacts(click, nodes, 1000, facts);
        CHECK(facts.clickBlocked[0]);

        nodes[0] = bg::AbNodeState::AllianceContested;
        bg::AbPrepareClickFacts(click, nodes, 1000, facts);
        CHECK(!facts.clickBlocked[0]);

        click.blocked[0] = true;
        click.blockedState[0] = bg::AbNodeState::Neutral;
        click.blockedAtMs[0] = 1000;
        bg::AbPrepareClickFacts(click, nodes, 1000 + bg::kAbClickBlockMs, facts);
        CHECK(!facts.clickBlocked[0]);
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
