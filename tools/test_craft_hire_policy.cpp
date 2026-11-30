// Craft-for-hire policy: plan refusals, the reagent hand-over check, the
// craft list and the pool bot's occasional buy offer.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_craft_hire_policy.cpp -o /tmp/test_craft_hire_policy
//   /tmp/test_craft_hire_policy

#include "../ai/playerbot/policy/profession/CraftHirePolicy.h"

#include <cstdio>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        return 1; \
    } \
} while (0)

using namespace ai::crafthire;

namespace
{
RecipeFacts ValidFacts()
{
    RecipeFacts facts;
    facts.itemId = 2996;
    facts.spellId = 2963;
    facts.fee = 2500;
    facts.knownRecipe = true;
    facts.hasTool = true;
    facts.freeBagSlots = 6;
    facts.reagents = {
        { 2589, 2, true, false },   // Linen Cloth
        { 2320, 1, true, false },   // Coarse Thread
    };
    return facts;
}
} // namespace

int main()
{
    // A known recipe with a tool, a station and room plans cleanly and keeps
    // the reagent counts and the fee.
    {
        CraftPlan plan;
        CHECK(DecidePlan(ValidFacts(), plan) == PlanRefusal::None);
        CHECK(plan.itemId == 2996);
        CHECK(plan.spellId == 2963);
        CHECK(plan.fee == 2500);
        CHECK(plan.reagents.size() == 2);
        CHECK(plan.reagents[0].itemId == 2589);
        CHECK(plan.reagents[0].count == 2);
        CHECK(std::string(PlanRefusalCode(PlanRefusal::None)) == "ok");
    }

    // An unknown item or recipe is refused first.
    {
        RecipeFacts facts = ValidFacts();
        facts.knownRecipe = false;
        CraftPlan plan;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::NoRecipe);
        CHECK(plan.itemId == 0);
        CHECK(std::string(PlanRefusalCode(PlanRefusal::NoRecipe)) == "no-recipe");
        CHECK(std::string(PlanRefusalText(PlanRefusal::NoRecipe)) == "I cannot craft this.");
    }

    // A recipe with no reagent list is not a trade-skill craft.
    {
        RecipeFacts facts = ValidFacts();
        facts.reagents.clear();
        CraftPlan plan;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::NoReagents);
    }

    // A missing tool or station refuses before any trade.
    {
        RecipeFacts facts = ValidFacts();
        facts.hasTool = false;
        CraftPlan plan;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::ToolMissing);
        CHECK(std::string(PlanRefusalCode(PlanRefusal::ToolMissing)) == "tool");

        facts = ValidFacts();
        facts.hasSkill = false;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::SkillTooLow);
        CHECK(std::string(PlanRefusalCode(PlanRefusal::SkillTooLow)) == "skill");

        facts = ValidFacts();
        facts.requiresFocus = true;
        facts.hasFocus = false;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::FocusMissing);
        CHECK(std::string(PlanRefusalCode(PlanRefusal::FocusMissing)) == "station");

        facts.hasFocus = true;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::None);
    }

    // A soulbound reagent cannot be handed over; a guild order's reagent is
    // never consumed for a hire.
    {
        RecipeFacts facts = ValidFacts();
        facts.reagents[0].tradeable = false;
        CraftPlan plan;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::UntradeableReagent);
        CHECK(std::string(PlanRefusalCode(PlanRefusal::UntradeableReagent)) == "untradeable");

        facts = ValidFacts();
        facts.reagents[1].protectedByOrder = true;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::ProtectedReagent);
        CHECK(std::string(PlanRefusalCode(PlanRefusal::ProtectedReagent)) == "protected");
    }

    // The plan needs one free slot per reagent stack plus the finished item.
    {
        RecipeFacts facts = ValidFacts();
        facts.freeBagSlots = 2;
        CraftPlan plan;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::FullBags);
        CHECK(std::string(PlanRefusalCode(PlanRefusal::FullBags)) == "bags");

        facts.freeBagSlots = 3;
        CHECK(DecidePlan(facts, plan) == PlanRefusal::None);
    }

    // The player's side covers every reagent; whole stacks are normal and a
    // shortfall names the first missing reagent.
    {
        std::vector<ReagentNeed> const required = {
            { 2589, 4, true, false },
            { 2320, 1, true, false },
        };
        OfferCheck covered = CheckReagentOffer(required, { { 2589, 20 }, { 2320, 5 } });
        CHECK(covered.complete);
        CHECK(covered.missingItemId == 0);

        OfferCheck exact = CheckReagentOffer(required, { { 2589, 4 }, { 2320, 1 } });
        CHECK(exact.complete);

        OfferCheck shortfall = CheckReagentOffer(required, { { 2589, 3 }, { 2320, 1 } });
        CHECK(!shortfall.complete);
        CHECK(shortfall.missingItemId == 2589);
        CHECK(shortfall.missingCount == 1);

        OfferCheck empty = CheckReagentOffer(required, {});
        CHECK(!empty.complete);
        CHECK(empty.missingItemId == 2589);
        CHECK(empty.missingCount == 4);

        // An unrelated extra item is ignored; it does not make the offer short.
        OfferCheck withExtra = CheckReagentOffer(required, { { 2589, 4 }, { 2320, 1 }, { 4536, 1 } });
        CHECK(withExtra.complete);
    }

    // `craft ?`: one entry per item, in discovery order, capped.
    {
        std::vector<std::uint32_t> const recipes = { 2996, 2997, 2996, 0, 2998, 2997, 2999 };
        std::vector<std::uint32_t> const unique = UniqueCraftItems(recipes, 10);
        CHECK(unique.size() == 4);
        CHECK(unique[0] == 2996);
        CHECK(unique[1] == 2997);
        CHECK(unique[2] == 2998);
        CHECK(unique[3] == 2999);

        std::vector<std::uint32_t> const capped = UniqueCraftItems(recipes, 2);
        CHECK(capped.size() == 2);
        CHECK(capped[0] == 2996);
        CHECK(capped[1] == 2997);

        CHECK(UniqueCraftItems({}, 5).empty());
        CHECK(UniqueCraftItems({ 0, 0 }, 5).empty());
    }

    // The pool bot offers about one ask in five, only for a useful item with
    // a real price.
    {
        CHECK(ShouldOfferBuy(0, true, 100));
        CHECK(ShouldOfferBuy(1, true, 100));
        CHECK(ShouldOfferBuy(2, true, 100));
        CHECK(!ShouldOfferBuy(3, true, 100));
        CHECK(!ShouldOfferBuy(15, true, 100));
        CHECK(!ShouldOfferBuy(0, false, 100));
        CHECK(!ShouldOfferBuy(0, true, 0));

        int offers = 0;
        for (std::uint32_t roll = 0; roll <= 15; ++roll)
            if (ShouldOfferBuy(roll, true, 100))
                ++offers;
        CHECK(offers == 3);
    }

    std::printf("test_craft_hire_policy: all checks passed\n");
    return 0;
}
