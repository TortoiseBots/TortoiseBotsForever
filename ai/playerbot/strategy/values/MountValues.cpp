#include "compat/forever-compat-shim.h"
#include "MountValues.h"
#include "host/TbItemTemplateHelpers.h"
#include "playerbot/ChatHelper.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "BudgetValues.h"
#include "SharedValueContext.h"
#include "playerbot/policy/travel/MountShopPolicy.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "ObjectMgr.h"
#include "SharedDefines.h"
#include "host/TbSpellHelpers.h"
#include "playerbot/RandomBotFacade.h"
#include "../../../runtime/PlayerbotAIStorage.h"
#include <algorithm>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>

using namespace ai;

uint32 MountValue::GetSpeed(uint32 spellId)
{
    SpellInfo const* const spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);

    if (!spellInfo)
        return 0;

    switch (spellInfo->Id) //Aura's hard coded in spell.cpp
    {
    case 783:  // travel form
    case 2645: // ghost wolf
        return 39;
    case 26656: //Black AQ mount
        return 99;
    }

    bool isMount = false;
    for (size_t i = 0, n = std::min<size_t>(3, spellInfo->GetEffects().size()); i < n; i++)
    {
        if (spellInfo->GetEffects()[i].ApplyAuraName == SPELL_AURA_MOUNTED)
        {
            isMount = true;
            break;
        }
    }

    if(!isMount)
        return 0;


    uint32 effect = SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED;

    if (isMount)
    {
        for (size_t i = 0, n = std::min<size_t>(3, spellInfo->GetEffects().size()); i < n; i++)
        {
            if (spellInfo->GetEffects()[i].ApplyAuraName == effect)
            {
                return TbSpellHelpers::EffectBasePoints(spellInfo, uint32(i));
            }
        }
    }

    return 0;
}

// Mirror of the core dynamic-speed rule for mount auras
// (HandleAuraModIncreaseMountedSpeed): SPELL_CUSTOM_MOUNT_SPEED_100 -> 100,
// SPELL_CUSTOM_IGNORE_RIDING_SKILL_MOUNT_SPEED -> static DBC speed, else the
// rider ladder below. Uses the bot's live skill/level; called on the world
// thread from selection/speed values only.
uint32 MountValue::GetDynamicMountSpeed(uint32 spellId, Player* bot)
{
    if (!bot)
        return 0;
    return GetDynamicMountSpeed(spellId, GetRiderMountSpeed(bot));
}

// The riding ladder: 150 skill rides at +100 %, 75 at +60 %, and nothing below.
uint32 MountValue::GetRiderMountSpeed(Player* bot)
{
    uint32 const riding = bot ? bot->GetSkillValue(SKILL_RIDING) : 0;
    return riding >= 150 ? 99 : riding >= 75 ? 59 : 0;
}

uint32 MountValue::GetDynamicMountSpeed(uint32 spellId, uint32 riderSpeed)
{
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellInfo)
        return 0;
    // A mount spell with its own speed aura keeps it; the rest scale with SKILL_RIDING.
    for (size_t i = 0, n = std::min<size_t>(3, spellInfo->GetEffects().size()); i < n; ++i)
        if (spellInfo->GetEffects()[i].ApplyAuraName == SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED)
            return GetSpeed(spellId);
    return riderSpeed;
}

bool MountValue::IsMountSpell(uint32 spellId)
{
    // Travel form and ghost wolf are not mount auras but bots use them as
    // their mount before riding (GetSpeed hardcodes their 39%).
    if (spellId == 783 || spellId == 2645)
        return true;
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellInfo)
        return false;
    // Core definition (HandleAuraModIncreaseMountedSpeed ~3895): the mount
    // aura sits in effect 0. Static speed is never consulted, so 0-speed
    // mounts (30174 Swift Riding Turtle) still count.
    if (!spellInfo->GetEffects().empty() && spellInfo->GetEffects()[0].ApplyAuraName == SPELL_AURA_MOUNTED)
        return true;
    // Legacy fallback: mounts GetSpeed already recognised before the
    // aura-based check (Black Qiraji Battle Tank 26656, whose effect 0 is a
    // dummy dispatching to 25863/26655 via the SpellEffects script, or a
    // mount aura outside effect 0). Keeps them in the mount list and out of
    // vendor/trash logic.
    return GetSpeed(spellId) != 0;
}

uint32 MountValue::GetSpeedFor(Player* bot) const
{
    if (!bot)
        return GetSpeed(spellId);
    return GetSpeedFor(bot, GetRiderMountSpeed(bot));
}

uint32 MountValue::GetSpeedFor(Player* bot, uint32 riderSpeed) const
{
    if (!bot)
        return GetSpeed(spellId);
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellInfo)
        return 0;
    // Hardcoded non-mount forms keep their static speeds (travel form,
    // ghost wolf, AQ mount above); only real mount-aura spells scale.
    bool isMountAura = false;
    for (size_t i = 0, n = std::min<size_t>(3, spellInfo->GetEffects().size()); i < n; i++)
        if (spellInfo->GetEffects()[i].ApplyAuraName == SPELL_AURA_MOUNTED)
            isMountAura = true;
    if (!isMountAura)
        return GetSpeed(spellId);
    return GetDynamicMountSpeed(spellId, riderSpeed);
}

uint32 MountValue::GetMountSpell(uint32 itemId)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);

    if (!proto)
        return 0;

    for (ItemEffectEntry const* effect : proto->Effects)
    {
        uint32 const effectSpellId = tbhost::GetItemEffectSpellId(effect);
        if (IsMountSpell(effectSpellId))
            return effectSpellId;
    }

    return 0;
}

std::vector<std::pair<uint32, uint32>> const& ai::CollectionMounts()
{
    // A mount item teaches its mount spell when used; there is no collection_mount table here.
    static std::vector<std::pair<uint32, uint32>> const mounts;
    return mounts;
}

namespace
{
    // The auras of a type, as the mount speed value walks them: the base aura of each effect applied with that type.
    std::vector<Aura*> AurasByType(Unit const* unit, AuraType type)
    {
        std::vector<Aura*> result;
        for (AuraEffect const* effect : unit->GetAuraEffectsByType(type))
            result.push_back(effect->GetBase());
        return result;
    }

    // spellId -> itemId for the collection mounts, built once. A learned
    // shop mount is only a spell, so this is how it is recognised.
    std::unordered_map<uint32, uint32> const& CollectionItemBySpell()
    {
        static std::unordered_map<uint32, uint32> itemBySpell;
        static bool built = false;
        if (!built)
        {
            built = true;
            for (auto const& [itemId, spellId] : CollectionMounts())
                itemBySpell.emplace(spellId, itemId);
        }
        return itemBySpell;
    }

    // Collection mounts that drop from loot (raid and dungeon bosses, rare
    // drops), read once. Pool bots never raid, so a Naxxramas spider on a
    // level 45 pool bot looks wrong (RandomBotShopMounts = 1 allows them).
    std::unordered_set<uint32> const& LootMountItems()
    {
        static std::unordered_set<uint32> const items;
        return items;
    }

    // Random pool bots and hired companions are gated. Player alts
    // (record.random = false) are never gated.
    bool IsRacialMountGated(Player* bot)
    {
        PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
        return ai && sRandomBotFacade.IsRandomBot(bot);
    }
}

uint32 MountValue::GetMountItem(uint32 spellId)
{
    auto itr = CollectionItemBySpell().find(spellId);
    if (itr != CollectionItemBySpell().end())
        return itr->second;
    return 0;
}

uint32 MountValue::GetItemId() const
{
    if (proto)
        return proto->GetId();
    return GetMountItem(spellId);
}

bool MountValue::IsAllowedFor(Player* bot) const
{
    // Player alts and non-gated bots keep every mount.
    if (!IsRacialMountGated(bot) || sPlayerbotAIConfig.randomBotShopMounts)
        return true;

    // Swift Riding Turtle (spell 30174) stays for 18-39 and as fallback.
    if (spellId == MountShopPolicy::TurtleMountSpell)
        return true;

    ItemTemplate const* itemProto = proto;
    if (!itemProto)
    {
        auto itr = CollectionItemBySpell().find(spellId);
        if (itr != CollectionItemBySpell().end())
            itemProto = sObjectMgr->GetItemTemplate(itr->second);
    }

    // Spell-only mounts (class mounts, forms, donor spells) have no item to classify.
    if (!itemProto)
        return true;

    if (LootMountItems().count(itemProto->GetId()))
        return false;

    // Strict own-race racial vendor mount check
    return MountShopPolicy::IsRacialMountAllowed(bot->GetRace(), bot->GetLevel(), itemProto->GetId());
}

bool MountValue::IsValidLocation(Player* bot)
{
    SpellInfo const* const spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);

    if (!spellInfo)
        return false;

    bool isAQ40Mounted = false;

    switch (spellInfo->Id)
    {
    case 25863:    // spell used by ingame item for Black Qiraji mount (legendary reward)
    case 26655:    // spells also related to Black Qiraji mount but use/trigger unknown
    case 26656:
    case 31700:
        if (bot->GetMapId() == 531)
            isAQ40Mounted = true;
        break;
    case 25953:    // spells of the 4 regular AQ40 mounts
    case 26054:
    case 26055:
    case 26056:
        if (bot->GetMapId() == 531)
        {
            isAQ40Mounted = true;
            break;
        }
        else
            return false; //SPELL_FAILED_NOT_HERE;
    default:
        break;
    }

    // Ignore map check if spell have AreaId. AreaId already checked and this prevent special mount spells
    if (bot->GetTypeId() == TYPEID_PLAYER &&
        !isAQ40Mounted &&   // [-ZERO] && !m_spellInfo->AreaId)
        bot->IsMountRestrictedHere(false) && bot->GetMapId() != 531)
    {
        return false;  //SPELL_FAILED_NO_MOUNTS_ALLOWED;
    }

    if (bot->GetAreaId() == 35)
        return false; //SPELL_FAILED_NO_MOUNTS_ALLOWED;

    return true;
}

uint32 CurrentMountSpeedValue::Calculate()
{
    Unit* unit = AI_VALUE(Unit*, getQualifier());

    if (!unit)
        return 0;

    uint32 mountSpeed = 0;
    // Mount, mounted-speed, and shapeshift auras: travel form 783 / ghost
    // wolf 2645 ride on SPELL_AURA_MOD_SHAPESHIFT, not SPELL_AURA_MOUNTED.
    // Without this the value reports 0 while shifted and Mount() cancels
    // the form, stops, and recasts it every tick.
    static const AuraType kMountAuraTypes[] = { SPELL_AURA_MOUNTED, SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED, SPELL_AURA_MOD_SHAPESHIFT };
    Player* speedBot = (unit->GetTypeId() == TYPEID_PLAYER) ? static_cast<Player*>(unit) : nullptr;
    uint32 riderSpeed = speedBot ? MountValue::GetRiderMountSpeed(speedBot) : 0;
    for (uint32 t = 0; t < sizeof(kMountAuraTypes) / sizeof(kMountAuraTypes[0]); ++t)
    {
        for (Aura* aura : AurasByType(unit, kMountAuraTypes[t]))
        {
            if (!aura)
                continue;

            SpellInfo const* auraSpell = aura->GetSpellInfo();
            if (!auraSpell)
                continue;
            // Only known mounts/forms report speed; any other buff sharing
            // these types falls back to cheap static speed (0 for non-mounts).
            uint32 auraSpeed = (speedBot && MountValue::IsMountSpell(auraSpell->Id))
                ? MountValue(auraSpell->Id).GetSpeedFor(speedBot, riderSpeed)
                : MountValue::GetSpeed(auraSpell->Id);

            if (auraSpeed < mountSpeed)
                continue;

            mountSpeed = auraSpeed;
        }
    }

    return mountSpeed;
}

std::vector<MountValue> FullMountListValue::Calculate()
{
    std::vector<MountValue> mounts;

    for (auto const& [id, tpl] : sObjectMgr->GetItemTemplateStore())
    {
        if (!MountValue::GetMountSpell(tpl.GetId()))
            continue;

        mounts.push_back(MountValue(&tpl));
    }

    sSpellMgr->ForEachSpellInfo([&mounts](SpellInfo const* spellInfo)
    {
        if (!spellInfo || spellInfo->Difficulty != DIFFICULTY_NONE)
            return;

        if (!MountValue::IsMountSpell(spellInfo->Id))
            return;

        mounts.push_back(MountValue(spellInfo->Id));
    });

    return mounts;
}

std::vector<MountValue> MountListValue::Calculate()
{
    std::vector<MountValue> mounts;

    for (auto& mount : AI_VALUE2(std::list<Item*>, "inventory items", "mount"))
    {
        MountValue value(mount);
        if (value.IsAllowedFor(bot))
            mounts.push_back(value);
    }

    for (PlayerSpellMap::iterator itr = bot->GetSpellMap().begin(); itr != bot->GetSpellMap().end(); ++itr)
    {
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(itr->first, DIFFICULTY_NONE);
        if (itr->second.state != PLAYERSPELL_REMOVED && !itr->second.disabled && (!spellInfo || !spellInfo->IsPassive()))
            if (MountValue::IsMountSpell(itr->first))
            {
                MountValue value(itr->first);
                if (value.IsAllowedFor(bot))
                    mounts.push_back(value);
            }
    }

    return mounts;
}

uint32 MaxMountSpeedValue::Calculate()
{
    std::vector<MountValue> mounts = AI_VALUE(std::vector<MountValue>, "mount list");

    uint32 maxSpeed = 0;
    uint32 riderSpeed = MountValue::GetRiderMountSpeed(bot);

    for (auto& mount : mounts)
        maxSpeed = std::max(maxSpeed, mount.GetSpeedFor(bot, riderSpeed));

    return maxSpeed;
}

std::string MountListValue::Format()
{
    std::ostringstream out; out << "{";
    uint32 riderSpeed = MountValue::GetRiderMountSpeed(bot);
    for (auto& mount : this->Calculate())
    {
        std::string speed = std::to_string(mount.GetSpeedFor(bot, riderSpeed) + 1) + "%";
        out << (mount.IsItem() ? "(item)" : "(spell)") << chat->formatSpell(mount.GetSpellId()) << "(" << speed << "),";
    }
    out << "}";
    return out.str();
}

uint32 MountSkillTypeValue::Calculate()
{
    return SKILL_RIDING;
}

std::vector<int32> AvailableMountVendors::Calculate()
{
    // The shared "full mount list" and "item vendor list" contexts are not built here.
    return std::vector<int32>();
}

bool CanTrainMountValue::Calculate()
{
    uint32 const skill = AI_VALUE(uint32, "mount skilltype");
    if (bot->GetSkillValue(skill) >= bot->GetPureMaxSkillValue(skill))
        return false;

    if (AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::mount) < AI_VALUE2(uint32, "total money needed for", (uint32)NeedMoneyFor::mount))
        return false;

    return true;
}

bool CanBuyMountValue::Calculate()
{
    uint8 minRidingLevel = 40;
    if (bot->GetLevel() < minRidingLevel)
        return false;

    if (!AI_VALUE(bool, "can buy"))
        return false;

    if (AI_VALUE2(uint32, "money needed for", (uint32)NeedMoneyFor::mount) == 0)
        return false;

    if (AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::mount) < AI_VALUE2(uint32, "total money needed for", (uint32)NeedMoneyFor::mount))
        return false;

    return true;
}
