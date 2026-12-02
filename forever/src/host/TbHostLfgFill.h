// the Group Finder fill, its `.tb lfg` command and, for the player surface, `.bot lfg`.
//
// The fill takes free host bots one at a time and groups them with the player who waits (BotMgr::GroupWith), sets the
// group's LFG role bits and forces the bot's kit role, then lets them go when the player leaves. A Group Finder listing
// arms the same fill's timer; the manual `.bot lfg` shortcut starts it without a listing. The keys are
// AiPlayerbot.RandomBotLft*.
//
// The server-formed crews (host/TbHostBotLfg.h) are the other half of the dungeon finder: groups of four world bots that
// advertise in LookingForGroup and take a player into their open slot. They are gated by AiPlayerbot.BotLfgGroups and
// AiPlayerbot.DungeonSelfClear, not by the fill's keys, and share only the role vocabulary of host/TbLfgFillPure.h.
//
// The decisions are pure (host/TbLfgFillPure.h); this header is the live side. Everything runs on the world thread.
#pragma once

#include "ChatCommand.h"
#include "host/TbLfgFillPure.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class ChatHandler;
class Player;

namespace TortoiseBots
{
namespace lfg
{
// `.tb lfg join <dungeon id> <tank|healer|dps> [#token]`, `status [<player>]`, `leave`. GM or console; join needs the
// sender's own character as the leader. Without the engine build the same command answers NotBuilt (TbH3Off.cpp).
bool HandleLfg(ChatHandler* handler, Trinity::ChatCommands::Tail args);

// `.bot lfg join|status|leave`: the same service for the caller's own character (host/player/TbPlayerCmd.cpp). Replies are
// chat lines; false only when there is no player.
bool HandlePlayerLfg(Player* who, std::string_view tail);

// The WorldScript that runs one fill pass per AiPlayerbot.RandomBotLftUpdateInterval.
void RegisterScripts();

// A Group Finder listing a player posted: arm the fill timer for that player's group. `activity` is the client's plain
// activity id (the table lives in host/TbGroupFinderPure.h); `role` is the player's own role. The timer starts at zero,
// so real players who apply before it runs out are in the group first.
struct ListingFill
{
    bool ok = false;
    std::string code;
    std::string detail;
    std::string dungeonName;
    std::vector<std::string> need;
};

ListingFill StartListingFill(Player* player, std::uint32_t activity, std::string const& dungeonName, std::uint8_t role,
    std::uint8_t size);

// The listing came down: stop the timer. Bots already grouped stay with the player; the entry keeps watching them so
// they are released when the player leaves the party or the world.
void CancelListingFill(Player* player);

// The candidate facts of one host bot, shared with the bot-led listings of host/TbHostGroupFinder.cpp.
lfgfill::CandidateFacts BotFacts(Player* bot, std::uint32_t playerTeam, bool claimed, bool owned);

// The queued players, for the two command entries.
struct JoinResult
{
    bool ok = false;
    std::string code;           // empty when ok
    std::string detail;
    std::string dungeonName;
    std::vector<std::string> need;   // roles still to fill, tank first
};

struct LeaveResult
{
    bool queued = false;
    std::vector<std::string> released;   // bot names
};

struct StatusRow
{
    std::string player;
    std::uint32_t dungeon = 0;
    std::string dungeonName;
    std::uint8_t role = 0;               // engine role bit
    bool complete = false;
    std::vector<std::string> need;       // role names, tank first
    std::vector<std::string> filled;     // "<role>:<bot name>"
};

JoinResult Join(Player* player, std::uint32_t dungeonId, std::uint8_t role);
LeaveResult Leave(Player* player);
std::vector<StatusRow> Rows();
bool IsQueued(Player* player);
} // namespace lfg
} // namespace TortoiseBots
