// Standalone test of the pool's registry and creation (forever/src/host/pool/TbPoolRegistry.cpp and TbPoolCreate.cpp):
//   g++ -std=c++17 -O1 -Wall -Wextra -DTORTOISEBOTS_SLICE1 -I forever/tools/pool_registry_fakes -I forever/src -I .
//       forever/tools/pool_registry_check.cpp forever/src/host/pool/TbPoolRegistry.cpp forever/src/host/pool/TbPoolCreate.cpp
//       -o /tmp/pool_registry_check && /tmp/pool_registry_check
//
// The two translation units are the module's own, compiled against a fake core: a fake characters database with ForeverCore's
// result-set contract and the registry's SQL shapes, a fake auth database behind AccountMgr, a fake character cache and a fake
// BotMgr::CreateCharacter. What is exercised is the behaviour the round fixes:
//  - a registry row whose account id now belongs to a real account is marked stale and never used (name, id back-lookup and
//    creation stamp each catch a case);
//  - a creation writes its claim row before the irreversible step and a crash after either step is finished or removed by
//    Reconcile - never left as an unmanaged account or character;
//  - the total cap refuses a create when the pool is full, and clamps a request that asks for more than fits.
#include "DatabaseEnv.h"
#include "AccountMgr.h"
#include "CharacterCache.h"
#include "Config.h"
#include "Log.h"
#include "ObjectGuid.h"
#include "Random.h"
#include "StringFormat.h"
#include "TbBotMgr.h"
#include "runtime/BotNameService.h"

#include "host/pool/TbPoolCreate.h"
#include "host/pool/TbPoolRegistry.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace pool = TortoiseBots::pool;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
char const* const kStamp = "0123456789ABCDEF";
char const* const kOtherStamp = "FEDCBA9876543210";

void Reset()
{
    CharacterDatabase = FakePoolDatabase();
    fakeAccounts.clear();
    fakeNextAccountId = 1;
    fakeCharacterCache.clear();
    fakeBotMgrState = FakeBotMgrState();
    fakeNextCharacterGuid = 1;
    TortoiseBots::fakeBotNames.clear();
    TortoiseBots::fakeBotNameIndex = 0;
    fakeConfig.bools.clear();
    fakeConfig.ints.clear();
    fakeConfig.bools["TortoiseBots.Pool.Enable"] = true;
    fakeConfig.ints["TortoiseBots.Pool.CreatePerMinute"] = 600;
    fakeConfig.ints["TortoiseBots.Pool.MaxCharacters"] = 50;
    pool::LoadConfig();          // the first call only reads the keys
    pool::LoadConfig();          // the second one is a reload: the rows and the schema cache start empty
}

void Name(std::string name)
{
    TortoiseBots::fakeBotNames = { std::move(name) };
    TortoiseBots::fakeBotNameIndex = 0;
}

void RunJob()
{
    for (int i = 0; i < 200 && pool::Creating(); ++i)
        pool::CreateUpdate(1000000);
}

FakePoolDatabase::AccountRow AccountRow(std::string username, bool hasId, uint32 id, std::string stamp, std::string state)
{
    FakePoolDatabase::AccountRow row;
    row.username = std::move(username);
    row.hasId = hasId;
    row.id = id;
    row.stamp = std::move(stamp);
    row.state = std::move(state);
    row.created = 1;
    return row;
}

void SeedAccount(std::string username, uint32 id, std::string stamp, std::string state)
{
    fakeAccounts.push_back(FakeAccount{ id, username, stamp });
    fakeNextAccountId = std::max(fakeNextAccountId, id + 1);
    CharacterDatabase.accounts.push_back(AccountRow(username, true, id, stamp, state));
}

void SeedCharacter(std::string name, uint64 guid, uint32 accountId, std::string state)
{
    fakeCharacterCache.push_back(FakeCachedCharacter{ guid, accountId, name, 0, 1, 1 });
    FakePoolDatabase::CharacterRow row;
    row.name = std::move(name);
    row.hasGuid = true;
    row.guid = guid;
    row.accountId = accountId;
    row.race = 1;
    row.klass = 1;
    row.gender = 0;
    row.state = std::move(state);
    row.created = 1;
    CharacterDatabase.characters.push_back(row);
}

// A pool of `characters` ready characters, ten per account, every row and account carrying its stamp (a valid identity).
void SeedPool(uint32 characters)
{
    uint32 made = 0;
    for (uint32 number = 1; made < characters; ++number)
    {
        std::string const username = "TBPOOL" + std::to_string(1000 + number);
        uint32 const id = number;
        SeedAccount(username, id, kStamp, "ready");
        for (uint32 onAccount = 0; onAccount < 10 && made < characters; ++onAccount, ++made)
            SeedCharacter("Bot" + std::to_string(made), 1000 + made, id, "ready");
    }
}

template <class T>
T const& At(std::vector<T> const& rows, std::size_t index)
{
    static T const none{};
    return index < rows.size() ? rows[index] : none;
}

int IndexOf(std::string const& event)
{
    for (std::size_t i = 0; i < fakePoolEvents.size(); ++i)
        if (fakePoolEvents[i] == event)
            return int(i);
    return -1;
}

std::string const& OnlyAccountStamp()
{
    static std::string const none;
    return CharacterDatabase.accounts.empty() ? none : CharacterDatabase.accounts.front().stamp;
}

void TestIdReuseIsStale()
{
    Reset();
    // The id the registry names now belongs to a real account.
    fakeAccounts.push_back(FakeAccount{ 3, "REALPLAYER", "REAL@EXAMPLE" });
    CharacterDatabase.accounts.push_back(AccountRow("TBPOOL0001", true, 3, kStamp, "ready"));
    SeedCharacter("Poolbot", 500, 3, "ready");

    CHECK(pool::Accounts().empty());
    CHECK(pool::Characters().empty());
    CHECK(pool::AccountWithRoom() == 0);
    CHECK(CharacterDatabase.accounts.size() == 1);
    CHECK(At(CharacterDatabase.accounts, 0).state == "stale");
    // And the real account was not touched.
    CHECK(fakeAccounts.size() == 1 && At(fakeAccounts, 0).name == "REALPLAYER");
}

void TestRenamedRealAccountIsStale()
{
    Reset();
    // Even renamed to the pool's own name, the account's id and name match but its stamp does not.
    fakeAccounts.push_back(FakeAccount{ 3, "TBPOOL0001", "REAL@EXAMPLE" });
    CharacterDatabase.accounts.push_back(AccountRow("TBPOOL0001", true, 3, kStamp, "ready"));

    CHECK(pool::Accounts().empty());
    CHECK(At(CharacterDatabase.accounts, 0).state == "stale");
}

void TestReusedNameIsStale()
{
    Reset();
    // The registry's username now resolves to another account: the row names an id that no longer exists.
    fakeAccounts.push_back(FakeAccount{ 9, "TBPOOL0001", kStamp });
    CharacterDatabase.accounts.push_back(AccountRow("TBPOOL0001", true, 3, kStamp, "ready"));

    CHECK(pool::Accounts().empty());
    CHECK(At(CharacterDatabase.accounts, 0).state == "stale");
}

void TestTrustedRowIsUsed()
{
    Reset();
    SeedAccount("TBPOOL0001", 3, kStamp, "ready");
    SeedCharacter("Poolbot", 500, 3, "ready");

    CHECK(pool::Accounts().size() == 1);
    CHECK(pool::Characters().size() == 1);
    CHECK(pool::AccountRegistered(3));
    CHECK(pool::AccountWithRoom() == 3);
    CHECK(At(CharacterDatabase.accounts, 0).state == "ready");
}

void TestCreationWritesTheClaimFirst()
{
    Reset();
    Name("Alarick");

    pool::CreateStart const start = pool::StartCreate(1);
    CHECK(start.started);
    RunJob();

    CHECK(fakeAccounts.size() == 1);
    CHECK(At(fakeAccounts, 0).name == "TBPOOL0001");
    CHECK(CharacterDatabase.accounts.size() == 1);
    CHECK(At(CharacterDatabase.accounts, 0).state == "ready");
    CHECK(At(CharacterDatabase.accounts, 0).hasId);
    CHECK(At(CharacterDatabase.accounts, 0).stamp == OnlyAccountStamp());
    CHECK(At(fakeAccounts, 0).email == At(CharacterDatabase.accounts, 0).stamp);   // the stamp is the account's e-mail
    CHECK(CharacterDatabase.characters.size() == 1);
    CHECK(At(CharacterDatabase.characters, 0).name == "Alarick");
    CHECK(At(CharacterDatabase.characters, 0).state == "ready");
    CHECK(At(CharacterDatabase.characters, 0).hasGuid);
    CHECK(pool::PoolCharacters() == 1);

    // The write-ahead order: the account claim is stored before the account is made, the character claim before the character.
    int const accountClaim = IndexOf("INSERT tb_pool_account TBPOOL0001");
    int const accountMade = IndexOf("CreateAccount TBPOOL0001");
    int const characterClaim = IndexOf("INSERT tb_pool_character Alarick");
    int const characterMade = IndexOf("CreateCharacter Alarick");
    CHECK(accountClaim >= 0 && accountMade >= 0 && accountClaim < accountMade);
    CHECK(characterClaim >= 0 && characterMade >= 0 && characterClaim < characterMade);
}

void TestCrashAfterAccountCreationIsRemoved()
{
    Reset();
    Name("Alarick");
    CharacterDatabase.failCharacterInserts = true;    // the character claim cannot land: the account is left without one

    pool::CreateStart start = pool::StartCreate(1);
    CHECK(start.started);
    RunJob();
    CHECK(fakeAccounts.size() == 1);                  // the account was made
    CHECK(CharacterDatabase.accounts.size() == 1);
    CHECK(At(CharacterDatabase.accounts, 0).state == "creating");
    CHECK(CharacterDatabase.characters.empty());

    // The next create reconciles first: the verified pool account with no character is deleted, then the new one is made.
    CharacterDatabase.failCharacterInserts = false;
    Name("Bromley");
    start = pool::StartCreate(1);
    CHECK(start.started);
    RunJob();

    CHECK(fakeAccounts.size() == 1);                  // exactly one pool account: the orphaned one is gone
    CHECK(pool::Accounts().size() == 1);
    CHECK(CharacterDatabase.characters.size() == 1);
    CHECK(At(CharacterDatabase.characters, 0).name == "Bromley");
    CHECK(At(CharacterDatabase.characters, 0).state == "ready");
    CHECK(pool::PoolCharacters() == 1);
}

void TestCrashAfterCharacterCreationIsFinished()
{
    Reset();
    Name("Alarick");
    CharacterDatabase.failCharacterUpdate = true;     // the character is made, its row's `ready` write does not land

    pool::CreateStart start = pool::StartCreate(1);
    CHECK(start.started);
    RunJob();

    CHECK(fakeBotMgrState.createCalls == 1);
    CHECK(fakeCharacterCache.size() == 1);
    CHECK(CharacterDatabase.characters.size() == 1);
    CHECK(At(CharacterDatabase.characters, 0).name == "Alarick");
    CHECK(At(CharacterDatabase.characters, 0).state == "creating");
    CHECK(!At(CharacterDatabase.characters, 0).hasGuid);

    // The next start adopts the character (its name, in the cache, is on the claim's account), does not make it again, and
    // the account row becomes ready; the new job makes one more.
    CharacterDatabase.failCharacterUpdate = false;
    Name("Bromley");
    start = pool::StartCreate(1);
    CHECK(start.started);
    CHECK(fakeBotMgrState.createCalls == 1);          // reconciliation adopted, did not create
    RunJob();

    CHECK(fakeBotMgrState.createCalls == 2);
    CHECK(CharacterDatabase.characters.size() == 2);
    for (FakePoolDatabase::CharacterRow const& row : CharacterDatabase.characters)
    {
        CHECK(row.state == "ready");
        CHECK(row.hasGuid);
        CHECK(row.guid == sCharacterCache->GetCharacterGuidByName(row.name).GetCounter());
    }
    CHECK(pool::Characters().size() == 2);
}

void TestTheTotalCapRefuses()
{
    Reset();
    SeedPool(50);
    CHECK(pool::PoolCharacters() == 50);

    pool::CreateStart const start = pool::StartCreate(1);
    CHECK(!start.started);
    CHECK(start.message.find("cap is 50") != std::string::npos);
    CHECK(start.message.find("MaxCharacters") != std::string::npos);
    CHECK(fakeBotMgrState.createCalls == 0);
}

void TestTheTotalCapClamps()
{
    Reset();
    SeedPool(48);
    TortoiseBots::fakeBotNames = { "Newone", "Newtwo" };
    TortoiseBots::fakeBotNameIndex = 0;

    pool::CreateStart const start = pool::StartCreate(10);
    CHECK(start.started);
    CHECK(start.message.find(" 2 ") != std::string::npos || start.message.find("the 2 that fit") != std::string::npos);
    RunJob();

    CHECK(pool::PoolCharacters() == 50);
    CHECK(CharacterDatabase.characters.size() == 50);
    CHECK(fakeBotMgrState.createCalls == 2);
}

void TestAForeignAccountUnderAClaimIsNeverDeleted()
{
    Reset();
    // A claim row, but the account of that name is somebody else's (different stamp).
    fakeAccounts.push_back(FakeAccount{ 3, "TBPOOL0005", "REAL@EXAMPLE" });
    CharacterDatabase.accounts.push_back(AccountRow("TBPOOL0005", true, 3, kStamp, "creating"));

    pool::Reconcile();

    CHECK(fakeAccounts.size() == 1);                  // never deleted
    CHECK(At(fakeAccounts, 0).name == "TBPOOL0005");
    CHECK(CharacterDatabase.accounts.size() == 1);
    CHECK(At(CharacterDatabase.accounts, 0).state == "stale");
}

void TestAClaimWithNoIdIsResolvedByItsStamp()
{
    Reset();
    // A crash between CreateAccount and the id write: the row has no id, the account's name and stamp are the row's.
    fakeAccounts.push_back(FakeAccount{ 9, "TBPOOL0007", kStamp });
    CharacterDatabase.accounts.push_back(AccountRow("TBPOOL0007", false, 0, kStamp, "creating"));

    pool::Reconcile();

    // It is the pool's account and it has no character: it is removed, and no pool artifact stays behind.
    CHECK(fakeAccounts.empty());
    CHECK(CharacterDatabase.accounts.empty());
    CHECK(pool::Accounts().empty());
}

void TestAClaimWithNoAccountIsDropped()
{
    Reset();
    // The claim was written and the account creation never ran (or never landed): only the pool's row goes.
    CharacterDatabase.accounts.push_back(AccountRow("TBPOOL0008", false, 0, kStamp, "creating"));

    pool::Reconcile();

    CHECK(CharacterDatabase.accounts.empty());
    CHECK(fakeAccounts.empty());
    CHECK(pool::Accounts().empty());
}

void TestAClaimWithAStrangersStampIsNotAdopted()
{
    Reset();
    fakeAccounts.push_back(FakeAccount{ 9, "TBPOOL0007", kOtherStamp });
    CharacterDatabase.accounts.push_back(AccountRow("TBPOOL0007", false, 0, kStamp, "creating"));

    pool::Reconcile();

    CHECK(fakeAccounts.size() == 1);                  // never deleted, never used
    CHECK(CharacterDatabase.accounts.size() == 1);
    CHECK(At(CharacterDatabase.accounts, 0).state == "stale");
}

void TestStaleRowsAreNotCounted()
{
    Reset();
    CharacterDatabase.accounts.push_back(AccountRow("TBPOOL0001", true, 3, kStamp, "stale"));
    CHECK(pool::Accounts().empty());
    CHECK(pool::PoolCharacters() == 0);
    CHECK(pool::NextAccountName() == "TBPOOL0002");
}
} // namespace

int main()
{
    TestIdReuseIsStale();
    TestRenamedRealAccountIsStale();
    TestReusedNameIsStale();
    TestTrustedRowIsUsed();
    TestCreationWritesTheClaimFirst();
    TestCrashAfterAccountCreationIsRemoved();
    TestCrashAfterCharacterCreationIsFinished();
    TestTheTotalCapRefuses();
    TestTheTotalCapClamps();
    TestAForeignAccountUnderAClaimIsNeverDeleted();
    TestAClaimWithNoIdIsResolvedByItsStamp();
    TestAClaimWithNoAccountIsDropped();
    TestAClaimWithAStrangersStampIsNotAdopted();
    TestStaleRowsAreNotCounted();

    if (g_fail)
        std::printf("pool_registry_check: %d checks, %d FAILED\n", g_checks, g_fail);
    else
        std::printf("RESULT: PASS (%d checks)\n", g_checks);

    return g_fail ? 1 : 0;
}
