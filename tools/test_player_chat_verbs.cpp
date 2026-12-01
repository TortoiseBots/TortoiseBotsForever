// Standalone test of the restored player chat verbs (forever/src/host/player/TbPlayerChatVerbsPure.h):
// the argument shapes, the `.bot command` forwarding payload, the single-bot cc intent and the per-bot focus words.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_player_chat_verbs.cpp -o /tmp/test_player_chat_verbs
//   /tmp/test_player_chat_verbs
#include "../forever/src/host/player/TbPlayerChatVerbsPure.h"

#include <cstdio>
#include <string>

namespace pc = TortoiseBots::playercmd;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main()
{
    // `.bot command <bot> follow` forwards exactly the words after the bot name, so a macro routes the order without
    // knowing the bot's whisper name.
    {
        pc::ForwardRequest const request = pc::ParseForward("Tank follow");
        CHECK(request.ok);
        CHECK(request.bot == "Tank");
        CHECK(request.words == "follow");
        pc::ForwardRequest const chained = pc::ParseForward("Tank follow\\\\co +focus");
        CHECK(chained.ok);
        CHECK(chained.bot == "Tank");
        CHECK(chained.words == "follow\\\\co +focus");
        pc::ForwardRequest const spaced = pc::ParseForward("  Tank   pull 30 ranged ");
        CHECK(spaced.ok);
        CHECK(spaced.bot == "Tank");
        CHECK(spaced.words == "pull 30 ranged");
        CHECK(!pc::ParseForward("Tank").ok);
        CHECK(!pc::ParseForward("   ").ok);
    }

    // `.bot cc skull <bot>` becomes the executor's own single-bot cc intent; a bare mark keeps the scope rule.
    {
        pc::CcRequest const single = pc::ParseCc("skull Tank");
        CHECK(single.ok);
        CHECK(single.mark == "skull");
        CHECK(single.bot == "Tank");
        CHECK(pc::CcIntent(single) == "cc skull Tank");
        pc::CcRequest const scoped = pc::ParseCc("MOON");
        CHECK(scoped.ok);
        CHECK(scoped.mark == "moon");
        CHECK(scoped.bot.empty());
        CHECK(pc::CcIntent(scoped) == "cc moon");
        pc::CcRequest const cleared = pc::ParseCc("clear Tank");
        CHECK(cleared.ok);
        CHECK(pc::CcIntent(cleared) == "cc clear Tank");
        CHECK(!pc::ParseCc("").ok);
        CHECK(!pc::ParseCc("yellow").ok);
        CHECK(!pc::ParseCc("skull Tank extra").ok);
        CHECK(pc::ParseCc("clear").ok);
        CHECK(pc::CcIntent(pc::ParseCc("clear")) == "cc clear");
    }

    // `.bot focus <bot|party> <mark|clear|status>`: the per-bot mark words, the clear and the read.
    {
        pc::FocusRequest const named = pc::ParseFocus("Tank moon");
        CHECK(named.ok);
        CHECK(!named.party);
        CHECK(named.bot == "Tank");
        CHECK(named.op == pc::FocusOp::Set);
        CHECK(named.mark == "moon");
        pc::FocusRequest const party = pc::ParseFocus("party crossover");
        CHECK(!party.ok);
        pc::FocusRequest const partyMark = pc::ParseFocus("Party cross");
        CHECK(partyMark.ok);
        CHECK(partyMark.party);
        CHECK(partyMark.op == pc::FocusOp::Set);
        CHECK(partyMark.mark == "cross");
        pc::FocusRequest const cleared = pc::ParseFocus("Tank clear");
        CHECK(cleared.ok);
        CHECK(cleared.op == pc::FocusOp::Clear);
        pc::FocusRequest const read = pc::ParseFocus("raid status");
        CHECK(read.ok);
        CHECK(read.party);
        CHECK(read.op == pc::FocusOp::Status);
        CHECK(!pc::ParseFocus("Tank").ok);
        CHECK(!pc::ParseFocus("Tank moon extra").ok);
        CHECK(!pc::ParseFocus("Tank heal").ok);
    }

    // `.bot loot [on|off]`, `.bot status/ready <bot>`, `.bot release/learn [bot]`, `.bot corpse run [bot]`.
    {
        pc::LootRequest const flip = pc::ParseLoot("");
        CHECK(flip.ok && flip.mode.empty());
        CHECK(pc::LootIntent(flip) == "loot");
        pc::LootRequest const on = pc::ParseLoot("ON");
        CHECK(on.ok && on.mode == "on");
        CHECK(pc::LootIntent(on) == "loot on");
        CHECK(!pc::ParseLoot("status").ok);

        CHECK(pc::ParseBotName(" Tank ").ok);
        CHECK(pc::ParseBotName("Tank").bot == "Tank");
        CHECK(!pc::ParseBotName("").ok);
        CHECK(!pc::ParseBotName("Tank extra").ok);

        pc::ScopeRequest const scoped = pc::ParseScopeBot("");
        CHECK(scoped.ok && scoped.bot.empty());
        pc::ScopeRequest const named = pc::ParseScopeBot("Tank");
        CHECK(named.ok && named.bot == "Tank");
        CHECK(!pc::ParseScopeBot("Tank extra").ok);

        pc::CorpseRequest const all = pc::ParseCorpseRun("run");
        CHECK(all.ok && all.bot.empty());
        pc::CorpseRequest const bare = pc::ParseCorpseRun("");
        CHECK(bare.ok && bare.bot.empty());
        pc::CorpseRequest const one = pc::ParseCorpseRun("run Tank");
        CHECK(one.ok && one.bot == "Tank");
        CHECK(!pc::ParseCorpseRun("walk").ok);
        CHECK(!pc::ParseCorpseRun("run Tank extra").ok);

        CHECK(pc::ParseLease(""));
        CHECK(pc::ParseLease("STATUS"));
        CHECK(!pc::ParseLease("rows"));
    }

    if (g_fail)
    {
        std::printf("%d of %d checks failed\n", g_fail, g_checks);
        return 1;
    }
    std::printf("%d checks passed\n", g_checks);
    return 0;
}
