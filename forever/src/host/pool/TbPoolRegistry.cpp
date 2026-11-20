// W0 (FOREVER-W0-W4-SPEC.md, round W0-A): the pool registry of host/pool/TbPoolRegistry.h.
//
// The DDL is forever/sql/characters/2026_11_20_01_tb_pool.sql, kept here as text and run once when the key is on, so an enabled
// server works without the migration. ForeverCore aborts the world on a statement naming a missing table or column
// (MySQLConnection.cpp), so every statement the registry makes goes through the guard of compat/TbCompat_WL0.h, which asks
// information_schema first. The column check is repeated before every write: a table dropped or altered after the first check must
// switch the pool off, not reach the core.
#include "host/pool/TbPoolRegistry.h"

#include "compat/TbCompat_WL0.h"

#include "AccountMgr.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "StringFormat.h"

#include <algorithm>
#include <ctime>
#include <set>
#include <string>

// The guard's one log line: global, as the header declares it (the shim's `sLog` is not the core's logger; this TU sees TC_LOG_ERROR).
void PoolGuardLogCompat(std::string const& message)
{
    TC_LOG_ERROR("tortoisebots", "{}", message);
}

namespace TortoiseBots
{
namespace pool
{
namespace
{
// The spec's cap: at most 10 characters per pool account.
constexpr std::uint32_t kCharactersPerAccount = 10;
char const* const kAccountTable = "tb_pool_account";
char const* const kCharacterTable = "tb_pool_character";
char const* const kAccountColumns = "`account_id`, `username`, `created`";
char const* const kCharacterColumns = "`guid`, `account_id`, `race`, `class`, `gender`, `created`, `last_login`, `last_logout`";
char const* const kSelectAccounts = "SELECT `account_id`, `username`, `created` FROM `tb_pool_account`";
char const* const kSelectCharacters = "SELECT `guid`, `account_id`, `race`, `class`, `gender`, `created`, `last_login`, `last_logout` FROM `tb_pool_character`";
char const* const kCreateAccountTable =
    "CREATE TABLE IF NOT EXISTS `tb_pool_account` ("
    "`account_id` int unsigned NOT NULL,"
    "`username` varchar(16) NOT NULL,"
    "`created` bigint NOT NULL DEFAULT '0',"
    "PRIMARY KEY (`account_id`)"
    ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";
char const* const kCreateCharacterTable =
    "CREATE TABLE IF NOT EXISTS `tb_pool_character` ("
    "`guid` bigint unsigned NOT NULL,"
    "`account_id` int unsigned NOT NULL,"
    "`race` tinyint unsigned NOT NULL,"
    "`class` tinyint unsigned NOT NULL,"
    "`gender` tinyint unsigned NOT NULL,"
    "`created` bigint NOT NULL DEFAULT '0',"
    "`last_login` bigint NOT NULL DEFAULT '0',"
    "`last_logout` bigint NOT NULL DEFAULT '0',"
    "PRIMARY KEY (`guid`)"
    ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

struct State
{
    bool configured = false;
    bool enabled = false;
    bool tableReady = false;
    bool tableWarned = false;
    bool tableTried = false;    // the module's own two CREATEs ran once for this config
    bool loadTried = false;
    std::uint32_t createPerMinute = 30;
    std::vector<Account> accounts;
    std::vector<Character> characters;
};

State& Get()
{
    static State state;
    return state;
}

// The information_schema check of both tables' columns. Runs on a synchronous connection: a queued statement could race it. Called
// before the load and again before EVERY write (a cached `true` is never trusted, as in the commander store).
bool CheckSchema(State& s)
{
    if (!s.enabled)
        return false;
    if (!s.tableTried)
    {
        s.tableTried = true;
        PoolCharacterExecuteCompat(kCreateAccountTable);      // on a database whose user may not create tables the rows are simply not stored
        PoolCharacterExecuteCompat(kCreateCharacterTable);
    }
    std::set<std::string> const accountColumns = { "account_id", "username", "created" };
    std::set<std::string> const characterColumns = { "guid", "account_id", "race", "class", "gender", "created", "last_login", "last_logout" };
    s.tableReady = CharacterSchemaHasCompat(kAccountTable, accountColumns) && CharacterSchemaHasCompat(kCharacterTable, characterColumns);
    if (!s.tableReady && !s.tableWarned)
    {
        s.tableWarned = true;
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: TortoiseBots.Pool.Enable is on but `{}` or `{}` is missing or lacks a column: the bot pool is off. Apply forever/sql/characters/2026_11_20_01_tb_pool.sql.",
            kAccountTable, kCharacterTable);
    }
    return s.tableReady;
}

std::vector<Account> ReadAccounts()
{
    std::vector<Account> rows;
    QueryResult result = PoolCharacterQueryCompat(kSelectAccounts);
    if (!result)
        return rows;
    // The core's Query hands the result over standing on its first row (an empty answer is a null result), so that row is read
    // before the loop advances.
    do
    {
        Field* fields = result->Fetch();
        Account row;
        row.id = fields[0].GetUInt32();
        row.username = fields[1].GetString();
        row.created = std::int64_t(fields[2].GetUInt64());
        if (row.id && !row.username.empty())
            rows.push_back(std::move(row));
    } while (result->NextRow());
    return rows;
}

std::vector<Character> ReadCharacters()
{
    std::vector<Character> rows;
    QueryResult result = PoolCharacterQueryCompat(kSelectCharacters);
    if (!result)
        return rows;
    do
    {
        Field* fields = result->Fetch();
        Character row;
        row.guid = fields[0].GetUInt64();
        row.accountId = fields[1].GetUInt32();
        row.race = fields[2].GetUInt8();
        row.klass = fields[3].GetUInt8();
        row.gender = fields[4].GetUInt8();
        row.created = std::int64_t(fields[5].GetUInt64());
        row.lastLogin = std::int64_t(fields[6].GetUInt64());
        row.lastLogout = std::int64_t(fields[7].GetUInt64());
        if (row.guid && row.accountId)
            rows.push_back(row);
    } while (result->NextRow());
    return rows;
}

// The account is still there in the auth database: `AccountMgr::GetName` is the only check (no auth SQL, and a pool row whose
// account was deleted is ignored, never touched).
bool AccountExists(Account const& account)
{
    std::string name;
    return AccountMgr::GetName(account.id, name) && !name.empty();
}

// One read of both tables: an account that is gone takes its characters with it (they are unusable, do less).
void LoadRows(State& s)
{
    s.accounts.clear();
    s.characters.clear();
    std::vector<Account> accounts = ReadAccounts();
    std::size_t droppedAccounts = 0;
    for (Account& account : accounts)
    {
        if (!AccountExists(account))
        {
            ++droppedAccounts;
            continue;
        }
        s.accounts.push_back(std::move(account));
    }
    std::vector<Character> characters = ReadCharacters();
    std::size_t droppedCharacters = 0;
    for (Character& character : characters)
    {
        auto const found = std::find_if(s.accounts.begin(), s.accounts.end(), [&](Account const& account) { return account.id == character.accountId; });
        if (found == s.accounts.end())
        {
            ++droppedCharacters;
            continue;
        }
        s.characters.push_back(character);
    }
    if (droppedAccounts || droppedCharacters)
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: the pool registry names {} account(s) that are not in the auth database and {} character(s) of such accounts: ignored",
            droppedAccounts, droppedCharacters);
}

bool Writable(State& s)
{
    if (!s.configured)
        LoadConfig();
    return CheckSchema(s);
}

// The row a write must find again, or the write did not land.
Account const* FindAccountRow(std::vector<Account> const& rows, std::uint32_t id)
{
    for (Account const& row : rows)
        if (row.id == id)
            return &row;
    return nullptr;
}

bool SameCharacter(Character const& a, Character const& b)
{
    return a.guid == b.guid && a.accountId == b.accountId && a.race == b.race && a.klass == b.klass && a.gender == b.gender && a.created == b.created;
}
} // namespace

void LoadConfig()
{
    State& s = Get();
    bool const reload = s.configured;
    s.configured = true;
    s.enabled = sConfigMgr->GetBoolDefault("TortoiseBots.Pool.Enable", false);
    s.createPerMinute = std::uint32_t(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.Pool.CreatePerMinute", 30), 0, 600));
    if (!reload)
        return;
    // A config reload re-reads everything: the key, the two tables and the rows. A server started with the key off and turned on
    // with `.reload config` must create and read the rows then.
    s.tableReady = false;
    s.tableWarned = false;
    s.tableTried = false;
    s.loadTried = false;
    s.accounts.clear();
    s.characters.clear();
}

bool Enabled()
{
    State& s = Get();
    if (!s.configured)
        LoadConfig();
    if (!s.enabled)
        return false;
    return CheckSchema(s);
}

std::uint32_t CreatePerMinute()
{
    State& s = Get();
    if (!s.configured)
        LoadConfig();
    return s.enabled ? s.createPerMinute : 0;
}

std::vector<Account> const& Accounts()
{
    State& s = Get();
    static std::vector<Account> const empty;
    if (!s.configured)
        LoadConfig();
    if (!s.enabled || (!s.tableReady && !CheckSchema(s)))
        return empty;
    if (s.loadTried)
        return s.accounts;
    s.loadTried = true;
    LoadRows(s);
    return s.accounts;
}

std::vector<Character> const& Characters()
{
    State& s = Get();
    static std::vector<Character> const empty;
    if (!s.configured)
        LoadConfig();
    if (!s.enabled || (!s.tableReady && !CheckSchema(s)))
        return empty;
    if (s.loadTried)
        return s.characters;
    s.loadTried = true;
    LoadRows(s);
    return s.characters;
}

bool AccountRegistered(std::uint32_t accountId)
{
    for (Account const& account : Accounts())
        if (account.id == accountId)
            return true;
    return false;
}

std::uint32_t CharactersOnAccount(std::uint32_t accountId)
{
    std::uint32_t count = 0;
    for (Character const& character : Characters())
        if (character.accountId == accountId)
            ++count;
    return count;
}

std::uint32_t AccountWithRoom()
{
    // The first account with room is the one creation fills.
    for (Account const& account : Accounts())
        if (CharactersOnAccount(account.id) < kCharactersPerAccount)
            return account.id;
    return 0;
}

std::string NextAccountName()
{
    std::uint32_t highest = 0;
    for (Account const& account : Accounts())
    {
        if (account.username.compare(0, 6, "TBPOOL") != 0 || account.username.size() <= 6)
            continue;
        std::string const digits = account.username.substr(6);
        std::uint32_t number = 0;
        bool valid = digits.size() <= 4;
        for (char const c : digits)
        {
            if (c < '0' || c > '9')
                valid = false;
            else
                number = number * 10 + std::uint32_t(c - '0');
        }
        if (valid)
            highest = std::max(highest, number);
    }
    return Trinity::StringFormat("TBPOOL{:04}", highest + 1);
}

bool StoreAccount(Account const& account)
{
    State& s = Get();
    if (!account.id || account.username.empty() || !Writable(s))
        return false;
    std::string username = account.username;
    CharacterDatabase.EscapeString(username);
    PoolCharacterExecuteCompat(Trinity::StringFormat(
        "INSERT INTO `tb_pool_account` ({}) VALUES ({}, '{}', {})", kAccountColumns, account.id, username, account.created));
    // A one-way statement cannot answer, so the row is read back: memory changes only after the database really holds it.
    std::vector<Account> const rows = ReadAccounts();
    Account const* now = FindAccountRow(rows, account.id);
    if (!now || now->username != account.username)
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: pool account #{} ({}) was not stored (the row is not there after the write)",
            account.id, account.username);
        return false;
    }
    auto const found = std::find_if(s.accounts.begin(), s.accounts.end(), [&](Account const& row) { return row.id == account.id; });
    if (found == s.accounts.end())
        s.accounts.push_back(*now);
    else
        *found = *now;
    return true;
}

bool StoreCharacter(Character const& character)
{
    State& s = Get();
    if (!character.guid || !character.accountId || !Writable(s))
        return false;
    PoolCharacterExecuteCompat(Trinity::StringFormat(
        "INSERT INTO `tb_pool_character` ({}) VALUES ({}, {}, {}, {}, {}, {}, {}, {})", kCharacterColumns, character.guid,
        character.accountId, uint32(character.race), uint32(character.klass), uint32(character.gender), character.created,
        character.lastLogin, character.lastLogout));
    Character now;
    if (!FindCharacter(character.guid, now) || !SameCharacter(now, character))
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: pool character #{} ({}) was not stored (the row is not there after the write)",
            character.guid, character.accountId);
        return false;
    }
    auto const found = std::find_if(s.characters.begin(), s.characters.end(), [&](Character const& row) { return row.guid == character.guid; });
    if (found == s.characters.end())
        s.characters.push_back(now);
    else
        *found = now;
    return true;
}

bool FindCharacter(std::uint64_t guid, Character& out)
{
    State& s = Get();
    if (!Writable(s))
        return false;
    std::vector<Character> const rows = ReadCharacters();
    for (Character const& row : rows)
    {
        if (row.guid == guid)
        {
            out = row;
            return true;
        }
    }
    return false;
}

} // namespace pool
} // namespace TortoiseBots
