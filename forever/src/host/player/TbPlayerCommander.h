// The player commander (TBF #300): `.bot commander bind|unbind|status`, the `.bot` surface of the binding the GameMaster
// binds with `.tb master` (host/cmd/TbCmdBinding.h). The rule without the core is host/player/TbPlayerCommanderPure.h;
// the live objects, the group shapes and the one reply builder are TbPlayerCommander.cpp.
//
// Threading: world thread (a chat opcode; the addon drain also runs there).
#pragma once

#include "host/player/TbPlayerAuthPure.h"
#include "runtime/RemoteCommanderPolicy.h"

#include <string_view>

class Player;

namespace TortoiseBots
{
namespace player
{
struct OwnerScope;
namespace cmdr
{
// The module's three switches, read once per command: every gate decision is the shared pure rule over these
// (runtime/RemoteCommanderPolicy.h).
RemoteCommander::FeatureGates Gates();
// Whether the `.bot commander|cmd|run` surface exists at all (the help rows; a binding needs its own shape's kind).
bool SurfaceOn();
// `.bot commander <bind|unbind|status> ...`; false only when the module or the engine is off (Dispatch then answers as it
// does for any unknown verb).
bool HandleCommander(Player* player, Caller const& caller, OwnerScope const& scope, std::string_view tail);
// The addon channel's dedicated `commander` verb (host/player/TbPlayerCommanderAddon.cpp): the same handler with the reply
// sink set, then every captured line (the human ones and the one ACK/ERR) sent as an addon message.
void RegisterAddonVerbsCommander();
}
}
}
