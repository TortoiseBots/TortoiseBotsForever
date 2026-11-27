// Standalone test of the `.bot revive` rule (forever/src/host/player/TbPlayerReviveRulePure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_player_revive_rule.cpp -o /tmp/test_player_revive_rule && /tmp/test_player_revive_rule
#include "host/player/TbPlayerAuthPure.h"
#include "host/player/TbPlayerReviveRulePure.h"

#include <cstdio>
#include <string>
#include <string_view>

namespace p = TortoiseBots::player;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
// A dead bot of the caller's, nobody in combat, the caller alive, a normal realm, revive on.
p::ReviveFacts DeadBot()
{
    p::ReviveFacts facts;
    facts.botAlive = false;
    facts.callerAlive = true;
    return facts;
}

constexpr p::ReviveSettings On{true, false};
constexpr p::ReviveSettings Off{false, false};
constexpr p::ReviveSettings Test{true, true};
}

int main()
{
    // A bot that is alive has nothing to raise, however the other facts read.
    // case: alive_bot_not_dead
    {
        p::ReviveFacts facts = DeadBot();
        facts.botAlive = true;
        CHECK(p::DecideRevive(false, facts, On) == p::ReviveRefusal::NotDead);
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::NotDead)) == "not-dead");
    }

    // The switch: a player is refused while it is off, a GameMaster is not.
    // case: off_refuses_player_not_gm
    {
        CHECK(p::DecideRevive(false, DeadBot(), Off) == p::ReviveRefusal::Off);
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::Off)) == "revive-off");
        CHECK(p::DecideRevive(true, DeadBot(), Off) == p::ReviveRefusal::None);
    }

    // Death is permanent on a hardcore realm: the GM is refused too, and the refusal comes before every placement rule.
    // case: hardcore_refuses_gm_too
    {
        p::ReviveFacts facts = DeadBot();
        facts.hardcoreRealm = true;
        CHECK(p::DecideRevive(false, facts, On) == p::ReviveRefusal::Hardcore);
        CHECK(p::DecideRevive(true, facts, On) == p::ReviveRefusal::Hardcore);
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::Hardcore)) == "hardcore");
    }

    // A battleground is no place to raise a bot: the GM is refused too.
    // case: battleground_refuses_gm_too
    {
        p::ReviveFacts facts = DeadBot();
        facts.botInBattleground = true;
        CHECK(p::DecideRevive(false, facts, On) == p::ReviveRefusal::InBattleground);
        CHECK(p::DecideRevive(true, facts, On) == p::ReviveRefusal::InBattleground);
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::InBattleground)) == "in-battleground");
    }

    // `.bot revive all` sweeps the caller's own bots and its recorded hires, alive or not by the `botDead` flag alone: no party,
    // raid or master binding is asked. A stranger's bot is never a candidate, and a GM sweeps only the bots bound to it.
    // case: all_candidates_ownership_only
    {
        p::Caller owner{false, 42, 100};
        p::BotFacts owned;
        owned.isBot = true;
        owned.account = 42;
        owned.master = 0;                       // BotMgr::Ungroup cleared the binding; the bot is still the caller's
        CHECK(p::ReviveAllCandidate(owner, owned, true, false));
        CHECK(!p::ReviveAllCandidate(owner, owned, false, false));   // nothing to raise

        p::BotFacts hire;
        hire.isBot = true;
        hire.account = 0;                       // a hire account is not the hirer's Battle.net account
        hire.master = 0;
        hire.hirer = 100;
        CHECK(p::ReviveAllCandidate(owner, hire, true, false));

        p::BotFacts stranger;
        stranger.isBot = true;
        stranger.account = 43;
        stranger.master = 200;
        stranger.hirer = 200;
        CHECK(!p::ReviveAllCandidate(owner, stranger, true, false));

        p::Caller gm{true, 42, 100};
        CHECK(p::ReviveAllCandidate(gm, stranger, true, true));       // bound to the GM
        CHECK(!p::ReviveAllCandidate(gm, stranger, true, false));     // never the whole world
    }

    // A dead caller cannot revive, unless the server runs the test mode; a GM may.
    // case: caller_dead_refused_except_test_and_gm
    {
        p::ReviveFacts facts = DeadBot();
        facts.callerAlive = false;
        CHECK(p::DecideRevive(false, facts, On) == p::ReviveRefusal::RequesterDead);
        CHECK(p::DecideRevive(false, facts, Test) == p::ReviveRefusal::None);
        CHECK(p::DecideRevive(true, facts, On) == p::ReviveRefusal::None);
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::RequesterDead)) == "requester-dead");
    }

    // Combat on either side refuses, unless the server runs the test mode; a GM may.
    // case: combat_refused_except_test_and_gm
    {
        p::ReviveFacts callerFights = DeadBot();
        callerFights.callerInCombat = true;
        CHECK(p::DecideRevive(false, callerFights, On) == p::ReviveRefusal::InCombat);
        CHECK(p::DecideRevive(false, callerFights, Test) == p::ReviveRefusal::None);
        CHECK(p::DecideRevive(true, callerFights, On) == p::ReviveRefusal::None);
        p::ReviveFacts botFights = DeadBot();
        botFights.botInCombat = true;
        CHECK(p::DecideRevive(false, botFights, On) == p::ReviveRefusal::InCombat);
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::InCombat)) == "in-combat");
    }

    // A bot in a teleport is refused for everybody, the test mode and the GM included.
    // case: teleporting_refused_for_all
    {
        p::ReviveFacts facts = DeadBot();
        facts.botTeleporting = true;
        CHECK(p::DecideRevive(false, facts, On) == p::ReviveRefusal::Teleporting);
        CHECK(p::DecideRevive(false, facts, Test) == p::ReviveRefusal::Teleporting);
        CHECK(p::DecideRevive(true, facts, On) == p::ReviveRefusal::Teleporting);
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::Teleporting)) == "teleporting");
    }

    // The checks run in the spec's order: the first failing one answers.
    // case: check_order
    {
        p::ReviveFacts aliveInBattleground = DeadBot();
        aliveInBattleground.botAlive = true;
        aliveInBattleground.botInBattleground = true;
        CHECK(p::DecideRevive(false, aliveInBattleground, On) == p::ReviveRefusal::NotDead);
        p::ReviveFacts hardcoreFighting = DeadBot();
        hardcoreFighting.hardcoreRealm = true;
        hardcoreFighting.callerInCombat = true;
        CHECK(p::DecideRevive(false, hardcoreFighting, On) == p::ReviveRefusal::Hardcore);
        p::ReviveFacts offAndAlive = DeadBot();
        offAndAlive.botAlive = true;
        CHECK(p::DecideRevive(false, offAndAlive, Off) == p::ReviveRefusal::Off);
    }

    // case: parse_args
    {
        p::ReviveArgs args = p::ParseReviveArgs("Mtank");
        CHECK(args.error.empty());
        CHECK(args.target == "Mtank");
        CHECK(!args.all);
        CHECK(!args.here);
        args = p::ParseReviveArgs("all");
        CHECK(args.error.empty());
        CHECK(args.all);
        CHECK(args.target.empty());
        args = p::ParseReviveArgs("ALL here");
        CHECK(args.error.empty());
        CHECK(args.all);
        CHECK(args.here);
        args = p::ParseReviveArgs("Mtank here");
        CHECK(args.error.empty());
        CHECK(args.target == "Mtank");
        CHECK(args.here);
        args = p::ParseReviveArgs("");
        CHECK(args.error == "usage");
        args = p::ParseReviveArgs("   ");
        CHECK(args.error == "usage");
        args = p::ParseReviveArgs("Mtank now");
        CHECK(args.error == "usage");
        args = p::ParseReviveArgs("all here extra");
        CHECK(args.error == "usage");
        args = p::ParseReviveArgs("  Mtank   HERE ");
        CHECK(args.error.empty());
        CHECK(args.target == "Mtank");
        CHECK(args.here);
    }

    // The revive wait reuses the one summon cooldown rule: refused inside it, allowed at it, GM exempt, 0 = none.
    // case: cooldown_reuse
    {
        std::uint32_t left = 0;
        CHECK(p::SummonCooldownLeft(1000 + 30 * 1000, 1000, 300, false, left));
        CHECK(left == 270);
        CHECK(!p::SummonCooldownLeft(1000 + 300 * 1000, 1000, 300, false, left));
        CHECK(!p::SummonCooldownLeft(1000 + 30 * 1000, 1000, 300, true, left));
        CHECK(!p::SummonCooldownLeft(1000 + 30 * 1000, 1000, 0, false, left));
        CHECK(!p::SummonCooldownLeft(1000 + 30 * 1000, 0, 300, false, left));
    }

    // Every refusal names its own stable word, and only "no refusal" is empty.
    // case: code_words_stable
    {
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::None)).empty());
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::Off)) == "revive-off");
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::NotDead)) == "not-dead");
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::Hardcore)) == "hardcore");
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::InBattleground)) == "in-battleground");
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::Teleporting)) == "teleporting");
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::RequesterDead)) == "requester-dead");
        CHECK(std::string_view(p::ReviveCodeOf(p::ReviveRefusal::InCombat)) == "in-combat");
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
