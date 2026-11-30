// The failure feedback of a bot, core-free so tools/ can check it: which engine trigger a failed buy or a failed
// equip/inventory change raises, and which of those triggers a poll answers. The host fills the values from the
// session's captured packets (forever/src/TbBotSession.cpp) and the poll raises the trigger (host/TbFeedback.h).
//
// The numbers are the core's own BuyResult members (ForeverCore src/server/game/Entities/Item/ItemDefines.h). The
// poll's translation unit asserts that they still equal the enum, so a core renumber fails the build instead of
// whispering the wrong reason.
#pragma once

#include <cstdint>
#include <string_view>

namespace tbhost
{
namespace feedback
{
// BuyResult: BUY_ERR_NOT_ENOUGHT_MONEY and BUY_ERR_REPUTATION_REQUIRE.
constexpr uint8_t kBuyNotEnoughMoney = 2;
constexpr uint8_t kBuyReputationRequire = 12;

// The engine trigger names of the default strategy's rows (WorldPacketHandlerStrategy.cpp and its packet table).
constexpr char const* kNotEnoughMoneyTrigger = "not enough money";
constexpr char const* kNotEnoughReputationTrigger = "not enough reputation";
constexpr char const* kInventoryChangeTrigger = "inventory change failure";
constexpr char const* kCannotEquipTrigger = "cannot equip";

// The engine trigger a buy failure raises, or nullptr for the results no line covers (item sold out, vendor too far).
inline char const* BuyFailureTrigger(uint8_t result)
{
    if (result == kBuyNotEnoughMoney)
        return kNotEnoughMoneyTrigger;
    if (result == kBuyReputationRequire)
        return kNotEnoughReputationTrigger;
    return nullptr;
}

// Which trigger the poll of a captured failure answers. The names are the engine keys of the default strategy, so a
// rename there and here is one change.
enum class FailurePoll
{
    None,
    BuyNotEnoughMoney,
    BuyNotEnoughReputation,
    InventoryChange,
};

inline FailurePoll PollFor(char const* triggerName)
{
    if (!triggerName)
        return FailurePoll::None;
    std::string_view const name(triggerName);
    if (name == kNotEnoughMoneyTrigger)
        return FailurePoll::BuyNotEnoughMoney;
    if (name == kNotEnoughReputationTrigger)
        return FailurePoll::BuyNotEnoughReputation;
    // Two rows for the same packet: `inventory change failure` is the pass-through of the default strategy, `cannot
    // equip` the row that names `tell cannot equip`. Whichever checks first takes the notice; both run the same action.
    if (name == kInventoryChangeTrigger || name == kCannotEquipTrigger)
        return FailurePoll::InventoryChange;
    return FailurePoll::None;
}
}
}
