// Issue #617: the manager's bank panel asks the server for `command <bot> bank ...` (TortoiseBotsForeverManager
// BotVault.lua), the same word the player can whisper. This piece registers the `command` verb and routes the bank
// words to host/TbHostBank.cpp; any other `command` tail is refused, so the verb is not a general engine proxy.
#pragma once

namespace TortoiseBots
{
namespace addonbank
{
// Startup only. Nothing with the engine off.
void RegisterAddonVerbsBank();
}
}
