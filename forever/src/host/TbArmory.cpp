#include "host/TbCoreGlue.h"
#include "host/TbArmory.h"
#include "host/TbAddonArmoryPure.h"
#include "host/TbArmoryPure.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbHostAltBots.h"
#include "host/gear/TbGearGen.h"
#include "host/player/TbPlayerCmd.h"
#include "runtime/ClaimLifecycle.h"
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

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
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

std::string Lower(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (char c : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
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

// One candidate's identity: the live player while it is in the world, else
// the core's character cache. The cache is what lets a claimed bot that is
// not logged in keep its row (name, class and level) in the snapshot.
ArmoryCandidate CandidateFor(ObjectGuid const& guid, Player* requester)
{
    ArmoryCandidate candidate;
    candidate.guidLow = std::uint32_t(guid.GetCounter());
    Group* group = requester->GetGroup();
    candidate.inGroup = group && group->IsMember(guid);

    Player* bot = ObjectAccessor::FindPlayer(guid);
    if (bot && bot->IsInWorld())
    {
        candidate.name = bot->GetName();
        candidate.classId = bot->GetClass();
        candidate.level = bot->GetLevel();
        candidate.online = true;
        return candidate;
    }
    if (CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(guid))
    {
        candidate.name = entry->Name;
        candidate.classId = entry->Class;
        candidate.level = entry->Level;
    }
    return candidate;
}

// The claimed-roster snapshot: the guild bots the caller controls, then the
// caller's own autonomous alts in the caller's guild (the Guild tab's rows).
std::vector<ArmoryCandidate> ClaimedCandidates(Player* requester)
{
    std::vector<ArmoryCandidate> claimed;
    for (std::uint32_t guidLow : ClaimLifecycle::Instance().GetControlledBots(requester))
        claimed.push_back(CandidateFor(ObjectGuid::Create<HighGuid::Player>(guidLow), requester));

    if (!requester->GetGuildId())
        return claimed;
    std::uint32_t const callerBnet = requester->GetSession() ? requester->GetSession()->GetBattlenetAccountId() : 0;
    if (!callerBnet)
        return claimed;
    for (ObjectGuid const& guid : BotMgr::Instance().BotGuids())
    {
        std::uint32_t const guidLow = std::uint32_t(guid.GetCounter());
        if (!tbhost::altbots::IsAutonomous(guid) || tbhost::altbots::OwnerBnetOf(guidLow) != callerBnet)
            continue;
        Player* alt = ObjectAccessor::FindPlayer(guid);
        if (!alt || alt->GetGuildId() != requester->GetGuildId())
            continue;
        claimed.push_back(CandidateFor(guid, requester));
    }
    return claimed;
}

// The party bots the caller may order, in group order.
std::vector<ArmoryCandidate> PartyCandidates(Player* requester)
{
    std::vector<ArmoryCandidate> party;
    Group* group = requester->GetGroup();
    if (!group)
        return party;
    for (GroupReference const& reference : group->GetMembers())
    {
        Player* member = reference.GetSource();
        if (!member || member == requester || !member->IsInWorld())
            continue;
        if (!BotMgr::Instance().IsBot(member->GetGUID()) || !player::VisibleToCaller(requester, member))
            continue;
        party.push_back(CandidateFor(member->GetGUID(), requester));
    }
    return party;
}

} // namespace

bool HandleArmory(Player* player, std::string_view tail)
{
    if (!player)
        return false;

    std::vector<ArmoryCandidate> const bots = ArmorySet(ClaimedCandidates(player), PartyCandidates(player));
    std::string const wanted = Trim(tail);
    std::vector<ArmoryCandidate> rows = bots;
    if (!wanted.empty())
    {
        std::string const lowerWanted = Lower(wanted);
        std::vector<ArmoryCandidate> match;
        for (ArmoryCandidate const& bot : bots)
            if (Lower(bot.name) == lowerWanted)
            {
                match.push_back(bot);
                break;
            }
        if (match.empty())
        {
            player::Refuse(player, "armory", "no-bot",
                "'" + wanted + "' is not in your armory (the bots you can order).");
            return true;
        }
        rows = std::move(match);
    }

    std::uint32_t const enchantSlotMask = gear::GearEnchantSlotMask();
    player::Say(player, BeginLine(rows.size()));
    for (ArmoryCandidate const& candidate : rows)
    {
        RowWire live;
        std::vector<std::string> entries;
        if (candidate.online)
        {
            Player* bot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(candidate.guidLow));
            if (bot && bot->IsInWorld())
            {
                FillLiveRow(bot, live);
                live.averageIlvl = FillEquipment(bot, enchantSlotMask, entries);
            }
        }

        ArmoryRowPlan const plan = PlanRow(candidate, live, entries);
        player::Say(player, RowLine(plan.row));
        // Only a live player has gear to read: an offline row carries no strip.
        if (plan.row.online)
            for (std::string const& line : EquipmentLines(plan.row.name, plan.equipment))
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
