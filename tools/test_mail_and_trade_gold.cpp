// Mail and trade-gold unit test: what may leave a bot by mail, the cash-on-delivery price a pool bot charges, the
// copper it must keep for postage, and the trade-window gold rules.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_mail_and_trade_gold.cpp -o /tmp/test_mail_and_trade_gold
//   /tmp/test_mail_and_trade_gold

#include "../ai/playerbot/policy/item/MailSendPolicy.h"
#include "../forever/src/host/TbAddonTradePure.h"

#include <cstdio>
#include <initializer_list>

#define CHECK(x) do { \
    if (!(x)) { \
        std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        return 1; \
    } \
} while (0)

int main()
{
    using ai::MailSendFacts;
    using ai::MailSendRefusal;
    using ai::MailSendDecision;

    // The core's postage, and the money rule that leaves it behind.
    CHECK(ai::MailPostage(0) == 30);
    CHECK(ai::MailPostage(1) == 30);
    CHECK(ai::MailPostage(2) == 60);
    CHECK(!ai::MailSendMoneyFits(100000, 100000, 0));        // exactly the money: postage unpaid
    CHECK(ai::MailSendMoneyFits(100030, 100000, 0));
    CHECK(!ai::MailSendMoneyFits(29, 0, 1));                 // an item mail still pays postage
    CHECK(ai::MailSendMoneyFits(30, 0, 1));

    // A recipient is named before anything else is judged.
    MailSendFacts f;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::NoRecipient);
    f.hasRecipient = true;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::NoPayload);

    // Money: more than the bot holds is refused, and a bot holding 5g refuses 10g.
    f.copper = 100000;                                       // 10g
    f.botMoney = 50000;                                      // 5g
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::NotEnoughMoney);
    f.botMoney = 100000;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::NotEnoughMoney);
    f.botMoney = 100030;
    MailSendDecision const money = ai::DecideMailSend(f);
    CHECK(money.refusal == MailSendRefusal::None && !money.itemMail && money.cod == 0);

    // One item per mail.
    f = MailSendFacts();
    f.hasRecipient = true;
    f.itemLinks = 2;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::TooManyItems);

    // An item the bot does not carry, then the item refusals in the order the policy keeps.
    f = MailSendFacts();
    f.hasRecipient = true;
    f.itemLinks = 1;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::ItemMissing);

    f.itemFound = true;
    f.guildOrderStock = true;
    f.soulbound = true;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::GuildOrderStock);

    f.guildOrderStock = false;
    f.conjured = true;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::Soulbound);

    f.soulbound = false;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::Conjured);

    // A pool bot sells a mail item: the stack price is the COD, and an item it would not sell is refused.
    f.conjured = false;
    f.itemCount = 5;
    f.unitSellPrice = 120;
    f.poolBot = false;
    f.botMoney = 30;
    MailSendDecision const owned = ai::DecideMailSend(f);
    CHECK(owned.refusal == MailSendRefusal::None && owned.itemMail && owned.cod == 0);

    f.poolBot = true;
    MailSendDecision const pool = ai::DecideMailSend(f);
    CHECK(pool.refusal == MailSendRefusal::None && pool.itemMail && pool.cod == 600);

    f.unitSellPrice = 0;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::NotForSale);

    // Even a free item mail has to pay the postage.
    f.unitSellPrice = 120;
    f.botMoney = 0;
    CHECK(ai::DecideMailSend(f).refusal == MailSendRefusal::NotEnoughMoney);

    // Every refusal has a code and a sentence for the whisper reply.
    for (MailSendRefusal refusal : { MailSendRefusal::NoRecipient, MailSendRefusal::NoPayload,
             MailSendRefusal::TooManyItems, MailSendRefusal::ItemMissing, MailSendRefusal::Soulbound,
             MailSendRefusal::Conjured, MailSendRefusal::GuildOrderStock, MailSendRefusal::NotEnoughMoney,
             MailSendRefusal::NotForSale })
    {
        CHECK(ai::MailSendRefusalCode(refusal)[0] != '\0');
        CHECK(ai::MailSendRefusalText(refusal)[0] != '\0');
    }
    CHECK(ai::MailSendRefusalCode(MailSendRefusal::None) != nullptr);
    CHECK(ai::MailSendRefusalText(MailSendRefusal::None) != nullptr);

    // Trade gold: a window with the asking player, an amount, and no more than the bot carries.
    using TortoiseBots::trade::DecideTradeGold;
    using TortoiseBots::trade::TradeGoldRefusal;
    CHECK(TortoiseBots::trade::TradeGoldFits(500000, 500000));
    CHECK(!TortoiseBots::trade::TradeGoldFits(499999, 500000));
    CHECK(DecideTradeGold(false, 100000, 500000) == TradeGoldRefusal::NoWindow);
    CHECK(DecideTradeGold(true, 0, 500000) == TradeGoldRefusal::NoAmount);
    CHECK(DecideTradeGold(true, 500000, 499999) == TradeGoldRefusal::NotEnoughMoney);
    CHECK(DecideTradeGold(true, 500000, 500000) == TradeGoldRefusal::None);

    std::puts("  [PASS] mail item/money/cash-on-delivery refusals and trade-window gold rules");
    return 0;
}
