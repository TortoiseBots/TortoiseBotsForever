// Standalone test of the player command rule (forever/src/host/player/TbPlayerAuthPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_player_auth.cpp -o /tmp/test_player_auth && /tmp/test_player_auth
#include "host/player/TbPlayerAuthPure.h"

#include <cstdio>
#include <string>
#include <string_view>

namespace p = TortoiseBots::player;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
// A real player on Battle.net account 42, guid 100.
constexpr p::Caller Owner{false, 42, 100};
constexpr p::Caller Stranger{false, 43, 200};
constexpr p::Caller GameMaster{true, 43, 300};

// An owned alt on an account of Battle.net account 42, following guid 100: the caller's own bot.
p::BotFacts OwnerBot()
{
    p::BotFacts bot;
    bot.isBot = true;
    bot.account = 42;
    bot.master = 100;
    return bot;
}

// A bot of another Battle.net account, masterless and in nobody's group.
p::BotFacts OtherBot()
{
    p::BotFacts bot;
    bot.isBot = true;
    bot.account = 99;
    return bot;
}
}

int main()
{
    // THE FAILING CASE: the owner (the bot's own Battle.net account) may order its alt, and follow is a tactical verb.
    // case: owner_same_account_follow_allowed
    {
        CHECK(p::TierOf("follow") == p::Tier::Tactical);
        CHECK(p::Decide(Owner, OwnerBot(), p::Tier::Tactical) == p::Verdict::Allowed);
        // The same Battle.net account without any master binding still owns the bot (D-2).
        p::BotFacts unbound = OwnerBot();
        unbound.master = 0;
        CHECK(p::Decide(Owner, unbound, p::Tier::Tactical) == p::Verdict::Allowed);
        CHECK(p::Decide(Owner, unbound, p::Tier::Owner) == p::Verdict::Allowed);
    }

    // A stranger's follow of another Battle.net account's bot is refused, and the refusal code is the stable word.
    // case: stranger_follow_refused_not_yours
    {
        p::Verdict const v = p::Decide(Stranger, OtherBot(), p::Tier::Tactical);
        CHECK(v == p::Verdict::NotYours);
        CHECK(std::string_view(p::CodeOf(v)) == "not-yours");
    }

    // A master that is not on the bot's Battle.net account may use the tactical verbs, never the owner verbs (logout).
    // case: master_logout_refused
    {
        p::BotFacts bot = OtherBot();
        bot.master = 200;                 // the stranger is the bot's master
        CHECK(p::Decide(Stranger, bot, p::Tier::Tactical) == p::Verdict::Allowed);
        CHECK(p::TierOf("logout") == p::Tier::Owner);
        CHECK(p::Decide(Stranger, bot, p::Tier::Owner) == p::Verdict::NotYours);
        bot.account = 43;                 // on the stranger's Battle.net account it is his bot again
        CHECK(p::Decide(Stranger, bot, p::Tier::Owner) == p::Verdict::Allowed);
    }

    // The real player leading the bot's group may use the tactical verbs.
    // case: leader_real_player_follow_allowed
    {
        p::BotFacts bot = OtherBot();
        bot.groupLeader = 200;
        bot.leaderIsBot = false;
        CHECK(p::Decide(Stranger, bot, p::Tier::Tactical) == p::Verdict::Allowed);
        CHECK(p::Decide(Stranger, bot, p::Tier::Owner) == p::Verdict::NotYours);
    }

    // A bot leading the group is not a real player: the caller gets nothing from the coincidence.
    // case: leader_bot_not_counted
    {
        p::BotFacts bot = OtherBot();
        bot.groupLeader = 200;
        bot.leaderIsBot = true;
        CHECK(p::Decide(Stranger, bot, p::Tier::Tactical) == p::Verdict::NotYours);
    }

    // A commander (cmd::IsCommandedBy) gets the tactical verbs only.
    // case: commander_tactical_only
    {
        p::BotFacts bot = OtherBot();
        bot.commandedByCaller = true;
        CHECK(p::Decide(Stranger, bot, p::Tier::Tactical) == p::Verdict::Allowed);
        CHECK(p::Decide(Stranger, bot, p::Tier::Owner) == p::Verdict::NotYours);
    }

    // case: owner_bnet_across_game_accounts
    // Two game accounts of one Battle.net account own the same bots: the rule sees Battle.net ids, so its owner branch
    // covers the alt the requester logs in on his second game account (D-1 amendment, 2026-11-22).
    {
        p::Caller secondGameAccount{false, 7, 101};        // another character of Battle.net account 7
        p::BotFacts alt = OtherBot();
        alt.account = 7;
        alt.master = 0;
        CHECK(p::Decide(secondGameAccount, alt, p::Tier::Owner) == p::Verdict::Allowed);
        p::Caller otherBnet{false, 8, 102};
        CHECK(p::Decide(otherBnet, alt, p::Tier::Owner) == p::Verdict::NotYours);
    }

    // The GM may use every verb on every bot.
    // case: gm_any_verb_allowed
    {
        CHECK(p::Decide(GameMaster, OtherBot(), p::Tier::Owner) == p::Verdict::Allowed);
        CHECK(p::Decide(GameMaster, OtherBot(), p::Tier::Tactical) == p::Verdict::Allowed);
        p::BotFacts notBot;               // even a character that is not a bot is answered as not-a-bot, not as allowed
        CHECK(p::Decide(GameMaster, notBot, p::Tier::Tactical) == p::Verdict::NotABot);
    }

    // Account 0 (a character without an account in the cache) never makes anyone an owner, on either side.
    // case: zero_account_never_owner
    {
        p::Caller zeroCaller{false, 0, 100};
        p::BotFacts zeroBot = OtherBot();
        zeroBot.account = 0;
        CHECK(p::Decide(zeroCaller, zeroBot, p::Tier::Tactical) == p::Verdict::NotYours);
        CHECK(p::Decide(zeroCaller, zeroBot, p::Tier::Owner) == p::Verdict::NotYours);
        p::Caller realCaller{false, 42, 100};
        CHECK(p::Decide(realCaller, zeroBot, p::Tier::Tactical) == p::Verdict::NotYours);
        p::BotFacts realBot = OtherBot();
        realBot.account = 42;
        CHECK(p::Decide(zeroCaller, realBot, p::Tier::Tactical) == p::Verdict::NotYours);
    }

    // A bot in a running dungeon run refuses every order, GMs included (they use `.tb run pause`).
    // case: in_run_refused_even_for_gm
    {
        p::BotFacts bot = OwnerBot();
        bot.inRun = true;
        CHECK(p::Decide(Owner, bot, p::Tier::Tactical) == p::Verdict::InRun);
        CHECK(p::Decide(GameMaster, bot, p::Tier::Owner) == p::Verdict::InRun);
        CHECK(std::string_view(p::CodeOf(p::Verdict::InRun)) == "in-run");
        p::BotFacts plain = OtherBot();
        plain.inRun = true;
        CHECK(p::Decide(GameMaster, plain, p::Tier::Tactical) == p::Verdict::InRun);
    }

    // THE FAILING CASE: a hired companion's Battle.net account is none of the caller's (it lives on a hire account), so the owner
    // rule refuses its hirer; the hirer recorded by the hire is the one extra way in. `Decide` itself stays as it is (other verbs
    // keep their behaviour); `DecideOwnerOrHirer` is the widened check `.bot summon` and `.bot revive` use.
    // case: hire_hirer_may_summon_and_revive
    {
        p::Caller hirer{false, 42, 100};
        p::BotFacts hire;
        hire.isBot = true;
        hire.account = 0;                 // the hire account is not the caller's Battle.net account
        hire.master = 100;                // its bloodpact master is the hirer
        hire.hirer = 100;
        CHECK(p::Decide(hirer, hire, p::Tier::Owner) == p::Verdict::NotYours);
        CHECK(p::DecideOwnerOrHirer(hirer, hire) == p::Verdict::Allowed);
    }

    // The owner change: an owned bot or a hire outside the caller's party and raid may be summoned and revived. Ownership is the
    // Battle.net account or the recorded hire; no party, raid or master binding is asked (BotMgr::Ungroup clears the binding of a
    // bot its owner still owns, and a hire follows the hirer without a group).
    // case: ungrouped_owned_and_hire_may_summon_and_revive
    {
        p::Caller owner{false, 42, 100};
        p::BotFacts owned;
        owned.isBot = true;
        owned.account = 42;
        owned.master = 0;                 // ungrouped: the binding was cleared, the bot is still the caller's
        CHECK(p::DecideOwnerOrHirer(owner, owned) == p::Verdict::Allowed);
        CHECK(p::OwnsBot(owner, owned));
        p::BotFacts followsAnother = owned;
        followsAnother.master = 200;      // grouped with another character of the same Battle.net account
        CHECK(p::DecideOwnerOrHirer(owner, followsAnother) == p::Verdict::Allowed);
        p::BotFacts hire;
        hire.isBot = true;
        hire.hirer = 100;
        CHECK(p::DecideOwnerOrHirer(owner, hire) == p::Verdict::Allowed);
    }

    // Another player is not the hire's hirer, and a hire in a running dungeon run refuses even its hirer.
    // case: hire_other_player_refused
    {
        p::Caller other{false, 42, 200};
        p::BotFacts hire;
        hire.isBot = true;
        hire.master = 100;
        hire.hirer = 100;
        CHECK(p::DecideOwnerOrHirer(other, hire) == p::Verdict::NotYours);
        CHECK(std::string_view(p::CodeOf(p::DecideOwnerOrHirer(other, hire))) == "not-yours");
    }

    // `.bot summon` also reaches a world pool bot nobody owns in the caller's own party (#842): only `not-yours` is widened, so a
    // running run still refuses, a bot outside the caller's party stays refused, and another player's alt or hire is never reached.
    // The cases of every caller are forever/tools/test_summon_authority.cpp.
    // case: summon_reaches_unowned_party_bot_not_run_or_strangers_alt
    {
        p::Caller player{false, 42, 100};
        p::BotFacts worldBot;
        worldBot.isBot = true;
        worldBot.account = 0;             // a pool bot: not the caller's Battle.net account, no hirer
        worldBot.master = 0;
        worldBot.poolUnowned = true;
        CHECK(p::DecideOwnerOrHirer(player, worldBot) == p::Verdict::NotYours);
        CHECK(p::DecideSummon(player, worldBot, true).verdict == p::Verdict::Allowed);
        CHECK(!p::DecideSummon(player, worldBot, true).ownRights);
        CHECK(p::DecideSummon(player, worldBot, false).verdict == p::Verdict::NotYours);
        p::BotFacts inRun = worldBot;
        inRun.inRun = true;
        CHECK(p::DecideSummon(player, inRun, true).verdict == p::Verdict::InRun);
        p::BotFacts notBot;
        CHECK(p::DecideSummon(player, notBot, true).verdict == p::Verdict::NotABot);
        p::BotFacts othersPoolBot = worldBot;
        othersPoolBot.master = 999;         // a pool bot another player invited
        CHECK(p::DecideSummon(player, othersPoolBot, true).verdict == p::Verdict::NotYours);
        p::BotFacts strangersAlt = worldBot;
        strangersAlt.poolUnowned = false;   // another player's alt in the caller's party
        CHECK(p::DecideSummon(player, strangersAlt, true).verdict == p::Verdict::NotYours);
        p::BotFacts owned;
        owned.isBot = true;
        owned.account = 42;
        CHECK(p::DecideSummon(player, owned, false).verdict == p::Verdict::Allowed);
        CHECK(p::DecideSummon(player, owned, false).ownRights);
    }

    // case: hire_in_run_refused_even_for_hirer
    {
        p::Caller hirer{false, 42, 100};
        p::BotFacts hire;
        hire.isBot = true;
        hire.master = 100;
        hire.hirer = 100;
        hire.inRun = true;
        CHECK(p::DecideOwnerOrHirer(hirer, hire) == p::Verdict::InRun);
    }

    // case: gm_allowed_any_hire
    {
        p::BotFacts hire;
        hire.isBot = true;
        hire.hirer = 555;
        CHECK(p::DecideOwnerOrHirer(GameMaster, hire) == p::Verdict::Allowed);
        CHECK(p::DecideOwnerOrHirer(GameMaster, p::BotFacts{}) == p::Verdict::NotABot);
    }

    // The zero guid is no owner: a caller without a guid never matches a bot without a recorded hirer.
    // case: hirer_zero_never_matches
    {
        p::Caller zeroCaller{false, 42, 0};
        p::BotFacts hire;
        hire.isBot = true;
        hire.hirer = 0;
        CHECK(p::DecideOwnerOrHirer(zeroCaller, hire) == p::Verdict::NotYours);
        p::Caller realCaller{false, 42, 100};
        CHECK(p::DecideOwnerOrHirer(realCaller, hire) == p::Verdict::NotYours);
    }

    // Account 0 is "unknown", never a match: a caller whose session names no Battle.net account owns nothing through the account
    // branch, even when every bot's account is also 0 (FactsOf leaves it 0 when the scope does not own the character).
    // case: zero_accounts_never_own
    {
        p::Caller noAccount{false, 0, 100};
        p::BotFacts noOwner;
        noOwner.isBot = true;
        CHECK(!p::OwnsBot(noAccount, noOwner));
        CHECK(p::DecideOwnerOrHirer(noAccount, noOwner) == p::Verdict::NotYours);
        p::BotFacts hireNoAccount;
        hireNoAccount.isBot = true;
        hireNoAccount.hirer = 100;        // the recorded hire is still a way in, without any account
        CHECK(p::DecideOwnerOrHirer(noAccount, hireNoAccount) == p::Verdict::Allowed);
    }

    // A guild bot the caller controls (its claimer, or an officer of its guild) is the caller's like an own bot; a run still
    // refuses it.
    // case: guild_bot_control_is_ownership
    {
        p::BotFacts guildBot;
        guildBot.isBot = true;
        guildBot.guildControl = true;
        CHECK(p::Decide(Stranger, guildBot, p::Tier::Owner) == p::Verdict::Allowed);
        CHECK(p::Decide(Stranger, guildBot, p::Tier::Tactical) == p::Verdict::Allowed);
        CHECK(p::OwnsBot(Stranger, guildBot));
        CHECK(p::DecideOwnerOrHirer(Stranger, guildBot) == p::Verdict::Allowed);
        guildBot.inRun = true;
        CHECK(p::DecideOwnerOrHirer(Stranger, guildBot) == p::Verdict::InRun);
        p::BotFacts other;
        other.isBot = true;
        CHECK(p::Decide(Stranger, other, p::Tier::Owner) == p::Verdict::NotYours);
    }

    // `revive` is an owner-tier word: it moves a bot's life, so a master or commander may not use it.
    // case: revive_is_owner_tier
    {
        CHECK(p::TierOf("revive") == p::Tier::Owner);
        CHECK(p::TierOf("REVIVE") == p::Tier::Owner);
        CHECK(p::TierOf("Revive") == p::Tier::Owner);
    }

    // Unknown verbs are owner tier (fail closed); help needs no bot, and the tactical/owner words are pinned.
    // case: unknown_verb_is_owner_tier
    {
        CHECK(p::TierOf("dance") == p::Tier::Owner);
        CHECK(p::TierOf("") == p::Tier::None);
        CHECK(p::TierOf("help") == p::Tier::None);
        for (char const* verb : { "follow", "stay", "attack", "flee", "who", "roster", "list", "stats" })
            CHECK(p::TierOf(verb) == p::Tier::Tactical);
        for (char const* verb : { "add", "logout", "remove", "summon", "revive" })
            CHECK(p::TierOf(verb) == p::Tier::Owner);
        CHECK(p::TierOf("HELP") == p::Tier::None);
        CHECK(p::TierOf("Logout") == p::Tier::Owner);
        // Not a bot: refused before any tier question, and never Allowed.
        CHECK(p::Decide(Owner, p::BotFacts{}, p::Tier::Tactical) == p::Verdict::NotABot);
        CHECK(std::string_view(p::CodeOf(p::Verdict::NotABot)) == "not-a-bot");
        CHECK(std::string_view(p::CodeOf(p::Verdict::Allowed)).empty());
    }

    // `.bot` claims the word `bot`, never a prefix of another word.
    // case: claims_bot_not_botany
    {
        std::string_view rest;
        CHECK(!p::ClaimsCommand("botany", rest));
        CHECK(!p::ClaimsCommand("bots", rest));
        CHECK(p::ClaimsCommand("bot", rest));             // `bot` alone IS claimed
        CHECK(rest.empty());
        CHECK(p::ClaimsCommand("bot who", rest));
        CHECK(rest == "who");
        CHECK(p::ClaimsCommand("bot who all", rest));
        CHECK(rest == "who all");
        CHECK(p::ClaimsCommand("  BOT   help ", rest));
        CHECK(rest == "help ");
        CHECK(!p::ClaimsCommand("", rest));
        CHECK(!p::ClaimsCommand("bo", rest));
    }

    // The case-insensitive claim, spelled out.
    // case: claims_case_insensitive
    {
        std::string_view rest;
        CHECK(p::ClaimsCommand("BoT help", rest));
        CHECK(rest == "help");
        CHECK(p::ClaimsCommand("bOt help", rest));
        CHECK(rest == "help");
        CHECK(!p::ClaimsCommand("bothelp", rest));        // no space: another word
    }

    // D-3/D-7: an owned login is the owner's account only (unless a GM), and the cap holds.
    // case: may_login_owned_cap
    // case: may_login_owned_other_account_refused
    // case: may_login_owned_gm_any_account
    {
        std::string code;
        CHECK(p::MayLoginOwned(42, 42, false, 0, 4, code));
        CHECK(code.empty());
        CHECK(p::MayLoginOwned(42, 42, false, 3, 4, code));
        CHECK(!p::MayLoginOwned(42, 42, false, 4, 4, code));
        CHECK(code == "too-many");
        CHECK(!p::MayLoginOwned(42, 43, false, 0, 4, code));
        CHECK(code == "not-yours");
        CHECK(!p::MayLoginOwned(0, 0, false, 0, 4, code));
        CHECK(code == "not-yours");
        CHECK(!p::MayLoginOwned(42, 43, false, 9, 4, code));   // the account rule comes first
        CHECK(code == "not-yours");
        CHECK(p::MayLoginOwned(0, 43, true, 99, 4, code));
        CHECK(code.empty());
        CHECK(p::MayLoginOwned(42, 42, true, 99, 0, code));    // a GM is not capped
    }

    // TortoiseBots.Player.MaxBots is the cap as configured, 0..39; a value above 39 is clamped.
    // case: max_bots_follows_config
    // case: max_bots_clamped_at_39
    {
        std::string code;
        CHECK(p::MaxBotsCap(10) == 10);
        // A configured 10 leaves the fifth owned login allowed: the cap is no longer pinned at 4.
        CHECK(p::MayLoginOwned(42, 42, false, 4, p::MaxBotsCap(10), code));
        CHECK(code.empty());
        CHECK(p::MaxBotsCap(0) == 0);                          // 0 still refuses every owned login
        CHECK(p::MaxBotsCap(-1) == 0);
        CHECK(p::MaxBotsCap(50) == 39);
        CHECK(p::MaxBotsCap(39) == 39);
        // 39 owns the player's own party plus a full 40-player raid; the fortieth bot is refused.
        CHECK(p::MayLoginOwned(42, 42, false, 38, p::MaxBotsCap(50), code));
        CHECK(!p::MayLoginOwned(42, 42, false, 39, p::MaxBotsCap(50), code));
        CHECK(code == "too-many");
    }

    // A cap above the party's four lets `.bot add` fill a raid, and only with the raid feature on.
    // case: owned_login_may_raid_above_a_party
    {
        CHECK(!p::OwnedLoginMayRaid(4, true));    // a party holds the player and four bots: no raid
        CHECK(p::OwnedLoginMayRaid(5, true));
        CHECK(p::OwnedLoginMayRaid(39, true));
        CHECK(!p::OwnedLoginMayRaid(10, false));  // raids off: the cap alone does not convert
        CHECK(!p::OwnedLoginMayRaid(0, true));
    }

    // D-8: the summon cooldown, stamped only by a teleport that started, and GMs are exempt.
    // case: cooldown_left_and_gm_exempt
    {
        std::uint32_t left = 0;
        CHECK(!p::SummonCooldownLeft(1000, 0, 300, false, left));   // never summoned: not on cooldown
        CHECK(p::SummonCooldownLeft(1000 + 30 * 1000, 1000, 300, false, left));
        CHECK(left == 270);
        CHECK(!p::SummonCooldownLeft(1000 + 300 * 1000, 1000, 300, false, left));
        CHECK(left == 0);
        CHECK(!p::SummonCooldownLeft(1000 + 30 * 1000, 1000, 300, true, left));
        CHECK(left == 0);
        CHECK(!p::SummonCooldownLeft(1000 + 30 * 1000, 1000, 0, false, left));
        // A clock that went backwards counts as just stamped, never as expired.
        CHECK(p::SummonCooldownLeft(500, 1000, 300, false, left));
        CHECK(left == 300);
    }

    // One owner rule for every surface: two equal, known Battle.net ids are one owner; account 0 is "unknown" and never matches.
    // case: bnet_ownership_never_zero
    {
        CHECK(p::OwnsBnet(42, 42));
        CHECK(!p::OwnsBnet(42, 43));
        CHECK(!p::OwnsBnet(0, 0));
        CHECK(!p::OwnsBnet(0, 42));
        CHECK(!p::OwnsBnet(42, 0));
        CHECK(p::ChatOwnerAllowed(false, 42, 42));
        CHECK(!p::ChatOwnerAllowed(false, 42, 43));
        CHECK(!p::ChatOwnerAllowed(false, 0, 0));
        CHECK(p::ChatOwnerAllowed(true, 0, 0));   // a GameMaster always passes
    }

    // D-6/D-8: the summon handler reads the shared teleport's refusal text back out of a reply record, where every value is
    // percent-encoded (TbH3.h Rec); the decoded text is what the player is shown. Malformed escapes stay as typed.
    // case: encoded_text_decodes
    {
        CHECK(p::EncDecode("") == "");
        CHECK(p::EncDecode("Elwynn%20Forest") == "Elwynn Forest");
        CHECK(p::EncDecode("a%2Cb%3Ac%3Bd%25e") == "a,b:c;d%e");
        CHECK(p::EncDecode("plain-name_1.2") == "plain-name_1.2");
        CHECK(p::EncDecode("%7e%7E") == "~~");
        CHECK(p::EncDecode("bad%zz%") == "bad%zz%");     // not two hex digits: left as typed
        CHECK(p::EncDecode("cut%2") == "cut%2");         // a trailing, unfinished escape too
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
