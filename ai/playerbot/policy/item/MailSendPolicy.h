#pragma once

#include <cstddef>
#include <cstdint>

// The `sendmail` whisper's refusal rules: what a bot may put in the mail, what a pool bot charges for an item, and
// the copper the core keeps for postage. Pure facts in, one decision out; the action
// (ai/playerbot/strategy/actions/SendMailAction.cpp) reads the bags, the guild-order store and the item table and
// hands them over, and the core's HandleSendMail still has the last word.
//
// Tested standalone by tools/test_mail_and_trade_gold.cpp.

namespace ai
{
    enum class MailSendRefusal
    {
        None,
        NoRecipient,
        NoPayload,
        TooManyItems,
        ItemMissing,
        Soulbound,
        Conjured,
        GuildOrderStock,
        NotEnoughMoney,
        NotForSale,
    };

    // The core's postage (MailHandler.cpp HandleSendMail): 30 copper an attachment, 30 for a money-only mail.
    inline std::uint64_t MailPostage(std::size_t attachments)
    {
        return 30ull * (attachments ? attachments : 1);
    }

    // The mail may carry `copper` and pay the postage of `attachments` out of what the bot holds.
    inline bool MailSendMoneyFits(std::uint64_t botMoney, std::uint64_t copper, std::size_t attachments)
    {
        return botMoney >= copper && botMoney - copper >= MailPostage(attachments);
    }

    struct MailSendFacts
    {
        bool hasRecipient = false;
        std::size_t itemLinks = 0;        // distinct item links in the whisper
        bool itemFound = false;           // a bag holds one of them
        bool soulbound = false;
        bool conjured = false;
        bool guildOrderStock = false;     // an unfinished guild order of the bot's guild keeps it
        bool poolBot = false;             // a pool bot sells the item cash on delivery
        std::uint32_t itemCount = 0;
        std::uint32_t unitSellPrice = 0;  // a pool bot's price for one item; 0 means it is not for sale
        std::uint64_t botMoney = 0;
        std::uint64_t copper = 0;         // the money word (0 for an item mail)
    };

    struct MailSendDecision
    {
        MailSendRefusal refusal = MailSendRefusal::None;
        bool itemMail = false;
        std::uint64_t cod = 0;
    };

    inline MailSendDecision DecideMailSend(MailSendFacts const& facts)
    {
        MailSendDecision out;
        if (!facts.hasRecipient)
        {
            out.refusal = MailSendRefusal::NoRecipient;
            return out;
        }
        if (facts.itemLinks > 1)
        {
            out.refusal = MailSendRefusal::TooManyItems;
            return out;
        }
        if (facts.itemLinks == 1)
        {
            if (!facts.itemFound)
            {
                out.refusal = MailSendRefusal::ItemMissing;
                return out;
            }
            if (facts.guildOrderStock)
            {
                out.refusal = MailSendRefusal::GuildOrderStock;
                return out;
            }
            if (facts.soulbound)
            {
                out.refusal = MailSendRefusal::Soulbound;
                return out;
            }
            if (facts.conjured)
            {
                out.refusal = MailSendRefusal::Conjured;
                return out;
            }
            if (facts.poolBot && facts.unitSellPrice == 0)
            {
                out.refusal = MailSendRefusal::NotForSale;
                return out;
            }
            if (!MailSendMoneyFits(facts.botMoney, 0, 1))
            {
                out.refusal = MailSendRefusal::NotEnoughMoney;
                return out;
            }
            out.itemMail = true;
            out.cod = facts.poolBot ? std::uint64_t(facts.itemCount) * facts.unitSellPrice : 0;
            return out;
        }
        if (facts.copper == 0)
        {
            out.refusal = MailSendRefusal::NoPayload;
            return out;
        }
        if (!MailSendMoneyFits(facts.botMoney, facts.copper, 0))
        {
            out.refusal = MailSendRefusal::NotEnoughMoney;
            return out;
        }
        return out;
    }

    inline char const* MailSendRefusalCode(MailSendRefusal refusal)
    {
        switch (refusal)
        {
            case MailSendRefusal::NoRecipient: return "no-recipient";
            case MailSendRefusal::NoPayload: return "no-payload";
            case MailSendRefusal::TooManyItems: return "many-items";
            case MailSendRefusal::ItemMissing: return "item-missing";
            case MailSendRefusal::Soulbound: return "soulbound";
            case MailSendRefusal::Conjured: return "conjured";
            case MailSendRefusal::GuildOrderStock: return "guild-order-stock";
            case MailSendRefusal::NotEnoughMoney: return "not-enough-money";
            case MailSendRefusal::NotForSale: return "not-for-sale";
            case MailSendRefusal::None: break;
        }
        return "none";
    }

    // The sentence the bot whispers back. Item refusals get the item link appended by the caller.
    inline char const* MailSendRefusalText(MailSendRefusal refusal)
    {
        switch (refusal)
        {
            case MailSendRefusal::NoRecipient:
                return "Whisper 'sendmail <character> <item link|money>' so I know who to mail.";
            case MailSendRefusal::NoPayload:
                return "Mail one item link or an amount of money.";
            case MailSendRefusal::TooManyItems:
                return "One item per mail.";
            case MailSendRefusal::ItemMissing:
                return "I don't carry that item.";
            case MailSendRefusal::Soulbound:
                return "That item is soulbound; I cannot mail it.";
            case MailSendRefusal::Conjured:
                return "That item is conjured; it cannot be mailed.";
            case MailSendRefusal::GuildOrderStock:
                return "That is guild-order stock; I never mail it.";
            case MailSendRefusal::NotEnoughMoney:
                return "I don't have that much money (the postage has to stay in my purse).";
            case MailSendRefusal::NotForSale:
                return "I would not sell that item, so I cannot send it cash on delivery.";
            case MailSendRefusal::None: break;
        }
        return "";
    }
}
