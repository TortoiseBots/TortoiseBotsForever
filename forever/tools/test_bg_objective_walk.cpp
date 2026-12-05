// Behaviour test of the shared objective layer's walk (forever/src/host/bg/TbBgObjective.cpp), compiled against
// forever/tools/bg_objective_fakes. Build (one line):
//   g++ -std=c++17 -O1 -Wall -Wextra -Iforever/tools/bg_objective_fakes -I. -Iforever/src test_bg_objective_walk.cpp
//       forever/src/host/bg/TbBgObjective.cpp forever/tools/bg_objective_fakes/bg_objective_fakes.cpp -o /tmp/test_bg_objective_walk
//
// Cases: a stunned, rooted, feared, confused, charmed or possessed flag carrier starts no walk home and keeps the engine's chase
// off its body; a feared carrier's own movement is left alone; a stun mid-walk stops the walk instead of letting it slide on;
// and a free carrier in combat still walks home (the round-1 rule), clearing only the engine's normal-priority movement.
#include "host/bg/TbBgObjective.h"

#include "GameObject.h"
#include "MotionMaster.h"
#include "PathGenerator.h"
#include "Player.h"

#include <cstdio>

namespace bg = TortoiseBots::bg;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{

// The carrier's step: run the flag home to a stand far from the bot, through the fight.
bg::BgObjectiveStep CarryHomeStep(bg::BgObjectiveResult& result)
{
    bg::BgObjectiveStep step;
    step.point = { 500.0f, 0.0f, 0.0f };
    step.movesInCombat = true;
    step.result = &result;
    return step;
}

void Reset(Player& bot)
{
    bot.x = 0.0f;
    bot.y = 0.0f;
    bot.z = 0.0f;
    bot.inCombat = true;
    bot.state = 0;
    bot.charmed = false;
    bot.possessed = false;
    bot.stopCalls = 0;
    bot.movespline->finalized = true;
    bot.movespline->started = false;
    bot.lastLaunchedPath.clear();
    bot.motionMaster = MotionMaster{};
    bgtest::pathOk = true;
    bgtest::path = { G3D::Vector3(10.0f, 0.0f, 0.0f), G3D::Vector3(500.0f, 0.0f, 0.0f) };
}

void CheckNoWalkUnderControl(uint32_t state)
{
    Player bot;
    Reset(bot);
    bot.state = state;

    bg::BgObjectiveResult result;
    bg::BgObjectiveStep step = CarryHomeStep(result);
    bool const acted = bg::ApplyBgObjective(&bot, step);

    CHECK(!acted);
    CHECK(!result.acted);
    CHECK(bot.lastLaunchedPath.empty());
    CHECK(bot.motionMaster.fullClears == 0);
    CHECK(bot.motionMaster.priorityClears == 0);
    CHECK(!bg::BgObjectiveWalkHolds(&bot));   // the fight in place is the engine's, not held off
}

} // namespace

int main()
{
    // ---- a stunned or rooted carrier cannot walk home and is free to fight where it stands ----
    CheckNoWalkUnderControl(UNIT_STATE_STUNNED);
    CheckNoWalkUnderControl(UNIT_STATE_ROOT);

    // ---- a feared carrier keeps its own fear movement: no walk is launched over it ----
    {
        Player bot;
        Reset(bot);
        bot.state = UNIT_STATE_FLEEING;
        bot.motionMaster.controlledActive = true;

        bg::BgObjectiveResult result;
        bg::BgObjectiveStep step = CarryHomeStep(result);
        CHECK(!bg::ApplyBgObjective(&bot, step));
        CHECK(bot.lastLaunchedPath.empty());
        CHECK(bot.motionMaster.fullClears == 0);
        CHECK(bot.motionMaster.priorityClears == 0);
        CHECK(bot.motionMaster.controlledActive);
        CHECK(!bg::BgObjectiveWalkHolds(&bot));
    }

    // ---- a confused, charmed or possessed carrier is not walked by this layer ----
    CheckNoWalkUnderControl(UNIT_STATE_CONFUSED);
    {
        Player bot;
        Reset(bot);
        bot.charmed = true;
        bg::BgObjectiveResult result;
        bg::BgObjectiveStep step = CarryHomeStep(result);
        CHECK(!bg::ApplyBgObjective(&bot, step));
        CHECK(bot.lastLaunchedPath.empty());
        CHECK(!bg::BgObjectiveWalkHolds(&bot));
    }
    {
        Player bot;
        Reset(bot);
        bot.possessed = true;
        bg::BgObjectiveResult result;
        bg::BgObjectiveStep step = CarryHomeStep(result);
        CHECK(!bg::ApplyBgObjective(&bot, step));
        CHECK(bot.lastLaunchedPath.empty());
        CHECK(!bg::BgObjectiveWalkHolds(&bot));
    }

    // ---- a stun mid-walk drops the walk: the body does not slide on to the stand ----
    {
        Player bot;
        Reset(bot);
        bg::BgObjectiveResult walked;
        bg::BgObjectiveStep walk = CarryHomeStep(walked);
        CHECK(bg::ApplyBgObjective(&bot, walk));
        CHECK(bg::BgObjectiveWalkHolds(&bot));
        CHECK(!bot.movespline->Finalized());

        bot.state = UNIT_STATE_STUNNED;
        bg::BgObjectiveResult stunned;
        bg::BgObjectiveStep again = CarryHomeStep(stunned);
        CHECK(!bg::ApplyBgObjective(&bot, again));
        CHECK(bot.movespline->Finalized());
        CHECK(!bg::BgObjectiveWalkHolds(&bot));
    }

    // ---- a free carrier in combat still walks home, over the chase only ----
    {
        Player bot;
        Reset(bot);
        bot.motionMaster.chaseActive = true;
        bot.motionMaster.controlledActive = true;   // a highest-priority generator in the body

        bg::BgObjectiveResult result;
        bg::BgObjectiveStep step = CarryHomeStep(result);
        bool const acted = bg::ApplyBgObjective(&bot, step);

        CHECK(acted);
        CHECK(result.acted);
        CHECK(!bot.lastLaunchedPath.empty());
        CHECK(bot.motionMaster.fullClears == 0);
        CHECK(bot.motionMaster.priorityClears == 1);
        CHECK(!bot.motionMaster.chaseActive);       // the engine's chase is replaced
        CHECK(bot.motionMaster.controlledActive);   // the controlled movement is not
        CHECK(bg::BgObjectiveWalkHolds(&bot));      // the carrier keeps its walk through the fight
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
