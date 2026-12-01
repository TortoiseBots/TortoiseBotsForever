// The player `.bot` verbs beside the player entry that are not one-bot movement (TBF #301 part B): the party
// fight/camp verbs TB fans out over the dynamic scope (guard, free, interrupt, pullback, repair, sell, rest), the
// `.bot action <intent>` line, and the verbs with their own shape (formation, strategy, use, trade, downtime).
// The reply shape is host/player/TbPlayerOpsPure.h; the world work is here. Threading: world thread (chat opcodes
// and the addon drain both run there).
#pragma once

#include <string>
#include <string_view>
#include <vector>

class Player;

namespace TortoiseBots
{
namespace playerops
{
// TB's dynamic scope (BotCommandContext.cpp BuildContext/ResolveDynamicScope): the selected bot when it is a live
// bot the caller may order at the Tactical tier, else the party bots it may order, else (ungrouped) the bots it
// masters. Sorted by name. `hadCandidates` says whether any bot was in reach at all, so a refusal can say "you may
// not order those bots" instead of "no bots".
std::vector<Player*> OrderScope(Player* requester, bool& hadCandidates);

// `.bot action <intent>`: TB's grammar, scope and per-intent path (the addon channel's own executor), answered in
// chat with the same TBM:ACTION_ACK/ACTION_ERR lines TB prints.
bool HandleAction(Player* player, std::string_view tail);
// `.bot guard|free|interrupt <bot>` and `.bot pullback|repair|sell|rest|drink|eat`: the action executor with that
// bot (guard/free/interrupt) or TB's scope, answered in the player layer's one-line shape.
bool HandleOrder(Player* player, std::string_view verb, std::string_view tail);
// `.bot formation [botName] <formation>`: the engine's formation action on that bot or the dynamic scope.
bool HandleFormation(Player* player, std::string_view tail);
// `.bot strategy <+/-/~>name[,name...] [@tank|@heal|@dps|@melee|@ranged|botName]` and `.bot strategy reset`.
bool HandleStrategy(Player* player, std::string_view tail);
// `.bot use [bot]`: the nearest usable object to the requester, used by the best scoped bot.
bool HandleUse(Player* player, std::string_view tail);
// `.bot trade [bot]`: the trade window with that bot, or with the selection.
bool HandleTrade(Player* player, std::string_view tail);
// `.bot downtime [bot]`: refused with the reason the build cannot run it.
bool HandleDowntime(Player* player, std::string_view tail);
// `.bot cc <mark> [bot]` / `.bot cc clear [bot]`: the `action` executor's crowd-control mark, with the named bot or
// TB's target/party scope.
bool HandleCc(Player* player, std::string_view tail);
// `.bot ready <bot>`: that bot's own readiness check, answered from that bot only.
bool HandleReady(Player* player, std::string_view tail);
// `.bot loot [on|off]`: the corpse-looting toggle over the scope; a bare word flips it.
bool HandleLoot(Player* player, std::string_view tail);
// `.bot corpse run [bot]` (also a bare `.bot corpse` and `.bot corpserun [bot]`): the dead bot's spirit walks back to
// its corpse.
bool HandleCorpseRun(Player* player, std::string_view verb, std::string_view tail);
// `.bot release [bot]` / `.bot learn [bot]`: the upkeep intents over the named bot or the current scope.
bool HandleUpkeepOrder(Player* player, std::string_view verb, std::string_view tail);
// `.bot focus <bot|party> <mark|clear|status>`: the per-bot raid mark a damage dealer or tank attacks first.
bool HandleFocus(Player* player, std::string_view tail);
// The bot's own focus mark (the engine's `rti` value); false when the bot has no running engine.
bool FocusMarkOf(Player* bot, std::string& mark);
} // namespace playerops
} // namespace TortoiseBots
