// The module's ForeverLua bot provider (TBF-B1, SPEC-forever-lua-bot-api.md section 7). Register() is called once from
// AddSC_tortoisebots when both modules are built; Shutdown() from TBF's WorldScript::OnShutdown. Without the engine the
// implementations are not compiled and both calls are compiled out at the call sites.
#pragma once

namespace TortoiseBots
{
namespace luabots
{
// Hands the engine the module's provider (static lifetime, never unregistered). Available only when the module is built
// with TORTOISEBOTS_SLICE1 and TBF_WITH_FOREVER_LUA.
void Register();
// After the world shutdown the provider answers available() == false; the engine empties its snapshot on the next tick.
void Shutdown();
}  // namespace luabots
}  // namespace TortoiseBots
