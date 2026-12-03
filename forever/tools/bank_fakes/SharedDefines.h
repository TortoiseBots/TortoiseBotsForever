#pragma once
#include <cstdint>

// The core enums the bank word reads, with ForeverCore's values (UnitDefines.h, ItemDefines.h, Player.h,
// SharedDefines.h).
inline constexpr uint32_t UNIT_NPC_FLAG_BANKER = 0x00020000;

inline constexpr uint8_t NULL_BAG = 0;
inline constexpr uint8_t NULL_SLOT = 255;
inline constexpr uint8_t INVENTORY_SLOT_BAG_0 = 255;
inline constexpr uint8_t INVENTORY_SLOT_ITEM_START = 35;
inline constexpr uint8_t BANK_SLOT_BAG_START = 63;
inline constexpr uint8_t BANK_SLOT_BAG_END = 72;

enum InventoryResult : uint8_t
{
    EQUIP_ERR_OK = 0,
    EQUIP_ERR_ITEM_NOT_FOUND = 1,
    EQUIP_ERR_INV_FULL = 2,
    EQUIP_ERR_NO_BANK_SLOT = 3,
};

enum Language
{
    LANG_UNIVERSAL = 0,
};
