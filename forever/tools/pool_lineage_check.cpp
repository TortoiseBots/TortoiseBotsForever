// Standalone test of the pool lineage store (forever/src/host/pool/TbPoolLineageStore.cpp) against the fake characters
// database of forever/tools/pool_registry_fakes:
//   g++ -std=c++17 -O0 -Wall -Wextra -I forever/tools/pool_registry_fakes -I forever/src -I .
//       forever/tools/pool_lineage_check.cpp forever/src/host/pool/TbPoolLineageStore.cpp
//       -o /tmp/pool_lineage_check && /tmp/pool_lineage_check
//
// What is exercised: the table's rows load into the line sizes and class masks the roll reads, a recorded alt lands and is
// indexed once (a duplicate write does not count twice), the level-60 stamp is written once, and a pool reset clears both
// the rows and the memory.
#include "DatabaseEnv.h"
#include "Log.h"
#include "StringFormat.h"

#include "host/pool/TbPoolLineageStore.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

namespace store = TortoiseBots::pool::lineage::store;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{

void Setup()
{
    CharacterDatabase = FakePoolDatabase();
    CharacterDatabase.extraTables["tortoise_bots_lineage"] = { "guid", "parent_guid", "founder_guid", "name", "race", "class", "created_at", "reached_60_at" };
    store::Load();
}

void SeedRows()
{
    CharacterDatabase.lineageRows.push_back(FakePoolDatabase::LineageRow{ 201, 200, 200, "Altone", 1, 2, 1000, 0 });
    CharacterDatabase.lineageRows.push_back(FakePoolDatabase::LineageRow{ 202, 201, 200, "Alttwo", 3, 4, 5000, 0 });
}

} // namespace

int main()
{
    // An empty table loads and answers the founder defaults.
    Setup();
    CHECK(store::Ready());
    CHECK(store::Count(6000).alts == 0);
    CHECK(!store::IsAlt(200));
    CHECK(store::FounderOf(200) == 200);
    CHECK(store::LineageSize(200) == 1);
    CHECK(store::AltClassMask(200) == 0);
    CHECK(store::LastCreatedAt() == 0);

    // Rows load into the lines, the taken classes and the rate limiter.
    SeedRows();
    store::Load();
    CHECK(store::Ready());
    CHECK(store::IsAlt(201) && store::IsAlt(202) && !store::IsAlt(200));
    CHECK(store::FounderOf(202) == 200 && store::FounderOf(201) == 200);
    CHECK(store::LineageSize(200) == 3);
    CHECK(store::AltClassMask(200) == ((1u << 1) | (1u << 3)));
    CHECK(store::LastCreatedAt() == 5000);
    store::Totals totals = store::Count(6000);
    CHECK(totals.alts == 2 && totals.last24h == 2 && totals.alliance == 2 && totals.horde == 0);
    totals = store::Count(1000 + 86400);              // the first row is exactly a day old: outside the 24 h count
    CHECK(totals.alts == 2 && totals.last24h == 1);

    // The level-cap stamp lands once in the table and is not written again.
    store::NoteLevel(201, 59, 60, 7000);
    CHECK(CharacterDatabase.lineageRows[0].reached60At == 0);
    store::NoteLevel(201, 60, 60, 7000);
    CHECK(CharacterDatabase.lineageRows[0].reached60At == 7000);
    store::NoteLevel(201, 60, 60, 9000);
    CHECK(CharacterDatabase.lineageRows[0].reached60At == 7000);
    store::NoteLevel(200, 60, 60, 7000);              // a founder has no row: nothing is written
    CHECK(CharacterDatabase.lineageRows.size() == 2);

    // A new alt is recorded, indexed and queued for the guild join; a repeated record counts once.
    store::Alt alt;
    alt.guid = 203;
    alt.parentGuid = 202;
    alt.founderGuid = 200;
    alt.name = "Altthree";
    alt.race = 1;
    alt.klass = 1;
    alt.createdAt = 9000;
    CHECK(store::Record(alt));
    CHECK(store::IsAlt(203) && store::FounderOf(203) == 200);
    CHECK(store::LineageSize(200) == 4);
    CHECK(store::AltClassMask(200) == ((1u << 0) | (1u << 1) | (1u << 3)));
    CHECK(store::LastCreatedAt() == 9000);
    CHECK(CharacterDatabase.lineageRows.size() == 3);
    CHECK(store::Record(alt));
    CHECK(store::LineageSize(200) == 4);
    CHECK(CharacterDatabase.lineageRows.size() == 3);
    std::vector<store::Alt> const pending = store::TakePendingGuildJoins();
    CHECK(pending.size() == 1 && pending[0].guid == 203);
    CHECK(store::TakePendingGuildJoins().empty());

    // A recorded alt whose row the table refuses (the write-back sees no row) is not indexed.
    CharacterDatabase.failLineageInserts = true;
    store::Alt refused = alt;
    refused.guid = 204;
    refused.name = "Altfour";
    CHECK(!store::Record(refused));
    CHECK(!store::IsAlt(204));
    CHECK(store::LineageSize(200) == 4);
    CharacterDatabase.failLineageInserts = false;

    // The pool reset clears the rows and the memory.
    store::Reset();
    CHECK(CharacterDatabase.lineageRows.empty());
    CHECK(!store::IsAlt(201) && !store::IsAlt(203));
    CHECK(store::LineageSize(200) == 1);
    CHECK(store::LastCreatedAt() == 0);
    CHECK(store::Count(6000).alts == 0);

    // A restart reads the table again.
    SeedRows();
    store::Load();
    CHECK(store::Ready() && store::Count(6000).alts == 2 && store::LastCreatedAt() == 5000);

    if (g_fail)
    {
        std::printf("RESULT: FAIL (%d of %d checks)\n", g_fail, g_checks);
        return 1;
    }
    std::printf("RESULT: PASS (%d checks)\n", g_checks);
    return 0;
}
