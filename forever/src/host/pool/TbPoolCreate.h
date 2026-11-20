// W0 (FOREVER-W0-W4-SPEC.md, round W0-A): creation of the pool's characters. `.tb pool create <n>` asks for n characters; they are
// made one at a time on the world tick, at most TortoiseBots.Pool.CreatePerMinute per minute (the scheduler's rate and the login
// budget of the spec: one call per tick, never a burst).
//
// Each character: the composition policy's race and class, a name from runtime/BotNameService.cpp, an account from the registry
// with room (`TBPOOL0001` ...: created through `AccountMgr::CreateAccount` with a random password that is neither logged nor
// stored), then the core's own creation sequence through `BotMgr::CreateCharacter`. A failure stops the job and the report names
// the reason: the spec's U4 (no Battle.net account on this core) is exactly this, and it must never retry into a loop.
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

// Starts a job of `count` characters. A second request while one runs is refused (the message says how many are left).
CreateStart StartCreate(std::uint32_t count);

// One world tick (TbScripts.cpp, right after BotMgr::Update): makes at most one character, when the rate's interval has passed.
void CreateUpdate(std::uint32_t diff);

bool Creating();

} // namespace pool
} // namespace TortoiseBots
