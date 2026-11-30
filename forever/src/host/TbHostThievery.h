#pragma once

// Host thievery (TBF #153): rogue pickpocketing, lockbox opening from the
// bot's own bags, the lockbox-by-mail service between guild bots, and the
// box a player parks in an open trade window's Do Not Trade slot. No legacy
// action exists for any of the four (TB has no pickpocket action and its
// trade/bag unlock action is not carried by ForeverCore), so the work rides
// the core's own handlers: Pick Lock 1804 cast on a bag item and recorded on
// the trade data for a trade item (the core casts that one when the window
// completes), Stealth 1784 + Pick Pocket 921 on a creature, the item's loot
// window through CMSG_OPEN_ITEM / CMSG_LOOT_ITEM / CMSG_LOOT_MONEY, and the
// guild mail seam for the mailed box and its return. World thread, memory
// only: the mailbox owns the queued box until the rogue takes it out.
#include "ObjectGuid.h"

#include <cstdint>

class Player;
class Mail;

namespace tbhost
{
namespace thievery
{

// TortoiseBots.World.Pickpocket, .Lockboxes, .LockboxMail (default 1 each),
// read once with the other world keys.
void LoadConfig();
bool PickpocketEnabled();
bool LockboxesEnabled();
bool LockboxMailEnabled();

// One per-bot pass: advance the running errand else look for work. Free bots
// only (the caller decides), beside the other host services.
void TickThievery(Player* bot, uint32_t diffMs);

// The trade window's Do Not Trade slot: a real player parks a locked box
// there and this rogue records Pick Lock on its side of the trade data. The
// core reads that record when the window completes and casts it at the slot
// 6 item, so the box (never traded) stays with the player unlocked. Called
// from the host trade tick for every bot with an open trade and before its
// accept decision; a no-op when the slot holds nothing to pick.
void TickTradedLockbox(Player* bot);

// True while that box still waits for the pick to land in this side's trade
// data: the trade tick holds its accept until it does, or the core would
// complete the window and drop the pick. Only true for a tick whose arm
// failed; recording the pick clears it at once.
bool TradeLockboxPending(Player* bot);

// The window is gone: the core applied the recorded pick while finishing it.
// Reads the box's unlocked flag back once. False when this window had no
// recorded pick, or the window is still open.
bool ConfirmTradedLockbox(Player* bot);

// The trade window closed for this bot: its picked-box state goes.
void ForgetTradedLockbox(uint32_t botGuidLow);

// True while the bot is stealthing, walking to a pocket, opening a box or
// walking to a mailbox for the service: the engine pauses.
bool HasActiveErrand(Player const* bot);

// A guild member bot's `lockbox` mail with an attached box: the service owns
// it, the generic mail take must leave it in the mailbox.
bool IsLockboxServiceMail(Player* bot, Mail* mail);

// The bot is leaving the world: its errand state goes.
void ForgetBot(uint32_t botGuidLow);

} // namespace thievery
} // namespace tbhost
