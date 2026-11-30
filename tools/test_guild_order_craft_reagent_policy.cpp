// Standalone test for forever/src/host/TbHostCraftOrderPure.h: which craft
// reagent leg runs next, and the bring= gate that keeps the giver's ticked
// materials out of every sourcing leg. No core, no DB.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -pedantic tools/test_guild_order_craft_reagent_policy.cpp -o /tmp/test_craft_reagent
//   /tmp/test_craft_reagent
#include "../forever/src/host/TbHostCraftOrderPure.h"

#include <cstdio>
#include <vector>

using namespace tbhost::craft_order;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static ReagentRequirement Req(uint32_t itemId, uint32_t need, uint32_t have,
    bool sub = false, bool gather = false, bool buy = false, bool ticked = false)
{
    ReagentRequirement r;
    r.itemId = itemId;
    r.needPerCraft = need;
    r.inBags = have;
    r.canCraftSub = sub;
    r.canGather = gather;
    r.canBuyAh = buy;
    r.ticked = ticked;
    return r;
}

int main()
{
    // Everything in bags: the craft itself.
    {
        std::vector<ReagentRequirement> r{ Req(100, 2, 2), Req(200, 1, 1) };
        CraftReagentDecision const d = DecideCraftReagentStep(r);
        CHECK(d.action == CraftReagentAction::CraftTarget);
        CHECK(d.tickedNeed.empty());
    }

    // A missing reagent uses the source order: sub-craft, auction, gather.
    {
        std::vector<ReagentRequirement> r{ Req(100, 2, 0, true, true, true) };
        CHECK(DecideCraftReagentStep(r).action == CraftReagentAction::CraftSub);
    }
    {
        std::vector<ReagentRequirement> r{ Req(100, 2, 1, false, true, true) };
        CHECK(DecideCraftReagentStep(r).action == CraftReagentAction::BuyAh);
    }
    {
        std::vector<ReagentRequirement> r{ Req(100, 2, 1, false, true, false) };
        CHECK(DecideCraftReagentStep(r).action == CraftReagentAction::Gather);
    }
    {
        std::vector<ReagentRequirement> r{ Req(100, 2, 1) };
        CHECK(DecideCraftReagentStep(r).action == CraftReagentAction::MissingReagents);
    }

    // A ticked material is never sourced, even though every leg is open:
    // its shortfall is what the giver must bring.
    {
        std::vector<ReagentRequirement> r{ Req(100, 3, 1, true, true, true, true) };
        CraftReagentDecision const d = DecideCraftReagentStep(r);
        CHECK(d.action == CraftReagentAction::NeedTicked);
        CHECK(d.tickedNeed.size() == 1);
        CHECK(d.tickedNeed[0].itemId == 100);
        CHECK(d.tickedNeed[0].count == 2);
        CHECK(d.reagentItemId == 100);
        CHECK(d.missingCount == 2);
    }

    // A sourceable reagent is worked before the ticked one parks the row.
    {
        std::vector<ReagentRequirement> r{ Req(100, 3, 0, false, true, true, true),
            Req(200, 2, 0, false, true, true) };
        CHECK(DecideCraftReagentStep(r).action == CraftReagentAction::BuyAh);
    }

    // Every missing ticked material joins the need list, in recipe order.
    {
        std::vector<ReagentRequirement> r{ Req(100, 3, 1, false, false, false, true),
            Req(200, 4, 4, false, false, false, true),
            Req(300, 2, 0, false, false, false, true) };
        CraftReagentDecision const d = DecideCraftReagentStep(r);
        CHECK(d.action == CraftReagentAction::NeedTicked);
        CHECK(d.tickedNeed.size() == 2);
        CHECK(d.tickedNeed[0].itemId == 100 && d.tickedNeed[0].count == 2);
        CHECK(d.tickedNeed[1].itemId == 300 && d.tickedNeed[1].count == 2);
    }

    // A ticked material already in the bags is satisfied and does not park.
    {
        std::vector<ReagentRequirement> r{ Req(100, 3, 3, false, false, false, true) };
        CHECK(DecideCraftReagentStep(r).action == CraftReagentAction::CraftTarget);
    }

    // A blocked non-ticked reagent still reports the dead end, not the need
    // list: the ticked material is not the reason the craft cannot run.
    {
        std::vector<ReagentRequirement> r{ Req(100, 2, 0, false, false, false, true),
            Req(200, 2, 0) };
        CHECK(DecideCraftReagentStep(r).action == CraftReagentAction::MissingReagents);
    }

    if (failures == 0)
        std::printf("test_guild_order_craft_reagent_policy ok\n");
    return failures ? 1 : 0;
}
