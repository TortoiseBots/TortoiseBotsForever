#pragma once
#include "ItemTemplate.h"

#include <cstdint>
#include <vector>

// An item as the bank word reads it: entry, count and the bag/slot it currently occupies. A bank tab is a Bag at
// INVENTORY_SLOT_BAG_0 position BANK_SLOT_BAG_START + tab, which is what ListBank walks.
class Item
{
public:
    uint32_t entry = 0;
    uint32_t count = 0;
    uint8_t bagSlot = 255;
    uint8_t slot = 0;
    bool inWorld = true;
    ItemTemplate const* tpl = nullptr;

    uint32_t GetEntry() const { return entry; }
    uint32_t GetCount() const { return count; }
    uint8_t GetBagSlot() const { return bagSlot; }
    uint8_t GetSlot() const { return slot; }
    bool IsInWorld() const { return inWorld; }
    ItemTemplate const* GetTemplate() const { return tpl; }
};

class Bag : public Item
{
public:
    std::vector<Item*> contents;

    uint32_t GetBagSize() const { return uint32_t(contents.size()); }
    Item* GetItemByPos(uint32_t index) const { return index < contents.size() ? contents[index] : nullptr; }
};
