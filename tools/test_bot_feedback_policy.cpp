// Standalone check for forever/src/host/TbFeedbackPure.h (the failed buy / equip feedback):
//   g++ -std=c++17 -Wall -Wextra -Werror tools/test_bot_feedback_policy.cpp -o /tmp/test_bot_feedback_policy && /tmp/test_bot_feedback_policy
// The numbers are the core's BuyResult values; the module asserts them against the enum, this test pins the mapping
// the poll and the whisper depend on.
#include "../forever/src/host/TbFeedbackPure.h"

#include <cstdlib>
#include <iostream>
#include <string>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace tbhost::feedback;

static std::string const& TriggerOf(std::uint8_t result)
{
    char const* trigger = BuyFailureTrigger(result);
    static std::string const none = "<none>";
    static std::string text;
    text = trigger ? trigger : none;
    return text;
}

int main()
{
    // BuyResult in the core's ItemDefines.h.
    CHECK(kBuyNotEnoughMoney == 2);
    CHECK(kBuyReputationRequire == 12);

    CHECK(TriggerOf(2) == "not enough money");
    CHECK(TriggerOf(12) == "not enough reputation");

    // Every other buy failure has no whisper line: sold out, too far, carry limit, rank, unknown, the success value.
    for (std::uint8_t result : { 0, 1, 4, 5, 7, 8, 11, 13, 255 })
        CHECK(TriggerOf(result) == "<none>");

    // Which row the poll answers.
    CHECK(PollFor("not enough money") == FailurePoll::BuyNotEnoughMoney);
    CHECK(PollFor("not enough reputation") == FailurePoll::BuyNotEnoughReputation);
    CHECK(PollFor("inventory change failure") == FailurePoll::InventoryChange);
    // The default strategy's other row for the same packet, so `tell cannot equip` is reachable too.
    CHECK(PollFor("cannot equip") == FailurePoll::InventoryChange);

    // Not feedback rows: the trigger names of other packet rows and an empty name.
    CHECK(PollFor("receive text emote") == FailurePoll::None);
    CHECK(PollFor("ready check") == FailurePoll::None);
    CHECK(PollFor("") == FailurePoll::None);
    CHECK(PollFor(nullptr) == FailurePoll::None);

    std::cout << "test_bot_feedback_policy: ok\n";
    return 0;
}
