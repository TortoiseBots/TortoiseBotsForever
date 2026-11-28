#include "host/TbPoolBags.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "TbBotMgr.h"
#include "host/TbBackpackSlots.h"
#include "runtime/HireLifecycle.h"
#include "runtime/PoolBagPolicy.h"

#include "Bag.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"

#include <array>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

static_assert(TortoiseBots::poolbags::kQuiverSubclass == ITEM_SUBCLASS_QUIVER, "quiver subclass moved");
static_assert(TortoiseBots::poolbags::kAmmoPouchSubclass == ITEM_SUBCLASS_AMMO_POUCH, "ammo pouch subclass moved");
static_assert(TortoiseBots::poolbags::kWeaponSubclassBow == ITEM_SUBCLASS_WEAPON_BOW, "bow subclass moved");
static_assert(TortoiseBots::poolbags::kWeaponSubclassGun == ITEM_SUBCLASS_WEAPON_GUN, "gun subclass moved");
static_assert(TortoiseBots::poolbags::kWeaponSubclassCrossbow == ITEM_SUBCLASS_WEAPON_CROSSBOW, "crossbow subclass moved");
static_assert(TortoiseBots::poolbags::kProjectileSubclassArrow == ITEM_SUBCLASS_ARROW, "arrow subclass moved");
static_assert(TortoiseBots::poolbags::kProjectileSubclassBullet == ITEM_SUBCLASS_BULLET, "bullet subclass moved");

namespace TortoiseBots
{
namespace poolbags
{
namespace
{

struct Catalog
{
    std::vector<Candidate> plain;
    std::vector<Candidate> ammo;
    bool built = false;
};

Catalog& Store()
{
    static Catalog catalog;
    return catalog;
}

constexpr std::uint32_t kMaxItemRequiredLevel = 60;

bool Eligible(Player* bot)
{
    if (!bot || !bot->IsInWorld())
        return false;

    ObjectGuid const guid = bot->GetGUID();
    BotMgr const& mgr = BotMgr::Instance();
    if (!mgr.IsBot(guid) || mgr.IsOwnedBot(guid))
        return false;   // a real player, or an owner's alt: its bags are the player's
    if (mgr.IsPoolBot(guid))
        return true;
    return HireLifecycle::Instance().IsHired(guid);
}

bool EquipBag(Player* bot, std::uint8_t slot, std::uint32_t itemId)
{
    std::uint16_t dest = 0;
    if (bot->CanEquipNewItem(slot, dest, itemId, false) != EQUIP_ERR_OK || (dest & 0xFF) != slot)
        return false;

    Item* equipped = bot->EquipNewItem(dest, itemId, ItemContext::NONE, true);
    return equipped && bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot) == equipped;
}

bool DestinationTouchesExcluded(ItemPosCountVec const& dest, std::uint8_t source,
    std::set<std::uint8_t> const& excluded)
{
    for (ItemPosCount const& pos : dest)
    {
        std::uint8_t const bag = std::uint8_t(pos.pos >> 8);
        if (bag == INVENTORY_SLOT_BAG_0)
            continue;
        if (bag == source || excluded.count(bag))
            return true;
    }
    return false;
}

// A destination outside the bags being emptied. The backpack is searched first
// (a bag slot that is being replaced must never be the place an item lands),
// then each other bag explicitly.
bool FindDestination(Player* bot, Item* item, std::uint8_t source,
    std::set<std::uint8_t> const& excluded, ItemPosCountVec& out)
{
    out.clear();

    ItemPosCountVec dest;
    if (bot->CanStoreItem(INVENTORY_SLOT_BAG_0, NULL_SLOT, dest, item, false) == EQUIP_ERR_OK &&
        !DestinationTouchesExcluded(dest, source, excluded))
    {
        out = std::move(dest);
        return true;
    }

    for (std::uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < BackpackSlotEnd(bot); ++slot)
    {
        dest.clear();
        if (bot->CanStoreItem(INVENTORY_SLOT_BAG_0, slot, dest, item, false) == EQUIP_ERR_OK)
        {
            out = std::move(dest);
            return true;
        }
    }

    for (std::uint8_t bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        if (bag == source || excluded.count(bag))
            continue;
        dest.clear();
        if (bot->CanStoreItem(bag, NULL_SLOT, dest, item, false) == EQUIP_ERR_OK &&
            !DestinationTouchesExcluded(dest, source, excluded))
        {
            out = std::move(dest);
            return true;
        }
    }
    return false;
}

// Moves every item out of one bag so it can be destroyed and replaced. False
// when a stack has nowhere to go (the bag keeps what is left and the upgrade
// waits for the next pass).
bool EvacuateBag(Player* bot, std::uint8_t slot, std::set<std::uint8_t> const& excluded)
{
    Bag* bag = bot->GetBagByPos(slot);
    if (!bag || bag->IsEmpty())
        return true;

    for (std::uint32_t i = 0; i < bag->GetBagSize(); ++i)
    {
        Item* item = bag->GetItemByPos(i);
        if (!item)
            continue;

        ItemPosCountVec dest;
        if (!FindDestination(bot, item, slot, excluded, dest))
            return false;

        bot->RemoveItem(slot, i, true);
        bot->StoreItem(dest, item, true);
    }

    Bag* after = bot->GetBagByPos(slot);
    return !after || after->IsEmpty();
}

struct SlotAction
{
    std::uint8_t slot = 0;
    std::uint32_t itemId = 0;
    bool replace = false;
};

} // namespace

void BuildCatalog()
{
    Catalog& catalog = Store();
    catalog.plain.clear();
    catalog.ammo.clear();

    for (auto const& [itemId, proto] : sObjectMgr->GetItemTemplateStore())
    {
        if (proto.GetRequiredExpansion() != 0)
            continue;
        std::uint32_t const slots = proto.GetContainerSlots();
        if (!slots || slots > kMaxBagSlots)
            continue;
        std::uint32_t const requiredLevel = proto.GetBaseRequiredLevel();
        if (requiredLevel > kMaxItemRequiredLevel)
            continue;

        Candidate const candidate{ itemId, slots, requiredLevel, proto.GetBaseItemLevel(),
            proto.GetQuality(), static_cast<std::uint8_t>(proto.GetSubClass()) };

        if (proto.GetClass() == ITEM_CLASS_CONTAINER && proto.GetSubClass() == ITEM_SUBCLASS_CONTAINER &&
            proto.GetBagFamily() == 0 && proto.GetMaxCount() != 1 &&
            !proto.HasFlag(ITEM_FLAG_UNIQUE_EQUIPPABLE))
        {
            // A unique or unique-equipped bag cannot fill four slots (the
            // core counts it across the whole inventory), so only a bag a bot
            // may own and wear several of is a plain-bag candidate. Ammo bags
            // stay as they are: one is worn.
            catalog.plain.push_back(candidate);
        }
        else if (proto.GetClass() == ITEM_CLASS_QUIVER &&
            (proto.GetSubClass() == ITEM_SUBCLASS_QUIVER || proto.GetSubClass() == ITEM_SUBCLASS_AMMO_POUCH))
        {
            catalog.ammo.push_back(candidate);
        }
    }

    catalog.built = true;
    TC_LOG_INFO("tortoisebots", "TortoiseBots: pool bag catalog: {} plain bag(s), {} ammo bag(s)",
        catalog.plain.size(), catalog.ammo.size());
}

std::uint32_t Sync(Player* bot, char const* why)
{
    if (!Eligible(bot))
        return 0;

    Catalog& catalog = Store();
    if (!catalog.built)
        BuildCatalog();
    if (catalog.plain.empty())
        return 0;

    std::uint8_t const level = bot->GetLevel();
    Candidate const* plain = PickPlainBag(level, catalog.plain);
    if (!plain)
        return 0;

    Item* ranged = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
    ItemTemplate const* rangedProto = ranged ? ranged->GetTemplate() : nullptr;
    bool const hasRangedWeapon = rangedProto && rangedProto->GetClass() == ITEM_CLASS_WEAPON;
    std::uint32_t const weaponSubClass = hasRangedWeapon ? rangedProto->GetSubClass() : 0;

    std::uint32_t const ammoId = bot->GetAmmoId();
    ItemTemplate const* ammoProto = ammoId ? sObjectMgr->GetItemTemplate(ammoId) : nullptr;
    bool const hasAmmo = ammoProto && ammoProto->GetClass() == ITEM_CLASS_PROJECTILE;
    std::uint32_t const ammoSubClass = hasAmmo ? ammoProto->GetSubClass() : 0;

    AmmoBagKind wanted = AmmoBagKind::None;
    Candidate const* ammo = nullptr;
    if (bot->GetClass() == CLASS_HUNTER)
    {
        wanted = WantedAmmoBagKind(hasRangedWeapon, weaponSubClass, hasAmmo, ammoSubClass);
        if (wanted != AmmoBagKind::None)
            ammo = PickAmmoBag(level, wanted, catalog.ammo);
    }

    std::array<Item*, kBagSlotCount> items{};
    std::array<ItemTemplate const*, kBagSlotCount> protos{};
    std::array<bool, kBagSlotCount> isPlain{};
    std::array<bool, kBagSlotCount> isAmmo{};
    std::array<bool, kBagSlotCount> planned{};
    for (std::uint8_t i = 0; i < kBagSlotCount; ++i)
    {
        std::uint8_t const slot = std::uint8_t(INVENTORY_SLOT_BAG_START + i);
        items[i] = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        protos[i] = items[i] ? items[i]->GetTemplate() : nullptr;
        if (protos[i])
        {
            isPlain[i] = protos[i]->GetClass() == ITEM_CLASS_CONTAINER &&
                protos[i]->GetSubClass() == ITEM_SUBCLASS_CONTAINER && protos[i]->GetBagFamily() == 0;
            isAmmo[i] = protos[i]->GetClass() == ITEM_CLASS_QUIVER;
        }
    }

    std::vector<SlotAction> actions;

    // One ammo slot for the hunter: upgrade the worn one, take an empty slot,
    // or evict the smallest plain bag (a hunter keeps three plain bags).
    if (ammo)
    {
        std::int8_t ammoSlot = -1;
        for (std::uint8_t i = 0; i < kBagSlotCount; ++i)
        {
            if (isAmmo[i])
            {
                ammoSlot = static_cast<std::int8_t>(i);
                break;
            }
        }

        if (ammoSlot >= 0)
        {
            ItemTemplate const* current = protos[std::uint8_t(ammoSlot)];
            if (AmmoBagIsUpgrade(current->GetSubClass(), current->GetContainerSlots(),
                    current->GetBaseItemLevel(), current->GetQuality(), *ammo))
            {
                actions.push_back({ std::uint8_t(INVENTORY_SLOT_BAG_START + std::uint8_t(ammoSlot)),
                    ammo->itemId, true });
            }
            planned[std::uint8_t(ammoSlot)] = true;
        }
        else
        {
            std::int8_t dest = -1;
            for (std::uint8_t i = 0; i < kBagSlotCount; ++i)
            {
                if (!items[i])
                {
                    dest = static_cast<std::int8_t>(i);
                    break;
                }
            }
            if (dest < 0)
            {
                std::uint32_t smallest = 0;
                for (std::uint8_t i = 0; i < kBagSlotCount; ++i)
                {
                    if (!isPlain[i])
                        continue;
                    std::uint32_t const slots = protos[i]->GetContainerSlots();
                    if (dest < 0 || slots < smallest)
                    {
                        dest = static_cast<std::int8_t>(i);
                        smallest = slots;
                    }
                }
            }
            if (dest >= 0)
            {
                actions.push_back({ std::uint8_t(INVENTORY_SLOT_BAG_START + std::uint8_t(dest)),
                    ammo->itemId, items[std::uint8_t(dest)] != nullptr });
                planned[std::uint8_t(dest)] = true;
            }
        }
    }

    // Plain bags: fill every empty slot, upgrade a plain bag below the level's
    // tier, and replace a stranger's quiver on a non-hunter. Specialty bags
    // (soul, herb, enchanting) are left alone, and a hunter with no ammo target
    // keeps its quiver for the weapon it may pick up later.
    for (std::uint8_t i = 0; i < kBagSlotCount; ++i)
    {
        if (planned[i])
            continue;
        std::uint8_t const slot = std::uint8_t(INVENTORY_SLOT_BAG_START + i);

        if (!items[i])
        {
            actions.push_back({ slot, plain->itemId, false });
            continue;
        }
        if (isPlain[i])
        {
            if (PlainBagNeedsUpgrade(protos[i]->GetContainerSlots(), plain->slots))
                actions.push_back({ slot, plain->itemId, true });
            continue;
        }
        if (isAmmo[i] && bot->GetClass() != CLASS_HUNTER)
            actions.push_back({ slot, plain->itemId, true });
    }

    if (actions.empty())
        return 0;

    std::set<std::uint8_t> replaceSlots;
    for (SlotAction const& action : actions)
        if (action.replace)
            replaceSlots.insert(action.slot);

    std::uint32_t changed = 0;
    for (SlotAction const& action : actions)
    {
        if (action.replace)
        {
            if (!EvacuateBag(bot, action.slot, replaceSlots))
                continue;
            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, action.slot))
            {
                bot->DestroyItem(INVENTORY_SLOT_BAG_0, action.slot, true);
                if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, action.slot))
                    continue;
            }
        }
        if (EquipBag(bot, action.slot, action.itemId))
            ++changed;
    }

    if (changed)
    {
        TC_LOG_INFO("tortoisebots", "TortoiseBots: pool bags: {} why={} equipped={} (plain {})",
            bot->GetName(), why ? why : "?", changed, plain->itemId);
    }
    return changed;
}

} // namespace poolbags
} // namespace TortoiseBots

#else

namespace TortoiseBots
{
namespace poolbags
{
void BuildCatalog() {}
std::uint32_t Sync(Player* /*bot*/, char const* /*why*/) { return 0; }
} // namespace poolbags
} // namespace TortoiseBots

#endif
