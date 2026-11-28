#pragma once

// One rule for every gear path that takes an item off a bot (fresh-seed
// cleanup, level top-up, hire provisioning, `.tb gear`, `.bot autogear`,
// `.bot regear`, `.autogear`): a piece a player is behind goes to the bags,
// then to the bot's own mailbox (the core's 30-day expiry); it is never
// silently destroyed. Only a masterless pool bot keeps the destroy behaviour,
// so bulk re-seeding does not stuff bags with replaced starter gear.
//
// The decision is the pure policy in policy/provision/ReplacedGearPolicy.h;
// this seam owns the bag/mail move and gathers the facts from the host
// (BotMgr, the hire ledger, the claim registry and the bot's group).
//
// Core callers only; the header itself includes no core headers, so the
// policy test can include it standalone.

#include "policy/provision/ReplacedGearPolicy.h"

#include <cstdint>

class Player;
class Item;

namespace TortoiseBots
{

enum class ReplacedGearOutcome : uint8_t
{
    Destroyed, // masterless pool bot, throwaway gear of the running operation, or nothing to move
    Stored,    // kept in the bags
    Mailed,    // bags full: the bot's own mailbox, the core's default 30-day expiry
};

// Opened around an operation that generates its own gear (hire provisioning):
// what it equips is not something a player owned, so a later step that
// replaces it must not file it in the bags. destroyAll covers provisioning a
// fresh character, whose starting outfit is throwaway too. Gear the bot wore
// before the scope opened stays under the keep rule. One bot, one scope; the
// world thread owns them.
class ThrowawayGearScope
{
public:
    explicit ThrowawayGearScope(Player* bot, bool destroyAll = false);
    ~ThrowawayGearScope();
    ThrowawayGearScope(ThrowawayGearScope const&) = delete;
    ThrowawayGearScope& operator=(ThrowawayGearScope const&) = delete;

private:
    uint32_t m_guidLow = 0;
};

// Takes `item` out of wherever it sits (an equipment slot or a bag) and keeps
// it under the rule above. The caller must not touch the item afterwards.
ReplacedGearOutcome ReleaseReplacedItem(Player* bot, Item* item);

} // namespace TortoiseBots
