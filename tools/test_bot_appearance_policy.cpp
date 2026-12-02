// Standalone test for the new bot's appearance picker
// (forever/src/host/TbBotAppearancePure.h, used by TbBotMgr.cpp's RollAppearance).
// The DB2 tables themselves are the core's; this checks the decision made on
// top of them: one choice per usable option group, sorted by option id, no
// group without choices, and duplicates merged into one pick.
//
// Build and run from the repo root:
//   g++ -std=c++17 -Wall -Wextra tools/test_bot_appearance_policy.cpp -o /tmp/test_bot_appearance_policy
//   /tmp/test_bot_appearance_policy
#include "../forever/src/host/TbBotAppearancePure.h"

#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <vector>

namespace
{
    int checks = 0;

    void Check(bool ok, char const* expr, int line)
    {
        ++checks;
        if (!ok)
        {
            std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
            std::exit(1);
        }
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace appearance = tbhost::appearance;

namespace
{
// The option groups one race/gender would offer: a variable number, one group
// with no usable choice sometimes, and a duplicate option when the model is
// shared with the parent race (the core appends both lists).
std::vector<appearance::OptionChoices> GroupsFor(uint8_t race, uint8_t gender, bool withEmptyGroup)
{
    std::vector<appearance::OptionChoices> groups;
    std::size_t const groupCount = 3 + (race + gender) % 4;
    for (std::size_t i = 0; i < groupCount; ++i)
    {
        appearance::OptionChoices group;
        group.optionId = uint32_t(100 * (i + 1) + race * 10 + gender);
        std::size_t const choiceCount = 1 + (race + gender + i) % 5;
        for (std::size_t c = 0; c < choiceCount; ++c)
            group.choiceIds.push_back(uint32_t(group.optionId * 10 + c));
        groups.push_back(std::move(group));
    }
    if (withEmptyGroup)
    {
        appearance::OptionChoices unusable;
        unusable.optionId = uint32_t(9000 + race * 10 + gender);
        groups.push_back(std::move(unusable));
    }
    if (race % 2 == 0)
        groups.push_back(groups.front()); // the same option listed again for a shared model
    return groups;
}
} // namespace

int main()
{
    // Every race and both genders: one valid choice per group that has choices.
    for (uint8_t race = 1; race <= 11; ++race)
    {
        for (uint8_t gender = 0; gender <= 1; ++gender)
        {
            std::vector<appearance::OptionChoices> const groups = GroupsFor(race, gender, true);
            std::size_t usable = 0;
            std::vector<uint32_t> counted;
            for (appearance::OptionChoices const& group : groups)
            {
                if (group.choiceIds.empty())
                    continue;
                bool const alreadyCounted = std::find(counted.begin(), counted.end(), group.optionId) != counted.end();
                if (!alreadyCounted)
                {
                    counted.push_back(group.optionId);
                    ++usable;
                }
            }

            std::size_t seenUsable = 0;
            auto roll = [&](std::size_t count)
            {
                ++seenUsable;
                CHECK(count > 0);
                return std::size_t(0);
            };
            std::vector<appearance::Choice> const picked = appearance::PickOnePerGroup(groups, roll);

            CHECK(seenUsable == usable);
            CHECK(appearance::IsCompleteChoiceSet(picked, groups));
            for (appearance::Choice const& choice : picked)
                CHECK(choice.optionId != uint32_t(9000 + race * 10 + gender)); // the group without choices is never included
        }
    }
    std::printf("  [PASS] every race and gender yields one valid choice per usable group\n");

    // No data at all (the core has no options for the race/gender): nothing is picked, and creation keeps the default look.
    CHECK(appearance::PickOnePerGroup({}, [](std::size_t) { return std::size_t(0); }).empty());
    CHECK(appearance::IsCompleteChoiceSet({}, {}));
    std::printf("  [PASS] no groups yields no choices\n");

    // A choice is rolled inside the group, and the result keeps option order even when the groups do not.
    std::vector<appearance::OptionChoices> groups = {
        { 30, { 301, 302, 303 } },
        { 10, { 101 } },
        { 20, {} },
    };
    std::vector<appearance::Choice> const picked = appearance::PickOnePerGroup(groups, [](std::size_t count)
    {
        CHECK(count == 1 || count == 3);
        return count - 1;
    });
    CHECK(picked.size() == 2);
    CHECK(picked[0].optionId == 10 && picked[0].choiceId == 101);
    CHECK(picked[1].optionId == 30 && picked[1].choiceId == 303);
    CHECK(appearance::IsCompleteChoiceSet(picked, groups));
    std::printf("  [PASS] roll lands inside the group and the set is sorted by option\n");

    // A shared model lists the same option twice; the core refuses an option sent twice, so the picker merges the copies.
    std::vector<appearance::OptionChoices> duplicates = {
        { 7, { 71 } },
        { 7, { 72 } },
    };
    bool sawSecondCopy = false;
    for (int i = 0; i < 64; ++i)
    {
        std::vector<appearance::Choice> const one = appearance::PickOnePerGroup(duplicates, [&](std::size_t count)
        {
            CHECK(count == 2);
            return std::size_t(i) % count;
        });
        CHECK(one.size() == 1);
        CHECK(one[0].optionId == 7);
        CHECK(one[0].choiceId == 71 || one[0].choiceId == 72);
        sawSecondCopy = sawSecondCopy || one[0].choiceId == 72;
    }
    CHECK(sawSecondCopy);
    std::printf("  [PASS] duplicate option groups are merged into one pick\n");

    // The validator refuses a broken set: a choice the group never offered, an unsorted set, a missing group, a repeated option.
    std::vector<appearance::OptionChoices> const offered = {
        { 1, { 11, 12 } },
        { 2, { 21 } },
        { 3, {} },
    };
    CHECK(appearance::IsCompleteChoiceSet({ { 1, 11 }, { 2, 21 } }, offered));
    CHECK(!appearance::IsCompleteChoiceSet({ { 1, 99 }, { 2, 21 } }, offered));
    CHECK(!appearance::IsCompleteChoiceSet({ { 2, 21 }, { 1, 11 } }, offered));
    CHECK(!appearance::IsCompleteChoiceSet({ { 1, 11 } }, offered));
    CHECK(!appearance::IsCompleteChoiceSet({ { 1, 11 }, { 2, 21 }, { 3, 31 } }, offered));
    CHECK(!appearance::IsCompleteChoiceSet({ { 1, 11 }, { 1, 12 }, { 2, 21 } }, offered));
    std::printf("  [PASS] the validator refuses a choice, order or group the data does not allow\n");

    std::printf("%d checks passed\n", checks);
    return 0;
}
