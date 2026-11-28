// Alt-bots on ForeverCore (TBF #299): a player's own alt (`.bot add`) that leaves the owner's party keeps playing on its own
// when AiPlayerbot.AltBots is on, with TB's rules from runtime/AltBotPolicy.h. The host state is here; the pure rules stay in
// the shared header so the Turtle build and tools/test_alt_bot_policy.cpp keep one answer.
//
// An alt is not a pool bot: it plays with the free kit (host/TbHostAltBots.cpp switches free mode on) but every pool behaviour
// keyed on BotMgr::IsFreePoolBot skips it, so its gear, gold, guild and PvP flag stay the player's. In memory only: alts do not
// come back after a restart.
//
// Threading: the lifecycle hooks run on the world thread; OnDeath also runs on a map thread, so the maps are locked as in TB.
#pragma once

#include "ObjectGuid.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

class Group;
class Player;

namespace tbhost
{
namespace altbots
{

// BotMgr::Update's once-per-tick pass: the queued group leaves/disbands, then the throttled alone-in-instance sweep.
void Update();

// A group event removed a member / a group broke up. The owner the bot had at that moment is captured now: the core calls the
// group hook before it removes the member and `.tb ungroup` clears the master right after.
void QueueGroupLeave(ObjectGuid guid);
void QueueGroupDisband(Group* group);

bool IsAutonomous(uint32_t guidLow);
bool IsAutonomous(ObjectGuid guid);
uint32_t ActiveCount();
// Active alts that take a pool slot *beyond* a displaced bot still in the manager: the scheduler's target reduction uses this,
// so the pass that sees the displaced bot leaving does not trim a second one, and once it is gone the alt counts.
uint32_t PoolSlotCount();
// The alt session's owner: the Battle.net account that logged it in as its alt (falls back to the character's own).
uint32_t OwnerBnetOf(uint32_t guidLow);

// System message to the alt's online owner. Unknown alts and offline owners are silent.
void TellOwner(uint32_t guidLow, std::string const& text);

// Names / away-summary lines of the account's autonomous alts, for `.bot alts` and the addon ALTBOTS/ALTSUM streams.
std::vector<std::string> Names(uint32_t ownerBnet);
std::vector<std::pair<std::string, std::string>> AwayLines(uint32_t ownerBnet);

// The addon Info window's FEATURE lines for the two engine keys (AiPlayerbot.* live in aiplayerbot.conf, not sConfigMgr).
std::vector<std::string> FeatureLines();

// `.bot add` on an autonomous alt: it joins the requester's party again and the master binding ends the session. Empty string =
// done, else the refusal. `gm` may take any alt back.
bool CanTakeBack(Player* requester, Player* bot, bool gm);
std::string TakeBack(Player* requester, Player* bot, bool gm);
// Every master binding lands here (BotMgr::BindMaster); only the owner's account ends the session (a stranger's group does not).
void OnMasterBound(Player* bot, Player* master);

// Session ends: the bot session is leaving (`.bot logout`/GM/shutdown) or the player is logging in on the alt itself.
void OnBotLogout(Player* bot);
void OnOwnerTakingOver(ObjectGuid botGuid);
// The owner left / came back: baseline snapshot and the config's logout rule, then one away line per alt on login.
void OnOwnerLogout(Player* owner);
void OnOwnerLogin(Player* owner);

// Session counters (quests turned in, deaths) and the quests the alt took itself while autonomous.
void OnQuestCompleted(Player* bot);
void OnDeath(Player* bot);
void AddTakenQuest(uint32_t guidLow, uint32_t questId);
bool IsTakenQuest(uint32_t guidLow, uint32_t questId);

// A session is going away (the BotMgr forgot the bot): nothing of it may outlive the bot.
void ForgetBot(ObjectGuid guid);

} // namespace altbots
} // namespace tbhost
