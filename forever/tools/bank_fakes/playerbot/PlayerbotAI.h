#pragma once
#include "Item.h"

#include <cstdint>
#include <functional>
#include <list>
#include <string>

// The engine's item mask (strategy/IterateItemsMask.h): the bank word asks for bag items to deposit and bank items to
// withdraw.
enum class IterateItemsMask : uint8_t
{
    ITERATE_ITEMS_IN_BAGS = 1,
    ITERATE_ITEMS_IN_EQUIP = 2,
    ITERATE_ITEMS_IN_BANK = 4,
    ITERATE_ITEMS_IN_BUYBACK = 8,
};

class Player;

// The AI surface the bank word calls: the owner/GM tier and the item query the engine parses (links, names, ids).
class PlayerbotAI
{
public:
    Player* owner = nullptr;
    std::function<std::list<Item*>(std::string const&, IterateItemsMask)> parseItems;

    bool IsBotOwnerOrGm(Player const& who) const { return &who == owner; }

    std::list<Item*> InventoryParseItems(std::string const& query, IterateItemsMask mask) const
    {
        return parseItems ? parseItems(query, mask) : std::list<Item*>{};
    }
};
