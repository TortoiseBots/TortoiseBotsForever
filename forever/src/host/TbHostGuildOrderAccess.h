#pragma once

// Per-guild bot rank for guild bank access (TBF #155): the rank every module-owned
// bot in a guild with a real player member is moved to, so the bots share one rank
// the master can open bank tabs to. Backed by `tortoise_bots_guild_bot_rank` (one
// row per guild, written when the player picks a rank with `.tb guildorder rank`);
// guilds without a row use the lowest rank. The on/off switch is
// TortoiseBots.World.GuildOrderBotRank.
//
// Also the order-permission gate (a real player of the bot's guild whose rank may
// edit officer notes) and the bank-access report `.tb guildorder access` prints.
//
// World thread only: every entry point is a `.tb guildorder` command or a guild
// join, never the bot tick.
#include <cstdint>
#include <optional>
#include <string>

class Player;

namespace tbhost
{
namespace guild_order_access
{

// True when TortoiseBots.World.GuildOrderBotRank is on. Read on demand, so
// `.reload config` is enough to turn the rank rule off.
bool BotRankEnabled();

// Characters the module owns: a pool character, online or offline. Never a
// player's own character running as a bot.
bool IsOrderBot(uint32_t guidLow);

// Who an order may go to: a guild bot of the pool or a player's own alt running
// as a bot, never a hired companion. Guild membership is checked by the caller.
bool TakesGuildOrders(uint32_t guidLow);

// Stored choice for the guild, or nullopt when nobody picked one (or the store
// is unavailable).
std::optional<uint32_t> StoredBotRank(uint32_t guildId);

// Rank every bot in the guild should hold: the stored choice, or the guild's
// lowest rank when nothing was stored. 0 when the switch is off.
uint32_t WantedBotRank(uint32_t guildId, uint32_t rankCount);

// What `.tb guildorder access` reports for one guild.
struct AccessReport
{
    bool enabled = false;       // the switch is on and the guild has a rank
    uint32_t guildId = 0;
    uint32_t botRank = 0;       // rank order (0 = master, which is never the bot rank)
    std::string rankName;
    std::string tabsOk = "-";   // 1-based bank tabs the bot rank may deposit into
    std::string tabsDenied = "-";
    bool bankGold = false;      // a bank exists and the bot rank may withdraw gold
    bool canSetRank = false;    // the asker may run `.tb guildorder rank`
    bool canGiveOrders = false; // the asker may place, cancel or move orders
};

// Fills `out` for `asker` (null: the console). Always succeeds for an existing
// guild; `enabled` says whether the rank rule is active.
bool BuildAccessReport(uint32_t guildId, Player* asker, AccessReport& out);

// Store `wanted` (a rank order 1..lowest) and move every bot of the guild to it.
// Empty `outCode` = stored and applied (moved may be 0 when the guild has no real
// player member); otherwise `outCode`/`outDetail` are the refusal.
bool SetBotRank(uint32_t guildId, uint32_t wanted,
    std::string* outCode = nullptr, std::string* outDetail = nullptr, uint32_t* moved = nullptr);

// A bot joined the guild: give it the bot rank when the rule applies there. Called
// from the join path after the core accepted the member.
void ApplyBotRankOnJoin(Player* joiner, uint32_t guildId);

// The order-permission gate: a real player in the order's guild whose rank may edit
// officer notes. Console sends have no Player and skip it upstream.
bool MayGiveOrders(uint32_t guildId, Player* asker, std::string& outCode, std::string& outDetail);

// The rank-change gate: a real player whose rank may promote and demote.
bool MayChangeBotRank(uint32_t guildId, Player* asker, std::string& outCode, std::string& outDetail);

// Loads the stored ranks once at startup and runs the module's own CREATE when the
// table is missing. Called from TbScripts.cpp with the order store's load.
void LoadBotRankAtStartup();

// Grants the bots' rank tab 1 in guild_bank_right for every guild where the
// rank rule applies and the tab is bought, raising a row short of the deposit
// mask or a daily slot budget (never lowering an existing one). The core loads
// bank tab rights once at startup, so the write shows from the next server
// start. One pass at startup; world thread only.
void OpenBotBankTabForNextStart();

// Whether a member of this rank may put items into at least one bought bank tab. Read from the database at most
// once a minute per guild and rank, so a delivery tick can ask it.
bool RankMayDepositItems(uint32_t guildId, uint32_t rankId);

// The management gate, read from a cache so no bot tick touches the roster or the
// database: true when the guild has a real player member and the bots hold the
// shared bot rank. A bot in such a guild refuses to invite, promote, demote or
// remove (its rank would fight the roster the player owns). All-bot guilds manage
// themselves as before, and an unknown guild is not blocked.
bool BotRankBlocksManagement(uint32_t guildId);

// Recompute the cached management verdict after a roster change, ignoring the
// member whose row is still in memory while the core is removing it. World
// thread only (the guild hooks and the `.tb guildorder rank` command).
void RefreshBotRankManagement(uint32_t guildId, uint32_t excludeGuidLow);

// Warm the cached verdict for every guild that already exists. World thread
// only, once at startup: it moves no member.
void LoadBotRankManagementAtStartup();

// Forget the verdict of a guild that disbanded.
void ForgetBotRankManagement(uint32_t guildId);

// The GuildScript roster hooks that keep the verdict warm (add, remove, disband).
void AddScripts();

// The name of a guild rank by its id (guild_rank.rid); empty when unknown. Reads the characters database.
std::string RankName(uint32_t guildId, uint32_t rankId);

} // namespace guild_order_access
} // namespace tbhost
