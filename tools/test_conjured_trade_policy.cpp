// Standalone test for ai/playerbot/policy/item/ConjuredTradePolicy.h: the rank
// a mage trades for a player's level, the healthstone a warlock trades, and the
// "leave the window alone" gates (another bot, an occupied side, a served
// window, a healthstone the trader already carries).
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_conjured_trade_policy.cpp -o /tmp/test_conjured_trade
//   /tmp/test_conjured_trade

#include "../ai/playerbot/policy/item/ConjuredTradePolicy.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

namespace
{

class Spellbook
{
public:
    Spellbook(std::initializer_list<uint32_t> ids) : ids_(ids) {}
    bool operator()(uint32_t spellId) const
    {
        return std::find(ids_.begin(), ids_.end(), spellId) != ids_.end();
    }

private:
    std::vector<uint32_t> ids_;
};

using ai::ConjuredTradeFacts;
using ai::ConjuredTradePlan;
using ai::ConjuredTradeService;
using ai::PlanConjuredTrade;

ConjuredTradeFacts MageFacts(uint32_t traderLevel, bool mana = false)
{
    ConjuredTradeFacts facts;
    facts.settingOn = true;
    facts.traderIsRealPlayer = true;
    facts.botSideEmpty = true;
    facts.service = ConjuredTradeService::Mage;
    facts.traderLevel = traderLevel;
    facts.traderUsesMana = mana;
    return facts;
}

ConjuredTradeFacts WarlockFacts(uint32_t traderLevel)
{
    ConjuredTradeFacts facts;
    facts.settingOn = true;
    facts.traderIsRealPlayer = true;
    facts.botSideEmpty = true;
    facts.service = ConjuredTradeService::Warlock;
    facts.traderLevel = traderLevel;
    return facts;
}

} // namespace

int main()
{
    std::cout << "Starting conjured trade policy tests...\n";

    Spellbook const allFood({ 587, 597, 990, 6129, 10144, 10145, 28612 });
    Spellbook const allWater({ 5504, 5505, 5506, 6127, 10138, 10139, 10140 });
    Spellbook const allStones({ 6201, 6202, 5699, 11729, 11730 });

    // 1. Food rank follows the created item's required level.
    CHECK(PlanConjuredTrade(MageFacts(1), allFood).foodItem == 5349);
    CHECK(PlanConjuredTrade(MageFacts(4), allFood).foodItem == 5349);
    CHECK(PlanConjuredTrade(MageFacts(5), allFood).foodItem == 1113);
    CHECK(PlanConjuredTrade(MageFacts(14), allFood).foodItem == 1113);
    CHECK(PlanConjuredTrade(MageFacts(15), allFood).foodItem == 1114);
    CHECK(PlanConjuredTrade(MageFacts(25), allFood).foodItem == 1487);
    CHECK(PlanConjuredTrade(MageFacts(35), allFood).foodItem == 8075);
    CHECK(PlanConjuredTrade(MageFacts(45), allFood).foodItem == 8076);
    CHECK(PlanConjuredTrade(MageFacts(55), allFood).foodItem == 22895);
    CHECK(PlanConjuredTrade(MageFacts(60), allFood).foodItem == 22895);
    std::cout << "  [PASS] food rank follows the player's level\n";

    // 2. Water rank, only for a mana user.
    CHECK(!PlanConjuredTrade(MageFacts(60, false), allWater).waterItem);
    for (uint32_t level : { 1u, 5u, 15u, 25u, 35u, 45u, 55u })
    {
        ConjuredTradePlan const noFood = PlanConjuredTrade(MageFacts(level, true), allWater);
        CHECK(noFood.foodItem == 0);
        CHECK(noFood.waterItem != 0);
    }
    CHECK(PlanConjuredTrade(MageFacts(1, true), allWater).waterItem == 5350);
    CHECK(PlanConjuredTrade(MageFacts(5, true), allWater).waterItem == 2288);
    CHECK(PlanConjuredTrade(MageFacts(60, true), allWater).waterItem == 8079);
    std::cout << "  [PASS] water rank is level-capped and mana-only\n";

    // 3. Only spells the bot knows; a low-level bot keeps its low rank.
    Spellbook const lowMage({ 587, 5504 });
    ConjuredTradePlan const low = PlanConjuredTrade(MageFacts(60, true), lowMage);
    CHECK(low.foodItem == 5349);
    CHECK(low.waterItem == 5350);
    Spellbook const noSpells({});
    CHECK(!PlanConjuredTrade(MageFacts(60, true), noSpells).Any());
    std::cout << "  [PASS] rank is capped by the bot's spellbook\n";

    // 4. Warlock healthstone rank and Improved Healthstone variants.
    CHECK(PlanConjuredTrade(WarlockFacts(1), allStones).healthstoneItem == 5512);
    CHECK(PlanConjuredTrade(WarlockFacts(12), allStones).healthstoneItem == 5511);
    CHECK(PlanConjuredTrade(WarlockFacts(24), allStones).healthstoneItem == 5509);
    CHECK(PlanConjuredTrade(WarlockFacts(36), allStones).healthstoneItem == 5510);
    CHECK(PlanConjuredTrade(WarlockFacts(48), allStones).healthstoneItem == 9421);
    CHECK(PlanConjuredTrade(WarlockFacts(60), allStones).healthstoneItem == 9421);

    ConjuredTradeFacts improved = WarlockFacts(60);
    improved.improvedHealthstone1 = true;
    CHECK(PlanConjuredTrade(improved, allStones).healthstoneItem == 19012);
    improved.improvedHealthstone2 = true;
    CHECK(PlanConjuredTrade(improved, allStones).healthstoneItem == 19013);

    // A trader who already carries a healthstone gets no second one.
    ConjuredTradeFacts carried = WarlockFacts(60);
    carried.traderCarriesHealthstone = true;
    CHECK(!PlanConjuredTrade(carried, allStones).Any());
    std::cout << "  [PASS] healthstone rank, improvement and carried-stone rule\n";

    // 5. Leave the window alone: another bot, an item already placed, a window
    //    already served, the setting off, another class.
    ConjuredTradeFacts facts = MageFacts(60, true);
    facts.traderIsRealPlayer = false;
    CHECK(!PlanConjuredTrade(facts, allFood).Any());

    facts = MageFacts(60, true);
    facts.botSideEmpty = false;
    CHECK(!PlanConjuredTrade(facts, allFood).Any());

    facts = MageFacts(60, true);
    facts.alreadyServedThisWindow = true;
    CHECK(!PlanConjuredTrade(facts, allFood).Any());

    facts = MageFacts(60, true);
    facts.settingOn = false;
    CHECK(!PlanConjuredTrade(facts, allFood).Any());

    facts = MageFacts(60, true);
    facts.service = ConjuredTradeService::None;
    CHECK(!PlanConjuredTrade(facts, allFood).Any());
    std::cout << "  [PASS] an occupied, served or bot-only window gets nothing\n";

    // 6. Healthstone item recognition covers every rank and variant.
    for (ai::ConjuredStoneRow const& row : ai::kHealthstoneRanks)
    {
        CHECK(ai::IsHealthstoneItem(row.baseItem));
        CHECK(ai::IsHealthstoneItem(row.improved1Item));
        CHECK(ai::IsHealthstoneItem(row.improved2Item));
    }
    CHECK(!ai::IsHealthstoneItem(5349));
    CHECK(!ai::IsHealthstoneItem(2288));
    std::cout << "  [PASS] healthstone item recognition\n";

    std::cout << "PASS test_conjured_trade_policy\n";
    return 0;
}
