// Putting the bot's own pieces back after a resist set (issue #20 round 1): WHICH held pieces can go back on one
// Restore call, when the world tick may try again, and when switching the feature off must release the set. The pure
// rules, with no core include (fully testable on the toolchain alone); the host (forever/src/host/TbResistGear.cpp)
// asks them and makes the moves with the core's Player::SwapItem.
//
// A hold is never dropped while it still names pieces that could not move: a dead bot, a full bag, a piece the bot no
// longer has or a refused swap keeps the hold (and, through the characters store, survives the restart), so the next
// try has something to put back.
//
// Tests: forever/tools/test_resist_gear_policy.cpp (RestoreLeavesADeadBotsHold, PartialRestoreKeepsTheRest,
// RetryIsBoundedAndOnlyForALiveBotOutOfCombat, DisableReleasesTheHold, AStoredHoldIsRecoveredOnLogin).
#pragma once

#include <cstddef>
#include <cstdint>

namespace ai
{
// One restore pass tries every held piece once; a piece that cannot move stays in the hold. The world tick retries an
// unfinished hold no more often than kRetrySeconds and at most kMaxRestoreAttempts times, then logs once and stops
// retrying (a logout, the feature being switched off or a later login still tries once).
constexpr std::uint32_t kMaxRestoreAttempts = 5;
constexpr std::uint32_t kRetrySeconds = 5;

// A dead bot's hold is not touched at all: the pieces stay recorded and a later, living retry puts them back.
inline bool MayRestoreHold(bool alive)
{
    return alive;
}

// The world tick's retry: a living bot out of combat, while the automatic attempts are not spent.
inline bool ShouldRetryRestore(bool alive, bool inCombat, std::uint32_t attempts)
{
    return alive && !inCombat && attempts < kMaxRestoreAttempts;
}

// How one held piece can go back on this pass.
enum class PieceBack
{
    SwapOwn,   // the bot's own piece is in the bags and the core accepts it in the slot: swap the two in place
    BagResist, // the slot was empty when the set went on: the resist piece comes off into a free bag position
    DropStale, // the slot no longer holds the resist piece: nothing of this hold is there, forget the piece
    Hold       // the piece cannot move yet (own piece gone, core refuses, no free bag position): keep it
};

inline PieceBack PlanPieceBack(bool slotHoldsResist, bool ownWasEmpty, bool ownFound, bool canEquipOwn, bool freeBagPos)
{
    if (!slotHoldsResist)
        return PieceBack::DropStale;
    if (ownWasEmpty)
        return freeBagPos ? PieceBack::BagResist : PieceBack::Hold;
    if (!ownFound)
        return PieceBack::Hold;
    return canEquipOwn ? PieceBack::SwapOwn : PieceBack::Hold;
}

// After a pass: a hold with pieces left is kept for the tick and for the store; an empty one is dropped.
inline bool HoldHasPieces(std::size_t remaining)
{
    return remaining > 0;
}

// Switching the feature off while a set is held releases it (the set comes off even though no raid is pending).
// `wasEnabled && !nowEnabled` is the reload edge; a world that starts with the key at 0 holds nothing.
inline bool ReleaseOnDisable(bool wasEnabled, bool nowEnabled, bool holding)
{
    return wasEnabled && !nowEnabled && holding;
}

// A bot with stored pieces and no hold in memory (a crash, or a logout that could not put every piece back): the login
// reads the store and restores it.
inline bool RecoverOnLogin(bool anyStoredPieces, bool alreadyHolding)
{
    return anyStoredPieces && !alreadyHolding;
}
}
