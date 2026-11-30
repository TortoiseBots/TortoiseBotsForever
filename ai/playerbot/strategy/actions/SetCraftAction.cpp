#include "playerbot/playerbot.h"
#include "SetCraftAction.h"

#include "host/TbHostCraftHire.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostProfession.h"
#include "playerbot/policy/profession/CraftHirePolicy.h"
#include "playerbot/policy/profession/ProfessionPickPolicy.h"
#include "playerbot/strategy/values/CraftValues.h"
#include "playerbot/strategy/values/ItemUsageValue.h"

#include "DB2Stores.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

#include <map>
#include <set>
#include <sstream>
#include <vector>

using namespace ai;

namespace
{
struct TradeSkill
{
    uint32 skillId = 0;
    uint32 requiredSkill = 0;
};

// Every spell any crafting profession teaches, with the skill line it belongs
// to and the rank the recipe needs. A conjured mage food or a quest item spell
// is not a trade-skill recipe and is never offered for hire.
std::map<uint32, TradeSkill> const& TradeSkillSpells()
{
    static std::map<uint32, TradeSkill> const spells = []()
    {
        std::map<uint32, TradeSkill> ids;
        uint32 const skills[] = {
            TortoiseBots::prof::SkillBlacksmithing,
            TortoiseBots::prof::SkillLeatherworking,
            TortoiseBots::prof::SkillAlchemy,
            TortoiseBots::prof::SkillTailoring,
            TortoiseBots::prof::SkillEngineering,
            TortoiseBots::prof::SkillEnchanting,
            TortoiseBots::prof::SkillFirstAid,
            TortoiseBots::prof::SkillCooking
        };
        for (uint32 skill : skills)
        {
            if (auto const* list = sDB2Manager.GetSkillLineAbilitiesBySkill(skill))
                for (SkillLineAbilityEntry const* ability : *list)
                    if (ability && ability->Spell > 0)
                        ids.emplace(uint32(ability->Spell), TradeSkill{ skill,
                            ability->MinSkillLineRank > 0 ? uint32(ability->MinSkillLineRank) : 0 });
        }
        return ids;
    }();
    return spells;
}

uint32 FindCraftSpell(Player* bot, uint32 itemId)
{
    for (auto const& [spellId, state] : bot->GetSpellMap())
    {
        if (state.state == PLAYERSPELL_REMOVED || state.disabled)
            continue;
        if (!TradeSkillSpells().count(spellId))
            continue;

        SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!spell || spell->IsPassive())
            continue;

        for (SpellEffectInfo const& effect : spell->GetEffects())
            if (effect.Effect == SPELL_EFFECT_CREATE_ITEM && effect.ItemType == itemId)
                return spellId;
    }
    return 0;
}

bool HasCraftTool(Player* bot, SpellInfo const* spell)
{
    for (uint32 i = 0; i < MAX_SPELL_TOTEMS; ++i)
    {
        if (spell->Totem[i] > 0 && !bot->HasItemCount(uint32(spell->Totem[i]), 1, false))
            return false;
        if (spell->TotemCategory[i] > 0 && !bot->HasItemTotemCategory(spell->TotemCategory[i]))
            return false;
    }
    return true;
}

bool HasCraftStation(Player* bot, SpellInfo const* spell)
{
    if (!spell->RequiresSpellFocus)
        return true;
    return bot->FindNearestGameObject(spell->RequiresSpellFocus, INTERACTION_DISTANCE * 2.0f) != nullptr;
}

bool Tradeable(ItemTemplate const* proto)
{
    if (!proto)
        return false;
    // Bound items cannot cross a trade window; a bind-on-equip or bind-on-use
    // item still can until the player binds it.
    ItemBondingType const bonding = proto->GetBonding();
    return bonding == BIND_NONE || bonding == BIND_ON_EQUIP || bonding == BIND_ON_USE;
}
} // namespace

bool SetCraftAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    if (!requester)
        return false;

    CraftData& data = AI_VALUE(CraftData&, "craft");
    std::string const param = event.GetParam();

    if (param == "reset")
    {
        data.Reset();
        tbhost::crafthire::ForgetPlan(bot);
        ai->TellPlayer(requester, "I will not craft anything");
        return true;
    }

    if (param == "?")
    {
        TellKnownCrafts(requester);
        return true;
    }

    if (param.empty())
    {
        ai->TellPlayer(requester, "Usage: 'craft <item link or id>', 'craft ?' or 'craft reset'");
        return false;
    }

    ItemIds itemIds = chat->parseItems(param);
    if (itemIds.empty())
    {
        ai->TellPlayer(requester, "Usage: 'craft <item link or id>', 'craft ?' or 'craft reset'");
        return false;
    }

    if (tbhost::prof::HasActiveErrand(bot))
    {
        ai->TellPlayer(requester, "I am busy with another profession errand; ask again when it is done.");
        return false;
    }

    uint32 const itemId = *itemIds.begin();
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
    if (!proto)
    {
        ai->TellPlayer(requester, "I cannot craft this.");
        return false;
    }

    uint32 const spellId = FindCraftSpell(bot, itemId);
    SpellInfo const* spell = spellId ? sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE) : nullptr;

    crafthire::RecipeFacts facts;
    facts.itemId = itemId;
    facts.spellId = spellId;
    facts.fee = ItemUsageValue::GetCraftingFee(proto);
    facts.knownRecipe = spell != nullptr;
    facts.freeBagSlots = bot->GetFreeInventorySlotCount();
    if (spell)
    {
        facts.hasTool = HasCraftTool(bot, spell);
        facts.requiresFocus = spell->RequiresSpellFocus != 0;
        facts.hasFocus = HasCraftStation(bot, spell);
        auto const skill = TradeSkillSpells().find(spellId);
        facts.hasSkill = skill == TradeSkillSpells().end() || skill->second.skillId == 0 ||
            bot->GetSkillValue(skill->second.skillId) >= skill->second.requiredSkill;
        for (uint32 i = 0; i < MAX_SPELL_REAGENTS; ++i)
        {
            if (spell->Reagent[i] <= 0 || spell->ReagentCount[i] <= 0)
                continue;
            crafthire::ReagentNeed reagent;
            reagent.itemId = uint32(spell->Reagent[i]);
            reagent.count = uint32(spell->ReagentCount[i]);
            reagent.tradeable = Tradeable(sObjectMgr->GetItemTemplate(reagent.itemId));
            reagent.protectedByOrder = tbhost::guild_orders::IsItemNeededByGuildOrder(bot->GetGuildId(), reagent.itemId);
            facts.reagents.push_back(reagent);
        }
    }

    crafthire::CraftPlan plan;
    crafthire::PlanRefusal const refusal = crafthire::DecidePlan(facts, plan);
    if (refusal != crafthire::PlanRefusal::None)
    {
        data.Reset();
        tbhost::crafthire::ForgetPlan(bot);
        ai->TellPlayer(requester, crafthire::PlanRefusalText(refusal));
        return false;
    }

    data.Reset();
    data.itemId = plan.itemId;
    data.spellId = plan.spellId;
    data.fee = plan.fee;
    data.requesterGuidLow = uint32(requester->GetGUID().GetCounter());
    for (crafthire::ReagentNeed const& reagent : plan.reagents)
    {
        data.required[reagent.itemId] = int(reagent.count);
        data.obtained[reagent.itemId] = 0;
    }

    tbhost::crafthire::NotePlan(bot, data.requesterGuidLow);
    TellCraft(requester);
    return true;
}

void SetCraftAction::TellCraft(Player* requester)
{
    CraftData& data = AI_VALUE(CraftData&, "craft");
    if (data.IsEmpty())
    {
        ai->TellPlayer(requester, "I will not craft anything");
        return;
    }

    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(data.itemId);
    if (!proto)
        return;

    std::ostringstream out;
    out << "I will craft " << chat->formatItem(proto) << " using reagents: ";
    bool first = true;
    for (std::map<uint32, int>::iterator i = data.required.begin(); i != data.required.end(); ++i)
    {
        ItemTemplate const* reagent = sObjectMgr->GetItemTemplate(i->first);
        if (!reagent)
            continue;
        if (first)
            first = false;
        else
            out << ", ";
        out << chat->formatItem(reagent, i->second);
        int const given = data.obtained[i->first];
        if (given)
            out << "|cffffff00(x" << given << " given)|r ";
    }

    out << " (craft fee: " << chat->formatMoney(data.fee) << ")";
    ai->TellPlayer(requester, out.str());
}

void SetCraftAction::TellKnownCrafts(Player* requester)
{
    std::vector<uint32> recipeItems;
    for (auto const& [spellId, state] : bot->GetSpellMap())
    {
        if (state.state == PLAYERSPELL_REMOVED || state.disabled)
            continue;
        if (!TradeSkillSpells().count(spellId))
            continue;

        SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!spell || spell->IsPassive())
            continue;

        for (SpellEffectInfo const& effect : spell->GetEffects())
            if (effect.Effect == SPELL_EFFECT_CREATE_ITEM && effect.ItemType > 0)
            {
                recipeItems.push_back(uint32(effect.ItemType));
                break;
            }
    }

    std::vector<uint32> const items = crafthire::UniqueCraftItems(recipeItems, 20);
    if (items.empty())
    {
        ai->TellPlayer(requester, "I cannot craft anything.");
        return;
    }

    std::ostringstream out;
    out << "I can craft: ";
    std::size_t listed = 0;
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(items[i]);
        if (!proto)
            continue;
        if (listed++)
            out << ", ";
        out << chat->formatItem(proto);
    }
    if (!listed)
    {
        ai->TellPlayer(requester, "I cannot craft anything.");
        return;
    }
    if (recipeItems.size() > items.size())
        out << " (and more)";
    ai->TellPlayer(requester, out.str());
}

uint32 SetCraftAction::GetCraftFee(CraftData& data)
{
    return data.IsEmpty() ? 0 : data.fee;
}
