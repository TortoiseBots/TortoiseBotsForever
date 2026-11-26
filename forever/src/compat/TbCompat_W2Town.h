// ForeverCore side of the both-core helpers for W2 (vendor, repair, trainer, mail read). The vendor stock, the trainer rows
// and the nearest mailbox are the host's (host/TbTownHelpers.h); the names below forward to them for the call sites that
// still use them.
#pragma once

#include <cmath>
#include <vector>

#include "CreatureData.h"
#include "Mail.h"

#include "host/TbTownHelpers.h"
#include "playerbot/policy/town/TownErrandPolicy.h"

// ForeverCore creature templates have no vendor template: creature_template's vendor rows are keyed by the creature entry
// alone, so the template half of a vendor's stock is empty.
inline VendorItemData const* VendorTemplateItemsCompat(Creature*)
{
    return nullptr;
}

inline uint32 VendorTemplateIdCompat(CreatureTemplate const*)
{
    return 0;
}

inline VendorItemData const* VendorTemplateItemsCompat(uint32)
{
    return nullptr;
}

// A vendor list as pointers on both cores.
inline std::vector<VendorItem const*> VendorItemRefsCompat(VendorItemData const* list)
{
    return tbhost::town::VendorItemRefs(list);
}

inline Creature* VendorIfCanInteractCompat(Player* bot, ObjectGuid const& guid)
{
    return tbhost::town::NpcIfCanInteract(bot, guid, UNIT_NPC_FLAG_VENDOR);
}

inline Creature* RepairIfCanInteractCompat(Player* bot, ObjectGuid const& guid)
{
    return tbhost::town::NpcIfCanInteract(bot, guid, UNIT_NPC_FLAG_REPAIR);
}

inline bool HasVendorStockCompat(Creature* vendor)
{
    return tbhost::town::HasVendorStock(vendor);
}

inline bool SellItemToVendorCompat(Player* bot, Creature* vendor, ObjectGuid const& /*vendorguid*/, Item* item, uint32 count)
{
    return tbhost::town::SellItem(bot, vendor, item, count);
}

inline std::vector<VendorItem const*> CollectVendorItemsCompat(Creature* vendor)
{
    return tbhost::town::VendorItems(vendor);
}

inline bool VendorItemBuyAllowedCompat(Player* bot, Creature* vendor, VendorItem const* vItem)
{
    return vItem && tbhost::town::CheckVendorItemAllowed(bot, vendor, *vItem);
}

inline bool BuyItemFromVendorSlotCompat(Player* bot, Creature* vendor, ObjectGuid const& /*vendorguid*/, uint32 slot, uint32 itemId, uint32 count)
{
    return tbhost::town::BuyItemFromVendorSlot(bot, vendor, slot, itemId, count);
}

inline void BuyBackItemCompat(Player* bot, ObjectGuid const& vendorguid, uint32 slot)
{
    tbhost::town::BuyBackItem(bot, vendorguid, slot);
}

inline uint32 RepairAllCompat(Player* bot, Creature* unit, float discountMod)
{
    return tbhost::town::RepairAll(bot, unit, discountMod);
}

inline uint32 DurabilityCostMultiplierCompat(DurabilityCostsEntry const* dcost, uint32 itemClass, uint32 itemSubClass)
{
    uint32 const idx = ItemSubClassToDurabilityMultiplierId(itemClass, itemSubClass);
    if (idx < 21)
        return dcost->WeaponSubClassCost[idx];
    uint32 const armorIdx = idx - 21;
    if (armorIdx < 8)
        return dcost->ArmorSubClassCost[armorIdx];
    return 0;
}

inline float DurabilityQualityModCompat(DurabilityQualityEntry const* dQualitymodEntry)
{
    return dQualitymodEntry->Data;
}

inline bool IsTrainerCompat(Creature const* creature)
{
    return tbhost::town::IsTrainer(creature);
}

inline bool IsTrainerOfCompat(Creature* creature, Player* bot)
{
    return tbhost::town::IsTrainerOf(creature, bot);
}

inline TrainerType GetTrainerTypeCompat(Creature const* creature)
{
    return static_cast<TrainerType>(tbhost::town::GetTrainerKind(creature));
}

inline std::vector<TrainerSpell> CollectTrainerSpellsCompat(Creature* creature)
{
    return tbhost::town::TrainerSpells(creature);
}

inline bool HasTrainerSpellsCompat(Creature* creature)
{
    return !tbhost::town::GetTrainerSpells(creature).empty();
}

inline bool LearnTrainerSpellForeverCompat(Player* bot, Creature* creature, uint32 spellId)
{
    return tbhost::town::TeachTrainerSpell(bot, creature, spellId);
}

inline bool UsesForeverTrainerCompat() { return true; }

inline bool CanTeachTrainerSpellForeverCompat(Player* bot, Creature* creature, TrainerSpell const& tSpell)
{
    return tbhost::town::CanTeachTrainerSpell(bot, creature, tSpell);
}

inline bool MailHasTextCompat(Mail const* mail)
{
    return mail && !mail->body.empty();
}

inline bool MailHasItemsCompat(Mail const* mail)
{
    return mail && !mail->items.empty();
}

inline bool MailIsAuctionCompat(Mail const* mail)
{
    return mail && mail->messageType == MAIL_AUCTION;
}

inline uint32 BuyBackPriceCompat(Player const* bot, uint32 slot)
{
    return bot->m_activePlayerData->BuybackPrice[slot - BUYBACK_SLOT_START];
}

inline void RemoveFeignDeathCompat(Player* bot)
{
    bot->RemoveAurasByType(SPELL_AURA_FEIGN_DEATH);
}

inline bool IsPrimaryProfessionFirstRankSpellCompat(uint32)
{
    return false;
}

inline Player* MailOwnerCompat(Player* bot)
{
    return bot;
}

inline PlayerMails::const_iterator MailBeginCompat(Player* owner) { return owner->GetMails().begin(); }
inline PlayerMails::const_iterator MailEndCompat(Player* owner) { return owner->GetMails().end(); }
inline Mail* MailByIdCompat(Player* owner, uint64 id) { return owner->GetMail(id); }
inline Item* MailItemCompat(Player* owner, uint64 itemGuid) { return owner->GetMItem(itemGuid); }

inline std::string MailBodyTextCompat(Mail const* mail)
{
    return mail ? mail->body : std::string();
}

inline ObjectGuid FindNearestMailboxCompat(Player* bot, bool* handled = nullptr)
{
    if (handled)
        *handled = true;
    return tbhost::town::NearestMailbox(bot);
}

inline bool MailTakeMoneyCompat(Player* bot, ObjectGuid const& mailbox, Mail const* mail)
{
    return mail && tbhost::town::TakeMailMoney(bot, mailbox, mail->messageID, mail->money);
}

inline bool MailTakeItemCompat(Player* bot, ObjectGuid const& mailbox, Mail const* mail, uint64 itemGuid)
{
    return mail && tbhost::town::TakeMailItem(bot, mailbox, mail->messageID, itemGuid);
}

inline void MailDeleteCompat(Player* bot, ObjectGuid const& /*mailbox*/, uint64 mailId)
{
    tbhost::town::DeleteMail(bot, mailId);
}

inline bool MailRequiresMailboxCompat()
{
    return true;
}

inline bool MailTakeAfterResultCompat(uint32 confirmedTakes)
{
    return ai::MailTakeAfterResult(true, confirmedTakes);
}
