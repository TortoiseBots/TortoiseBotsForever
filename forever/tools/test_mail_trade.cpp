// Standalone test of the core-free mail and trade-gold rules (forever/src/host/TbHostMailPure.h):
// money parsing, the sendmail argument shape, the item/money refusal order, and the trade-gold guard.
#include "forever/src/host/TbHostMailPure.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>

using namespace TortoiseBots::mail;

int main()
{
    int checks = 0;
    auto ok = [&](bool cond)
    {
        assert(cond);
        ++checks;
    };

    // 1. ParseMoney: the client's g/s/c notation, a bare copper count, and junk.
    {
        std::uint64_t copper = 0;
        ok(ParseMoney("10g", copper) && copper == 100000);
        ok(ParseMoney(" 1g2s3c ", copper) && copper == 10203);
        ok(ParseMoney("500", copper) && copper == 500);
        ok(ParseMoney("5s", copper) && copper == 500);
        ok(ParseMoney("7c", copper) && copper == 7);
        ok(!ParseMoney("10x", copper));
        ok(!ParseMoney("g", copper));
        ok(!ParseMoney("0g", copper));
        ok(!ParseMoney("", copper));
        ok(!ParseMoney("9999999999", copper));
    }

    // 2. ParseSendMailArgs: recipient first, then one item link or one amount.
    {
        SendMailArgs const money = ParseSendMailArgs("Aelindra 10g");
        ok(money.valid && money.recipient == "Aelindra" && money.copper == 100000 && !money.hasItem);

        SendMailArgs const bare = ParseSendMailArgs("  Aelindra  ");
        ok(bare.valid && bare.recipient == "Aelindra" && bare.copper == 0 && !bare.hasItem);

        SendMailArgs const link = ParseSendMailArgs(
            "Aelindra |cffa335ee|Hitem:1234:0:0:0|h[Cured Leather Vest]|h|r");
        ok(link.valid && link.hasItem && link.itemId == 1234 && link.copper == 0);

        SendMailArgs const junk = ParseSendMailArgs("Aelindra nonsense");
        ok(!junk.valid);
        ok(!ParseSendMailArgs("   ").valid);
    }

    // 3. JudgeMail: the answer order and every refusal.
    {
        SendMailArgs const money = ParseSendMailArgs("Aelindra 10g");

        MailFacts facts;
        facts.atMailbox = false;
        ok(JudgeMail(money, facts).refusal == Refusal::NoMailbox);

        facts.atMailbox = true;
        facts.botMoney = 1000000;
        MailPlan const paid = JudgeMail(money, facts);
        ok(paid.refusal == Refusal::None && paid.copper == 100000 && paid.cod == 0);

        facts.poolPurse = true;
        ok(JudgeMail(money, facts).refusal == Refusal::PoolMoney);
        facts.poolPurse = false;

        facts.botMoney = 100000 + kPostage - 1; // the postage itself must be covered
        ok(JudgeMail(money, facts).refusal == Refusal::NotEnoughMoney);
        facts.botMoney = 100000 + kPostage;
        ok(JudgeMail(money, facts).refusal == Refusal::None);

        SendMailArgs const link = ParseSendMailArgs("Aelindra |Hitem:555|h[Thing]|h");
        facts.botMoney = 1000000;
        ok(JudgeMail(link, facts).refusal == Refusal::NotInBags);

        facts.itemFound = true;
        facts.soulbound = true;
        ok(JudgeMail(link, facts).refusal == Refusal::Soulbound);
        facts.soulbound = false;
        facts.conjured = true;
        ok(JudgeMail(link, facts).refusal == Refusal::Conjured);
        facts.conjured = false;
        facts.guildStock = true;
        ok(JudgeMail(link, facts).refusal == Refusal::GuildStock);
        facts.guildStock = false;

        MailPlan const free = JudgeMail(link, facts);
        ok(free.refusal == Refusal::None && free.cod == 0 && free.copper == 0);

        facts.poolPurse = true;
        ok(JudgeMail(link, facts).refusal == Refusal::NoPrice);
        facts.codPrice = 4200;
        MailPlan const cod = JudgeMail(link, facts);
        ok(cod.refusal == Refusal::None && cod.cod == 4200 && cod.copper == 0);

        facts.poolPurse = false;
        facts.botMoney = kPostage - 1;
        ok(JudgeMail(link, facts).refusal == Refusal::NotEnoughMoney);

        SendMailArgs const empty = ParseSendMailArgs("Aelindra");
        facts.atMailbox = true;
        ok(JudgeMail(empty, facts).refusal == Refusal::NoContent);
        ok(JudgeMail(SendMailArgs{}, facts).refusal == Refusal::Invalid);
    }

    // 3b. PoolPurseRestricted: only the pool's own login is restricted; an alt and a claimed guild bot are not.
    {
        ok(PoolPurseRestricted(true, false, false));    // a pool login nobody owns or claimed
        ok(!PoolPurseRestricted(true, true, false));    // an owner's alt that the pool also counts
        ok(!PoolPurseRestricted(true, false, true));    // a claimed guild bot
        ok(!PoolPurseRestricted(false, false, false));  // an owned or hired login
    }

    // 4. JudgeTradeGold: no amount, more than the purse, and the exact purse.
    {
        TradeGoldPlan const none = JudgeTradeGold(0, 500);
        ok(!none.ok && std::string(none.code) == "no-money");

        TradeGoldPlan const tooMuch = JudgeTradeGold(501, 500);
        ok(!tooMuch.ok && std::string(tooMuch.code) == "not-enough-money");

        TradeGoldPlan const exact = JudgeTradeGold(500, 500);
        ok(exact.ok && exact.copper == 500);
    }

    std::cout << "test_mail_trade: " << checks << " checks passed\n";
    return 0;
}
