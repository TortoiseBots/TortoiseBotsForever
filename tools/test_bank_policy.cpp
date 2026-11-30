// Standalone test of issue #617's chat rules (forever/src/host/TbBankPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. tools/test_bank_policy.cpp -o /tmp/test_bank_policy && /tmp/test_bank_policy
//
// Covers the personal bank word's three forms (`bank`, `bank <item>`, `bank -<item>`), the guild word and its `gb`
// alias, the party addressing forms, and the refusal order the host applies: authorization, then the right kind of
// banker, then the guild and its pending work.
#include "forever/src/host/TbBankPure.h"

#include <cstdio>
#include <string>

namespace bc = TortoiseBots::bankcmd;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void CheckWord(bc::Word const& word, bc::Word::Kind kind, bc::Word::Action action, std::string const& query = {})
{
    CHECK(word.kind == kind);
    CHECK(word.action == action);
    CHECK(word.query == query);
}

int main()
{
    // The personal word: bare and `?` list, a name deposits, `-` withdraws.
    CheckWord(bc::Parse("bank", false, "Tanky"), bc::Word::Kind::Personal, bc::Word::Action::List);
    CheckWord(bc::Parse("  BANK ?  ", false, "Tanky"), bc::Word::Kind::Personal, bc::Word::Action::List);
    CheckWord(bc::Parse("bank list", false, "Tanky"), bc::Word::Kind::Personal, bc::Word::Action::List);
    CheckWord(bc::Parse("bank [Thunderfury, Blessed Blade of the Windseeker]", false, "Tanky"),
        bc::Word::Kind::Personal, bc::Word::Action::Deposit,
        "[Thunderfury, Blessed Blade of the Windseeker]");
    CheckWord(bc::Parse("bank -12345", false, "Tanky"),
        bc::Word::Kind::Personal, bc::Word::Action::Withdraw, "12345");
    CheckWord(bc::Parse("bank  -  Runed Arcanite Rod ", false, "Tanky"),
        bc::Word::Kind::Personal, bc::Word::Action::Withdraw, "Runed Arcanite Rod");

    // The guild word and its alias; its arguments do not change what it does.
    CheckWord(bc::Parse("gbank", false, "Tanky"), bc::Word::Kind::Guild, bc::Word::Action::None);
    CheckWord(bc::Parse("GB", false, "Tanky"), bc::Word::Kind::Guild, bc::Word::Action::None);
    CheckWord(bc::Parse("gbank now please", false, "Tanky"), bc::Word::Kind::Guild, bc::Word::Action::None);

    // A party line may name the bot or say `all`; a whisper may not carry a name in front of the verb.
    CheckWord(bc::Parse("Tanky bank 12345", true, "Tanky"),
        bc::Word::Kind::Personal, bc::Word::Action::Deposit, "12345");
    CheckWord(bc::Parse("all gbank", true, "Tanky"), bc::Word::Kind::Guild, bc::Word::Action::None);
    CHECK(bc::Parse("Tanky bank 12345", false, "Tanky").kind == bc::Word::Kind::None);
    CHECK(bc::Parse("Healer gbank", true, "Tanky").kind == bc::Word::Kind::None);

    // Words the bank does not own, and a bare `bank -` (the engine still sees it).
    CHECK(bc::Parse("", false, "Tanky").kind == bc::Word::Kind::None);
    CHECK(bc::Parse("banky", false, "Tanky").kind == bc::Word::Kind::None);
    CHECK(bc::Parse("gbanker", false, "Tanky").kind == bc::Word::Kind::None);
    CHECK(bc::Parse("bank -", false, "Tanky").kind == bc::Word::Kind::None);

    // The refusal order: who, then guild, then the right banker, then pending work.
    CHECK(bc::JudgeGate(bc::Word::Kind::Personal, false, true, true, true) == bc::Gate::NotOwner);
    CHECK(bc::JudgeGate(bc::Word::Kind::Guild, false, false, false, false) == bc::Gate::NotOwner);
    CHECK(bc::JudgeGate(bc::Word::Kind::Guild, true, false, false, true) == bc::Gate::NoGuild);
    CHECK(bc::JudgeGate(bc::Word::Kind::Guild, true, true, false, true) == bc::Gate::NoBanker);
    CHECK(bc::JudgeGate(bc::Word::Kind::Guild, true, true, true, false) == bc::Gate::NoWork);
    CHECK(bc::JudgeGate(bc::Word::Kind::Guild, true, true, true, true) == bc::Gate::Ok);
    CHECK(bc::JudgeGate(bc::Word::Kind::Personal, true, false, false, true) == bc::Gate::NoBanker);
    CHECK(bc::JudgeGate(bc::Word::Kind::Personal, true, false, true, false) == bc::Gate::Ok);

    CHECK(std::string(bc::GateWord(bc::Gate::NoBanker)) == "no banker nearby");
    CHECK(std::string(bc::GateWord(bc::Gate::NoGuild)) == "no guild");
    CHECK(std::string(bc::GateWord(bc::Gate::NoWork)) == "no pending bank work");

    // The no-banker refusal names the nearest banker only when one was in sight: a live run staged on the Stormwind
    // guild master (no banker flag) stood 47 yd from the bank counter and could not tell why the word refused.
    CHECK(bc::NoBankerWord(-1) == "no banker nearby");
    CHECK(bc::NoBankerWord(0) == "no banker nearby (nearest 0 yd away)");
    CHECK(bc::NoBankerWord(47) == "no banker nearby (nearest 47 yd away)");
    CHECK(bc::NoBankerWord(47).rfind("no banker nearby", 0) == 0);

    if (g_fail)
    {
        std::printf("%d/%d bank checks failed\n", g_fail, g_checks);
        return 1;
    }
    std::printf("all %d bank checks passed\n", g_checks);
    return 0;
}
