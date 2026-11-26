// Standalone test for the player `.bot` verb shapes of TBF #301 part B (forever/src/host/player/TbPlayerOpsPure.h):
// the formation and strategy arguments TB accepts and the one line the action executor's TBM replies fold into.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_player_ops_policy.cpp -o /tmp/test_player_ops_policy
//   /tmp/test_player_ops_policy
#include "../forever/src/host/player/TbPlayerOpsPure.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace po = TortoiseBots::playerops;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static void TestFormation()
{
    // One public word: TB's dynamic scope.
    po::FormationRequest party = po::ParseFormation("circle");
    CHECK(party.ok && !party.hasBot && party.formation == "circle");
    CHECK(po::ParseFormation("  SHIELD ").ok && po::ParseFormation("  SHIELD ").formation == "shield");
    for (char const* word : { "default", "melee", "queue", "chaos", "circle", "line", "shield", "arrow", "near", "far" })
        CHECK(po::ParseFormation(word).ok);

    // Two words: that bot only; the bot name keeps its case.
    po::FormationRequest named = po::ParseFormation("Shadow line");
    CHECK(named.ok && named.hasBot && named.bot == "Shadow" && named.formation == "line");

    // The engine's own extra words (`reset`, `?`, `show`, a custom name) are not player words (TB's IsPublicFormation).
    CHECK(!po::ParseFormation("reset").ok);
    CHECK(!po::ParseFormation("?").ok);
    CHECK(!po::ParseFormation("").ok);
    CHECK(!po::ParseFormation("Shadow").ok);            // a lone word must be a formation
    CHECK(!po::ParseFormation("Shadow circle extra").ok);
    CHECK(!po::ParseFormation("Shadow reset").ok);
}

static void TestStrategyChanges()
{
    // The change line: comma-separated [+-~]name items, spaces inside a name allowed ("+pull back").
    po::ChangeList one = po::ParseChanges("+aoe");
    CHECK(one.ok && one.items.size() == 1 && one.items[0].op == '+' && one.items[0].name == "aoe");

    po::ChangeList many = po::ParseChanges("-aoe, ~grind ,+pull back");
    CHECK(many.ok && many.items.size() == 3);
    CHECK(many.items[0].op == '-' && many.items[0].name == "aoe");
    CHECK(many.items[1].op == '~' && many.items[1].name == "grind");
    CHECK(many.items[2].op == '+' && many.items[2].name == "pull back");

    CHECK(!po::ParseChanges("").ok);
    CHECK(!po::ParseChanges("aoe").ok);           // no operator
    CHECK(!po::ParseChanges("+").ok);             // no name
    CHECK(!po::ParseChanges("+,aoe").ok);
    CHECK(!po::ParseChanges("+aoe,").ok);         // trailing comma, TB's own refusal

    CHECK(po::LooksLikeStrategyChange("+aoe"));
    CHECK(po::LooksLikeStrategyChange("  ~grind"));
    CHECK(!po::LooksLikeStrategyChange("reset"));
    CHECK(!po::LooksLikeStrategyChange(""));

    // The whole list is all-or-nothing: the first unknown name is the one reported.
    po::ChangeList list = po::ParseChanges("+aoe,+bogus");
    CHECK(list.ok);
    std::vector<std::string> const known = { "aoe", "grind" };
    CHECK(po::FirstUnknownChange(list, known) == "bogus");
    CHECK(po::FirstUnknownChange(po::ParseChanges("+aoe,-grind"), known).empty());

    // The role suffixes.
    CHECK(po::ParseRoleFilter("@tank") == po::RoleFilter::Tank);
    CHECK(po::ParseRoleFilter("@HEAL") == po::RoleFilter::Heal);
    CHECK(po::ParseRoleFilter("@dps") == po::RoleFilter::Dps);
    CHECK(po::ParseRoleFilter("@melee") == po::RoleFilter::Melee);
    CHECK(po::ParseRoleFilter("@ranged") == po::RoleFilter::Ranged);
    CHECK(po::ParseRoleFilter("@healer") == po::RoleFilter::Invalid);
    CHECK(po::ParseRoleFilter("Shadow") == po::RoleFilter::Invalid);
}

static void TestActionReply()
{
    po::ActionReply reply;
    CHECK(po::ParseActionReply("TBM:ACTION_ACK|guard|bot:Shadow|1|-", reply));
    CHECK(reply.ok && reply.intent == "guard" && reply.scope == "bot:Shadow" && reply.count == 1 && reply.detail == "-");
    CHECK(po::PlayerLine("guard", reply) == "TortoiseBots: guard Shadow: ok");

    CHECK(po::ParseActionReply("TBM:ACTION_ACK|use|bot:Shadow|1|Sturdy Chest", reply));
    CHECK(po::PlayerLine("use", reply) == "TortoiseBots: use Shadow: ok Sturdy Chest");

    CHECK(po::ParseActionReply("TBM:ACTION_ACK|repair|party|3|-", reply));
    CHECK(reply.count == 3 && po::PlayerLine("repair", reply) == "TortoiseBots: repair: ok 3 bot(s)");

    CHECK(po::ParseActionReply("TBM:ACTION_ERR|pullback|no-pull-strategy|the bot has no `pull` combat strategy", reply));
    CHECK(!reply.ok && reply.intent == "pullback" && reply.code == "no-pull-strategy");
    CHECK(po::PlayerLine("pullback", reply) ==
        "TortoiseBots: pullback: refused no-pull-strategy: the bot has no `pull` combat strategy");

    // Anything that is not one of the two shapes is passed through untouched by the caller.
    CHECK(!po::ParseActionReply("TortoiseBots: stats: ok 2 bot(s)", reply));
    CHECK(!po::ParseActionReply("TBM:ACTION_ACK|guard|party|1", reply));       // truncated
    CHECK(!po::ParseActionReply("", reply));
}

int main()
{
    TestFormation();
    TestStrategyChanges();
    TestActionReply();
    std::printf("test_player_ops_policy: %d checks passed\n", checks);
    return 0;
}
