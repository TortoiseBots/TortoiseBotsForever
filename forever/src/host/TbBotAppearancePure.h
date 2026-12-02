// Core-free decisions for a new bot's appearance (forever/src/TbBotMgr.cpp
// fills CharacterCreateInfo::Customizations with the result).
//
// ForeverCore draws a character's look from its ChrCustomization data: one
// option group per appearance feature the race and gender have (skin, face,
// hair style, hair colour, ...) and one choice inside each. A group the model
// does not have is absent from its option list, and a group whose every choice
// is ruled out for the race or class has nothing to pick. The core's own
// appearance check wants one choice per option, sorted by option id and each
// option at most once (WorldSession::ValidateAppearance), so the picker returns
// exactly that: one random choice per usable group, in option order.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace tbhost
{
namespace appearance
{

struct Choice
{
    uint32_t optionId = 0;
    uint32_t choiceId = 0;
};

// One option group with the choices that are usable for this race, class and
// gender. An empty list means nothing may be picked for the group.
struct OptionChoices
{
    uint32_t optionId = 0;
    std::vector<uint32_t> choiceIds;
};

// `roll(n)` returns a zero-based index below n; n is never zero.
template <typename Roll>
std::vector<Choice> PickOnePerGroup(std::vector<OptionChoices> groups, Roll&& roll)
{
    std::sort(groups.begin(), groups.end(), [](OptionChoices const& left, OptionChoices const& right)
    {
        return left.optionId < right.optionId;
    });

    std::vector<Choice> picked;
    for (std::size_t i = 0; i < groups.size();)
    {
        // The same option can be listed twice for a race that shares its model with another race (the core's own list appends
        // both), and the appearance check refuses an option sent twice: pick once from the choices of every copy.
        std::size_t end = i + 1;
        while (end < groups.size() && groups[end].optionId == groups[i].optionId)
            ++end;

        std::vector<uint32_t> choices;
        for (std::size_t copy = i; copy < end; ++copy)
            choices.insert(choices.end(), groups[copy].choiceIds.begin(), groups[copy].choiceIds.end());

        if (!choices.empty())
            picked.push_back({ groups[i].optionId, choices[roll(choices.size())] });

        i = end;
    }
    return picked;
}

// True when the set holds exactly one choice per usable group, in ascending
// option id, and every choice is one the group offered.
inline bool IsCompleteChoiceSet(std::vector<Choice> const& choices, std::vector<OptionChoices> const& groups)
{
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        if (i && choices[i - 1].optionId >= choices[i].optionId)
            return false;

        bool optionSeen = false;
        bool choiceSeen = false;
        for (OptionChoices const& group : groups)
        {
            if (group.optionId != choices[i].optionId)
                continue;
            optionSeen = true;
            if (std::find(group.choiceIds.begin(), group.choiceIds.end(), choices[i].choiceId) != group.choiceIds.end())
            {
                choiceSeen = true;
                break;
            }
        }
        if (!optionSeen || !choiceSeen)
            return false;
    }

    for (OptionChoices const& group : groups)
    {
        if (group.choiceIds.empty())
            continue;
        auto const found = std::find_if(choices.begin(), choices.end(), [&group](Choice const& choice)
        {
            return choice.optionId == group.optionId;
        });
        if (found == choices.end())
            return false;
    }
    return true;
}

} // namespace appearance
} // namespace tbhost
