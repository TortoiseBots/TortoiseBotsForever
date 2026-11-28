// Vendor, trainer and mail answers the town actions need beyond the host seam itself: a vendor's stock as item rows, a
// trainer's rows in the shape the trainer action sorts and prints, the nearest mailbox, and the trainer eligibility check
// that asks without money (the caller tracks the cheapest unaffordable visit).
#pragma once

#include <vector>

#include "Creature.h"
#include "CreatureData.h"
#include "ObjectMgr.h"
#include "Mail.h"
#include "ObjectGuid.h"
#include "Player.h"

#include "host/TbHostTown.h"

// Trainer kinds the core's TrainerType lacks (it keeps only the class trainer): the trainer action's visit type and the
// purse a rank is paid from name them.
#ifndef TRAINER_TYPE_MOUNTS
#define TRAINER_TYPE_MOUNTS static_cast<TrainerType>(1)
#endif
#ifndef TRAINER_TYPE_TRADESKILLS
#define TRAINER_TYPE_TRADESKILLS static_cast<TrainerType>(2)
#endif
#ifndef TRAINER_TYPE_PETS
#define TRAINER_TYPE_PETS static_cast<TrainerType>(3)
#endif

// One row of a trainer's list, in the shape the trainer action and the trainer values already work with.
struct TrainerSpell
{
    uint32 spell = 0;
    uint32 spellCost = 0;
    uint32 reqSkill = 0;
    uint32 reqSkillValue = 0;
    uint32 reqLevel = 0;
};

namespace tbhost
{
namespace town
{

// A vendor's own list. ForeverCore creature templates carry no vendor template, so this is the whole stock of a creature.
inline std::vector<VendorItem const*> VendorItems(Creature* vendor)
{
    std::vector<VendorItem const*> out;
    if (!vendor)
        return out;
    if (VendorItemData const* items = vendor->GetVendorItems())
        for (VendorItem const& item : items->m_items)
            out.push_back(&item);
    return out;
}

// A vendor list as pointers: ForeverCore keeps the values in the list.
inline std::vector<VendorItem const*> VendorItemRefs(VendorItemData const* list)
{
    std::vector<VendorItem const*> out;
    if (!list)
        return out;
    for (VendorItem const& item : list->m_items)
        out.push_back(&item);
    return out;
}

inline std::vector<TrainerSpell> TrainerSpells(Creature* creature)
{
    std::vector<TrainerSpell> out;
    for (TrainerSpellView const& spell : GetTrainerSpells(creature))
    {
        TrainerSpell row;
        row.spell = spell.spellId;
        row.spellCost = spell.moneyCost;
        row.reqSkill = spell.reqSkillLine;
        row.reqSkillValue = spell.reqSkillRank;
        row.reqLevel = spell.reqLevel;
        out.push_back(row);
    }
    return out;
}

// Eligibility without money (discountMod = 0), so the caller can track the cheapest unaffordable visit.
inline bool CanTeachTrainerSpell(Player* bot, Creature* creature, TrainerSpell const& spell)
{
    TrainerSpellView view;
    view.spellId = spell.spell;
    view.moneyCost = spell.spellCost;
    view.reqSkillLine = spell.reqSkill;
    view.reqSkillRank = spell.reqSkillValue;
    view.reqLevel = spell.reqLevel;
    return CanTeachTrainerSpell(bot, creature, view, 0.0f);
}

// The nearest mailbox as a guid (empty when there is none).
inline ObjectGuid NearestMailbox(Player* bot)
{
    GameObject* mailbox = FindNearestMailbox(bot);
    return mailbox ? mailbox->GetGUID() : ObjectGuid::Empty;
}

}
}
