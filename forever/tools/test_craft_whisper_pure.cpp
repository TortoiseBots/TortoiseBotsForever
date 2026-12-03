// Standalone test of the `craft`/`wts` whisper rules (forever/src/host/TbCraftWhisperPure.h): the command parse, the plan fee
// and reply text, the two trade-window checks and the occasional-offer roll. Core-free: no game headers, no fake prelude.

#include "forever/src/host/TbCraftWhisperPure.h"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace tbhost::craftwhisper;

int main()
{
    int checks = 0;
    auto ok = [&](bool cond)
    {
        assert(cond);
        ++checks;
    };

    // 1. The craft words: usage, help, reset, a link and a bare id.
    {
        Command const empty = ParseCommand("   ");
        ok(empty.kind == CommandKind::Usage);

        ok(ParseCommand("?").kind == CommandKind::Help);
        ok(ParseCommand("  ?  ").kind == CommandKind::Help);
        ok(ParseCommand("RESET").kind == CommandKind::Reset);
        ok(ParseCommand("Reset").kind == CommandKind::Reset);

        Command const bare = ParseCommand(" 2568 ");
        ok(bare.kind == CommandKind::Item && bare.itemId == 2568);

        Command const linked = ParseCommand("|cff9d9d9d|Hitem:2568:0:0:0:0:0:0:0|h[Linen Bag]|h|r");
        ok(linked.kind == CommandKind::Item && linked.itemId == 2568);

        ok(ParseCommand("Linen Bag").kind == CommandKind::Usage);
        ok(ParseCommand("craft 2568").kind == CommandKind::Usage);
    }

    // 2. The wts item: link first, then a bare id.
    {
        ok(WtsItemId("|Hitem:2589:0:0:0:0:0:0:0|h[Linen Cloth]|h") == 2589);
        ok(WtsItemId("2589") == 2589);
        ok(WtsItemId("hello") == 0);
        ok(WtsItemId("") == 0);
    }

    // 3. The fee TB charges: 2.5 copper per level squared, the highest of item and required level.
    {
        ok(CraftFeeCopper(0, 0) == 0);
        ok(CraftFeeCopper(1, 0) == 2);
        ok(CraftFeeCopper(20, 0) == 1000);
        ok(CraftFeeCopper(0, 20) == 1000);
        ok(CraftFeeCopper(40, 30) == 4000);
    }

    // 4. Money text.
    {
        ok(FormatCopper(0) == "0");
        ok(FormatCopper(5) == "5c");
        ok(FormatCopper(100) == "1s");
        ok(FormatCopper(150) == "1s 50c");
        ok(FormatCopper(10000) == "1g");
        ok(FormatCopper(12345) == "1g 23s 45c");
    }

    // 5. Reply text: the reagent list, and a recipe list that stays inside its byte budget.
    {
        ok(FormatReagentList({}) == "");
        ok(FormatReagentList({ "[Linen Cloth]x3", "[Coarse Thread]" }) == "[Linen Cloth]x3, [Coarse Thread]");

        std::vector<std::string> const all = { "[A]", "[B]", "[C]" };
        ok(FormatCraftList(all, 200) == "[A], [B], [C]");
        std::string const cut = FormatCraftList(all, 10);
        ok(cut.substr(0, 3) == "[A]");
        ok(cut.find("and 1 more") != std::string::npos);
    }

    // 6. The reagent window: only the plan's reagents, all of them, no money.
    Plan plan;
    plan.itemId = 2568;
    plan.spellId = 1;
    plan.feeCopper = 1000;
    plan.reagents = { { 2589, 3 }, { 2320, 1 } };
    {
        TradeCheck const partial = CheckReagentTrade(plan, { { 2589, 2 } }, 0);
        ok(partial.verdict == TradeVerdict::Wait && partial.missingItemId == 2589);

        TradeCheck const full = CheckReagentTrade(plan, { { 2589, 3 }, { 2320, 1 } }, 0);
        ok(full.verdict == TradeVerdict::Accept);

        TradeCheck const split = CheckReagentTrade(plan, { { 2589, 2 }, { 2589, 1 }, { 2320, 1 } }, 0);
        ok(split.verdict == TradeVerdict::Accept);

        TradeCheck const extra = CheckReagentTrade(plan, { { 2589, 3 }, { 2320, 1 }, { 2592, 1 } }, 0);
        ok(extra.verdict == TradeVerdict::Refuse && extra.badItemId == 2592);

        TradeCheck const money = CheckReagentTrade(plan, { { 2589, 3 }, { 2320, 1 } }, 1);
        ok(money.verdict == TradeVerdict::Refuse);
    }

    // 7. The fee window: the item on the bot's side, the fee in money, and nothing else.
    {
        ok(CheckPaymentTrade(plan, {}, 1000, false).verdict == TradeVerdict::Wait);
        ok(CheckPaymentTrade(plan, {}, 999, true).verdict == TradeVerdict::Wait);
        ok(CheckPaymentTrade(plan, {}, 1000, true).verdict == TradeVerdict::Accept);
        ok(CheckPaymentTrade(plan, {}, 5000, true).verdict == TradeVerdict::Accept);

        TradeCheck const item = CheckPaymentTrade(plan, { { 2589, 1 } }, 1000, true);
        ok(item.verdict == TradeVerdict::Refuse && item.badItemId == 2589);
    }

    // 8. The pool offer: a pool bot, a useful item, a price, and the low roll only.
    {
        WtsFacts facts;
        ok(!ShouldOfferWts(facts));

        facts.poolBot = true;
        facts.itemUseful = true;
        facts.buyPriceCopper = 120;
        for (std::uint32_t roll = 0; roll <= 15; ++roll)
        {
            facts.roll = roll;
            ok(ShouldOfferWts(facts) == (roll <= 2));
        }
        facts.roll = 0;
        facts.itemUseful = false;
        ok(!ShouldOfferWts(facts));
        facts.itemUseful = true;
        facts.buyPriceCopper = 0;
        ok(!ShouldOfferWts(facts));
        facts.buyPriceCopper = 120;
        facts.poolBot = false;
        ok(!ShouldOfferWts(facts));
    }

    std::cout << "OK test_craft_whisper_pure " << checks << " checks" << std::endl;
    return 0;
}
