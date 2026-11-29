#include "host/TbFieldKit.h"

#include "host/TbAutoFood.h"

#include "Item.h"
#include "ItemDefines.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "playerbot/AiFactory.h"
#endif

#include <cstdint>

namespace TortoiseBots
{
namespace fieldkit
{
namespace
{

// The ForeverCore SkillType enum has no name for First Aid.
constexpr std::uint16_t kSkillFirstAid = 129;

std::uint32_t MaxStackOf(std::uint32_t itemId)
{
    if (!itemId)
        return 0;
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
    return proto ? proto->GetMaxStackSize() : 0;
}

Item* RangedSlot(Player* bot)
{
    return bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
}

bool IsThrownEquipped(Player* bot)
{
    Item* ranged = RangedSlot(bot);
    if (!ranged || !ranged->GetTemplate())
        return false;
    return ranged->GetTemplate()->GetClass() == ITEM_CLASS_WEAPON &&
        ranged->GetTemplate()->GetSubClass() == ITEM_SUBCLASS_WEAPON_THROWN;
}

KitFacts FactsOf(Player* bot)
{
    KitFacts facts;
    facts.classId = bot->GetClass();
    facts.level = bot->GetLevel();
    facts.manaUser = bot->GetMaxPower(POWER_MANA) > 0;
    facts.firstAidSkill = static_cast<std::uint16_t>(bot->GetSkillValue(kSkillFirstAid));
    return facts;
}

// Grant only what the slot is short of, and only while the bot is below the slot's threshold. A template the core
// does not know is skipped by the plan's max-stack callback.
std::uint32_t Grant(Player* bot, KitSlot const& slot)
{
    if (!slot.itemId || !slot.want || !slot.threshold)
        return 0;
    std::uint32_t const have = bot->GetItemCount(slot.itemId, false);
    if (have >= slot.threshold)
        return 0;
    std::uint32_t const want = slot.want > have ? slot.want - have : 0;
    if (!want)
        return 0;
    if (!bot->StoreNewItemInBestSlots(slot.itemId, want, ItemContext::NONE))
        return 0;
    return want;
}

template <typename Filter>
std::uint32_t StockKinds(Player* bot, Filter&& wanted)
{
    if (!bot)
        return 0;
    KitPlan const plan = BuildKit(FactsOf(bot), MaxStackOf);
    std::uint32_t granted = 0;
    for (std::size_t i = 0; i < plan.count; ++i)
    {
        KitSlot const& slot = plan.slots[i];
        if (!wanted(slot.kind))
            continue;
        // A thrown weapon is kept once equipped: the bot's gifted or already-earned one is never replaced.
        if (slot.kind == KitKind::Thrown && IsThrownEquipped(bot))
            continue;
        granted += Grant(bot, slot);
    }
    return granted;
}

} // namespace

std::uint32_t StockReagents(Player* bot)
{
    return StockKinds(bot, [](KitKind kind) { return kind == KitKind::Reagent; });
}

std::uint32_t StockPotions(Player* bot)
{
    return StockKinds(bot, [](KitKind kind) {
        return kind == KitKind::HealingPotion || kind == KitKind::ManaPotion || kind == KitKind::DarkRune;
    });
}

std::uint32_t StockBandages(Player* bot)
{
    return StockKinds(bot, [](KitKind kind) { return kind == KitKind::Bandage; });
}

std::uint32_t StockThrown(Player* bot)
{
    return StockKinds(bot, [](KitKind kind) { return kind == KitKind::Thrown; });
}

std::uint32_t StockConsumables(Player* bot)
{
    if (!bot)
        return 0;
    // A shadow priest imbues spellpower (wizard oil); the other priest specs imbue mana. The tab is the engine's
    // (AiFactory::GetPlayerSpecTab, 2 = shadow), so a build without the engine seeds the mana line.
    bool shadowPriest = false;
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    shadowPriest = bot->GetClass() == CLASS_PRIEST && AiFactory::GetPlayerSpecTab(bot) == 2;
#endif
    ConsumablePlan const plan = BuildConsumables(bot->GetClass(), bot->GetLevel(), shadowPriest, MaxStackOf);
    std::uint32_t granted = 0;
    for (std::size_t i = 0; i < plan.count; ++i)
        granted += Grant(bot, plan.slots[i]);
    return granted;
}

std::uint32_t StockRations(Player* bot)
{
    return autofood::StockRations(bot, false, "field-kit");
}

Summary Stock(Player* bot)
{
    Summary summary;
    if (!bot)
        return summary;
    summary.itemsGranted += StockKinds(bot, [](KitKind) { return true; });
    summary.itemsGranted += StockRations(bot);
    return summary;
}

std::string Describe(Summary const& summary)
{
    return std::to_string(summary.itemsGranted) + " item(s) granted";
}

} // namespace fieldkit
} // namespace TortoiseBots
