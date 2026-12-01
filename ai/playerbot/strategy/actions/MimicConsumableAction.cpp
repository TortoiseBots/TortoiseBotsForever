#include "playerbot/playerbot.h"
#include "MimicConsumableAction.h"
#include "TbBotMgr.h"
#include "host/TbItemCast.h"
#include "host/TbItemTemplateHelpers.h"
#include "playerbot/ServerFacade.h"
#include "runtime/policy/provision/ClassConsumablePolicy.h"

using namespace ai;
using namespace TortoiseBots;

// The bot must see the master drink; a bot on another map or beyond this range skips the use.
static constexpr float MIMIC_MASTER_SIGHT_YARDS = 40.0f;

namespace
{
// The first on-use spell of an item. Item effects replaced the fixed seven-slot
// spell array, so the spell a real client's use packet picks is the first
// effect that is not passive or equipped-triggered.
uint32_t FirstOnUseSpell(ItemTemplate const* proto)
{
    if (!proto)
        return 0;

    for (ItemEffectEntry const* effect : proto->Effects)
    {
        uint32_t const spellId = tbhost::GetItemEffectSpellId(effect);
        if (!spellId)
            continue;
        if (effect->TriggerType != ITEM_SPELLTRIGGER_ON_USE && effect->TriggerType != ITEM_SPELLTRIGGER_ON_NO_DELAY_USE)
            continue;
        return spellId;
    }
    return 0;
}
}

bool MimicConsumableAction::isPossible()
{
    if (!ai->HasStrategy("mimic consumables", BotState::BOT_STATE_NON_COMBAT))
        return false;
    if (!bot->IsAlive() || bot->IsInCombat())
        return false;
    if (bot->HasAuraType(SPELL_AURA_GHOST))
        return false;
    if (bot->IsMounted() || bot->IsInFlight() || bot->IsBeingTeleported())
        return false;

    Player* master = ai->GetMaster();
    if (!master || !master->IsAlive() || master->IsInCombat())
        return false;
    if (bot->GetMapId() != master->GetMapId())
        return false;
    return bot->GetDistance(master) <= MIMIC_MASTER_SIGHT_YARDS;
}

bool MimicConsumableAction::isUseful()
{
    return isPossible();
}

uint32_t MimicConsumableAction::ResolveBotItem(MimicPurpose purpose, uint32_t masterItemId,
    MimicResolution const& resolution)
{
    switch (purpose)
    {
        case MimicPurpose::BATTLE_PHYS_STR:
        case MimicPurpose::BATTLE_PHYS_AGI:
        case MimicPurpose::BATTLE_CASTER:
            // Tanks keep their own guardian; only the battle slot changes.
            return resolution.battleItemId;
        case MimicPurpose::GUARDIAN_ARMOR:
        case MimicPurpose::GUARDIAN_HEALTH:
        case MimicPurpose::GUARDIAN_MANA:
            return resolution.guardianItemId;
        case MimicPurpose::SCROLL_STAT:
        case MimicPurpose::FLASK:
        case MimicPurpose::PROT_POTION:
        case MimicPurpose::FOOD_BUFF:
        case MimicPurpose::ALCOHOL_BUFF:
        case MimicPurpose::SPECIAL_RAID:
        case MimicPurpose::UTILITY:
        case MimicPurpose::WEAPON_IMBUE:
            return resolution.singleItemId;
        default:
            break;
    }
    (void)masterItemId;
    return 0;
}

void MimicConsumableAction::RemoveConflictingAura(MimicPurpose purpose, uint32_t botItemId)
{
    uint32_t const mySpell = FirstOnUseSpell(sObjectMgr->GetItemTemplate(botItemId));
    if (!mySpell)
        return;

    // The core does not enforce the one battle and one guardian elixir rule
    // for ordinary elixirs, so each side clears only its own previous aura;
    // a flask clears both sides and the previous flask.
    auto clearSide = [this, mySpell](MimicTier const* ladder, size_t count)
    {
        for (size_t i = 0; i < count; ++i)
        {
            uint32_t const otherSpell = FirstOnUseSpell(sObjectMgr->GetItemTemplate(ladder[i].itemId));
            if (!otherSpell || otherSpell == mySpell)
                continue;
            if (bot->HasAura(otherSpell))
                bot->RemoveAurasDueToSpell(otherSpell);
        }
    };

    if (IsBattleElixirPurpose(purpose))
    {
        clearSide(BATTLE_STR_LADDER, sizeof(BATTLE_STR_LADDER) / sizeof(BATTLE_STR_LADDER[0]));
        clearSide(BATTLE_AGI_LADDER, sizeof(BATTLE_AGI_LADDER) / sizeof(BATTLE_AGI_LADDER[0]));
        clearSide(BATTLE_FIRE_LADDER, sizeof(BATTLE_FIRE_LADDER) / sizeof(BATTLE_FIRE_LADDER[0]));
        clearSide(BATTLE_FROST_LADDER, sizeof(BATTLE_FROST_LADDER) / sizeof(BATTLE_FROST_LADDER[0]));
        clearSide(BATTLE_ARCANE_LADDER, sizeof(BATTLE_ARCANE_LADDER) / sizeof(BATTLE_ARCANE_LADDER[0]));
        clearSide(BATTLE_SHADOW_LADDER, sizeof(BATTLE_SHADOW_LADDER) / sizeof(BATTLE_SHADOW_LADDER[0]));
        clearSide(BATTLE_NATURE_LADDER, sizeof(BATTLE_NATURE_LADDER) / sizeof(BATTLE_NATURE_LADDER[0]));
    }
    else if (IsGuardianElixirPurpose(purpose))
    {
        clearSide(GUARDIAN_ARMOR_LADDER, sizeof(GUARDIAN_ARMOR_LADDER) / sizeof(GUARDIAN_ARMOR_LADDER[0]));
        clearSide(GUARDIAN_HEALTH_LADDER, sizeof(GUARDIAN_HEALTH_LADDER) / sizeof(GUARDIAN_HEALTH_LADDER[0]));
        clearSide(GUARDIAN_MANA_LADDER, sizeof(GUARDIAN_MANA_LADDER) / sizeof(GUARDIAN_MANA_LADDER[0]));
    }
    else if (purpose == MimicPurpose::FLASK)
    {
        RemoveConflictingAura(MimicPurpose::BATTLE_PHYS_STR, botItemId);
        RemoveConflictingAura(MimicPurpose::GUARDIAN_ARMOR, botItemId);
        bot->RemoveAurasDueToSpell(FLASK_TITANS_AURA_ID);
        bot->RemoveAurasDueToSpell(FLASK_WISDOM_AURA_ID);
        bot->RemoveAurasDueToSpell(FLASK_SUPREME_AURA_ID);
        bot->RemoveAurasDueToSpell(FLASK_CHROMATIC_AURA_ID);
    }
    else if (purpose == MimicPurpose::FOOD_BUFF)
    {
        bot->RemoveAurasDueToSpell(FOOD_SQUID_AURA_ID);
        bot->RemoveAurasDueToSpell(FOOD_CHIMAEROK_AURA_ID);
        bot->RemoveAurasDueToSpell(FOOD_DUMPLINGS_AURA_ID);
        bot->RemoveAurasDueToSpell(FOOD_NIGHTFIN_AURA_ID);
        bot->RemoveAurasDueToSpell(FOOD_TUBER_AURA_ID);
    }
    else if (purpose == MimicPurpose::SPECIAL_RAID)
    {
        // One Zanza at a time: spirit, sheen and swiftness overwrite each other.
        bot->RemoveAurasDueToSpell(24382);
        bot->RemoveAurasDueToSpell(24417);
        bot->RemoveAurasDueToSpell(24383);
    }
}

bool MimicConsumableAction::ApplyWeaponImbue(uint32_t stoneItemId)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(stoneItemId);
    uint32_t spellId = FirstOnUseSpell(proto);
    if (!spellId)
        return false;

    Item* mainWeapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    if (!mainWeapon)
        return false;
    // A shaman's own weapon imbues and an existing temporary enchant win.
    if (bot->GetClass() == CLASS_SHAMAN)
        return false;
    if (mainWeapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) != 0)
        return false;
    // Feral druids in animal form hold stat sticks.
    if (bot->GetClass() == CLASS_DRUID)
    {
        ShapeshiftForm const form = bot->GetShapeshiftForm();
        if (form == FORM_CAT_FORM || form == FORM_BEAR_FORM || form == FORM_DIRE_BEAR_FORM)
            return false;
    }

    // Blunt weapons take weightstones, edged weapons sharpening stones. Oils fit either.
    if (!IsOilEntry(stoneItemId))
    {
        ItemTemplate const* mainProto = mainWeapon->GetTemplate();
        uint32_t const subClass = mainProto ? mainProto->GetSubClass() : 0;
        bool const blunt = subClass == ITEM_SUBCLASS_WEAPON_MACE || subClass == ITEM_SUBCLASS_WEAPON_MACE2 ||
                           subClass == ITEM_SUBCLASS_WEAPON_AXE || subClass == ITEM_SUBCLASS_WEAPON_AXE2;

        bool isWeight = false;
        for (MimicTier const& tier : WEIGHTSTONE_LADDER)
            if (tier.itemId == stoneItemId)
                isWeight = true;

        if (blunt != isWeight)
        {
            uint32_t const betterId = blunt ? BestTierForLevel(WEIGHTSTONE_LADDER, bot->GetLevel())
                                           : BestTierForLevel(SHARPENING_LADDER, bot->GetLevel());
            spellId = FirstOnUseSpell(sObjectMgr->GetItemTemplate(betterId));
            if (!spellId)
                return false;
        }
    }

    bool ok = tbhost::itemcast::CastUnownedItemOnItem(bot, spellId, mainWeapon);

    // A dual-wielding warrior mirrors the stone onto an off-hand weapon; a shield is not a weapon.
    if (bot->GetClass() == CLASS_WARRIOR)
    {
        Item* offWeapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
        ItemTemplate const* offProto = offWeapon ? offWeapon->GetTemplate() : nullptr;
        if (offProto && offProto->GetClass() == ITEM_CLASS_WEAPON)
            ok = tbhost::itemcast::CastUnownedItemOnItem(bot, spellId, offWeapon) || ok;
    }

    if (ok)
        SetDuration(3000);
    return ok;
}

bool MimicConsumableAction::CastMimicItem(uint32_t botItemId, bool withEatEmote)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(botItemId);
    uint32_t const spellId = FirstOnUseSpell(proto);
    if (!spellId)
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellInfo)
        return false;
    // Weapon imbues carry an item target and go through ApplyWeaponImbue.
    if (spellInfo->GetExplicitTargetMask() & TARGET_FLAG_ITEM)
        return false;

    if (!ai->CastSpell(spellId, bot, nullptr, false))
        return false;

    if (withEatEmote)
        bot->HandleEmoteCommand(EMOTE_ONESHOT_EAT);
    SetDuration(3000);
    return true;
}

void MimicConsumableAction::Feedback(char const* itemName, bool silent)
{
    if (silent || !itemName)
        return;

    Player* master = ai->GetMaster();
    if (!master)
        return;

    ai->TellPlayerNoFacing(master, std::string("Using ") + itemName);
}

bool MimicConsumableAction::Execute(Event& event)
{
    if (!isPossible())
        return false;

    Player* master = ai->GetMaster();
    if (!master)
        return false;

    // The host's item-use hook writes the entry the master used; the item itself
    // is already consumed by the time the bot's next tick runs this.
    WorldPacket p(event.GetPacket());
    p.rpos(0);
    uint32_t masterItemId = 0;
    if (p.size() < sizeof(masterItemId))
        return false;
    p >> masterItemId;
    if (!masterItemId)
        return false;

    MimicPurpose purpose = PurposeForMasterItem(masterItemId);
    if (purpose == MimicPurpose::NONE)
        return false;

    // A shaman tank still reports the enhancement spec; thread the live tank read through so
    // the tank ladders (stamina, armor, Titans) apply.
    MimicResolution resolution = ResolveMimicItem(masterItemId, bot->GetClass(),
        static_cast<uint32_t>(ai->GetTalentSpec()), bot->GetLevel(), ai->IsTank(bot));

    bool const silent = BotMgr::Instance().BotsOfMaster(master->GetGUID()).size() > kMaxWhisperBots;

    if (purpose == MimicPurpose::WEAPON_IMBUE)
    {
        if (resolution.skipWeaponImbue || !resolution.singleItemId)
            return false;

        ItemTemplate const* stoneProto = sObjectMgr->GetItemTemplate(resolution.singleItemId);
        if (!stoneProto)
            return false;
        if (!ApplyWeaponImbue(resolution.singleItemId))
            return false;
        Feedback(stoneProto->GetDefaultLocaleName(), silent);
        return true;
    }

    uint32_t const botItemId = ResolveBotItem(purpose, masterItemId, resolution);
    if (!botItemId)
        return false;

    RemoveConflictingAura(purpose, botItemId);

    bool const eatEmote = purpose == MimicPurpose::BATTLE_PHYS_STR || purpose == MimicPurpose::BATTLE_PHYS_AGI ||
                          purpose == MimicPurpose::BATTLE_CASTER || IsGuardianElixirPurpose(purpose) ||
                          purpose == MimicPurpose::FLASK || purpose == MimicPurpose::FOOD_BUFF ||
                          purpose == MimicPurpose::ALCOHOL_BUFF || purpose == MimicPurpose::SPECIAL_RAID;
    if (!CastMimicItem(botItemId, eatEmote))
        return false;

    ItemTemplate const* botProto = sObjectMgr->GetItemTemplate(botItemId);
    Feedback(botProto ? botProto->GetDefaultLocaleName() : nullptr, silent);
    return true;
}
