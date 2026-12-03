// Core-free rules for the `sendmail` and `trade <money>` whispers and `.bot trade <money>`
// (forever/src/host/TbHostMail.cpp, forever/src/host/TbAddonTrade.cpp). Tested standalone by
// forever/tools/test_mail_trade.cpp.
#pragma once

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace TortoiseBots
{
namespace mail
{
// The core's postage for one letter with or without attachments: 30 copper. A bot must be
// able to pay it on top of any money it encloses.
inline constexpr std::uint64_t kPostage = 30;
inline constexpr std::uint64_t kMaxCopper = 2147483647; // the core's MAX_MONEY_AMOUNT

inline std::string_view TrimWide(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
    return text;
}

// `10g`, `10g5s`, `5s20c` or a bare copper count. Only the last money token is read: the
// caller passes the token it means. A malformed tail or an amount the core cannot hold is
// not money.
inline bool ParseMoney(std::string_view text, std::uint64_t& copper)
{
    text = TrimWide(text);
    copper = 0;
    if (text.empty())
        return false;

    std::uint64_t total = 0;
    std::uint64_t part = 0;
    bool sawDigit = false;
    bool sawUnit = false;
    for (char c : text)
    {
        if (std::isdigit(static_cast<unsigned char>(c)))
        {
            part = part * 10 + static_cast<std::uint64_t>(c - '0');
            if (part > kMaxCopper)
                return false;
            sawDigit = true;
            continue;
        }
        std::uint64_t unit = 0;
        if (c == 'g' || c == 'G')
            unit = 10000;
        else if (c == 's' || c == 'S')
            unit = 100;
        else if (c == 'c' || c == 'C')
            unit = 1;
        else
            return false;
        if (!sawDigit)
            return false;
        total += part * unit;
        if (total > kMaxCopper)
            return false;
        part = 0;
        sawDigit = false;
        sawUnit = true;
    }

    if (!sawDigit && !sawUnit)
        return false;
    if (sawDigit)
        total += part;
    copper = total;
    return copper > 0;
}

struct SendMailArgs
{
    bool valid = false;
    std::string recipient;
    std::uint64_t copper = 0;
    bool hasItem = false;
    std::uint32_t itemId = 0;
};

// `sendmail <recipient> <item link|money>`: the recipient is the first word; the rest is one
// item link or one amount of money.
inline SendMailArgs ParseSendMailArgs(std::string_view args)
{
    SendMailArgs out;
    std::string_view const text = TrimWide(args);
    std::size_t end = 0;
    while (end < text.size() && !std::isspace(static_cast<unsigned char>(text[end])))
        ++end;
    if (end == 0)
        return out;

    out.recipient.assign(text.substr(0, end));
    std::string_view const rest = TrimWide(text.substr(end));
    if (rest.empty())
    {
        out.valid = true;
        return out;
    }

    std::size_t const link = rest.find("Hitem:");
    if (link != std::string_view::npos)
    {
        std::size_t pos = link + 6;
        std::uint64_t id = 0;
        std::size_t digits = 0;
        while (pos < rest.size() && std::isdigit(static_cast<unsigned char>(rest[pos])) && digits < 9)
        {
            id = id * 10 + static_cast<std::uint64_t>(rest[pos] - '0');
            ++pos;
            ++digits;
        }
        if (digits > 0)
        {
            out.valid = true;
            out.hasItem = true;
            out.itemId = static_cast<std::uint32_t>(id);
        }
        return out;
    }

    if (ParseMoney(rest, out.copper))
        out.valid = true;
    return out;
}

enum class Refusal
{
    None,
    Invalid,
    NoMailbox,
    NoContent,
    NotInBags,
    Soulbound,
    Conjured,
    GuildStock,
    PoolMoney,
    NotEnoughMoney,
    NoPrice,
};

// What the world half reads before the verdict: the mailbox, the bot's purse, the chosen item
// and, for a restricted purse, the COD price its own sale rule gives the stack.
struct MailFacts
{
    bool atMailbox = false;
    bool poolPurse = false;
    std::uint64_t botMoney = 0;
    bool itemFound = false;
    bool soulbound = false;
    bool conjured = false;
    bool guildStock = false;
    std::uint64_t codPrice = 0;
};

// Only the pool's own bot — a pool login nobody owns and nobody has claimed into a guild — has a purse
// that is not a player's to give away: it never encloses money and sells items cash-on-delivery. An
// owner's alt and a claimed guild bot answer to a player and mail like one; guild-order stock is
// refused for every bot before this rule.
inline bool PoolPurseRestricted(bool poolBot, bool owned, bool claimed)
{
    return poolBot && !owned && !claimed;
}

struct MailPlan
{
    Refusal refusal = Refusal::None;
    std::uint64_t copper = 0;
    std::uint64_t cod = 0;
};

// The order of the checks is the order the player is answered in: usage, mailbox, content,
// then the item/money rules. A restricted purse never encloses money; its mailed item goes COD at
// the price its own sale rule gives the stack, and an item it would never sell is not for sale.
inline MailPlan JudgeMail(SendMailArgs const& args, MailFacts const& facts)
{
    MailPlan plan;
    if (!args.valid)
    {
        plan.refusal = Refusal::Invalid;
        return plan;
    }
    if (!facts.atMailbox)
    {
        plan.refusal = Refusal::NoMailbox;
        return plan;
    }

    if (args.copper > 0)
    {
        if (facts.poolPurse)
        {
            plan.refusal = Refusal::PoolMoney;
            return plan;
        }
        if (args.copper + kPostage > facts.botMoney)
        {
            plan.refusal = Refusal::NotEnoughMoney;
            return plan;
        }
        plan.copper = args.copper;
        return plan;
    }

    if (!args.hasItem)
    {
        plan.refusal = Refusal::NoContent;
        return plan;
    }
    if (!facts.itemFound)
    {
        plan.refusal = Refusal::NotInBags;
        return plan;
    }
    if (facts.soulbound)
    {
        plan.refusal = Refusal::Soulbound;
        return plan;
    }
    if (facts.conjured)
    {
        plan.refusal = Refusal::Conjured;
        return plan;
    }
    if (facts.guildStock)
    {
        plan.refusal = Refusal::GuildStock;
        return plan;
    }
    if (facts.botMoney < kPostage)
    {
        plan.refusal = Refusal::NotEnoughMoney;
        return plan;
    }
    if (facts.poolPurse)
    {
        if (facts.codPrice == 0)
        {
            plan.refusal = Refusal::NoPrice;
            return plan;
        }
        plan.cod = facts.codPrice;
    }
    return plan;
}

inline char const* RefusalText(Refusal refusal)
{
    switch (refusal)
    {
        case Refusal::None:           return "";
        case Refusal::Invalid:        return "Usage: sendmail <name> <item link|money>";
        case Refusal::NoMailbox:      return "I need to be at a mailbox to send mail.";
        case Refusal::NoContent:      return "Name one item link or an amount of money to send.";
        case Refusal::NotInBags:      return "I don't have that item in my bags.";
        case Refusal::Soulbound:      return "I cannot send soulbound items.";
        case Refusal::Conjured:       return "I cannot send conjured items.";
        case Refusal::GuildStock:     return "That item belongs to a guild order; I cannot send it.";
        case Refusal::PoolMoney:      return "I cannot send money.";
        case Refusal::NotEnoughMoney: return "I don't have enough money for that.";
        case Refusal::NoPrice:        return "That item is not for sale.";
    }
    return "";
}

struct TradeGoldPlan
{
    bool ok = false;
    std::uint64_t copper = 0;
    char const* code = "";
    char const* text = "";
};

inline TradeGoldPlan JudgeTradeGold(std::uint64_t copper, std::uint64_t carried)
{
    TradeGoldPlan plan;
    if (copper == 0)
    {
        plan.code = "no-money";
        plan.text = "Name an amount of money to trade, for example 10g.";
        return plan;
    }
    if (copper > carried)
    {
        plan.code = "not-enough-money";
        plan.text = "I don't have that much money.";
        return plan;
    }
    plan.ok = true;
    plan.copper = copper;
    return plan;
}
} // namespace mail
} // namespace TortoiseBots
