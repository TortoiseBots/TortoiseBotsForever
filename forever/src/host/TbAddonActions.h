// The `action` addon verb (TBF #130 piece f-actions): `action <intent>`
// drives the bots from the addon over the TBM channel, with TB's exact
// intents, scope rule and ACK/ERR lines. The grammar, scope rule and support
// table are the core-free host/TbAddonActionsPure.h; this header exposes the
// one registration the channel calls from TbScripts.cpp and the same executor
// for the player's own `.bot` chat line (#301 part B).
#pragma once

#include <string>
#include <string_view>
#include <vector>

class Player;

namespace TortoiseBots
{
namespace action
{
// Registers the `action` verb and advertises `action:<intent>` for every
// intent the live half really runs. Nothing with the engine off.
void RegisterAddonVerbsActions();

// One intent through the addon's own executor, for a player's chat line:
// `.bot action <args>` (empty botName keeps TB's target/party scope) and the
// single-verb forms (`.bot guard Shadow` passes that bot as botName). The
// lines the addon would have been whispered are appended to `lines` instead
// (`TBM:ACTION_ACK|...` / `TBM:ACTION_ERR|...`). Nothing with the engine off.
void RunForPlayer(Player* requester, std::string_view args, std::string const& botName, std::vector<std::string>& lines);
} // namespace action
} // namespace TortoiseBots
