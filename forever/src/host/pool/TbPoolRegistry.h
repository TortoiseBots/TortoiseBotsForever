// W0 (FOREVER-W0-W4-SPEC.md, round W0-A): the pool's registry in the characters database. `tb_pool_account` lists the accounts the
// module itself created (`TBPOOL0001` ...), `tb_pool_character` the characters on them; only a registered account or character is
// ever touched (decision D2). The tables are forever/sql/characters/2026_11_20_01_tb_pool.sql, and the module runs the two
// CREATE TABLE IF NOT EXISTS statements itself, once, when TortoiseBots.Pool.Enable = 1.
//
// Every statement goes through the characters-database guard of compat/TbCompat_WL0.h: a missing table or column is one error line
// and the pool is off (it does less), never the core's abort (MySQLConnection.cpp).
//
// The rows are read once per config load, on the world thread. `last_login` / `last_logout` are the scheduler's (round W0-B).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace pool
{

struct Account
{
    std::uint32_t id = 0;
    std::string username;
    std::int64_t created = 0;
};

struct Character
{
    std::uint64_t guid = 0;
    std::uint32_t accountId = 0;
    std::uint8_t race = 0;
    std::uint8_t klass = 0;
    std::uint8_t gender = 0;
    std::int64_t created = 0;
    std::int64_t lastLogin = 0;
    std::int64_t lastLogout = 0;
};

// TortoiseBots.Pool.Enable and TortoiseBots.Pool.CreatePerMinute, read now and again on `.reload config` (the rows are re-read then
// too). Also called at boot from TbScripts.cpp.
void LoadConfig();

// True when the key is on AND both tables are there. One error line when an enabled pool has no tables.
bool Enabled();

// How many characters one creation tick may make, per minute (1..600; 0 = the key is off).
std::uint32_t CreatePerMinute();

// The rows that are usable: an account whose `AccountMgr::GetName` still answers (no auth SQL) and its characters. Read on first use.
std::vector<Account> const& Accounts();
std::vector<Character> const& Characters();

bool AccountRegistered(std::uint32_t accountId);
std::uint32_t CharactersOnAccount(std::uint32_t accountId);
// The first account with room for another character (< 10 of the spec's cap), or 0.
std::uint32_t AccountWithRoom();

// `TBPOOL<nnnn>`: one past the highest registered number (0001 when there is none).
std::string NextAccountName();

// One row, written synchronously and read back through the guard. False = the database does not hold it (logged), and the row is NOT
// in memory: a caller must not count it.
bool StoreAccount(Account const& account);
bool StoreCharacter(Character const& character);
// The row of that character as the database has it now, the read-back of a write. False = not there.
bool FindCharacter(std::uint64_t guid, Character& out);

} // namespace pool
} // namespace TortoiseBots
