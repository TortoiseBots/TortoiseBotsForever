// Standalone test of BG3's Warsong Gulch objective rules (ai/playerbot/policy/bg/WsgObjectivePolicy.h) and BG4's Arathi Basin
// objective rules (ai/playerbot/policy/bg/AbObjectivePolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_bg_wsg_ab_objective_policy.cpp -o /tmp/test_bg_wsg_ab_objective_policy && /tmp/test_bg_wsg_ab_objective_policy
//
// Cases: the WSG roster split (one bot still carries, ten split four/three/three), both sides' carrier, defender and midfielder
// steps, a carried, a dropped and a returned flag, and the AB role split, both attack orders, both sides' defence, a flipped node,
// the assault hold window, the answer under a node's alternating contested column (attacker and defender), the re-target off a
// captured node, the kept roles, the guarded nodes and the two call responders, the attackers standing on a node the enemy
// clicks, the capture edge's sampling slack, and the bounded click retries.
#include "ai/playerbot/policy/bg/AbObjectivePolicy.h"
#include "ai/playerbot/policy/bg/BgObjectiveMove.h"
#include "ai/playerbot/policy/bg/WsgObjectivePolicy.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <map>
#include <vector>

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
        bg::WsgRoleCounts const two = bg::WsgRoleSplit(2);
        CHECK(two.carriers == 1 && two.defenders == 1);

        bg::WsgRoleCounts const three = bg::WsgRoleSplit(3);
        CHECK(three.carriers == 1 && three.defenders == 1);

        bg::WsgRoleCounts const ten = bg::WsgRoleSplit(10);
        CHECK(ten.carriers == 4 && ten.defenders == 3);
    }

    // ---- WSG: the roles are sticky for a bot's stay ----
    {
        std::vector<std::uint64_t> ten;
        for (std::uint64_t guid = 1; guid <= 10; ++guid)
            ten.push_back(guid);
        std::vector<bg::WsgRoleSlot> const first = bg::WsgStickyRoles(ten, {});
        CHECK(first.size() == 10);
        for (std::size_t i = 0; i < first.size(); ++i)
        {
            bg::WsgRole const expected = i < 4 ? bg::WsgRole::Carrier
                : i < 7 ? bg::WsgRole::Defender : bg::WsgRole::Midfielder;
            CHECK(first[i].guid == ten[i]);
            CHECK(first[i].role == expected);
        }

        // A carrier dies: it is still in the match, so no other bot's role moves; it keeps its role after the resurrection.
        std::vector<bg::WsgRoleSlot> const afterDeath = bg::WsgStickyRoles(ten, first);
        CHECK(afterDeath.size() == first.size());
        for (std::size_t i = 0; i < first.size(); ++i)
            CHECK(afterDeath[i].role == first[i].role);
        CHECK(bg::WsgRoleInRoster(afterDeath, 1) == bg::WsgRole::Carrier);

        // A bot entering gets a role; the bots already in the match keep theirs.
        std::vector<std::uint64_t> eleven = ten;
        eleven.push_back(11);
        std::vector<bg::WsgRoleSlot> const joined = bg::WsgStickyRoles(eleven, first);
        CHECK(joined.size() == 11);
        for (std::size_t i = 0; i < ten.size(); ++i)
            CHECK(joined[i].role == first[i].role);

        // A carrier leaves: a role is empty because its holder left, so a teammate is promoted; every other role stands.
        std::vector<std::uint64_t> const nine(ten.begin() + 1, ten.end());
        std::vector<bg::WsgRoleSlot> const left = bg::WsgStickyRoles(nine, first);
        CHECK(left.size() == 9);
        CHECK(bg::WsgRoleInRoster(left, 1) == bg::WsgRole::Midfielder);   // the leaver is gone
        CHECK(bg::WsgRoleInRoster(left, 2) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleInRoster(left, 3) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleInRoster(left, 4) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleInRoster(left, 8) == bg::WsgRole::Carrier);      // a surplus midfielder takes the empty slot
        CHECK(bg::WsgRoleInRoster(left, 5) == bg::WsgRole::Defender);
        CHECK(bg::WsgRoleInRoster(left, 6) == bg::WsgRole::Defender);
        CHECK(bg::WsgRoleInRoster(left, 7) == bg::WsgRole::Defender);
        CHECK(bg::WsgRoleInRoster(left, 9) == bg::WsgRole::Midfielder);
        CHECK(bg::WsgRoleInRoster(left, 10) == bg::WsgRole::Midfielder);

        // A three-bot team loses its carrier: a teammate carries, so the role is never vacant.
        std::vector<bg::WsgRoleSlot> const threeRoles = bg::WsgStickyRoles({ 1, 2, 3 }, {});
        std::vector<bg::WsgRoleSlot> const twoLeft = bg::WsgStickyRoles({ 2, 3 }, threeRoles);
        CHECK(bg::WsgRoleInRoster(twoLeft, 2) == bg::WsgRole::Defender);
        CHECK(bg::WsgRoleInRoster(twoLeft, 3) == bg::WsgRole::Carrier);

        // Five bots lose their only midfielder: the four-bot split has one, so a defender over its quota fills it; every other
        // role stands.
        std::vector<bg::WsgRoleSlot> const five = bg::WsgStickyRoles({ 1, 2, 3, 4, 5 }, {});
        std::vector<bg::WsgRoleSlot> const four = bg::WsgStickyRoles({ 1, 2, 3, 4 }, five);
        CHECK(bg::WsgRoleInRoster(four, 1) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleInRoster(four, 2) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleInRoster(four, 3) == bg::WsgRole::Midfielder);   // the longest-held surplus defender
        CHECK(bg::WsgRoleInRoster(four, 4) == bg::WsgRole::Defender);

        // A surplus move never takes the bot carrying the flag: the next-longest holder of the over-quota role goes instead.
        std::vector<std::uint64_t> const eight = { 1, 2, 3, 4, 6, 7, 9, 10 };
        std::vector<bg::WsgRoleSlot> const shrunk = bg::WsgStickyRoles(eight, first, 1);
        CHECK(bg::WsgRoleInRoster(shrunk, 1) == bg::WsgRole::Carrier);     // the flag carrier keeps its role
        CHECK(bg::WsgRoleInRoster(shrunk, 2) == bg::WsgRole::Midfielder);  // a surplus carrier fills the midfield
        CHECK(bg::WsgRoleInRoster(shrunk, 3) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleInRoster(shrunk, 4) == bg::WsgRole::Carrier);
        CHECK(bg::WsgRoleInRoster(shrunk, 6) == bg::WsgRole::Defender);
        CHECK(bg::WsgRoleInRoster(shrunk, 7) == bg::WsgRole::Defender);
        CHECK(bg::WsgRoleInRoster(shrunk, 9) == bg::WsgRole::Midfielder);
        CHECK(bg::WsgRoleInRoster(shrunk, 10) == bg::WsgRole::Midfielder);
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

        // The enemy's flag on the ground underfoot is taken by any nearby bot, not only by the carrier role: with the carrier
        // dead the flag still gets picked up.
        f = WsgFacts();
        f.role = bg::WsgRole::Midfielder;
        f.enemyFlag = bg::WsgFlagState::Dropped;
        f.enemyDroppedKnown = true;
        f.enemyDroppedPoint = { 130.0f, 0.0f, 0.0f };
        bg::WsgObjective const enemyNearby = bg::WsgChooseObjective(f);
        CHECK(enemyNearby.action == bg::WsgAction::Click);
        CHECK(enemyNearby.click == bg::WsgClick::EnemyDroppedFlag);
        CHECK(enemyNearby.why == bg::WsgWhy::EnemyDropped);
        CHECK(enemyNearby.point.x == 130.0f);

        f.enemyDroppedPoint = { 400.0f, 0.0f, 0.0f };   // beyond kWsgAssistYd: midfield play stays
        bg::WsgObjective const enemyFar = bg::WsgChooseObjective(f);
        CHECK(enemyFar.why == bg::WsgWhy::Midfield);

        f = WsgFacts();
        f.role = bg::WsgRole::Midfielder;
        bg::WsgObjective const mid = bg::WsgChooseObjective(f);
        CHECK(mid.why == bg::WsgWhy::Midfield);
        CHECK_NEAR(mid.point.x, 250.0f);
    }

    // ---- AB: the role split ranks each team's bots by guid: max(1, n/5) defend ----
    {
        // The bg5 match: `guid % 5` gave the Alliance three defenders of seven and the Horde one. Seven guids with three of
        // them divisible by five, and seven with none, both give exactly one defender now.
        std::vector<std::vector<std::uint64_t>> const teams = {
            { 3, 5, 10, 15, 21, 22, 23 },
            { 1, 2, 4, 6, 7, 8, 9 },
        };
        for (std::vector<std::uint64_t> const& roster : teams)
        {
            std::uint32_t defenders = 0;
            std::vector<std::uint32_t> ranks;
            for (std::uint64_t guid : roster)
            {
                bg::AbRoleSlot const slot = bg::AbRoleInRoster(roster, guid);
                if (slot.defender)
                    ++defenders;
                else
                    ranks.push_back(slot.attackerRank);
            }
            CHECK(defenders == 1);
            CHECK(ranks.size() == 6);
            for (std::size_t rank = 0; rank < ranks.size(); ++rank)
                CHECK(ranks[rank] == rank);                      // the attackers' ranks follow the guid order, 0 first
        }
        CHECK(bg::AbDefenderCount(0) == 0);
        CHECK(bg::AbDefenderCount(1) == 1);
        CHECK(bg::AbDefenderCount(9) == 1);
        CHECK(bg::AbDefenderCount(10) == 2);
        CHECK(bg::AbDefenderCount(15) == 3);
        CHECK(!bg::AbRoleInRoster({ 4, 9 }, 7).defender);      // a bot the roster does not list attacks
    }

    // ---- AB: roles are kept for a bot's stay: a joiner with a lower guid moves nobody ----
    {
        // r11 L2: the rank split re-ranked the whole side on every join, so a lower guid joining took a defender's slot and
        // shifted every attacker's rank. Ten bots (guids 10-100, two defenders), then guid 1 joins mid-match.
        std::vector<std::uint64_t> roster = { 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
        std::vector<bg::AbRoleEntry> roles = bg::AbStickyRoles(roster, {});
        std::vector<bg::AbRoleSlot> before;
        for (std::uint64_t guid : roster)
            before.push_back(bg::AbRoleOf(roles, guid));
        CHECK(before[0].defender && before[1].defender && !before[2].defender);
        roster.insert(roster.begin(), 1);
        roles = bg::AbStickyRoles(roster, roles);
        for (std::size_t i = 1; i < roster.size(); ++i)
        {
            bg::AbRoleSlot const now = bg::AbRoleOf(roles, roster[i]);
            CHECK(now.defender == before[i - 1].defender);
            CHECK(now.attackerRank == before[i - 1].attackerRank);
        }
        CHECK(!bg::AbRoleOf(roles, 1).defender);                  // two defenders already: the joiner attacks, ranked last
        CHECK(bg::AbRoleOf(roles, 1).attackerRank == 8);

        // A defender leaves: its slot is free and no one else moves; the next joiner fills it.
        roster.erase(std::find(roster.begin(), roster.end(), 10));
        roles = bg::AbStickyRoles(roster, roles);
        CHECK(!bg::AbRoleOf(roles, 1).defender);
        CHECK(bg::AbRoleOf(roles, 20).defender);
        roster.push_back(110);
        roles = bg::AbStickyRoles(roster, roles);
        CHECK(bg::AbRoleOf(roles, 110).defender);
        CHECK(!bg::AbRoleOf(roles, 30).defender);

        // Death does not move a role: the roster keeps the dead, so the same roster keeps every slot.
        std::vector<bg::AbRoleEntry> const again = bg::AbStickyRoles(roster, roles);
        for (std::uint64_t guid : roster)
            CHECK(bg::AbRoleOf(again, guid).defender == bg::AbRoleOf(roles, guid).defender);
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

    // ---- AB: an attacker's objective at a node both teams contest does not flip every second ----
    {
        // The live round 9 report: Horde attackers on Blacksmith changed assault <-> assault-hold 174-208 times a match, a
        // second apart, while the core's column under them alternated between the two contested states.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;                 // Farm taken: the order stands on Blacksmith
        bg::AbMemory memory;
        std::uint32_t changes = 0;
        bg::AbWhy previous = bg::AbWhy::None;
        for (std::uint32_t tick = 0; tick < 60; ++tick)
        {
            f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested;
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, tick * 1000);
            CHECK(step.node == 1);
            if (tick > 0 && step.why != previous)
                ++changes;
            if (f.nodes[1] == bg::AbNodeState::HordeContested)
                CHECK(step.action == bg::AbAction::Hold);           // never click our own contested banner
            previous = step.why;
        }
        CHECK(changes <= 1);

        // A strict 1:1 alternation: the answer stays a click (its objective assault); an own-contested tick stands by for that
        // tick only.
        f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[1] = bg::AbNodeState::AllianceContested;
        bg::AbMemory held;
        CHECK(bg::AbChooseObjective(f, held, 0).why == bg::AbWhy::Assault);
        previous = bg::AbWhy::Assault;
        changes = 0;
        for (std::uint32_t tick = 1; tick < 60; ++tick)
        {
            f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::AllianceContested : bg::AbNodeState::HordeContested;
            bg::AbObjective const step = bg::AbChooseObjective(f, held, tick * 1000);
            if (step.why != previous)
                ++changes;
            if (f.nodes[1] == bg::AbNodeState::HordeContested)
                CHECK(step.action == bg::AbAction::Hold);
            previous = step.why;
        }
        CHECK(changes <= 1);
    }

    // ---- AB: the live ping-pong shape (five enemy ticks, one ours) does not move the attacker's step either ----
    {
        // The live report was runs of four to nine enemy seconds broken by a one-second ours tick, not a strict alternation:
        // re-deciding every tick changed the objective twice around each ours tick (about 20 changes a minute). The held
        // answer does not change at all.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;                 // Farm taken: the order stands on Blacksmith
        bg::AbMemory memory;
        std::uint32_t changes = 0;
        bg::AbWhy previous = bg::AbWhy::None;
        for (std::uint32_t tick = 0; tick < 60; ++tick)
        {
            f.nodes[1] = tick % 6 == 5 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested;
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, tick * 1000);
            CHECK(step.node == 1);
            if (tick > 0 && step.why != previous)
                ++changes;
            if (f.nodes[1] == bg::AbNodeState::HordeContested)
                CHECK(step.action == bg::AbAction::Hold);
            previous = step.why;
        }
        CHECK(changes == 0);
    }

    // ---- AB: an attacker gives up a node both teams keep contesting, whichever column is live ----
    {
        // The bg5 ping-pong (five enemy-contested seconds, one ours-contested second) for two minutes, with the node's contest
        // clock fed the way the host feeds it (NodesOf: AbNextContestedSinceMs; TickAbTactics: AbContestGivenUp). The old clock
        // restarted on every column change and only counted ours-contested, and the order's enemy-contested branch had no limit:
        // Fandango stayed on Blacksmith 25 minutes.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;                 // Farm taken: Blacksmith is the order's first node
        bg::AbMemory memory;
        bg::AbNodeTrack track;
        std::uint32_t movedAtMs = 0;
        bool leftOnOursTick = false;
        bool leftOnEnemyTick = false;
        for (std::uint32_t tick = 1; tick <= 130; ++tick)
        {
            std::uint32_t const now = tick * 1000;
            f.nodes[1] = tick % 6 == 0 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested;
            track = bg::AbNextNodeTrack(track, f.nodes[1], now);
            f.holdExpired[1] = bg::AbContestGivenUp(track.contestedSinceMs, now);
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, now);
            CHECK(track.contestedSinceMs == 1000);                  // the clock never restarts under the flicker
            CHECK(step.node == (now - 1000 < bg::kAbContestGiveUpMs ? 1 : 4));   // Gold Mine: the next node of the order
            if (step.node != 1 && movedAtMs == 0)
                movedAtMs = now;
            if (step.node != 1 && f.nodes[1] == bg::AbNodeState::HordeContested)
                leftOnOursTick = true;
            if (step.node != 1 && f.nodes[1] == bg::AbNodeState::AllianceContested)
                leftOnEnemyTick = true;
        }
        CHECK(movedAtMs == 1000 + bg::kAbContestGiveUpMs);          // 90 s after the fight started
        CHECK(leftOnOursTick);
        CHECK(leftOnEnemyTick);
    }

    // ---- AB: a node that stays settled for kAbDefendHoldMs restarts its contest clock ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        bg::AbMemory memory;
        bg::AbNodeTrack track;
        for (std::uint32_t tick = 1; tick <= 200; ++tick)
        {
            std::uint32_t const now = tick * 1000;
            if (tick >= 80 && tick <= 91)
                f.nodes[1] = bg::AbNodeState::AllianceOccupied;      // the Alliance takes it for 12 s: the fight settled
            else
                f.nodes[1] = tick % 6 == 0 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested;
            track = bg::AbNextNodeTrack(track, f.nodes[1], now);
            f.holdExpired[1] = bg::AbContestGivenUp(track.contestedSinceMs, now);
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, now);
            if (tick >= 80 && tick <= 91)
                CHECK(track.contestedSinceMs == 0);                 // r14 M1: the Alliance's capture clears the clock at once
            // Ticks 1-79 count from 1 s, ticks 92 on from 92 s: the order stays on Blacksmith until 182 s, then walks on.
            CHECK(step.node == (tick < 92 + bg::kAbContestGiveUpMs / 1000 ? 1 : 4));
        }
    }

    // ---- AB: a node captured during the ping-pong still moves the order on at once; a given-up node settling takes it back ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        bg::AbMemory memory;
        bg::AbNodeTrack track;
        auto tickAt = [&](std::uint32_t now, bg::AbNodeState state) {
            f.nodes[1] = state;
            track = bg::AbNextNodeTrack(track, state, now);
            f.holdExpired[1] = bg::AbContestGivenUp(track.contestedSinceMs, now);
            return bg::AbChooseObjective(f, memory, now);
        };
        for (std::uint32_t tick = 1; tick <= 40; ++tick)
            CHECK(tickAt(tick * 1000, tick % 6 == 0 ? bg::AbNodeState::HordeContested
                                                    : bg::AbNodeState::AllianceContested).node == 1);
        CHECK(tickAt(41000, bg::AbNodeState::HordeOccupied).node == 4);   // captured: the next node on the same tick
        CHECK(track.owner == bg::AbNodeState::HordeOccupied);
        CHECK(track.contestedSinceMs == 0);                       // r14 M1: a capture (the owner changes) clears the clock at once

        // Contested again and given up; then the Alliance takes it: the clock clears, but the attacker keeps the node it is
        // committed to (Gold Mine) until that one is ours, and only then takes Blacksmith back.
        for (std::uint32_t tick = 42; tick <= 139; ++tick)
            tickAt(tick * 1000, tick % 6 == 0 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested);
        CHECK(f.holdExpired[1]);
        CHECK(tickAt(140000, bg::AbNodeState::AllianceContested).node == 4);
        CHECK(tickAt(141000, bg::AbNodeState::AllianceOccupied).node == 4);
        CHECK(track.contestedSinceMs == 0);                       // the Alliance's capture cleared the clock (r14 M1)
        f.nodes[4] = bg::AbNodeState::HordeOccupied;
        CHECK(tickAt(142000, bg::AbNodeState::AllianceOccupied).node == 1);   // Gold Mine is ours: Blacksmith is open again
    }

    // ---- AB: the contest clock runs across column changes and clears only when the node settles ----
    {
        using bg::AbNodeState;
        auto at = [](bg::AbNodeTrack track, AbNodeState state, std::uint32_t now) {
            return bg::AbNextNodeTrack(track, state, now);
        };
        bg::AbNodeTrack track = at({}, AbNodeState::HordeOccupied, 1000);   // the Horde owns it
        CHECK(track.owner == AbNodeState::HordeOccupied);
        track = at(track, AbNodeState::AllianceContested, 5000);
        CHECK(track.contestedSinceMs == 5000);
        track = at(track, AbNodeState::HordeContested, 6000);
        CHECK(track.contestedSinceMs == 5000);
        track = at(track, AbNodeState::AllianceContested, 61000);    // the Horde column stood 55 s: no capture in between
        CHECK(track.contestedSinceMs == 5000);
        track = at(track, AbNodeState::HordeOccupied, 62000);
        CHECK(track.contestedSinceMs == 5000);                       // a held second keeps the clock (r13 M1)
        CHECK(track.owner == AbNodeState::HordeOccupied);
        track = at(track, AbNodeState::Neutral, 63000);
        CHECK(track.contestedSinceMs == 5000);
        CHECK(track.owner == AbNodeState::Neutral);
        track = at(track, AbNodeState::Neutral, 70999);              // 9.999 s after the last contested sample (61 s)
        CHECK(track.contestedSinceMs == 5000);
        track = at(track, AbNodeState::Neutral, 71000);              // kAbDefendHoldMs settled: cleared
        CHECK(track.contestedSinceMs == 0);
        track = at(track, AbNodeState::HordeContested, 72000);
        CHECK(track.contestedSinceMs == 72000);
        // Contested again inside the hold: the clock goes on instead of restarting, while the owner stays the same team.
        track = at(track, AbNodeState::HordeOccupied, 73000);        // neutral -> Horde: a capture clears the clock (r14 M1)
        CHECK(track.contestedSinceMs == 0);
        track = at(track, AbNodeState::AllianceContested, 75000);
        CHECK(track.contestedSinceMs == 75000);
        track = at(track, AbNodeState::HordeOccupied, 76000);        // the Horde clicks back: same owner, the clock goes on
        CHECK(track.contestedSinceMs == 75000);
        track = at(track, AbNodeState::AllianceContested, 78000);
        CHECK(track.contestedSinceMs == 75000);
    }

    // ---- AB: the answer turns into a click only after the enemy column has been live the whole window ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[1] = bg::AbNodeState::HordeContested;                // contested by us
        bg::AbMemory memory;
        CHECK(bg::AbChooseObjective(f, memory, 0).why == bg::AbWhy::AssaultHold);
        f.nodes[1] = bg::AbNodeState::AllianceContested;             // the enemy column is live
        CHECK(bg::AbChooseObjective(f, memory, 1000).why == bg::AbWhy::AssaultHold);
        CHECK(bg::AbChooseObjective(f, memory, 1000 + bg::kAbContestHoldMs - 1).why == bg::AbWhy::AssaultHold);
        bg::AbObjective const click = bg::AbChooseObjective(f, memory, 1000 + bg::kAbContestHoldMs);
        CHECK(click.why == bg::AbWhy::Assault);
        CHECK(click.action == bg::AbAction::Click);
    }

    // ---- AB: a captured node sends its attackers to the next node of the order ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[1] = bg::AbNodeState::HordeContested;                // Blacksmith assaulted by us
        bg::AbMemory memory;
        CHECK(bg::AbChooseObjective(f, memory, 0).node == 1);
        f.nodes[1] = bg::AbNodeState::HordeOccupied;                 // captured
        for (std::uint32_t tick = 1; tick <= 10; ++tick)
            CHECK(bg::AbChooseObjective(f, memory, tick * 1000).node == 4);   // Lumber Mill: the next of the order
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
        f.wasOurs[3] = true;                            // both were ours before
        f.wasOurs[4] = true;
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

        // A home node the host reported unreachable takes no walk while the cooldown lasts: the defender takes the nearest
        // reachable node instead of re-pathing to the same contested point every retry window.
        f = AbFacts(bg::BgSide::Alliance, false);
        f.nodes[0] = bg::AbNodeState::AllianceContested;
        f.routeBlocked[0] = true;
        bg::AbObjective const fallback = bg::AbChooseObjective(f);
        CHECK(fallback.node == 1);                      // nearest reachable node from the bot at -500
        CHECK(fallback.action == bg::AbAction::Click);
        CHECK(fallback.why == bg::AbWhy::Assault);

        // A reachable contested node is still held rather than clicked.
        f.nodes[1] = bg::AbNodeState::AllianceContested;
        bg::AbObjective const fallbackHold = bg::AbChooseObjective(f);
        CHECK(fallbackHold.node == 1);
        CHECK(fallbackHold.action == bg::AbAction::Hold);
        CHECK(fallbackHold.why == bg::AbWhy::AssaultHold);

        f = AbFacts(bg::BgSide::Horde, false);
        bg::AbObjective const hordeHome = bg::AbChooseObjective(f);
        CHECK(hordeHome.node == 2);                     // Farm: the Horde home node
    }

    // ---- AB: a defender keeps its node while both teams assault it, so the alternating contested column does not move it ----
    {
        // The live round 5 report: the enemy's and the defender's own attackers click the same node, so the core's column
        // names one team, then the other, every second. One pick per tick walked the defender to its home and back.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;     // Farm: home, ours
        f.wasOurs[1] = true;                             // the Blacksmith was ours before the fight
        bg::AbMemory memory;
        std::uint32_t changes = 0;
        bg::AbObjective previous;
        for (std::uint32_t tick = 0; tick <= 10; ++tick)
        {
            f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::AllianceContested : bg::AbNodeState::HordeContested;
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, tick * 1000);
            if (tick > 0)
            {
                if (step.why != previous.why || step.node != previous.node)
                    ++changes;
                float const dx = step.point.x - previous.point.x;
                float const dy = step.point.y - previous.point.y;
                float const dz = step.point.z - previous.point.z;
                CHECK(!bg::BgObjectiveMoved(std::sqrt(dx * dx + dy * dy + dz * dz)));
            }
            previous = step;
        }
        CHECK(changes <= 1);
        CHECK(previous.why == bg::AbWhy::Defend);
        CHECK(previous.node == 1);
        CHECK(previous.point.x == f.nodePoints[1].x);

        // A node the enemy captured ends the choice: the defence is over and the defender garrisons a node it holds.
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;
        bg::AbObjective const captured = bg::AbChooseObjective(f, memory, 11000);
        CHECK(captured.why == bg::AbWhy::Garrison);
        CHECK(captured.node == 2);
    }

    // ---- AB: a defender's held answer drops the fallback node from an earlier tick ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, false);
        f.nodes[0] = bg::AbNodeState::AllianceOccupied;   // Stables: home, ours
        bg::AbMemory garrison;
        garrison.defence.why = bg::AbWhy::Garrison;
        garrison.defence.node = 0;
        garrison.fallbackNode = 1;                        // an earlier fallback pick while home was unreachable
        CHECK(bg::AbChooseObjective(f, garrison, 1000).why == bg::AbWhy::Garrison);
        CHECK(garrison.fallbackNode == -1);

        f.nodes[3] = bg::AbNodeState::HordeContested;     // Lumber Mill assaulted
        bg::AbMemory defence;
        defence.defence.why = bg::AbWhy::Defend;
        defence.defence.node = 3;
        defence.defence.lastEnemyMs = 0;
        defence.fallbackNode = 4;
        CHECK(bg::AbChooseObjective(f, defence, 1000).why == bg::AbWhy::Defend);
        CHECK(defence.fallbackNode == -1);
    }

    // ---- AB: a garrisoned node answers an attack on itself at once, and keeps its garrison through anything else ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        bg::AbMemory memory;
        CHECK(bg::AbChooseObjective(f, memory, 0).why == bg::AbWhy::Garrison);

        // Its own node is being taken: the next tick answers it.
        f.nodes[2] = bg::AbNodeState::AllianceContested;
        f.wasOurs[2] = true;
        bg::AbObjective const own = bg::AbChooseObjective(f, memory, 1000);
        CHECK(own.why == bg::AbWhy::Defend);
        CHECK(own.node == 2);

        // A quiet garrison is kept while an attack goes on elsewhere, even on a node of ours: no timer re-picks it.
        f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        bg::AbMemory quiet;
        CHECK(bg::AbChooseObjective(f, quiet, 0).why == bg::AbWhy::Garrison);
        f.nodes[1] = bg::AbNodeState::AllianceContested;
        f.wasOurs[1] = true;
        for (std::uint32_t tick = 1; tick <= 60; ++tick)
        {
            bg::AbObjective const step = bg::AbChooseObjective(f, quiet, tick * 1000);
            CHECK(step.why == bg::AbWhy::Garrison);
            CHECK(step.node == 2);
        }
        CHECK(quiet.post == 2);

        // A defender with no garrison yet answers that node of ours at once.
        bg::AbMemory fresh;
        f.nodes[2] = bg::AbNodeState::Neutral;
        bg::AbObjective const answer = bg::AbChooseObjective(f, fresh, 0);
        CHECK(answer.why == bg::AbWhy::Defend);
        CHECK(answer.node == 1);
    }

    // ---- AB: a defence outlives the enemy's last contest by the dwell, not the whole capture window ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[1] = bg::AbNodeState::AllianceContested;
        f.wasOurs[1] = true;
        f.wasOurs[3] = true;
        bg::AbMemory memory;
        CHECK(bg::AbChooseObjective(f, memory, 0).node == 1);

        // The enemy leaves and our attackers take node 1; meanwhile the enemy assaults node 3.
        f.nodes[1] = bg::AbNodeState::HordeContested;
        f.nodes[3] = bg::AbNodeState::AllianceContested;
        bg::AbObjective const held = bg::AbChooseObjective(f, memory, bg::kAbDefendHoldMs - 1);
        CHECK(held.why == bg::AbWhy::Defend);
        CHECK(held.node == 1);
        bg::AbObjective const newer = bg::AbChooseObjective(f, memory, bg::kAbDefendHoldMs);
        CHECK(newer.why == bg::AbWhy::Defend);
        CHECK(newer.node == 3);

        // A banner six clicks could not change is given up at once, not held for the capture window.
        f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[1] = bg::AbNodeState::AllianceContested;
        f.wasOurs[1] = true;
        bg::AbMemory blocked;
        CHECK(bg::AbChooseObjective(f, blocked, 0).node == 1);
        f.clickBlocked[1] = true;
        bg::AbObjective const elsewhere = bg::AbChooseObjective(f, blocked, 1000);
        CHECK(elsewhere.node != 1);
        CHECK(elsewhere.why == bg::AbWhy::Garrison);
        CHECK(elsewhere.node == 2);
    }

    // ---- AB: the reclaim cycle logs at most one event per dwell, not one per click ----
    {
        // Our defender's click puts a node we held straight back to occupied, the enemy clicks it again: the state alternates
        // OursHeld <-> EnemyContested. With the enemy-recency the answer stays "defend" throughout.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.wasOurs[1] = true;
        bg::AbMemory memory;
        std::uint32_t changes = 0;
        bg::AbObjective previous;
        for (std::uint32_t tick = 0; tick <= 20; ++tick)
        {
            f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::AllianceContested : bg::AbNodeState::HordeOccupied;
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, tick * 1000);
            if (tick > 0 && (step.why != previous.why || step.node != previous.node))
                ++changes;
            previous = step;
        }
        CHECK(changes <= 2);                            // one event per 10 s at most
        CHECK(previous.why == bg::AbWhy::Defend);
        CHECK(previous.node == 1);
    }

    // ---- AB: an attacker keeps its click/wait answer while both teams contest its node ----
    {
        // The live round 7 report: node 1 is assaulted by both teams, so its column names our side, then theirs, every
        // second. A fresh pick each tick clicked, then stood, then clicked again, and the step's point moved with it.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.position = { -520.0f, 0.0f, 0.0f };
        f.nodePoints[0] = { -500.0f, 0.0f, 0.0f };
        f.nodes[0] = bg::AbNodeState::AllianceContested;      // our column first: the answer starts as wait
        bg::AbMemory memory;
        std::uint32_t changes = 0;
        bg::AbObjective previous;
        for (std::uint32_t tick = 0; tick <= 12; ++tick)
        {
            f.nodes[0] = tick % 2 == 0 ? bg::AbNodeState::AllianceContested : bg::AbNodeState::HordeContested;
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, tick * 1000);
            CHECK(step.node == 0);
            if (tick > 0)
            {
                if (step.why != previous.why || step.node != previous.node)
                    ++changes;
                float const dx = step.point.x - previous.point.x;
                float const dy = step.point.y - previous.point.y;
                float const dz = step.point.z - previous.point.z;
                CHECK(!bg::BgObjectiveMoved(std::sqrt(dx * dx + dy * dy + dz * dz)));
            }
            previous = step;
        }
        CHECK(changes == 0);
        CHECK(previous.why == bg::AbWhy::AssaultHold);

        // Starting on the enemy's column keeps the click answer while the columns alternate (kAbContestHoldMs both ways): the
        // enemy's ticks click, our own column's ticks stand by, and the objective does not move off assault.
        f = AbFacts(bg::BgSide::Alliance, true);
        f.position = { -520.0f, 0.0f, 0.0f };
        f.nodePoints[0] = { -500.0f, 0.0f, 0.0f };
        bg::AbMemory enemyFirst;
        bg::AbClickState click;
        changes = 0;
        std::uint32_t clicks = 0;
        std::uint32_t refused = 0;
        for (std::uint32_t tick = 0; tick <= 12; ++tick)
        {
            f.nodes[0] = tick % 2 == 0 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested;
            bg::AbPrepareClickFacts(click, f.nodes, tick * 1000, f);
            bg::AbObjective const step = bg::AbChooseObjective(f, enemyFirst, tick * 1000);
            bool const send = step.action == bg::AbAction::Click;
            bool const lands = send && !bg::AbOurs(f.nodes[0], f.side);
            if (send)
                ++clicks;
            if (send && !lands)
                ++refused;
            std::int32_t const recordNode = send ? step.node : -1;   // the host records only a click step
            bg::AbRecordClickAttempt(click, recordNode, f.nodes, f.side, true, lands, tick * 1000);
            if (tick > 0 && (step.why != previous.why || step.node != previous.node))
                ++changes;
            previous = step;
        }
        CHECK(clicks == 7);                    // each tick the enemy's column is the live one
        CHECK(refused == 0);                   // no click is sent while our own column is live
        CHECK(!click.blocked[0]);
        CHECK(changes == 0);                   // the click answer holds through the flicker
        CHECK(previous.why == bg::AbWhy::Assault);
    }

    // ---- AB: a skipped node does not reset the chosen node's click/wait answer ----
    {
        // The order passes a blocked node to reach the chosen one. The skipped node must not take the contest memory over:
        // the chosen node keeps its hold window instead of clicking on the first enemy tick after ours.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::HordeContested;          // blocked below, so passed
        f.clickBlocked[0] = true;
        f.nodes[1] = bg::AbNodeState::AllianceContested;       // chosen: our contest
        bg::AbMemory memory;
        CHECK(bg::AbChooseObjective(f, memory, 0).why == bg::AbWhy::AssaultHold);
        CHECK(memory.contest.node == 1);

        f.nodes[1] = bg::AbNodeState::HordeContested;          // the enemy's column turns live
        CHECK(bg::AbChooseObjective(f, memory, 1000).why == bg::AbWhy::AssaultHold);
        CHECK(bg::AbChooseObjective(f, memory, bg::kAbContestHoldMs - 1).why == bg::AbWhy::AssaultHold);
        CHECK(bg::AbChooseObjective(f, memory, bg::kAbContestHoldMs + 1000).why == bg::AbWhy::Assault);
    }

    // ---- AB: a defender's click/stand answer is held while its node's column flickers ----
    {
        // The live round 7 report: one defender kept issuing a move every sample. On the node it answers the column names our
        // occupancy, then the enemy's contest, every second; a fresh answer each tick walked it to the live banner and back.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;           // Farm ours
        f.nodes[1] = bg::AbNodeState::AllianceContested;       // the enemy is taking the Blacksmith
        f.wasOurs[1] = true;                                   // ours before
        bg::AbMemory memory;
        bg::AbClickState click;
        std::uint32_t changes = 0;
        std::uint32_t actions = 0;
        std::uint32_t clicks = 0;
        std::uint32_t refused = 0;
        bg::AbObjective previous;
        for (std::uint32_t tick = 0; tick <= 12; ++tick)
        {
            f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::AllianceContested : bg::AbNodeState::HordeOccupied;
            bg::AbPrepareClickFacts(click, f.nodes, tick * 1000, f);
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, tick * 1000);
            CHECK(step.why == bg::AbWhy::Defend);
            CHECK(step.node == 1);
            bool const send = step.action == bg::AbAction::Click;
            bool const lands = send && !bg::AbOurs(f.nodes[1], f.side);
            if (send)
                ++clicks;
            if (send && !lands)
                ++refused;
            std::int32_t const recordNode = send ? step.node : -1;   // the host records only a click step
            bg::AbRecordClickAttempt(click, recordNode, f.nodes, f.side, true, lands, tick * 1000);
            if (tick > 0)
            {
                if (step.action != previous.action)
                    ++actions;
                if (step.why != previous.why || step.node != previous.node)
                    ++changes;
            }
            previous = step;
        }
        CHECK(changes == 0);
        CHECK(actions == 1);                   // the enemy's live column is clicked once, then ours waits
        CHECK(clicks == 1);
        CHECK(refused == 0);
        CHECK(!click.blocked[1]);

        // The two contested columns flickering are held the same way.
        f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[1] = bg::AbNodeState::AllianceContested;
        f.wasOurs[1] = true;
        bg::AbMemory contested;
        bg::AbClickState contestedClick;
        actions = 0;
        changes = 0;
        clicks = 0;
        refused = 0;
        for (std::uint32_t tick = 0; tick <= 12; ++tick)
        {
            f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::AllianceContested : bg::AbNodeState::HordeContested;
            bg::AbPrepareClickFacts(contestedClick, f.nodes, tick * 1000, f);
            bg::AbObjective const step = bg::AbChooseObjective(f, contested, tick * 1000);
            CHECK(step.why == bg::AbWhy::Defend);
            CHECK(step.node == 1);
            bool const send = step.action == bg::AbAction::Click;
            bool const lands = send && !bg::AbOurs(f.nodes[1], f.side);
            if (send)
                ++clicks;
            if (send && !lands)
                ++refused;
            std::int32_t const recordNode = send ? step.node : -1;   // the host records only a click step
            bg::AbRecordClickAttempt(contestedClick, recordNode, f.nodes, f.side, true, lands, tick * 1000);
            if (tick > 0)
            {
                if (step.action != previous.action)
                    ++actions;
                if (step.why != previous.why || step.node != previous.node)
                    ++changes;
            }
            previous = step;
        }
        CHECK(changes == 0);
        CHECK(actions == 12);                  // the enemy's live ticks click, our own ticks stand by; the answer is held
        CHECK(clicks == 7);
        CHECK(refused == 0);
        CHECK(!contestedClick.blocked[1]);
    }

    // ---- AB: a captured node still moves the order on at once ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodePoints[0] = { -500.0f, 0.0f, 0.0f };
        f.nodes[0] = bg::AbNodeState::AllianceContested;
        bg::AbMemory memory;
        CHECK(bg::AbChooseObjective(f, memory, 0).why == bg::AbWhy::AssaultHold);

        f.nodes[0] = bg::AbNodeState::AllianceOccupied;      // captured while the hold is up
        for (std::int32_t node = 1; node < std::int32_t(bg::kAbNodeBannerCount); ++node)
            f.nodes[std::size_t(node)] = bg::AbNodeState::AllianceOccupied;
        bg::AbObjective const garrison = bg::AbChooseObjective(f, memory, 1000);
        CHECK(garrison.why == bg::AbWhy::Garrison);
        CHECK(memory.contest.node == -1);                    // the captured node's answer is done

        // The enemy takes that node again later: the fresh contest clicks at once instead of inheriting the old hold.
        f.nodes[0] = bg::AbNodeState::HordeContested;
        bg::AbObjective const fresh = bg::AbChooseObjective(f, memory, 2000);
        CHECK(fresh.node == 0);
        CHECK(fresh.why == bg::AbWhy::Assault);

        // A node the enemy takes is a clean click target at once too.
        f = AbFacts(bg::BgSide::Alliance, true);
        f.nodePoints[0] = { -500.0f, 0.0f, 0.0f };
        f.nodes[0] = bg::AbNodeState::AllianceContested;
        bg::AbMemory retaken;
        CHECK(bg::AbChooseObjective(f, retaken, 0).why == bg::AbWhy::AssaultHold);
        f.nodes[0] = bg::AbNodeState::HordeOccupied;
        CHECK(bg::AbChooseObjective(f, retaken, 1000).why == bg::AbWhy::Assault);
    }

    // ---- AB: the defender's fallback to its home node keeps one answer while the node's column flickers ----
    {
        // The live round 7 report: a defender with nothing to save and nothing held took its home node, whose column flipped
        // between our contest and neutral every second. The answer must settle once, not switch (and with it the step's point)
        // each tick.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeContested;
        bg::AbMemory memory;
        std::uint32_t changes = 0;
        bg::AbObjective previous;
        for (std::uint32_t tick = 0; tick <= 12; ++tick)
        {
            f.nodes[2] = tick % 2 == 0 ? bg::AbNodeState::HordeContested : bg::AbNodeState::Neutral;
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, tick * 1000);
            CHECK(step.node == 2);
            CHECK(step.why == bg::AbWhy::AssaultHold);
            if (tick > 0)
            {
                if (step.why != previous.why || step.node != previous.node)
                    ++changes;
                float const dx = step.point.x - previous.point.x;
                float const dy = step.point.y - previous.point.y;
                float const dz = step.point.z - previous.point.z;
                CHECK(!bg::BgObjectiveMoved(std::sqrt(dx * dx + dy * dy + dz * dz)));
            }
            previous = step;
        }
        CHECK(changes == 0);

        // Starting on the neutral tick keeps the click answer through the flicker: the neutral ticks click, our own contest's
        // ticks stand by instead of clicking our banner. The word names what the step does that tick (assault while it clicks,
        // assault-hold while it stands by), and the answer never flips to the wait answer under the flicker.
        f = AbFacts(bg::BgSide::Horde, false);
        bg::AbMemory neutralFirst;
        bg::AbClickState neutralClick;
        std::uint32_t refused = 0;
        std::uint32_t clicks = 0;
        for (std::uint32_t tick = 0; tick <= 12; ++tick)
        {
            f.nodes[2] = tick % 2 == 0 ? bg::AbNodeState::Neutral : bg::AbNodeState::HordeContested;
            bg::AbPrepareClickFacts(neutralClick, f.nodes, tick * 1000, f);
            bg::AbObjective const step = bg::AbChooseObjective(f, neutralFirst, tick * 1000);
            CHECK(step.node == 2);
            bool const send = step.action == bg::AbAction::Click;
            bool const lands = send && !bg::AbOurs(f.nodes[2], f.side);
            if (send)
                ++clicks;
            if (send && !lands)
                ++refused;
            std::int32_t const recordNode = send ? step.node : -1;   // the host records only a click step
            bg::AbRecordClickAttempt(neutralClick, recordNode, f.nodes, f.side, true, lands, tick * 1000);
            if (f.nodes[2] == bg::AbNodeState::Neutral)
                CHECK(send);                                         // the held click answer is used when it can be
            else
                CHECK(!send);                                        // our own banner refuses the click
            CHECK(step.why == (send ? bg::AbWhy::Assault : bg::AbWhy::AssaultHold));
            previous = step;
        }
        CHECK(clicks == 7);                    // the neutral ticks click, our own contest's ticks stand by
        CHECK(refused == 0);
        CHECK(!neutralClick.blocked[2]);
        CHECK(previous.why == bg::AbWhy::Assault);
    }

    // ---- AB: a defender standing by under a held click answer shows the hold word, home and fallback ----
    {
        // The r9 LOW: the held click answer on a node that reads ours-contested holds (our banner refuses the click), but the
        // step said assault for up to kAbContestHoldMs. The word follows what the step does.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, false);
        bg::AbMemory home;
        bg::AbObjective step = bg::AbChooseObjective(f, home, 1000);          // home Farm neutral: click
        CHECK(step.node == 2 && step.action == bg::AbAction::Click && step.why == bg::AbWhy::Assault);
        f.nodes[2] = bg::AbNodeState::HordeContested;                         // our click landed
        step = bg::AbChooseObjective(f, home, 2000);
        CHECK(step.node == 2 && step.action == bg::AbAction::Hold && step.why == bg::AbWhy::AssaultHold);

        f = AbFacts(bg::BgSide::Horde, false);
        f.routeBlocked[2] = true;                                             // home refused: the fallback nearest node answers
        bg::AbMemory fallback;
        step = bg::AbChooseObjective(f, fallback, 1000);
        std::int32_t const node = step.node;
        CHECK(node >= 0 && node != 2 && step.action == bg::AbAction::Click && step.why == bg::AbWhy::Assault);
        f.nodes[std::size_t(node)] = bg::AbNodeState::HordeContested;
        step = bg::AbChooseObjective(f, fallback, 2000);
        CHECK(step.node == node && step.action == bg::AbAction::Hold && step.why == bg::AbWhy::AssaultHold);
    }

    // ---- AB: the fallback nearest node is kept until another is clearly nearer ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, false);
        for (std::int32_t node = 0; node < std::int32_t(bg::kAbNodeBannerCount); ++node)
            f.routeBlocked[std::size_t(node)] = true;
        f.routeBlocked[1] = false;                    // the home node (0) stays refused, so the fallback pick answers
        f.routeBlocked[3] = false;
        f.nodePoints[1] = { 0.0f, 0.0f, 0.0f };
        f.nodePoints[3] = { 100.0f, 0.0f, 0.0f };
        bg::AbMemory memory;
        f.position = { 0.0f, 0.0f, 0.0f };
        CHECK(bg::AbChooseObjective(f, memory, 0).node == 1);
        CHECK(memory.fallbackNode == 1);

        // A few yards of walking do not move it: node 3 is only 10 yd nearer here.
        f.position = { 55.0f, 0.0f, 0.0f };
        CHECK(bg::AbChooseObjective(f, memory, 1000).node == 1);
        CHECK(memory.fallbackNode == 1);

        // Clearly nearer (more than kAbNearestSwitchYd) takes over.
        f.position = { 60.0f, 0.0f, 0.0f };
        CHECK(bg::AbChooseObjective(f, memory, 2000).node == 3);
        CHECK(memory.fallbackNode == 3);

        // A current node that stopped answering is resolved, so the other is taken even from further away.
        f.position = { 0.0f, 0.0f, 0.0f };
        f.routeBlocked[3] = true;
        CHECK(bg::AbChooseObjective(f, memory, 3000).node == 1);

        // The fallback pick is forgotten once the home node answers again.
        f.routeBlocked[0] = false;
        bg::AbObjective const home = bg::AbChooseObjective(f, memory, 4000);
        CHECK(home.node == 0);
        CHECK(memory.fallbackNode == -1);
    }

    // ---- AB: a node our own attackers are taking is not a defence while no enemy is there ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, false);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[1] = bg::AbNodeState::HordeContested;   // ours, uncontested by the enemy
        bg::AbMemory memory;
        bg::AbObjective const step = bg::AbChooseObjective(f, memory, 0);
        CHECK(step.why == bg::AbWhy::Garrison);
        CHECK(step.node == 2);

        // The same, with nothing of ours held: it takes the home node back instead of defending our own assault.
        f.nodes[2] = bg::AbNodeState::Neutral;
        bg::AbMemory none;
        bg::AbObjective const home = bg::AbChooseObjective(f, none, 0);
        CHECK(home.why == bg::AbWhy::Assault);
        CHECK(home.node == 2);
    }

    // ---- AB: the attackers spread over the first two open nodes, and the split holds through a 5 min contest ----
    {
        // bg5: every Alliance attacker walked the same order and stood on the Blacksmith together for 14 minutes while the
        // Lumber Mill and the Gold Mine sat free. Four Alliance attackers, all nodes neutral: two on Stables, two on the
        // Blacksmith; then the Blacksmith is contested by both teams for 5 minutes (the clock fed the way the host feeds it).
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        std::array<bg::AbMemory, 4> memories{};
        bg::AbNodeTrack track;
        for (std::uint32_t tick = 0; tick <= 300; ++tick)
        {
            std::uint32_t const now = 1000 + tick * 1000;
            if (tick > 0)
                f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::AllianceContested : bg::AbNodeState::HordeContested;
            track = bg::AbNextNodeTrack(track, f.nodes[1], now);
            f.holdExpired[1] = bg::AbContestGivenUp(track.contestedSinceMs, now);
            std::array<std::uint32_t, bg::kAbNodeBannerCount> on{};
            for (std::uint32_t rank = 0; rank < 4; ++rank)
            {
                f.attackerRank = rank;
                bg::AbObjective const step = bg::AbChooseObjective(f, memories[rank], now);
                CHECK(step.node >= 0);
                if (step.node >= 0)
                    ++on[std::size_t(step.node)];
                if (now - 2000 < bg::kAbContestGiveUpMs)
                    CHECK(step.node == (rank % 2 == 0 ? 0 : 1));   // odd ranks on the second open node of the order
            }
            std::uint32_t nodesUsed = 0;
            for (std::uint32_t count : on)
            {
                if (count != 0)
                {
                    ++nodesUsed;
                    CHECK(count == 2);
                }
            }
            CHECK(nodesUsed == 2);                                // never all four on one node
        }
        // After the give-up the Blacksmith pair took the next open node (Lumber Mill); the Stables pair stayed.
        f.attackerRank = 1;
        CHECK(bg::AbChooseObjective(f, memories[1], 302000).node == 3);
        f.attackerRank = 0;
        CHECK(bg::AbChooseObjective(f, memories[0], 302000).node == 0);
    }

    // ---- AB: no yo-yo: a node the enemy keeps taking from us does not pull an attacker off its target ----
    {
        // bg5: after the Alliance took the Blacksmith, its attackers swung Lumber Mill -> Blacksmith -> Lumber Mill each time
        // the Horde clicked it. Node 1 alternates ours-held / enemy-contested every 20 s for 3 minutes, its owner tracked the
        // way the host tracks it: the attacker heading for the Lumber Mill stays on it.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::AllianceOccupied;
        f.answersCall = true;                                     // even a call responder leaves a guarded node to its defender
        f.guarded[1] = true;
        bg::AbMemory memory;
        bg::AbNodeTrack track;
        for (std::uint32_t tick = 0; tick <= 180; ++tick)
        {
            std::uint32_t const now = 1000 + tick * 1000;
            f.nodes[1] = (tick / 20) % 2 == 0 ? bg::AbNodeState::AllianceOccupied : bg::AbNodeState::HordeContested;
            track = bg::AbNextNodeTrack(track, f.nodes[1], now);
            f.wasOurs[1] = bg::AbOursHeld(track.owner, f.side);
            f.holdExpired[1] = bg::AbContestGivenUp(track.contestedSinceMs, now);
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, now);
            CHECK(step.node == 3);
        }

        // Without any commitment too: a fresh attacker skips the node the enemy is taking from us.
        f.answersCall = false;
        f.guarded[1] = false;
        f.nodes[1] = bg::AbNodeState::HordeContested;
        f.wasOurs[1] = true;
        bg::AbMemory fresh;
        CHECK(bg::AbChooseObjective(f, fresh, 1000).node == 3);
        // A node the enemy takes that was never ours is still the order's.
        f.wasOurs[1] = false;
        bg::AbMemory neutral;
        CHECK(bg::AbChooseObjective(f, neutral, 1000).node == 1);
    }

    // ---- AB: an attacker keeps its target until it is ours or given up ----
    {
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;
        f.attackerRank = 1;                                       // the second open node: Gold Mine (order 2, 1, 4, 0, 3)
        bg::AbMemory memory;
        CHECK(bg::AbChooseObjective(f, memory, 1000).node == 4);
        f.nodes[1] = bg::AbNodeState::HordeOccupied;              // the Blacksmith falls to the other half: Gold Mine stays
        CHECK(bg::AbChooseObjective(f, memory, 2000).node == 4);
        f.nodes[4] = bg::AbNodeState::HordeContested;
        CHECK(bg::AbChooseObjective(f, memory, 3000).node == 4);
        f.nodes[4] = bg::AbNodeState::HordeOccupied;              // ours: the next pick (open: 0, 3 -> rank 1 takes 3)
        CHECK(bg::AbChooseObjective(f, memory, 4000).node == 3);
    }

    // ---- AB: our home node taken with no live defender guarding it: two attackers go home, the rest keep their targets ----
    {
        // r11 M1: one enemy click on an unguarded home node pulled every attacker off its target at once. Seven Alliance bots
        // (one defender, six attackers), all committed to the Lumber Mill; the Horde takes Stables with no defender near it:
        // exactly the two lowest-ranked live attackers answer (AbCallResponders), the other four keep node 3.
        std::vector<std::uint64_t> const roster = { 11, 12, 13, 14, 15, 16, 17 };
        std::vector<bg::AbRoleEntry> const roles = bg::AbStickyRoles(roster, {});
        std::vector<bg::AbSideBot> bots;
        for (std::uint64_t guid : roster)
        {
            bg::AbSideBot bot;
            bot.guid = guid;
            bot.alive = true;
            bot.position = { 300.0f, 0.0f, 0.0f };               // all at the Lumber Mill, far from Stables
            bots.push_back(bot);
        }
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::AllianceOccupied;
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        f.nodes[4] = bg::AbNodeState::HordeOccupied;
        f.position = { 300.0f, 30.0f, 0.0f };
        f.guarded = bg::AbGuardedNodes(roles, bots, f.nodePoints, 1000);
        CHECK(!f.guarded[0]);
        std::vector<std::uint64_t> responders = bg::AbCallResponders(roles, bots, 3000);
        CHECK(responders.size() == bg::kAbCallResponders);
        std::array<bg::AbMemory, 7> memories{};
        for (std::uint64_t guid : roster)
        {
            bg::AbRoleSlot const slot = bg::AbRoleOf(roles, guid);
            if (slot.defender)
                continue;
            f.attackerRank = slot.attackerRank;
            f.answersCall = bg::AbAnswersCall(responders, guid);
            memories[guid - 11].target = 3;                       // committed to the Lumber Mill
            CHECK(bg::AbChooseObjective(f, memories[guid - 11], 1000).node == 3);
        }
        f.nodes[0] = bg::AbNodeState::HordeContested;             // the Horde takes Stables
        f.wasOurs[0] = true;
        std::uint32_t home = 0;
        for (std::uint64_t guid : roster)
        {
            bg::AbRoleSlot const slot = bg::AbRoleOf(roles, guid);
            if (slot.defender)
                continue;
            f.attackerRank = slot.attackerRank;
            f.answersCall = bg::AbAnswersCall(responders, guid);
            bg::AbMemory& memory = memories[guid - 11];
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, 2000);
            if (step.node == 0)
            {
                ++home;
                CHECK(slot.attackerRank < 2);                     // the two lowest ranks
                CHECK(step.action == bg::AbAction::Click);
            }
            else
                CHECK(step.node == 3);
            CHECK(memory.target == 3);                            // nobody's target is overwritten by the call
        }
        CHECK(home == 2);

        // The lowest-ranked attacker is dead: the next live one answers in its place.
        bots[1].alive = false;                                    // guid 12, attacker rank 0
        responders = bg::AbCallResponders(roles, bots, 3000);
        CHECK(responders.size() == 2);
        CHECK(!bg::AbAnswersCall(responders, 12));
        CHECK(bg::AbAnswersCall(responders, 13) && bg::AbAnswersCall(responders, 14));

        // A live defender guards Stables: nobody answers the call, every attacker keeps its target.
        bots[0].position = f.nodePoints[0];                       // guid 11, the defender
        f.guarded = bg::AbGuardedNodes(roles, bots, f.nodePoints, 3000);
        CHECK(f.guarded[0]);
        f.answersCall = true;
        f.attackerRank = 0;
        bg::AbMemory guardedMemory;
        guardedMemory.target = 3;
        CHECK(bg::AbChooseObjective(f, guardedMemory, 3000).node == 3);

        // A responder that clicked Stables back keeps answering while our own contested column shows, then walks back.
        f.guarded[0] = false;
        bg::AbMemory responder;
        responder.target = 3;
        CHECK(bg::AbChooseObjective(f, responder, 4000).node == 0);
        f.nodes[0] = bg::AbNodeState::AllianceContested;
        f.wasOurs[0] = true;
        CHECK(bg::AbChooseObjective(f, responder, 5000).node == 0);
        f.nodes[0] = bg::AbNodeState::AllianceOccupied;
        CHECK(bg::AbChooseObjective(f, responder, 65000).node == 3);
    }

    // ---- AB: attackers garrisoning a node stay on it when the enemy clicks it ----
    {
        // r11 H1: every node ours, four attackers garrison the Blacksmith; one Horde click turned it enemy-contested with
        // wasOurs set, the attackers skipped it and walked to another node of ours, and nobody saved it. They stand on it, so
        // they answer it, with or without a defender near it, and none of them is a call responder here.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        for (std::size_t node = 0; node < bg::kAbNodeBannerCount; ++node)
        {
            f.nodes[node] = bg::AbNodeState::AllianceOccupied;
            f.wasOurs[node] = true;
        }
        std::array<bg::AbMemory, 4> memories{};
        std::array<bg::AbPoint, 4> positions{};
        for (std::uint32_t rank = 0; rank < 4; ++rank)
        {
            positions[rank] = { 100.0f + float(rank) * 2.0f - 3.0f, 9.0f, 0.0f };   // about 9-10 yd off node 1
            f.position = positions[rank];
            f.attackerRank = rank;
            bg::AbObjective const step = bg::AbChooseObjective(f, memories[rank], 1000);
            CHECK(step.why == bg::AbWhy::Garrison);
            CHECK(step.node == 1);
        }
        for (bool guard : { false, true })
        {
            std::array<bg::AbMemory, 4> run = memories;
            f.guarded[1] = guard;
            for (std::uint32_t tick = 2; tick <= 30; ++tick)
            {
                f.nodes[1] = tick < 20 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested;
                for (std::uint32_t rank = 0; rank < 4; ++rank)
                {
                    f.position = positions[rank];
                    f.attackerRank = rank;
                    CHECK(bg::AbChooseObjective(f, run[rank], tick * 1000).node == 1);
                }
            }
        }

        // With a guard there, the attackers far from it keep their targets (the Gold Mine the Horde holds).
        f.nodes[1] = bg::AbNodeState::HordeContested;
        f.nodes[4] = bg::AbNodeState::HordeOccupied;
        f.wasOurs[4] = false;
        f.guarded[1] = true;
        f.answersCall = true;
        for (std::uint32_t rank = 0; rank < 2; ++rank)
        {
            bg::AbMemory far;
            far.target = 4;
            f.position = { 400.0f, 30.0f, 0.0f };
            f.attackerRank = rank;
            CHECK(bg::AbChooseObjective(f, far, 40000).node == 4);
            CHECK(far.target == 4);
        }
    }

    // ---- AB: a node both teams keep clicking flips ours-held / enemy-contested each second: no 1 s target flip ----
    {
        // bg6 (838617d59): the Horde attackers flipped Blacksmith <-> Gold Mine every second in bursts (Sazi 11:49:07 eight
        // switches in one sample). Our own re-click returns a node we held to occupied at once, so the Blacksmith read
        // HordeOccupied and AllianceContested on alternate seconds. Fed the way the host feeds it (the owner from AbNextNodeTrack):
        // an attacker standing on it, a call responder walking to it and a far attacker with a guard there each keep one node.
        for (int kind = 0; kind < 3; ++kind)
        {
            bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
            f.nodes[2] = bg::AbNodeState::HordeOccupied;
            f.nodes[4] = bg::AbNodeState::AllianceOccupied;
            f.nodes[0] = bg::AbNodeState::AllianceOccupied;
            f.nodes[3] = bg::AbNodeState::AllianceOccupied;
            f.position = kind == 0 ? bg::AbPoint{ 100.0f, 9.0f, 0.0f } : bg::AbPoint{ 400.0f, 30.0f, 0.0f };
            f.answersCall = kind == 1;
            f.guarded[1] = kind == 2;
            std::int32_t const expected = kind == 2 ? 4 : 1;
            bg::AbMemory memory;
            memory.target = 4;
            bg::AbNodeTrack track = bg::AbNextNodeTrack({}, bg::AbNodeState::HordeOccupied, 500);
            std::uint32_t switches = 0;
            std::int32_t previous = -1;
            for (std::uint32_t tick = 1; tick <= 60; ++tick)
            {
                std::uint32_t const now = tick * 1000;
                f.nodes[1] = tick % 2 == 1 ? bg::AbNodeState::AllianceContested : bg::AbNodeState::HordeOccupied;
                track = bg::AbNextNodeTrack(track, f.nodes[1], now);
                f.wasOurs[1] = bg::AbOursHeld(track.owner, f.side);
                f.holdExpired[1] = bg::AbContestGivenUp(track.contestedSinceMs, now);
                bg::AbObjective const step = bg::AbChooseObjective(f, memory, now);
                CHECK(step.node == expected);
                if (previous >= 0 && step.node != previous)
                    ++switches;
                previous = step.node;
            }
            CHECK(switches == 0);
            CHECK(memory.target == 4);
            // Quiet: the node stays ours; the call ends kAbDefendHoldMs after the enemy's last click and the attacker walks back.
            f.nodes[1] = bg::AbNodeState::HordeOccupied;
            CHECK(bg::AbChooseObjective(f, memory, 59000 + bg::kAbDefendHoldMs - 1000).node == expected);
            CHECK(bg::AbChooseObjective(f, memory, 59000 + bg::kAbDefendHoldMs).node == 4);
        }
    }

    // ---- AB: the guarded nodes: a live defender of ours near a node, not one just risen at its graveyard ----
    {
        // r11 L3: HomeGuarded counted any live defender within reach, also one standing at the graveyard it just rose at.
        std::vector<bg::AbRoleEntry> const roles = bg::AbStickyRoles({ 1, 2, 3, 4, 5 }, {});
        std::array<bg::AbPoint, bg::kAbNodeBannerCount> points{};
        for (std::size_t node = 0; node < bg::kAbNodeBannerCount; ++node)
            points[node] = { float(node) * 200.0f, 0.0f, 0.0f };
        bg::AbSideBot defender;
        defender.guid = 1;                                        // the lowest guid of five: the side's one defender
        defender.alive = true;
        defender.position = { 20.0f, 30.0f, 0.0f };               // about 36 yd from node 0
        CHECK(bg::AbRoleOf(roles, 1).defender);
        std::uint32_t const now = 100000;
        CHECK(bg::AbGuardedNodes(roles, { defender }, points, now)[0]);
        CHECK(!bg::AbGuardedNodes(roles, { defender }, points, now)[1]);   // 200 yd away
        defender.lastDeadMs = now - 3000;                         // rose at the graveyard 3 s ago
        CHECK(!bg::AbGuardedNodes(roles, { defender }, points, now)[0]);
        defender.lastDeadMs = now - bg::kAbRisenMs;               // walked off its graveyard since
        CHECK(bg::AbGuardedNodes(roles, { defender }, points, now)[0]);
        defender.alive = false;
        CHECK(!bg::AbGuardedNodes(roles, { defender }, points, now)[0]);
        bg::AbSideBot attacker = defender;
        attacker.guid = 2;
        attacker.alive = true;
        attacker.lastDeadMs = 0;
        CHECK(!bg::AbGuardedNodes(roles, { attacker }, points, now)[0]);    // an attacker guards nothing
    }

    // ---- AB: a defender keeps its garrison while a node it never held flickers between the two contested states ----
    {
        // bg5: the defenders commuted between their home and the Blacksmith 24-26 times a match, every ten seconds, and once
        // all three Alliance defenders ran to the Horde's own Farm. Node 0 ours, node 1 flickering HordeContested /
        // AllianceContested for 3 minutes (never ours, as the host's owner track says): the defender stays garrison 0.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, false);
        f.position = f.nodePoints[0];
        f.nodes[0] = bg::AbNodeState::AllianceOccupied;
        bg::AbMemory memory;
        bg::AbNodeTrack track;
        std::uint32_t changes = 0;
        bg::AbObjective previous;
        for (std::uint32_t tick = 0; tick <= 180; ++tick)
        {
            std::uint32_t const now = 1000 + tick * 1000;
            f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested;
            track = bg::AbNextNodeTrack(track, f.nodes[1], now);
            f.wasOurs[1] = bg::AbOursHeld(track.owner, f.side);
            bg::AbObjective const step = bg::AbChooseObjective(f, memory, now);
            CHECK(step.why == bg::AbWhy::Garrison);
            CHECK(step.node == 0);
            if (tick > 0 && (step.why != previous.why || step.node != previous.node))
                ++changes;
            previous = step;
        }
        CHECK(changes == 0);

        // A node near its post (within kAbDefendReachYd) is answered even if it was never ours.
        bg::AbObjectiveFacts near = AbFacts(bg::BgSide::Alliance, false);
        near.nodePoints[3] = { near.nodePoints[0].x + bg::kAbDefendReachYd - 1.0f, 0.0f, 0.0f };
        near.nodes[3] = bg::AbNodeState::HordeContested;
        bg::AbMemory nearMemory;
        CHECK(bg::AbChooseObjective(near, nearMemory, 1000).node == 3);
        near.nodePoints[3] = { near.nodePoints[0].x + bg::kAbDefendReachYd + 1.0f, 0.0f, 0.0f };
        bg::AbMemory farMemory;
        CHECK(bg::AbChooseObjective(near, farMemory, 1000).node == 0);   // too far: it takes its home node instead
    }

    // ---- AB: an attacker holding nothing, with every other node given up or blocked, takes the first given-up node ----
    {
        // The r10 LOW: the attacker walked back to its start for up to a minute.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::HordeContested;
        f.nodes[1] = bg::AbNodeState::AllianceContested;
        f.holdExpired[0] = true;
        f.holdExpired[1] = true;
        f.clickBlocked[2] = f.clickBlocked[3] = f.clickBlocked[4] = true;
        bg::AbMemory memory;
        bg::AbObjective const step = bg::AbChooseObjective(f, memory, 1000);
        CHECK(step.why != bg::AbWhy::Start);
        CHECK(step.node == 0);                                    // Stables: the first of the order
        CHECK(step.point.x != f.start.x);

        f = AbFacts(bg::BgSide::Horde, true);
        for (std::int32_t node = 0; node < std::int32_t(bg::kAbNodeBannerCount); ++node)
        {
            f.nodes[std::size_t(node)] = bg::AbNodeState::AllianceContested;
            f.holdExpired[std::size_t(node)] = true;
        }
        bg::AbMemory horde;
        CHECK(bg::AbChooseObjective(f, horde, 1000).node == 2);   // Farm: the first of the Horde order
    }

    // ---- AB: a capture and a re-click inside one sample restart the contest clock (the capture edge) ----
    {
        // The r10 LOW: the Blacksmith flickers for 30 s, then the Alliance column stands until it captures at about 90 s and
        // the Horde clicks it inside the same 1 s sample. The samples show Alliance-contested -> Horde-contested only; the old
        // clock kept its 1 s start and gave the new contest up at once.
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Horde, true);
        f.nodes[2] = bg::AbNodeState::HordeOccupied;
        bg::AbMemory memory;
        bg::AbNodeTrack track;
        for (std::uint32_t tick = 1; tick <= 91; ++tick)
        {
            std::uint32_t const now = tick * 1000;
            if (tick < 30)
                f.nodes[1] = tick % 2 == 0 ? bg::AbNodeState::HordeContested : bg::AbNodeState::AllianceContested;
            else if (tick < 91)
                f.nodes[1] = bg::AbNodeState::AllianceContested;
            else
                f.nodes[1] = bg::AbNodeState::HordeContested;     // captured at 89 s, re-clicked before the 91 s sample
            track = bg::AbNextNodeTrack(track, f.nodes[1], now);
            f.holdExpired[1] = bg::AbContestGivenUp(track.contestedSinceMs, now);
            CHECK(bg::AbChooseObjective(f, memory, now).node == 1);
        }
        CHECK(track.contestedSinceMs == 91000);
        CHECK(track.owner == bg::AbNodeState::AllianceOccupied);
        CHECK(!f.holdExpired[1]);

        // A column that changes before the capture time is the flicker, not a capture: the clock keeps running.
        bg::AbNodeTrack flicker = bg::AbNextNodeTrack({}, bg::AbNodeState::AllianceContested, 1000);
        flicker = bg::AbNextNodeTrack(flicker, bg::AbNodeState::AllianceContested, 1000 + bg::kAbCaptureMs - 1000);
        flicker = bg::AbNextNodeTrack(flicker, bg::AbNodeState::HordeContested, 1000 + bg::kAbCaptureMs - 1);
        CHECK(flicker.contestedSinceMs == 1000);
        CHECK(flicker.owner == bg::AbNodeState::Neutral);

        // r11 L1: both stamps are sample times at least a second apart. A re-click 59.5 s after the column's real start, with
        // the first sample 0.1 s late and the next 0.9 s late, measures 60.3 s: that is no capture. 61.6 s measured is one.
        bg::AbNodeTrack early = bg::AbNextNodeTrack({}, bg::AbNodeState::HordeContested, 1000);
        early = bg::AbNextNodeTrack(early, bg::AbNodeState::AllianceContested, 2000);   // the column's real start at 1.9 s
        early = bg::AbNextNodeTrack(early, bg::AbNodeState::AllianceContested, 30000);
        early = bg::AbNextNodeTrack(early, bg::AbNodeState::HordeContested, 2000 + 60300);
        CHECK(early.owner == bg::AbNodeState::Neutral);
        CHECK(early.contestedSinceMs == 1000);
        bg::AbNodeTrack late = bg::AbNextNodeTrack({}, bg::AbNodeState::HordeContested, 1000);
        late = bg::AbNextNodeTrack(late, bg::AbNodeState::AllianceContested, 2000);
        late = bg::AbNextNodeTrack(late, bg::AbNodeState::HordeContested, 2000 + 61600);
        CHECK(late.owner == bg::AbNodeState::AllianceOccupied);
        CHECK(late.contestedSinceMs == 2000 + 61600);
        // The 59.5 s case measured at its earliest, too.
        bg::AbNodeTrack edge = bg::AbNextNodeTrack({}, bg::AbNodeState::AllianceContested, 1000);
        edge = bg::AbNextNodeTrack(edge, bg::AbNodeState::HordeContested, 1000 + 59500);
        CHECK(edge.owner == bg::AbNodeState::Neutral);
    }

    // ---- AB: bounded click retries confirm on a state change and expire on the cooldown ----
    {
        std::array<bg::AbNodeState, bg::kAbNodeBannerCount> nodes{};
        bg::AbObjectiveFacts facts = AbFacts(bg::BgSide::Alliance, true);
        bg::AbClickState click;
        bg::AbPrepareClickFacts(click, nodes, 1000, facts);
        CHECK(!facts.clickBlocked[0]);

        for (std::uint8_t attempt = 0; attempt < bg::kAbMaxClickAttempts; ++attempt)
            bg::AbRecordClickAttempt(click, 0, nodes, bg::BgSide::Alliance, true, false, 1000);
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

        // A click the core refused on our own banner (ours contested or occupied) is not counted: a click-first answer that
        // keeps trying our banner must not block the node mid-fight.
        for (bg::AbNodeState ours : { bg::AbNodeState::AllianceContested, bg::AbNodeState::AllianceOccupied })
        {
            std::array<bg::AbNodeState, bg::kAbNodeBannerCount> refusedNodes{};
            refusedNodes[0] = ours;
            bg::AbClickState refusedClick;
            for (std::uint8_t attempt = 0; attempt < 2 * bg::kAbMaxClickAttempts; ++attempt)
                bg::AbRecordClickAttempt(refusedClick, 0, refusedNodes, bg::BgSide::Alliance, true, false, 2000);
            CHECK(!refusedClick.blocked[0]);
        }

        // The same refused clicks away from ours still block the node.
        nodes[0] = bg::AbNodeState::HordeContested;
        bg::AbClickState enemyClick;
        for (std::uint8_t attempt = 0; attempt < bg::kAbMaxClickAttempts; ++attempt)
            bg::AbRecordClickAttempt(enemyClick, 0, nodes, bg::BgSide::Alliance, true, false, 2000);
        CHECK(enemyClick.blocked[0]);
    }

    // ---- AB (r13 M1): a node both teams keep clicking back is given up at 90 s, and a settled hold restarts the clock ----
    {
        // r12 M1: the enemy clicks our node, our responder clicks it back, the node reads ours-held and enemy-contested on
        // alternate seconds. The clock cleared on every held second, so neither side's give-up ever fired and the attackers
        // stood on it forever. Fed the way the host feeds it; an attacker standing on the node and a call responder walking to
        // it (both on the node, call kept through the held seconds) must both leave at 90 s.
        for (int scenario = 0; scenario < 2; ++scenario)
        {
            bg::AbObjectiveFacts base = AbFacts(bg::BgSide::Alliance, true);
            base.nodes[0] = bg::AbNodeState::AllianceOccupied;
            bg::AbMemory standing;
            bg::AbMemory responder;
            standing.target = 3;
            responder.target = 3;
            bg::AbNodeTrack track = bg::AbNextNodeTrack({}, bg::AbNodeState::AllianceOccupied, 500);
            std::uint32_t leftAtMs = 0;
            for (std::uint32_t tick = 1; tick <= 140; ++tick)
            {
                std::uint32_t const now = tick * 1000;
                // Scenario 1: ticks 31-42 the node stays ours (a settled hold of 12 s), then the clicking resumes at tick 43.
                bool const quiet = scenario == 1 && tick >= 31 && tick <= 42;
                bool const clicking = scenario == 0 ? tick <= 95 : (tick <= 30 || tick >= 43);
                base.nodes[1] = !quiet && clicking && tick % 2 == 1 ? bg::AbNodeState::HordeContested
                                                                    : bg::AbNodeState::AllianceOccupied;
                track = bg::AbNextNodeTrack(track, base.nodes[1], now);
                base.wasOurs[1] = bg::AbOursHeld(track.owner, base.side);
                base.holdExpired[1] = bg::AbContestGivenUp(track.contestedSinceMs, now);
                std::uint32_t const started = scenario == 0 ? 1000 : 43000;   // the clock's start of the last fight
                if (scenario == 1 && tick == 43)
                    CHECK(track.contestedSinceMs == started);
                if (scenario == 1 && tick == 100)
                    CHECK(track.contestedSinceMs == started);   // past 91 s: the first fight's clock would have expired
                bg::AbObjectiveFacts a = base;
                a.position = { 100.0f, 9.0f, 0.0f };           // standing on the node
                bg::AbObjectiveFacts r = base;
                r.position = { 400.0f, 30.0f, 0.0f };
                r.answersCall = true;
                r.attackerRank = 0;
                std::int32_t const stepA = bg::AbChooseObjective(a, standing, now).node;
                std::int32_t const stepR = bg::AbChooseObjective(r, responder, now).node;
                if (scenario == 0)
                {
                    // Every second up to the give-up (tick 90) both are on the node; from tick 91 on both walk on to node 3.
                    CHECK(stepA == (tick <= 90 ? 1 : 3));
                    CHECK(stepR == (tick <= 90 ? 1 : 3));
                    if (stepA != 1 && leftAtMs == 0)
                        leftAtMs = now;
                }
                else if (tick >= 43)
                {
                    bool const given = now - started >= bg::kAbContestGiveUpMs;
                    CHECK(stepA == (given ? 3 : 1));
                    CHECK(stepR == (given ? 3 : 1));
                }
            }
            if (scenario == 0)
                CHECK(leftAtMs == 1000 + bg::kAbContestGiveUpMs);
        }
    }

    // ---- AB (r14 M1): a real capture restarts the contest clock; the enemy's click right after it is a new fight ----
    {
        // The Alliance clicks a node at t=0 and its column stands 60 s: captured at 60. The Horde clicks at 65 s and the two
        // teams then keep clicking. The clock ran on from t=0 and gave the fight up at 90 s, 25 s into the counter-assault.
        using bg::AbNodeState;
        bg::AbNodeTrack track = bg::AbNextNodeTrack({}, AbNodeState::Neutral, 500);
        bool givenUp = false;
        for (std::uint32_t now = 1000; now <= 59000; now += 1000)
            track = bg::AbNextNodeTrack(track, AbNodeState::AllianceContested, now);
        CHECK(track.contestedSinceMs == 1000);
        track = bg::AbNextNodeTrack(track, AbNodeState::AllianceOccupied, 60000);   // captured
        CHECK(track.owner == AbNodeState::AllianceOccupied);
        CHECK(track.contestedSinceMs == 0);
        for (std::uint32_t now = 61000; now <= 64000; now += 1000)
            track = bg::AbNextNodeTrack(track, AbNodeState::AllianceOccupied, now);
        for (std::uint32_t now = 65000; now <= 154000; now += 1000)
        {
            // the Horde clicks at 65 s; both teams then keep it flipping every second (ours-held / enemy-contested)
            track = bg::AbNextNodeTrack(track, now % 2000 == 1000 ? AbNodeState::HordeContested : AbNodeState::AllianceOccupied,
                now);
            givenUp = givenUp || bg::AbContestGivenUp(track.contestedSinceMs, now);
        }
        CHECK(!givenUp);                                             // 65 s + 90 s = 155 s
        track = bg::AbNextNodeTrack(track, AbNodeState::HordeContested, 155000);
        CHECK(track.contestedSinceMs == 65000);
        CHECK(bg::AbContestGivenUp(track.contestedSinceMs, 155000));
    }

    // ---- AB (r14 L1): a responder seen dead drops its call, so its risen self does not walk back while a stand-in answers ----
    {
        std::vector<std::uint64_t> const roster = { 11, 12, 13, 14, 15, 16, 17 };
        std::vector<bg::AbRoleEntry> const roles = bg::AbStickyRoles(roster, {});
        std::vector<bg::AbSideBot> bots;
        for (std::uint64_t guid : roster)
        {
            bg::AbSideBot bot;
            bot.guid = guid;
            bot.alive = true;
            bot.position = { 300.0f, 0.0f, 0.0f };
            bots.push_back(bot);
        }
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::HordeContested;                // Stables taken by the Horde, nobody guards it
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;
        f.wasOurs[0] = true;
        f.position = { 300.0f, 30.0f, 0.0f };
        std::array<bg::AbMemory, 7> memories{};
        for (bg::AbMemory& memory : memories)
            memory.target = 3;
        // One host second: the dead bots are seen (and drop their call), the responders are re-picked, the live bots step.
        auto second = [&](std::uint32_t now) {
            for (std::size_t i = 0; i < bots.size(); ++i)
            {
                if (!bots[i].alive)
                    bots[i].lastDeadMs = now;
                bg::AbForgetCallOfDead(memories[i], bots[i].alive);
                bg::AbSampleCall(bots[i], bots[i].alive ? memories[i].call : -1, f.nodes, f.nodePoints, f.side);
            }
            std::vector<std::uint64_t> const responders = bg::AbCallResponders(roles, bots, now);
            std::size_t answering = 0;
            for (std::size_t i = 1; i < bots.size(); ++i)             // guid 11 defends
            {
                if (!bots[i].alive)
                    continue;
                f.attackerRank = bg::AbRoleOf(roles, bots[i].guid).attackerRank;
                f.answersCall = bg::AbAnswersCall(responders, bots[i].guid);
                answering += bg::AbChooseObjective(f, memories[i], now).node == 0 ? 1 : 0;
            }
            return answering;
        };
        std::size_t most = 0;
        auto track = [&](std::uint32_t now) { most = std::max(most, second(now)); };
        CHECK(second(1000) == 2);                                    // guids 12 and 13
        for (std::uint32_t now = 2000; now <= 3000; now += 1000)
            track(now);
        bots[1].alive = false;                                       // guid 12 dies
        track(4000);
        CHECK(memories[1].call == -1);                               // seen dead: its call is gone
        CHECK(memories[3].call == 0 && memories[2].call == 0);       // 13 stays, the stand-in 14 has it
        for (std::uint32_t now = 5000; now <= 29000; now += 1000)
            track(now);
        bots[1].alive = true;                                        // it rises at its graveyard
        track(30000);
        CHECK(memories[1].call == -1);                               // no call: it does not walk back from the graveyard
        CHECK(memories[3].call == 0);                                // the stand-in keeps it
        track(31000);
        bots[2].alive = false;                                       // the second death: guid 13
        track(32000);
        track(33000);
        bots[3].alive = false;                                       // the third: the stand-in 14
        track(34000);
        for (std::uint32_t now = 35000; now <= 38000; now += 1000)
            track(now);
        CHECK(most <= bg::kAbCallResponders);                        // never more than two answerers over the three deaths
        CHECK(memories[1].call == -1);
    }

    // ---- AB (r15 M1): two responders dying together and rising never grow the answerers past two ----
    {
        std::vector<std::uint64_t> const roster = { 11, 12, 13, 14, 15, 16, 17 };
        std::vector<bg::AbRoleEntry> const roles = bg::AbStickyRoles(roster, {});
        std::vector<bg::AbSideBot> bots;
        for (std::uint64_t guid : roster)
        {
            bg::AbSideBot bot;
            bot.guid = guid;
            bot.alive = true;
            bot.position = { 300.0f, 0.0f, 0.0f };
            bots.push_back(bot);
        }
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::HordeContested;                // Stables taken by the Horde, nobody guards it
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;
        f.wasOurs[0] = true;
        f.position = { 300.0f, 30.0f, 0.0f };
        std::array<bg::AbMemory, 7> memories{};
        for (bg::AbMemory& memory : memories)
            memory.target = 3;
        std::size_t most = 0;
        std::size_t last = 0;
        auto second = [&](std::uint32_t now) {
            for (std::size_t i = 0; i < bots.size(); ++i)
            {
                if (!bots[i].alive)
                    bots[i].lastDeadMs = now;
                bg::AbForgetCallOfDead(memories[i], bots[i].alive);
                bg::AbSampleCall(bots[i], bots[i].alive ? memories[i].call : -1, f.nodes, f.nodePoints, f.side);
            }
            std::vector<std::uint64_t> const responders = bg::AbCallResponders(roles, bots, now);
            std::size_t answering = 0;
            for (std::size_t i = 1; i < bots.size(); ++i)
            {
                if (!bots[i].alive)
                    continue;
                f.attackerRank = bg::AbRoleOf(roles, bots[i].guid).attackerRank;
                f.answersCall = bg::AbAnswersCall(responders, bots[i].guid);
                answering += bg::AbChooseObjective(f, memories[i], now).node == 0 ? 1 : 0;
            }
            last = answering;
            most = std::max(most, answering);
        };
        auto run = [&](std::uint32_t from, std::uint32_t to) {
            for (std::uint32_t now = from; now <= to; now += 1000)
                second(now);
        };
        run(1000, 3000);
        CHECK(last == 2 && memories[1].call == 0 && memories[2].call == 0);
        // Wave 1: guids 12 and 13 die within 10 s of each other, 14 and 15 stand in, then 12 and 13 rise and 10 s pass.
        bots[1].alive = false;
        bots[2].alive = false;
        run(4000, 5000);
        CHECK(memories[3].call == 0 && memories[4].call == 0);
        run(6000, 19000);
        bots[1].alive = true;
        bots[2].alive = true;
        run(20000, 40000);
        CHECK(most <= bg::kAbCallResponders);                        // never a third or fourth answerer
        CHECK(last == 2);
        CHECK(memories[1].call == -1 && memories[2].call == -1);     // the risen pair holds no call and does not join
        CHECK(memories[3].call == 0 && memories[4].call == 0);
        // Wave 2: the stand-ins 14 and 15 die together and rise.
        bots[3].alive = false;
        bots[4].alive = false;
        run(41000, 45000);
        CHECK(last == 2 && memories[1].call == 0 && memories[2].call == 0);
        bots[3].alive = true;
        bots[4].alive = true;
        run(46000, 70000);
        CHECK(most <= bg::kAbCallResponders);
        CHECK(last == 2 && memories[3].call == -1 && memories[4].call == -1);
        // Wave 3: 12 and 13 again, with 14 and 15 free to answer once more.
        bots[1].alive = false;
        bots[2].alive = false;
        run(71000, 75000);
        bots[1].alive = true;
        bots[2].alive = true;
        run(76000, 100000);
        CHECK(most <= bg::kAbCallResponders);
        CHECK(last == 2);
        // The cap is on the side: a bot standing on the call node takes a place but is not added to the set, and a call whose
        // node is ours again frees its place for the next one.
        std::vector<bg::AbSideBot> held = bots;
        for (bg::AbSideBot& bot : held)
        {
            bot.alive = true;
            bot.lastDeadMs = 0;
            bot.callNode = -1;
            bot.onCall = false;
        }
        held[1].callNode = 0;                                        // 12 stands on node 0
        held[1].onCall = true;
        held[2].callNode = 0;                                        // 13 walks to it
        std::vector<std::uint64_t> const set = bg::AbCallResponders(roles, held, 500000);
        CHECK(set.size() == 1 && bg::AbAnswersCall(set, 13) && !bg::AbAnswersCall(set, 12));   // 12 on the node still holds a place
        bg::AbSampleCall(held[2], 0, f.nodes, f.nodePoints, f.side);
        CHECK(held[2].callNode == 0 && !held[2].onCall);
        std::array<bg::AbNodeState, bg::kAbNodeBannerCount> settled = f.nodes;
        settled[0] = bg::AbNodeState::AllianceOccupied;
        bg::AbSampleCall(held[2], 0, settled, f.nodePoints, f.side);
        CHECK(held[2].callNode == -1);                               // the node is ours again: the place is free
        bg::AbSampleCall(held[2], -1, f.nodes, f.nodePoints, f.side);
        CHECK(held[2].callNode == -1);
        f.position = { 0.0f, 0.0f, 0.0f };
        held[3].position = { 0.0f, 0.0f, 0.0f };
        bg::AbSampleCall(held[3], 0, f.nodes, f.nodePoints, f.side);
        CHECK(held[3].callNode == 0 && held[3].onCall);              // within kAbOwnNodeYd of the node
    }

    // ---- AB (r16 M1, L1): arriving responders keep their places; a home call preempts a non-home call ----
    {
        std::vector<std::uint64_t> const roster = { 11, 12, 13, 14, 15, 16, 17 };
        std::vector<bg::AbRoleEntry> const roles = bg::AbStickyRoles(roster, {});
        std::vector<bg::AbSideBot> bots;
        for (std::uint64_t guid : roster)
        {
            bg::AbSideBot bot;
            bot.guid = guid;
            bot.alive = true;
            bot.position = { 300.0f, 0.0f, 0.0f };
            bots.push_back(bot);
        }
        std::array<bg::AbMemory, 7> memories{};
        for (bg::AbMemory& memory : memories)
            memory.target = 4;
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;
        std::size_t most = 0;
        std::size_t last = 0;
        std::uint64_t preempted = 0;
        // One host second, as TbBgAb does it: the call each bot holds and where it stands are sampled, the responders and the
        // home preempt are picked, then every live attacker steps and walks 20 yd toward its step's point.
        auto second = [&](std::uint32_t now) {
            bg::AbObjectiveFacts base = f;
            std::array<bool, bg::kAbNodeBannerCount> noGuard{}, noExpiry{};
            for (std::size_t i = 0; i < bots.size(); ++i)
                bg::AbSampleCall(bots[i], bots[i].alive ? memories[i].call : -1, f.nodes, f.nodePoints, f.side);
            std::vector<std::uint64_t> const responders = bg::AbCallResponders(roles, bots, now,
                bg::AbHomeCallNode(f.side, f.nodes, f.wasOurs, noGuard, noExpiry), &preempted);
            std::size_t answering = 0;
            for (std::size_t i = 1; i < bots.size(); ++i)             // guid 11 defends
            {
                base.position = bots[i].position;
                base.attackerRank = bg::AbRoleOf(roles, bots[i].guid).attackerRank;
                base.answersCall = bg::AbAnswersCall(responders, bots[i].guid);
                base.dropCall = preempted == bots[i].guid;
                bg::AbObjective const step = bg::AbChooseObjective(base, memories[i], now);
                answering += memories[i].call >= 0 ? 1 : 0;      // holds a call: answers
                if (step.node >= 0)
                {
                    float const dx = step.point.x - bots[i].position.x;
                    bots[i].position.x += std::fabs(dx) <= 20.0f ? dx : (dx > 0 ? 20.0f : -20.0f);
                }
            }
            last = answering;
            most = std::max(most, answering);
        };

        // M1: the Horde keeps taking Stables (node 0, the home node, with a defender far off) for 80 s. Two responders walk to it
        // and stay within 12 yd; no third bot may ever answer.
        f.nodes[0] = bg::AbNodeState::HordeContested;
        f.wasOurs[0] = true;
        for (std::uint32_t now = 1000; now <= 80000; now += 1000)
            second(now);
        CHECK(bots[1].position.x < 12.0f && bots[2].position.x < 12.0f);   // 12 and 13 stand on it
        CHECK(memories[1].call == 0 && memories[2].call == 0);
        CHECK(most <= bg::kAbCallResponders);
        CHECK(last == 2);
        for (std::size_t i = 3; i < bots.size(); ++i)
            CHECK(memories[i].call == -1 && bots[i].position.x > 12.0f);   // nobody else was pulled in

        // L1: two responders walk to a non-home node (3, Gold Mine) while it is taken; then home is taken too.
        for (bg::AbMemory& memory : memories)
            memory = bg::AbMemory{}, memory.target = 4;
        for (bg::AbSideBot& bot : bots)
            bot.position = { 1000.0f, 0.0f, 0.0f };
        f.nodes[0] = bg::AbNodeState::AllianceOccupied;
        f.nodes[3] = bg::AbNodeState::HordeContested;
        f.wasOurs[3] = true;
        second(100000);
        CHECK(memories[1].call == 3 && memories[2].call == 3 && last == 2);
        f.nodes[0] = bg::AbNodeState::HordeContested;                // home taken, unguarded
        second(101000);
        CHECK(preempted == 12);                                      // the lowest-ranked holder is pulled off node 3
        CHECK(memories[1].call == 0 && memories[2].call == 3);       // 12 answers home, 13 keeps node 3
        second(102000);
        CHECK(preempted == 0 && memories[1].call == 0 && memories[2].call == 3);   // no cascade: home is held
        for (std::uint32_t now = 103000; now <= 110000; now += 1000)
            second(now);
        CHECK(most <= bg::kAbCallResponders && last == 2);
        CHECK(memories[3].call == -1 && memories[4].call == -1);
        // A holder standing on its node is not the one pulled off: 13 stands on node 3 (call 3), 12 walks (call 3) -> 12 goes home.
        // With 12 on its node and 13 walking, 13 is the one pulled.
        std::vector<bg::AbSideBot> two = bots;
        for (bg::AbSideBot& bot : two)
        {
            bot.alive = true;
            bot.lastDeadMs = 0;
            bot.callNode = -1;
            bot.onCall = false;
        }
        two[1].callNode = 3;
        two[1].onCall = true;
        two[2].callNode = 3;
        std::uint64_t pulled = 0;
        std::vector<std::uint64_t> const set = bg::AbCallResponders(roles, two, 500000, 0, &pulled);
        CHECK(pulled == 13 && set.size() == 1 && bg::AbAnswersCall(set, 13));
        two[2].onCall = true;                                        // both stand on node 3: nobody can be pulled
        CHECK(bg::AbCallResponders(roles, two, 500000, 0, &pulled).empty() && pulled == 0);
        two[2].onCall = false;
        two[2].callNode = 0;                                         // someone already holds home: no preempt
        bg::AbCallResponders(roles, two, 500000, 0, &pulled);
        CHECK(pulled == 0);
    }

    // ---- AB (r13 M2): a responder's death does not flip the responders back and forth ----
    {
        // r12 M2: responder rank 0 dies, rank 2 takes the call and walks to it; rank 0 rises at its graveyard (alive again) and
        // rank 2 stopped being a responder and walked back while the node still read enemy-contested. Seven Alliance bots:
        // guid 11 defends, 12-17 attack with ranks 0-5.
        std::vector<std::uint64_t> const roster = { 11, 12, 13, 14, 15, 16, 17 };
        std::vector<bg::AbRoleEntry> const roles = bg::AbStickyRoles(roster, {});
        std::vector<bg::AbSideBot> bots;
        for (std::uint64_t guid : roster)
        {
            bg::AbSideBot bot;
            bot.guid = guid;
            bot.alive = true;
            bot.position = { 300.0f, 0.0f, 0.0f };
            bots.push_back(bot);
        }
        bg::AbObjectiveFacts f = AbFacts(bg::BgSide::Alliance, true);
        f.nodes[0] = bg::AbNodeState::HordeContested;                // the Horde is taking Stables, nobody guards it
        f.nodes[1] = bg::AbNodeState::AllianceOccupied;
        f.wasOurs[0] = true;
        f.position = { 300.0f, 30.0f, 0.0f };
        std::array<bg::AbMemory, 7> memories{};
        for (bg::AbMemory& memory : memories)
            memory.target = 3;
        auto stepOf = [&](std::uint64_t guid, std::uint32_t now, std::vector<std::uint64_t> const& responders)
        {
            f.attackerRank = bg::AbRoleOf(roles, guid).attackerRank;
            f.answersCall = bg::AbAnswersCall(responders, guid);
            return bg::AbChooseObjective(f, memories[guid - 11], now).node;
        };

        std::vector<std::uint64_t> responders = bg::AbCallResponders(roles, bots, 1000);
        CHECK(responders.size() == 2 && bg::AbAnswersCall(responders, 12) && bg::AbAnswersCall(responders, 13));
        CHECK(stepOf(12, 1000, responders) == 0);
        CHECK(stepOf(13, 1000, responders) == 0);
        CHECK(stepOf(14, 1000, responders) == 3);                    // not a responder: keeps its target

        // Rank 0 (guid 12) dies: guid 14 takes the call.
        bots[1].alive = false;
        bots[1].lastDeadMs = 2000;
        responders = bg::AbCallResponders(roles, bots, 3000);
        CHECK(bg::AbAnswersCall(responders, 13) && bg::AbAnswersCall(responders, 14) && !bg::AbAnswersCall(responders, 12));
        CHECK(stepOf(14, 3000, responders) == 0);

        // It rises 30 s later at its graveyard: still out of the responders (it guards and answers nothing there yet), so
        // guid 14 is not replaced, and it keeps its call although it is no longer a responder.
        bots[1].alive = true;
        bots[1].lastDeadMs = 30000;                                  // last sample it was dead
        responders = bg::AbCallResponders(roles, bots, 31000);
        CHECK(!bg::AbAnswersCall(responders, 12));
        CHECK(bg::AbAnswersCall(responders, 14));
        // Ten seconds on it counts again; the lowest two are 12 and 13 and guid 14 is out of the set, but keeps the call while
        // the enemy column shows, also on the seconds our own column does.
        responders = bg::AbCallResponders(roles, bots, 41000);
        CHECK(bg::AbAnswersCall(responders, 12) && bg::AbAnswersCall(responders, 13) && !bg::AbAnswersCall(responders, 14));
        CHECK(stepOf(14, 41000, responders) == 0);
        f.nodes[0] = bg::AbNodeState::AllianceContested;             // our own click turned the column
        CHECK(stepOf(14, 42000, responders) == 0);
        f.nodes[0] = bg::AbNodeState::HordeContested;
        CHECK(stepOf(14, 43000, responders) == 0);
        // A guid that was never on the call still does not join it: the cap holds for new responders.
        CHECK(stepOf(15, 43000, responders) == 3);
        // The call ends: the node is ours and quiet for the hold, and guid 14 walks back to its target.
        f.nodes[0] = bg::AbNodeState::AllianceOccupied;
        CHECK(stepOf(14, 43000 + bg::kAbDefendHoldMs - 1000, responders) == 0);
        CHECK(stepOf(14, 43000 + bg::kAbDefendHoldMs, responders) == 3);
        // The graveyard window itself: a responder dead 5 s ago is not one, a risen one 10 s on is.
        bots[1].lastDeadMs = 50000;
        CHECK(!bg::AbAnswersCall(bg::AbCallResponders(roles, bots, 55000), 12));
        CHECK(bg::AbAnswersCall(bg::AbCallResponders(roles, bots, 50000 + bg::kAbRisenMs), 12));
    }

    // ---- AB (r13 L1): a side short of a defender for 30 s promotes its lowest-ranked attacker that holds no call ----
    {
        // Ten bots (guids 10-100, defenders 10 and 20); both defenders leave and nobody joins: the quota of the eight left is one.
        std::vector<std::uint64_t> roster = { 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
        std::vector<bg::AbRoleEntry> roles = bg::AbStickyRoles(roster, {});
        std::uint32_t shortSince = 0;
        bg::AbRefillDefender(roles, shortSince, {}, 1000);
        CHECK(shortSince == 0);                                      // at quota: nothing runs
        roster.erase(roster.begin(), roster.begin() + 2);
        roles = bg::AbStickyRoles(roster, roles);
        CHECK(!bg::AbRoleOf(roles, 30).defender);
        bg::AbRefillDefender(roles, shortSince, { 30 }, 2000);       // the clock starts, guid 30 holds a call
        CHECK(shortSince == 2000);
        bg::AbRefillDefender(roles, shortSince, { 30 }, 2000 + bg::kAbRefillMs - 1);
        CHECK(!bg::AbRoleOf(roles, 30).defender && !bg::AbRoleOf(roles, 40).defender);
        bg::AbRefillDefender(roles, shortSince, { 30 }, 2000 + bg::kAbRefillMs);
        CHECK(!bg::AbRoleOf(roles, 30).defender);                    // holds a call: skipped
        CHECK(bg::AbRoleOf(roles, 40).defender);                     // the next lowest-ranked attacker defends
        CHECK(shortSince == 0);
        std::size_t defenders = 0;
        for (bg::AbRoleEntry const& entry : roles)
            defenders += entry.defender ? 1 : 0;
        CHECK(defenders == 1);
        bg::AbRefillDefender(roles, shortSince, {}, 40000);          // at quota again: no second promotion
        bg::AbRefillDefender(roles, shortSince, {}, 90000);
        CHECK(!bg::AbRoleOf(roles, 30).defender && !bg::AbRoleOf(roles, 50).defender);
        // The promotion is kept through the next samples (roles are sticky).
        roles = bg::AbStickyRoles(roster, roles);
        CHECK(bg::AbRoleOf(roles, 40).defender);

        // Every attacker holds a call: nobody is promoted, and the clock keeps running for the next second.
        std::vector<bg::AbRoleEntry> busy = bg::AbStickyRoles({ 1, 2, 3, 4, 5, 6 }, {});
        busy[0].defender = false;                                    // the lone defender is gone
        std::uint32_t busySince = 0;
        bg::AbRefillDefender(busy, busySince, { 1, 2, 3, 4, 5, 6 }, 1000);
        bg::AbRefillDefender(busy, busySince, { 1, 2, 3, 4, 5, 6 }, 1000 + bg::kAbRefillMs);
        CHECK(busySince == 1000);
        for (bg::AbRoleEntry const& entry : busy)
            CHECK(!entry.defender);
        bg::AbRefillDefender(busy, busySince, { 1, 2, 3, 4, 5 }, 2000 + bg::kAbRefillMs);
        CHECK(bg::AbRoleOf(busy, 6).defender);

        // A death does not count as short: the roster keeps the dead, so the defender stays in the count.
        std::vector<bg::AbRoleEntry> alive = bg::AbStickyRoles({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 }, {});
        std::uint32_t aliveSince = 0;
        bg::AbRefillDefender(alive, aliveSince, {}, 1000);
        bg::AbRefillDefender(alive, aliveSince, {}, 100000);
        CHECK(aliveSince == 0);
        CHECK(bg::AbRoleOf(alive, 1).defender && bg::AbRoleOf(alive, 2).defender && !bg::AbRoleOf(alive, 3).defender);
    }

    // ---- AB (r13 L2): a bot not in the match's player list keeps its place on the seconds it is not the sample ----
    {
        std::vector<std::uint64_t> full = { 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
        std::vector<bg::AbRoleEntry> roles = bg::AbStickyRoles(full, {});
        bg::AbRoleSlot const before = bg::AbRoleOf(roles, 70);
        std::map<std::uint64_t, std::uint32_t> lastSeen;
        for (std::uint64_t guid : full)
            lastSeen[guid] = 1000;
        // Guid 50 is not in GetPlayers this second and is not the sample: it is found in the match, so it stays.
        std::vector<std::uint64_t> listed = { 10, 20, 30, 40, 60, 70, 80, 90, 100 };
        bg::AbCarryRoster(listed, roles, lastSeen,
            [](std::uint64_t) { return bg::AbPresence::Here; }, 2000);
        CHECK(listed.size() == 10 && std::find(listed.begin(), listed.end(), 50) != listed.end());
        CHECK(std::is_sorted(listed.begin(), listed.end()));
        std::vector<bg::AbRoleEntry> const carried = bg::AbStickyRoles(listed, roles);
        CHECK(bg::AbRoleOf(carried, 50).attackerRank == bg::AbRoleOf(roles, 50).attackerRank);
        CHECK(bg::AbRoleOf(carried, 70).attackerRank == before.attackerRank);
        CHECK(lastSeen[50] == 2000);
        // Without the carry it would have dropped out and come back last, moving every attacker after it.
        std::vector<bg::AbRoleEntry> const dropped = bg::AbStickyRoles({ 10, 20, 30, 40, 60, 70, 80, 90, 100 }, roles);
        std::vector<bg::AbRoleEntry> const back = bg::AbStickyRoles(full, dropped);
        CHECK(bg::AbRoleOf(back, 50).attackerRank != bg::AbRoleOf(roles, 50).attackerRank);

        // Not found at all (loading, between maps): kept for kAbRosterCarryMs of not being seen, then dropped.
        listed = { 10, 20, 30, 40, 60, 70, 80, 90, 100 };
        bg::AbCarryRoster(listed, roles, lastSeen,
            [](std::uint64_t guid) { return guid == 50 ? bg::AbPresence::Unknown : bg::AbPresence::Here; },
            2000 + bg::kAbRosterCarryMs - 1);
        CHECK(std::find(listed.begin(), listed.end(), 50) != listed.end());
        listed = { 10, 20, 30, 40, 60, 70, 80, 90, 100 };
        bg::AbCarryRoster(listed, roles, lastSeen,
            [](std::uint64_t guid) { return guid == 50 ? bg::AbPresence::Unknown : bg::AbPresence::Here; },
            2000 + bg::kAbRosterCarryMs);
        CHECK(std::find(listed.begin(), listed.end(), 50) == listed.end());

        // A bot found elsewhere (left the match, changed side, now commanded) is dropped at once.
        lastSeen[50] = 100000;
        listed = { 10, 20, 30, 40, 60, 70, 80, 90, 100 };
        bg::AbCarryRoster(listed, roles, lastSeen,
            [](std::uint64_t guid) { return guid == 50 ? bg::AbPresence::Elsewhere : bg::AbPresence::Here; }, 100500);
        CHECK(std::find(listed.begin(), listed.end(), 50) == listed.end());
        CHECK(lastSeen.find(50) == lastSeen.end());
    }

    // ---- AB (r13 L3): the graveyard clock is the last sample a bot was seen dead ----
    {
        std::map<std::uint64_t, std::uint32_t> dead;
        CHECK(bg::AbStampDeath(dead, 5, true, 1000) == 0);           // a live bot is never stamped
        CHECK(dead.empty());
        CHECK(bg::AbStampDeath(dead, 5, false, 1000) == 1000);
        CHECK(bg::AbStampDeath(dead, 5, false, 9000) == 9000);       // each dead sample moves it: the window runs from the rise
        CHECK(bg::AbStampDeath(dead, 5, true, 10000) == 9000);       // risen: the stamp stays
        bg::AbSideBot bot;
        bot.guid = 5;
        bot.alive = true;
        bot.lastDeadMs = dead[5];
        CHECK(bg::AbAtGraveyard(bot, 9000 + bg::kAbRisenMs - 1));
        CHECK(!bg::AbAtGraveyard(bot, 9000 + bg::kAbRisenMs));
        bg::AbPruneDeaths(dead, 9000 + bg::kAbRisenMs - 1);
        CHECK(dead.size() == 1);
        bg::AbPruneDeaths(dead, 9000 + bg::kAbRisenMs);              // older than the window: erased
        CHECK(dead.empty());
        CHECK(bg::AbStampDeath(dead, 5, true, 20000) == 0);
        CHECK(bg::AbStampDeath(dead, 6, false, 0) == 1);             // 0 means "not seen dead": a stamp at t=0 is 1
        // Several bots are pruned independently.
        bg::AbStampDeath(dead, 7, false, 4000);
        bg::AbStampDeath(dead, 8, false, 12000);
        bg::AbPruneDeaths(dead, 14000);
        CHECK(dead.find(7) == dead.end() && dead.find(6) == dead.end() && dead.find(8) != dead.end());
    }

    // ---- The shared layer's movement gate: a step that must survive combat walks, a normal step waits ----
    {
        // A carrier hit in the enemy flag room is in combat, far from its own stand, and its walk must start.
        CHECK(bg::BgStepWantsMove(false, true, true, false, 100.0f));
        // A normal assault step in combat is unchanged: it does not start a walk the fight would cancel.
        CHECK(!bg::BgStepWantsMove(false, true, false, false, 100.0f));
        // Out of combat both step kinds walk; a bot already at its point walks in neither.
        CHECK(bg::BgStepWantsMove(false, false, false, false, 100.0f));
        CHECK(!bg::BgStepWantsMove(true, true, true, false, 100.0f));
        // Closer than the move distance: no walk in either kind.
        CHECK(!bg::BgStepWantsMove(false, false, false, false, bg::kAvObjectiveMoveYd));

        // In combat on the walk this layer launched to the same point, the tick neither stops nor restarts it.
        CHECK(!bg::BgStepEndsOtherWalk(false, false, true, 1.0f));
        // A step whose point differs still ends the old walk when it starts none.
        CHECK(bg::BgStepEndsOtherWalk(false, false, true, 100.0f));
        CHECK(!bg::BgStepEndsOtherWalk(true, false, true, 100.0f));
        CHECK(!bg::BgStepEndsOtherWalk(false, true, true, 100.0f));

        // A point that moved a couple of yards is the same objective: the walk the layer started continues.
        CHECK(!bg::BgObjectiveMoved(2.0f));
        CHECK(!bg::BgObjectiveMoved(bg::kAvObjectiveMoveYd));
        CHECK(bg::BgObjectiveMoved(bg::kAvObjectiveMoveYd + 1.0f));
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
