// W0 (FOREVER-W0-W4-SPEC.md, round W0-A, fix round): creation of the pool's characters. `.tb pool create <n>` asks for n
// characters; they are made one at a time on the world tick, at most TortoiseBots.Pool.CreatePerMinute per minute (the
// scheduler's rate and the login budget of the spec: one call per tick, never a burst), and never beyond
// TortoiseBots.Pool.MaxCharacters in total.
//
// A creation is a two-row claim written before each irreversible step (TbPoolRegistry): the account row `creating` before
// `AccountMgr::CreateAccount`, the character row `creating` before `BotMgr::CreateCharacter`, and each row becomes `ready`
// only when the thing it names exists. A failure or a crash between two steps therefore leaves a row the reconciliation
// (Reconcile, run at module start and before every create) can finish, or remove - and it removes only an account with the
// pool's name prefix whose creation stamp is the row's, never anything else.
//
// Each character: the composition policy's race and class, a name from runtime/BotNameService.cpp, an account from the registry
// with room (`TBPOOL0001` ...: created through `AccountMgr::CreateAccount` with a random password and the row's stamp as its
// e-mail, neither logged nor stored), then the core's own creation sequence through `BotMgr::CreateCharacter`. A failure stops
// the job and the report names the reason: the spec's U4 (no Battle.net account on this core) is exactly this, and it must
// never retry into a loop.
#pragma once

#include <cstdint>
#include <string>

namespace TortoiseBots
{
namespace pool
{

struct CreateStart
{
    bool started = false;
    std::string message;     // the refusal (started = false) or what is now running
};

// Finishes or removes the creations that stopped halfway: rows in state `creating`. Idempotent, and a no-op without them.
// Called at module start (TbScripts.cpp, OnWorldInitialized) and by StartCreate before a job.
void Reconcile();

// Starts a job of `count` characters, bounded by TortoiseBots.Pool.MaxCharacters. A second request while one runs is refused
// (the message says how many are left). The pool at or over its cap refuses with the size and the key.
CreateStart StartCreate(std::uint32_t count);

// One world tick (TbScripts.cpp, right after BotMgr::Update): makes at most one character, when the rate's interval has passed.
void CreateUpdate(std::uint32_t diff);

bool Creating();

} // namespace pool
} // namespace TortoiseBots
