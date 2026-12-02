// W0 (FOREVER-W0-W4-SPEC.md, round W0-B): the pool's scheduler. Once a second, on the world thread, right after BotMgr::Update:
// keep TortoiseBots.Pool.TargetOnline pool bots of both factions online, each for a rolled session (SessionMinutes.Min..Max),
// each back after a rolled offline time (OfflineMinutes.Min..Max), at most LoginsPerMinute logins in any 60 s window and
// alternating factions, the bot offline longest first and only on an account without a session (one session per account, D2).
//
// The decisions are ai/playerbot/policy/world/PoolSchedulePolicy.h (pure, tested by forever/tools/test_pool_schedule_policy.cpp);
// this file only translates: registry rows and BotMgr bots into PoolBotState, the pass's guids back into Login/Logout, and the
// session's two stamps into `tb_pool_character` (last_login, last_logout). A bot that got a master leaves the count and is
// never logged out by the pool (the policy's `bound`, from `IsPoolBot`, `IsFreeBot` and `MasterOf`); no login is planned while
// the core's shutdown countdown runs; when that countdown has only the seconds the drain needs left, the pool stops logins
// and drains at the ordinary rate (ShutdownInitiated). The level ladder (`AiPlayerbot.LevelLadder`, on): each bot's level
// comes from the Player in the world or the character cache outside it, and the policy picks the band with the largest
// shortfall first.
//
// `.tb pool start|stop|status` (TbScripts.cpp): starts automatically at world startup when enabled with a positive
// TargetOnline; `.tb pool stop` drains every pool bot at 5 logouts per second and keeps it stopped until `.tb pool start`
// or the next restart. The pool is on by default (TortoiseBots.Pool.Enable = 1, TargetOnline = 20), so a fresh install
// populates itself; both keys still turn it off.
//
// AiPlayerbot.RandomBotLoginWithPlayer (off by default): while no real (non-bot) session is online the pass plans no login
// and drains the random pool bots at the ordinary five per second; the first real login puts the ordinary schedule back.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace pool
{
namespace PoolScheduler
{

// The `# W0 pool` keys of forever/conf/tortoisebots.conf.dist: TargetOnline, LoginsPerMinute, SessionMinutes.Min/.Max,
// OfflineMinutes.Min/.Max, PopulationLow/.High and the day rhythm's eight keys. Called beside the registry's LoadConfig at
// boot and on `.reload config` (which also clears the day rhythm's hour pin).
void LoadConfig();

// Called once at the end of OnWorldInitialized (TbScripts.cpp): starts the scheduler when the module and pool are enabled
// with TargetOnline > 0, or arms it to start once an active startup reset finishes.
void StartAtStartup();

// TortoiseBots.Pool.TargetOnline as the startup refill reads it: the configured target, before the day rhythm's first
// pass or a `.tb pool population` change can move it. Loads the keys when nothing has yet.
std::uint32_t StartupTargetOnline();

// One world tick, right after BotMgr::Update (TbScripts.cpp): runs the pass when a second has passed. True = this tick started
// a login, and the creation step waits a tick (the spec's budget: never a character creation in the same tick as a login).
bool Update(std::uint32_t diff);

struct SwitchResult
{
    bool ok = false;
    std::string message;
};

// `.tb pool start` starts (or restarts, cancelling a drain in progress) the schedule; `.tb pool stop` starts the drain.
SwitchResult Start();
SwitchResult Stop();

// A world shutdown countdown started (WorldScript::OnShutdownInitiate) and its cancel (WorldScript::OnShutdownCancel). The
// pool keeps playing while a long countdown runs, then stops logins and drains at the ordinary five per second once only
// `world::PoolShutdownDrainSeconds(bots)` remain; a cancelled countdown resumes the schedule it had. Without a countdown (a
// signal, `.server shutdown 0`) the final teardown takes whatever is left, because nothing can wait for it.
void ShutdownInitiated();
void ShutdownCancelled();

// `.tb pool status`: one line, `state=`, `target=`, the counted online bots and their factions, the pool's size, the bots due to
// return, `in_bg=` (bots whose session a running battleground holds), the logins of the last 60 s, the drain's queue and the
// last pass's cost; ` capped by accounts: N` when the target is
// above the accounts the pool can still log in on (the ones its characters sit on, less the accounts a bound bot holds).
std::vector<std::string> Status();

// `.tb pool population <n|low|high>`: a new online target at runtime (`low`/`high` are the PopulationLow/High presets, a number
// is used as-is). The pool adds or logs out bots gradually from the next pass; `.reload config` puts the configured TargetOnline back.
SwitchResult SetPopulation(std::string const& word);

// `.tb pool rhythm` (the day rhythm when AiPlayerbot.WorldDayRhythm is on): the status fragment, or the off message and
// `ok = false`. `.tb pool rhythm hour <0-23|off>` pins the curve's hour in memory (the test switch); a reload clears it.
SwitchResult RhythmStatus();
SwitchResult SetRhythmHour(std::string const& word);

// The live ladder settings the lineage pass reads (host/pool/TbPoolLineage.cpp): the current online target (including a
// `.tb pool population` change), the band math, and the session lengths a level 60's turn through the ladder is estimated from.
struct LadderSettings
{
    std::uint32_t targetOnline = 0;
    std::uint32_t maxLevel = 60;
    std::uint32_t bandSize = 5;
    std::uint32_t maxLevelSharePct = 10;
    bool levelLadder = true;
    std::int64_t sessionMinMs = 0;
    std::int64_t sessionMaxMs = 0;
};
LadderSettings LadderConfig();

} // namespace PoolScheduler
} // namespace pool
} // namespace TortoiseBots
