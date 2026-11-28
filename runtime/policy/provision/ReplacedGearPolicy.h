#pragma once

// What happens to a piece a gear pass takes off a bot (fresh-seed cleanup,
// level top-up, hire provisioning, `.tb gear`, `.bot autogear`, `.bot regear`,
// `.autogear`): a player is behind owned, hired, claimed and grouped bots, so
// their replaced gear goes to the bags and then to the bot's own mailbox. A
// masterless pool bot has no player to hand the piece to.
//
// Gear that only exists because of the operation running right now is exempt
// and is destroyed instead: the outfit a brand-new hire arrives in, and any
// piece an earlier step of the same operation equipped and a later step
// replaces. See ThrowawayGearScope.
//
// Pure policy: no core/engine headers, unit-tested standalone
// (forever/tools/test_replaced_gear_pure.cpp).

#include <cstdint>

namespace TortoiseBots
{

// isBot: the character runs on a module headless session (a real player always
//   keeps what they wore).
// isPoolBot: a module random-pool record on a registered pool account.
// hasLiveRealPlayerMaster: the bot's bound master is online with a network
//   session (hired companions, adopted party bots).
// isHired / isClaimed: the hire ledger / claim registry own the character.
// groupedWithRealPlayer: a network player shares the bot's group.
inline bool KeepsReplacedGear(bool isBot, bool isPoolBot, bool hasLiveRealPlayerMaster,
    bool isHired, bool isClaimed, bool groupedWithRealPlayer)
{
    if (!isBot)
        return true;
    return !isPoolBot || hasLiveRealPlayerMaster || isHired || isClaimed ||
        groupedWithRealPlayer;
}

// Inside a ThrowawayGearScope: a release destroys the piece when the scope
// discards everything (initial provisioning) or when the piece did not exist
// when the scope opened (gear an earlier step of the same operation equipped).
inline bool DiscardsReplacedGear(bool inThrowawayScope, bool scopeDiscardsAll, bool ownedBeforeScope)
{
    return inThrowawayScope && (scopeDiscardsAll || !ownedBeforeScope);
}

} // namespace TortoiseBots
