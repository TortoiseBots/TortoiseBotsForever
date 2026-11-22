// #189: the core-free half of the class-quest spells (forever/src/host/TbClassQuestSpellsPure.h).
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_class_quest_spells.cpp -o /tmp/test_class_quest_spells && /tmp/test_class_quest_spells
// The fixtures are QuestRaw literals copied from the pinned core's quest data (CLASS-QUEST-SPELLS-SPEC.md section 3).
#include "forever/src/host/TbClassQuestSpellsPure.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace Q = TortoiseBots::questspells;

static int g_checks = 0;
static bool g_fail = false;

static void Check(bool ok, char const* caseName, char const* what, int line)
{
    ++g_checks;
    if (ok)
        return;
    g_fail = true;
    std::printf("FAIL %s: %s (line %d)\n", caseName, what, line);
}

#define CHECK(caseName, cond) Check((cond), (caseName), #cond, __LINE__)

static char const* kCase1 = "case 1 (level-1 orc warlock gets 688)";

// A new level-1 orc warlock that knows nothing is taught Summon Imp.
static void TestNewWarlockGetsImp()
{
    Q::QuestRaw const stolenTome{ 1598, 256, false, 1, 7763, { 688 }, { 688 }, 0, {} };
    Q::QuestRaw const beginnings{ 1485, 256, false, 1, 7763, { 688 }, { 688 }, 0, {} };

    CHECK(kCase1, Q::FindRow(9, 688) != nullptr);
    CHECK(kCase1, Q::CollectTaught(beginnings, 9) == std::vector<uint32_t>{ 688 });
    CHECK(kCase1, Q::CollectTaught(stolenTome, 9) == std::vector<uint32_t>{ 688 });

    Q::AllowedSpell const* row = Q::FindRow(9, 688);
    if (!row)
        return;
    std::vector<Q::Candidate> const cands{ { 1485, true, 1 } };
    Q::Decision const d = Q::Decide(*row, 1, cands, /*known*/ false, /*fits*/ true);
    CHECK(kCase1, d.verdict == Q::Verdict::Teach);
    CHECK(kCase1, d.spellId == 688);
    CHECK(kCase1, d.questId == 1485);
    CHECK(kCase1, d.gate == 1);
}

int main()
{
    TestNewWarlockGetsImp();
    if (g_fail)
    {
        std::printf("%d checks, FAILED\n", g_checks);
        return 1;
    }
    std::printf("all %d checks passed\n", g_checks);
    return 0;
}
