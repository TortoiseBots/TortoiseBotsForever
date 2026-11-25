// Where a worn item came from, as far as the module knows (#323): the generated spawn kit records the item it put in
// each slot, so the snapshot read-out (host/TbSnapshot.cpp, `.tb snapshot`) answers `source=spawn` for the piece still
// standing there and `unknown` for every other one. Nothing else is tracked: loot, a vendor purchase and an item given by
// a player are not, so they answer `unknown` too, and a bot wearing gear from an earlier session does as well.
//
// A record names the item INSTANCE (its guid), not only the entry: a generated piece that was removed and replaced by
// another item of the same entry (loot, trade, a restore) must answer `unknown` again, and only the guid tells them apart.
//
// Header-only because the ledger is plain data: character guid low -> slot -> item. World thread only, like the spawn and
// top-up calls that fill it (host/gear/TbGearGen.cpp).
#pragma once

#include <cstdint>
#include <map>
#include <unordered_map>

namespace TortoiseBots
{
namespace gear
{
namespace origin
{
struct KitPiece
{
    uint32_t itemId = 0;
    uint32_t itemGuidLow = 0;
};

inline std::unordered_map<uint32_t, std::map<uint8_t, KitPiece>>& KitPieces()
{
    static std::unordered_map<uint32_t, std::map<uint8_t, KitPiece>> pieces;
    return pieces;
}

// The spawn kit put `itemGuidLow` (entry `itemId`) in `slot` on this character (a fresh spawn or a level-up top-up).
inline void NoteKitPiece(uint32_t characterGuidLow, uint8_t slot, uint32_t itemId, uint32_t itemGuidLow)
{
    if (!characterGuidLow || !itemId || !itemGuidLow)
        return;
    KitPieces()[characterGuidLow][slot] = KitPiece{ itemId, itemGuidLow };
}

// The kit put this exact item instance in this slot. A different guid means the piece was replaced - even by another
// item of the same entry - so its origin is unknown again.
inline bool IsKitPiece(uint32_t characterGuidLow, uint8_t slot, uint32_t itemId, uint32_t itemGuidLow)
{
    auto const bot = KitPieces().find(characterGuidLow);
    if (bot == KitPieces().end())
        return false;
    auto const piece = bot->second.find(slot);
    return piece != bot->second.end() && piece->second.itemId == itemId &&
        piece->second.itemGuidLow == itemGuidLow;
}
} // namespace origin
} // namespace gear
} // namespace TortoiseBots
