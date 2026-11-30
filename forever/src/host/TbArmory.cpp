#include "host/TbCoreGlue.h"
#include "host/TbArmory.h"
#include "host/TbAddonArmoryPure.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/gear/TbGearGen.h"
#include "host/player/TbPlayerCmd.h"
#include "host/TbAddonRoster.h"
#include "host/TbArmorySetPure.h"
#include "runtime/PlayerbotAIStorage.h"
#include "runtime/policy/armory/ArmoryPolicy.h"
#include "TbBotMgr.h"

#include "playerbot/AiFactory.h"
#include "playerbot/PlayerbotAI.h"

#include "CharacterCache.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "SharedDefines.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace armory
{
namespace
{

std::string Trim(std::string_view text)
{
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])))
        ++begin;
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
        --end;
    return std::string(text.substr(begin, end - begin));
}

// The weapon skill the core's own miss roll reads for one attack (Unit::
// GetClassicWeaponSkill): the worn weapon's skill, unarmed without one, and
// the level maximum for ranged with no ranged weapon.
double WeaponSkill(Player* bot, WeaponAttackType attackType)
{
    std::uint32_t skillId = SKILL_UNARMED;
    if (Item* weapon = bot->GetWeaponForAttack(attackType, true))
        skillId = weapon->GetTemplate()->GetSkill();
    else if (attackType != BASE_ATTACK)
        return double(bot->GetMaxSkillValueForLevel());
    std::int32_t const value = bot->GetSkillValue(skillId);
    return value ? double(value) : double(bot->GetMaxSkillValueForLevel());
}

std::uint32_t DefenseSkill(Player* bot)
{
    std::int32_t const value = bot->GetSkillValue(SKILL_DEFENSE);
    return value ? std::uint32_t(value) : std::uint32_t(bot->GetMaxSkillValueForLevel());
}

// The live numbers behind one online bot's row. Shared by the Armory tab's
// command and the row on every call; nothing is cached on the bot.
void FillLiveRow(Player* bot, RowWire& row)
{
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    SpecRole const spec = ResolveSpecRole(bot->GetClass(), AiFactory::GetKitSpecTab(bot, ai),
        PlayerbotAI::IsTank(bot));
    row.role = spec.role;
    row.spec = spec.spec;

    std::uint32_t const targetLevel = TargetLevel(bot->GetLevel());
    double weaponSkill = 0.0;
    if (spec.hitKind == HitKind::Melee)
        weaponSkill = WeaponSkill(bot, BASE_ATTACK);
    else if (spec.hitKind == HitKind::Ranged)
        weaponSkill = WeaponSkill(bot, RANGED_ATTACK);
    row.hitCap = HitCap(spec.hitKind, weaponSkill, bot->GetLevel(), targetLevel);
    if (std::string(spec.role) == "tank")
        row.defenseCap = DefenseCritCap(targetLevel);

    std::int32_t spellDamage[MAX_SPELL_SCHOOL] = {};
    std::int32_t spellPower = 0;
    for (int school = SPELL_SCHOOL_HOLY; school < MAX_SPELL_SCHOOL; ++school)
    {
        spellDamage[school] = bot->SpellBaseDamageBonusDone(SpellSchoolMask(1 << school));
        spellPower = school == SPELL_SCHOOL_HOLY ? spellDamage[school]
                                                 : std::min(spellPower, spellDamage[school]);
    }

    StatsView stats;
    stats.attackPower = std::int32_t(bot->GetTotalAttackPowerValue(BASE_ATTACK));
    stats.crit = bot->GetUnitCriticalChanceDone(BASE_ATTACK);
    stats.armor = std::int32_t(bot->GetArmor());
    stats.stamina = std::int32_t(bot->GetStat(STAT_STAMINA));
    stats.intellect = std::int32_t(bot->GetStat(STAT_INTELLECT));
    stats.spellPower = spellPower;
    stats.healingPower = bot->SpellBaseHealingBonusDone(SPELL_SCHOOL_MASK_HOLY);
    stats.spellCrit = float(bot->m_activePlayerData->SpellCritPercentage);
    stats.manaRegen = std::int32_t(bot->GetTotalAuraModifierByMiscValue(SPELL_AURA_MOD_POWER_REGEN, POWER_MANA));

    row.meleeHit = bot->m_modMeleeHitChance;
    row.rangedHit = bot->m_modRangedHitChance;
    row.spellHit = bot->m_modSpellHitChance;
    row.defense = DefenseSkill(bot);
    row.fireResist = bot->GetResistance(SPELL_SCHOOL_FIRE);
    row.natureResist = bot->GetResistance(SPELL_SCHOOL_NATURE);
    row.frostResist = bot->GetResistance(SPELL_SCHOOL_FROST);
    row.shadowResist = bot->GetResistance(SPELL_SCHOOL_SHADOW);
    row.arcaneResist = bot->GetResistance(SPELL_SCHOOL_ARCANE);
    row.stats = StatsLine(stats);
}

// One bot's equipment strip: every reported slot in slot order, with the
// permanent-enchant miss flag and the item quality (so the addon can colour an
// item the client has not cached yet).
std::uint32_t FillEquipment(Player* bot, std::uint32_t enchantSlotMask, std::vector<std::string>& entries)
{
    Item* mainHand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, kSlotMainHand);
    bool const offHandIntentional = mainHand && OffHandIsIntentional(mainHand->GetTemplate()->GetInventoryType());

    std::uint32_t ilvlSum = 0;
    std::uint32_t ilvlCount = 0;
    for (int slot = 0; slot <= kMaxEquipmentSlot; ++slot)
    {
        if (!SlotReported(slot))
            continue;
        Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
        std::uint32_t itemId = proto ? proto->GetId() : 0;
        std::uint32_t enchantId = item ? item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) : 0;
        std::uint8_t miss = kMissNone;

        if (slot == kSlotOffHand && offHandIntentional)
        {
            itemId = 0;
            enchantId = 0;
        }
        else
        {
            bool const expects = proto &&
                SlotWantsPermanentEnchant(slot, bot->GetClass(), enchantSlotMask) &&
                ItemTakesSlotEnchant(slot, proto->GetClass(), proto->GetInventoryType());
            miss = SlotMiss(proto != nullptr, expects, enchantId != 0);
            if (proto)
            {
                ilvlSum += proto->GetBaseItemLevel();
                ++ilvlCount;
            }
        }

        std::string entry = std::to_string(slot) + ":" + std::to_string(itemId) + ":" +
            std::to_string(enchantId) + ":" + std::to_string(std::uint32_t(miss)) + ":" +
            std::to_string(proto ? proto->GetQuality() : 0u);
        entries.push_back(std::move(entry));
    }
    return ilvlCount ? (ilvlSum + ilvlCount / 2) / ilvlCount : 0;
}

// One row's identity: the live body when the bot is in the world, the character cache otherwise (an offline claimed
// guild bot keeps its name, class and level), as TB's Armory does.
ArmoryEntry EntryOf(std::uint32_t guidLow, Group* group, Player* bot)
{
    ArmoryEntry entry;
    entry.guidLow = guidLow;
    ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(guidLow);
    entry.inGroup = group && group->IsMember(guid);
    if (bot && bot->IsInWorld())
    {
        entry.name = bot->GetName();
        entry.classId = bot->GetClass();
        entry.level = bot->GetLevel();
        entry.online = true;
    }
    else if (CharacterCacheEntry const* cached = sCharacterCache->GetCharacterCacheByGuid(guid))
    {
        entry.name = cached->Name;
        entry.classId = cached->Class;
        entry.level = cached->Level;
    }
    return entry;
}

// The claimed-roster snapshot (claimed guild bots and the caller's own alts), the rows an officer reads without
// logging the bots in.
std::vector<ArmoryEntry> ClaimedEntries(Player* requester, Group* group)
{
    std::vector<ArmoryEntry> entries;
    for (roster::ClaimedBotRef const& ref : roster::ClaimedRosterRows(requester))
    {
        ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(ref.guidLow);
        entries.push_back(EntryOf(ref.guidLow, group, ObjectAccessor::FindPlayer(guid)));
    }
    return entries;
}

// The bots `.bot who` lists and that are in the world now: the party bots and the other bots the caller may order.
std::vector<ArmoryEntry> LiveEntries(Player* requester, Group* group)
{
    std::vector<ArmoryEntry> entries;
    for (ObjectGuid const& guid : BotMgr::Instance().BotGuids())
    {
        Player* bot = ObjectAccessor::FindPlayer(guid);
        if (!bot || !bot->IsInWorld() || !player::VisibleToCaller(requester, bot))
            continue;
        entries.push_back(EntryOf(std::uint32_t(guid.GetCounter()), group, bot));
    }
    return entries;
}

} // namespace

bool HandleArmory(Player* player, std::string_view tail)
{
    if (!player)
        return false;

    Group* group = player->GetGroup();
    std::vector<ArmoryEntry> const set =
        BuildArmorySet(ClaimedEntries(player, group), LiveEntries(player, group));
    std::string const wanted = Trim(tail);
    std::vector<ArmoryEntry> const rows = SelectArmorySet(set, wanted);
    if (rows.empty() && !wanted.empty())
    {
        player::Refuse(player, "armory", "no-bot",
            "'" + wanted + "' is not in your armory (claimed guild bots and party bots only).");
        return true;
    }

    std::uint32_t const enchantSlotMask = gear::GearEnchantSlotMask();
    player::Say(player, BeginLine(rows.size()));
    for (ArmoryEntry const& entry : rows)
    {
        RowWire row;
        row.name = entry.name;
        row.classId = entry.classId;
        row.level = entry.level;
        row.online = RowHasLiveData(entry);
        row.inGroup = entry.inGroup;

        std::vector<std::string> entries;
        if (row.online)
        {
            // Resolve the body by guid rather than keeping a Player* in the row: a bot that is no longer in the world
            // keeps the name and level the set was built with, and its row degrades to the offline shape.
            Player* bot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(entry.guidLow));
            if (!bot || !bot->IsInWorld())
            {
                row.online = false;
            }
            else
            {
                FillLiveRow(bot, row);
                row.averageIlvl = FillEquipment(bot, enchantSlotMask, entries);
            }
        }

        player::Say(player, RowLine(row));
        if (row.online)
            for (std::string const& line : EquipmentLines(row.name, entries))
                player::Say(player, line);
    }
    player::Say(player, EndLine(rows.size()));
    player::Say(player, "TortoiseBots: armory: ok " + std::to_string(rows.size()) + " bot(s)");
    return true;
}

} // namespace armory
} // namespace TortoiseBots

#else   // no engine: the player entry never dispatches, so there is no armory

namespace TortoiseBots
{
namespace armory
{
bool HandleArmory(Player*, std::string_view) { return false; }
} // namespace armory
} // namespace TortoiseBots

#endif
