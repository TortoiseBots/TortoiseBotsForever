#pragma once

// The craft-for-hire and pool `wts` whisper words, core-free half: the command parse, the craft plan (reagents and fee),
// the reply text builders, the two trade-window checks and the occasional-offer roll. The world half is
// host/TbHostCraftWhisper.cpp; forever/tools/test_craft_whisper_pure.cpp proves these rules standalone.
#include "host/TbChatLinkPure.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tbhost
{
namespace craftwhisper
{

enum class CommandKind
{
    None,
    Usage,
    Help,
    Reset,
    Item,
};

struct Command
{
    CommandKind kind = CommandKind::None;
    std::uint32_t itemId = 0;
};

inline bool IsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline std::string_view TrimSpace(std::string_view text)
{
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last && IsSpace(text[first]))
        ++first;
    while (last > first && IsSpace(text[last - 1]))
        --last;
    return text.substr(first, last - first);
}

inline bool EqualsLower(std::string_view text, std::string_view word)
{
    if (text.size() != word.size())
        return false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        unsigned char const c = static_cast<unsigned char>(text[i]);
        char const lowered = (c >= 'A' && c <= 'Z') ? char(c + ('a' - 'A')) : char(c);
        if (lowered != word[i])
            return false;
    }
    return true;
}

// The text after the `craft` word: empty asks for usage, `?` lists the recipes, `reset` clears the plan, and a link or bare
// number names the item. Anything else is usage, never a guessed id.
inline Command ParseCommand(std::string_view tail)
{
    std::string_view const text = TrimSpace(tail);
    if (text.empty())
        return { CommandKind::Usage, 0 };
    if (EqualsLower(text, "?"))
        return { CommandKind::Help, 0 };
    if (EqualsLower(text, "reset"))
        return { CommandKind::Reset, 0 };

    std::uint32_t const link = TortoiseBots::chatlink::LinkId(text, "item");
    if (link)
        return { CommandKind::Item, link };
    std::uint32_t const bare = TortoiseBots::chatlink::BareNumber(text);
    if (bare)
        return { CommandKind::Item, bare };
    return { CommandKind::Usage, 0 };
}

// The item of a `wts` whisper: the first item link, else a bare id, else 0.
inline std::uint32_t WtsItemId(std::string_view tail)
{
    std::string_view const text = TrimSpace(tail);
    if (text.empty())
        return 0;
    std::uint32_t const link = TortoiseBots::chatlink::LinkId(text, "item");
    if (link)
        return link;
    return TortoiseBots::chatlink::BareNumber(text);
}

// The fee TB's crafting service charges: 100 copper times the item's level squared, over 40 (a level-20 item is 10 silver).
inline std::uint32_t CraftFeeCopper(std::uint32_t itemLevel, std::uint32_t requiredLevel)
{
    std::uint32_t const level = std::max(itemLevel, requiredLevel);
    return 100u * level * level / 40u;
}

// 12345 -> "1g 23s 45c"; zero -> "0"; trailing zero components are left out.
inline std::string FormatCopper(std::uint64_t copper)
{
    if (copper == 0)
        return "0";
    std::uint64_t gold = copper / 10000;
    copper %= 10000;
    std::uint64_t silver = copper / 100;
    copper %= 100;

    std::string out;
    auto append = [&out](std::uint64_t value, char suffix)
    {
        if (!out.empty())
            out.push_back(' ');
        out += std::to_string(value);
        out.push_back(suffix);
    };
    if (gold)
        append(gold, 'g');
    if (silver)
        append(silver, 's');
    if (copper)
        append(copper, 'c');
    return out;
}

inline std::string FormatReagentList(std::vector<std::string> const& entries)
{
    std::string out;
    for (std::string const& entry : entries)
    {
        if (!out.empty())
            out += ", ";
        out += entry;
    }
    return out;
}

// A one-line recipe list that fits maxBytes: entries joined by ", ", then ", and N more" when the tail was cut. The first
// entry is always kept, because a list with nothing in it says less than an overlong one.
inline std::string FormatCraftList(std::vector<std::string> const& names, std::size_t maxBytes)
{
    std::string out;
    std::size_t kept = 0;
    // Leave room for ", and 999 more".
    std::size_t const budget = maxBytes > 24 ? maxBytes - 24 : maxBytes;

    for (std::string const& name : names)
    {
        std::size_t const extra = (out.empty() ? 0 : 2) + name.size();
        if (kept > 0 && out.size() + extra > budget)
            break;
        if (!out.empty())
            out += ", ";
        out += name;
        ++kept;
    }
    if (kept < names.size())
    {
        if (!out.empty())
            out += ", ";
        out += "and " + std::to_string(names.size() - kept) + " more";
    }
    return out;
}

struct Reagent
{
    std::uint32_t itemId = 0;
    std::uint32_t need = 0;
};

struct Plan
{
    std::uint32_t itemId = 0;
    std::uint32_t spellId = 0;
    std::uint32_t feeCopper = 0;
    std::vector<Reagent> reagents;
};

struct SideItem
{
    std::uint32_t itemId = 0;
    std::uint32_t count = 0;
};

enum class TradeVerdict
{
    Wait,
    Accept,
    Refuse,
};

struct TradeCheck
{
    TradeVerdict verdict = TradeVerdict::Wait;
    std::uint32_t badItemId = 0;      // an offered stack the trade must not contain
    std::uint32_t missingItemId = 0;  // the first reagent still short
};

// The reagent hand-over window: only the plan's reagents (no money yet), all of them, then accept.
inline TradeCheck CheckReagentTrade(Plan const& plan, std::vector<SideItem> const& playerSide, std::uint64_t playerMoney)
{
    if (playerMoney != 0)
        return { TradeVerdict::Refuse, 0, 0 };

    for (SideItem const& offered : playerSide)
    {
        bool const required = std::any_of(plan.reagents.begin(), plan.reagents.end(),
            [&offered](Reagent const& reagent) { return reagent.itemId == offered.itemId; });
        if (!required)
            return { TradeVerdict::Refuse, offered.itemId, 0 };
    }

    for (Reagent const& reagent : plan.reagents)
    {
        std::uint32_t have = 0;
        for (SideItem const& offered : playerSide)
            if (offered.itemId == reagent.itemId)
                have += offered.count;
        if (have < reagent.need)
            return { TradeVerdict::Wait, 0, reagent.itemId };
    }
    return { TradeVerdict::Accept, 0, 0 };
}

// The finished-item window: the bot's item is on its side, the player offers the fee in copper and nothing else.
inline TradeCheck CheckPaymentTrade(Plan const& plan, std::vector<SideItem> const& playerSide, std::uint64_t playerMoney,
    bool botSideHasItem)
{
    if (!botSideHasItem)
        return { TradeVerdict::Wait, 0, 0 };
    for (SideItem const& offered : playerSide)
        return { TradeVerdict::Refuse, offered.itemId, 0 };
    if (playerMoney < plan.feeCopper)
        return { TradeVerdict::Wait, 0, 0 };
    return { TradeVerdict::Accept, 0, 0 };
}

struct WtsFacts
{
    bool poolBot = false;
    bool itemUseful = false;
    std::uint32_t buyPriceCopper = 0;
    std::uint32_t roll = 0;  // urand(0, 15)
};

// Roughly one offer in five, and never from an owned alt, an item the bot has no use for, or a zero price.
inline bool ShouldOfferWts(WtsFacts const& facts)
{
    return facts.poolBot && facts.itemUseful && facts.buyPriceCopper > 0 && facts.roll <= 2;
}

} // namespace craftwhisper
} // namespace tbhost
