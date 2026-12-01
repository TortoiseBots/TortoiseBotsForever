#pragma once
#include "playerbot/PlayerbotAI.h"
#include "ListSpellsAction.h"
#include "playerbot/strategy/values/CraftValues.h"
#include "playerbot/strategy/values/ItemUsageValue.h"
#include "GenericActions.h"
#include "playerbot/RandomItemMgr.h"
#include "playerbot/policy/rpg/TownRoleplayPolicy.h"
#include "host/TbSpellHelpers.h"

namespace ai
{
    class CastCustomSpellAction : public ChatCommandAction, public Qualified
    {
    public:
        CastCustomSpellAction(PlayerbotAI* ai, std::string name = "cast") : ChatCommandAction(ai, name), Qualified() {}
        virtual bool Execute(Event& event) override;
        virtual std::string castString(WorldObject* target) { return "cast"; }
        virtual uint32 getDuration() const { return 3000U; }
        virtual std::string GetTargetName() override { return "current target"; }
    private:

        bool CastSummonPlayer(Player* requester, std::string command);

    protected:
        bool ncCast = false;
    };

    class CastCustomNcSpellAction : public CastCustomSpellAction
    {
    public:
        CastCustomNcSpellAction(PlayerbotAI* ai, std::string name = "cast custom nc spell") : CastCustomSpellAction(ai, name) {}
        virtual bool isUseful() override { return !IsMovingCompat(bot); }
        virtual std::string castString(WorldObject* target) override { return "castnc" +(target ? " "+ chat->formatWorldobject(target):""); }
    };

    class CastRandomSpellAction : public ListSpellsAction
    {
    public:
        CastRandomSpellAction(PlayerbotAI* ai, std::string name = "cast random spell") : ListSpellsAction(ai, name) {}

        virtual bool AcceptSpell(SpellInfo const* pSpellInfo)
        {
            bool const createsItem = !pSpellInfo->GetEffects().empty() &&
                pSpellInfo->GetEffects()[0].Effect == SPELL_EFFECT_CREATE_ITEM;

            return rpgtown::AcceptsRandomCast(TbSpellHelpers::ManaCost(pSpellInfo) > 0, createsItem,
                createsItem && pSpellInfo->ReagentCount[0] > 0 ? uint32(pSpellInfo->ReagentCount[0]) : 0,
                TbSpellHelpers::SchoolId(pSpellInfo->SchoolMask), pSpellInfo->GetRecoveryTime(),
                ai->HasActivePlayerMaster());
        }

        virtual uint32 GetSpellPriority(SpellInfo const* pSpellInfo) { return 1; }
        virtual bool Execute(Event& event) override;

        virtual bool castSpell(uint32 spellId, WorldObject* wo, Player* requester);
    };

    class CraftRandomItemAction : public CastRandomSpellAction
    {
    public:
        CraftRandomItemAction(PlayerbotAI* ai) : CastRandomSpellAction(ai, "craft random item") {}
    public:
        virtual bool Execute(Event& event) override;
    };

    class DisenchantRandomItemAction : public CastCustomSpellAction
    {
    public:
        DisenchantRandomItemAction(PlayerbotAI* ai) : CastCustomSpellAction(ai, "disenchant random item")  {}
        virtual bool isUseful() override { return ai->HasSkill(SKILL_ENCHANTING) && !bot->IsInCombat() && AI_VALUE2(uint32, "item count", "usage " + std::to_string((uint8)ItemUsage::ITEM_USAGE_DISENCHANT)) > 0; }
        virtual bool Execute(Event& event) override;
    };

    // Disenchants items queued from guild `disenchant` mail and mails every
    // item back: the results, or the item with a reason. Only when idle (no
    // combat, move, mount, cast, trader), one queued item per tick.
    class GuildDisenchantServiceAction : public CastCustomSpellAction
    {
    public:
        GuildDisenchantServiceAction(PlayerbotAI* ai) : CastCustomSpellAction(ai, "guild disenchant service") {}
        virtual bool isUseful() override;
        virtual bool Execute(Event& event) override;
    };

    class EnchantRandomItemAction : public CastRandomSpellAction
    {
    public:
        EnchantRandomItemAction(PlayerbotAI* ai) : CastRandomSpellAction(ai, "enchant random item") {}
        virtual bool isUseful() override { return ai->HasSkill(SKILL_ENCHANTING); }

        virtual bool AcceptSpell(SpellInfo const* pSpellInfo) override
        {
            return !pSpellInfo->GetEffects().empty() &&
                pSpellInfo->GetEffects()[0].Effect == SPELL_EFFECT_ENCHANT_ITEM &&
                pSpellInfo->ReagentCount[0] > 0;
        }

        virtual uint32 GetSpellPriority(SpellInfo const* pSpellInfo) override
        {
            if (pSpellInfo->GetEffects().empty() || pSpellInfo->GetEffects()[0].Effect != SPELL_EFFECT_ENCHANT_ITEM)
                return 0;

            uint32 enchant_id = pSpellInfo->GetEffects()[0].MiscValue;

            Item* item = AI_VALUE2(Item*, "item for spell", pSpellInfo->Id);

            if (!item)
                return 0;

            uint32 castCount = AI_VALUE2(uint32, "has reagents for", pSpellInfo->Id);

            if (!castCount)
                return 0;

            ItemTemplate const* proto = item->GetTemplate();

            //Upgrade current equiped item enchantment.
            if (item->GetBagSlot() == INVENTORY_SLOT_BAG_0)
            {
                if (HAS_AI_VALUE2("force item usage", proto->GetId()))
                    return 0;

                uint32 currentEnchnatWeight = 0;
                if (item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT))
                    currentEnchnatWeight = sRandomItemMgr.CalculateEnchantWeight(bot->GetClass(), sRandomItemMgr.GetPlayerSpecId(bot, ai), item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT));

                uint32 newEnchantWeight = sRandomItemMgr.CalculateEnchantWeight(bot->GetClass(), sRandomItemMgr.GetPlayerSpecId(bot, ai), enchant_id);

                if (currentEnchnatWeight > newEnchantWeight) //Do not replace better enchants.
                    return 0;

                if (currentEnchnatWeight < newEnchantWeight) //Place better enchants.
                    return 100;
            }

            ItemUsage usage = AI_VALUE2(ItemUsage, "item usage", proto->GetId());

            if (usage != ItemUsage::ITEM_USAGE_AH && usage != ItemUsage::ITEM_USAGE_BROKEN_AH && usage != ItemUsage::ITEM_USAGE_VENDOR && usage != ItemUsage::ITEM_USAGE_DISENCHANT && usage != ItemUsage::ITEM_USAGE_NONE)
                return 0;

            //Enchant for skillup
            if (ShouldCraftSpellValue::SpellGivesSkillUp(pSpellInfo->Id, bot))
                return 10;

            return 0;
        }
    };
}
