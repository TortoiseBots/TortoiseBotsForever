// Standalone test for the guild bank's item leg: the craft-order reagent
// decision picks a bank withdrawal before the other acquisition legs, the
// startup pass plans only the guild_bank_right write it needs, and a refused
// tab keeps the lane off long enough not to probe every tick.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -pedantic -I. tools/test_guild_order_bank_source.cpp
//       -o /tmp/test_guild_order_bank_source && /tmp/test_guild_order_bank_source

#include "forever/src/host/TbHostCraftOrderPure.h"
#include "forever/src/host/TbHostGuildOrderAccessPure.h"
#include "runtime/GuildOrderBankPolicy.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace craft = tbhost::craft_order;
namespace access = tbhost::guild_order_access;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static void TestBankBeforeTheOtherLegs()
{
    // The bank holds the missing reagent: take it before a sub-craft, an
    // auction purchase or a node.
    {
        std::vector<craft::ReagentRequirement> reqs = {
            { 2770, 2, 0, true, true, true, true },
        };
        craft::CraftReagentDecision const d = craft::DecideCraftReagentStep(reqs);
        CHECK(d.action == craft::CraftReagentAction::WithdrawBank);
        CHECK(d.reagentItemId == 2770);
        CHECK(d.missingCount == 2);
    }
    // A denied bank lane (or the setting off) falls back to the normal legs.
    {
        std::vector<craft::ReagentRequirement> reqs = {
            { 2770, 2, 0, true, true, true, false },
        };
        craft::CraftReagentDecision const d = craft::DecideCraftReagentStep(reqs);
        CHECK(d.action == craft::CraftReagentAction::CraftSub);
    }
    // Nothing missing means the target craft runs, bank stocked or not.
    {
        std::vector<craft::ReagentRequirement> reqs = {
            { 2770, 2, 2, false, false, false, true },
        };
        craft::CraftReagentDecision const d = craft::DecideCraftReagentStep(reqs);
        CHECK(d.action == craft::CraftReagentAction::CraftTarget);
    }
    // The first missing reagent decides: a later reagent's bank stock does
    // not jump ahead of it.
    {
        std::vector<craft::ReagentRequirement> reqs = {
            { 2320, 1, 0, false, false, false, false },
            { 2770, 2, 0, false, false, false, true },
        };
        craft::CraftReagentDecision const d = craft::DecideCraftReagentStep(reqs);
        CHECK(d.action == craft::CraftReagentAction::MissingReagents);
        CHECK(d.reagentItemId == 2320);
        CHECK(d.missingCount == 1);
    }
}

static void TestTabGrant()
{
    CHECK(!access::PlanBotRankTabGrant(false, true, 0, 0).write);
    CHECK(!access::PlanBotRankTabGrant(true, false, 0, 0).write);

    // Absent row: view, deposit and an unlimited slot budget.
    {
        access::BankTabGrant const g = access::PlanBotRankTabGrant(true, true, 0, 0);
        CHECK(g.write);
        CHECK(g.rights == access::kBankRightDepositItem);
        CHECK(g.slots == access::kBotRankTabSlots);
    }
    // View-only row: raise the rights, fill the missing slot budget.
    {
        access::BankTabGrant const g = access::PlanBotRankTabGrant(true, true, access::kBankRightViewTab, 0);
        CHECK(g.write);
        CHECK(g.rights == access::kBankRightDepositItem);
        CHECK(g.slots == access::kBotRankTabSlots);
    }
    // Deposit rights with a positive daily budget are already enough.
    CHECK(!access::PlanBotRankTabGrant(true, true, access::kBankRightDepositItem, 10).write);
    // A zero or negative budget is raised to unlimited.
    {
        access::BankTabGrant const g = access::PlanBotRankTabGrant(true, true, access::kBankRightDepositItem, 0);
        CHECK(g.write);
        CHECK(g.rights == access::kBankRightDepositItem);
        CHECK(g.slots == access::kBotRankTabSlots);
    }
    // Never lower: extra rights and a master-set positive limit stay.
    CHECK(!access::PlanBotRankTabGrant(true, true, 0x07, 20).write);
    {
        access::BankTabGrant const g = access::PlanBotRankTabGrant(true, true, access::kBankRightViewTab | 0x04, 20);
        CHECK(g.write);
        CHECK(g.rights == 0x07);
        CHECK(g.slots == 20);
    }
    // The core's full mask is the signed -1; a missing slot budget must not
    // write it back as 255 into the signed tinyint.
    {
        access::BankTabGrant const g = access::PlanBotRankTabGrant(true, true, 0xFF, 0);
        CHECK(g.write);
        CHECK(g.rights == -1);
        CHECK(g.slots == access::kBotRankTabSlots);
    }
}

static void TestBankLaneTiming()
{
    using namespace TortoiseBots::GuildOrders;
    CHECK(!BankLaneBlocked(false, 1000, 900));
    CHECK(!BankLaneBlocked(true, 1000, 0));
    CHECK(BankLaneBlocked(true, 1000, 900));
    CHECK(!BankLaneBlocked(true, 900 + kBankLaneRetryMs, 900));
    CHECK(BankCountFresh(500, 0) == false);
    CHECK(BankCountFresh(500, 400));
    CHECK(!BankCountFresh(400 + kBankCountCacheMs, 400));
}

int main()
{
    TestBankBeforeTheOtherLegs();
    TestTabGrant();
    TestBankLaneTiming();
    std::printf("PASS: test_guild_order_bank_source (%d checks, 0 failed)\n", checks);
    return 0;
}
