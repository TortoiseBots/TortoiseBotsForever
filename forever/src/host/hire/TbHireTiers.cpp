// Package P4 of the hire port (issue #298): the gear-tier sets and the contract unlocks, the core/engine half.
// The catalog (tiers, quests, credit creatures, bosses, fees) is pure: host/hire/TbHireTiersPure.h, tested by
// forever/tools/test_hire_tiers_pure.cpp. This file loads the sets, equips them, resolves the player's unlocks,
// renders the contracts gossip page and counts boss kills. TortoiseBots reference: host/HireRecruiterScript.cpp
// (contracts page), host/HireUnlockKillAdapter.cpp (kill credit), runtime/HireProvisionService.cpp (equip pass).
#include "host/TbCoreGlue.h"
#include "host/TbBackpackSlots.h"
#include "host/hire/TbHireTiers.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/hire/TbHireTiersPure.h"

#include "host/TbCharStore.h"
#include "host/TbSqlNames.h"
#include "host/TbWorldWrite.h"
#include "CellImpl.h"
#include "Creature.h"
#include "DBCEnums.h"
#include "DatabaseEnv.h"
#include "Bag.h"
#include "GameTime.h"
#include "GossipDef.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Item.h"
#include "ItemDefines.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "ScriptMgr.h"
#include "TbBotMgr.h"
#include "WorldSession.h"


#include "host/gear/TbGearVarietyPure.h"

#include "playerbot/AiFactory.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/RandomItemMgr.h"
#include "playerbot/policy/item/GearSetPolicy.h"
#include "runtime/ReplacedGear.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace hire
{
namespace
{

// Straight to the core logger: the compat shim above replaces the legacy `sLog` the TC_LOG_ macros expand, so they do
// not compile in a file that includes it.
template <typename... Args>
void LogAt(char const* logger, LogLevel level, fmt::format_string<Args...> message, Args&&... args)
{
    Log::instance()->OutMessage(logger, level, message, std::forward<Args>(args)...);
}

// ---- tier sets ----

std::mutex g_gearMutex;
std::vector<TierGearRow> g_gearRows;

char const* const kGearTable = "tortoise_bots_hire_gear";
char const* const kGearSelect = "SELECT `class`, `spec`, `race`, `tier`, `slot`, `item_id` FROM `tortoise_bots_hire_gear`";

std::set<std::string> GearColumns()
{
    return { "class", "spec", "race", "tier", "slot", "item_id" };
}

// A copy of the rows of one set: the equip pass destroys and creates items, so it never holds the cache lock.
std::vector<TierGearRow> SetRows(uint8 classId, char const* spec, uint8 tier)
{
    std::vector<TierGearRow> rows;
    if (!spec)
        return rows;
    std::lock_guard<std::mutex> lock(g_gearMutex);
    for (TierGearRow const& row : g_gearRows)
        if (row.classId == classId && row.tier == tier && std::strcmp(row.spec, spec) == 0)
            rows.push_back(row);
    return rows;
}

bool HasSet(uint8 classId, char const* spec, uint8 tier)
{
    if (!spec)
        return false;
    std::lock_guard<std::mutex> lock(g_gearMutex);
    return HasTierSet(g_gearRows.data(), g_gearRows.size(), classId, spec, tier);
}

// ---- contract kill store (characters DB, TB's table) ----

char const* const kKillTable = "tortoise_bots_hire_unlock_kills";
char const* const kKillCreate =
    "CREATE TABLE IF NOT EXISTS `tortoise_bots_hire_unlock_kills` ("
    "`guid` bigint unsigned NOT NULL,"
    "`boss_entry` int unsigned NOT NULL,"
    "`killed_at` int unsigned NOT NULL DEFAULT 0,"
    "PRIMARY KEY (`guid`, `boss_entry`)"
    ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

std::mutex g_killMutex;
std::map<uint32, std::set<uint32>> g_kills;
bool g_killCreateTried = false;

// ForeverCore aborts the world on a statement that names a missing table or column, so every write checks first.
bool KillTableReady()
{
    if (!g_killCreateTried)
    {
        g_killCreateTried = true;
        TbCharStore::Execute(kKillCreate);
    }
    std::set<std::string> const columns = { "guid", "boss_entry", "killed_at" };
    return TbCharStore::HasColumns(kKillTable, columns);
}

void LoadKills(uint32 guidLow)
{
    std::set<uint32> kills;
    if (KillTableReady())
    {
        QueryResult rows = TbCharStore::Query("SELECT `boss_entry` FROM `tortoise_bots_hire_unlock_kills` WHERE `guid` = " + std::to_string(guidLow));
        if (rows)
            do
            {
                kills.insert(rows->Fetch()[0].GetUInt32());
            } while (rows->NextRow());
    }
    std::lock_guard<std::mutex> lock(g_killMutex);
    g_kills[guidLow] = std::move(kills);
}

void DropKills(uint32 guidLow)
{
    std::lock_guard<std::mutex> lock(g_killMutex);
    g_kills.erase(guidLow);
}

// Records the encounter once per character, ever; false when it was already there.
bool AddKill(uint32 guidLow, uint32 encounter)
{
    {
        std::lock_guard<std::mutex> lock(g_killMutex);
        if (!g_kills[guidLow].insert(encounter).second)
            return false;
    }
    if (KillTableReady())
        TbCharStore::Execute("INSERT IGNORE INTO `tortoise_bots_hire_unlock_kills` (`guid`, `boss_entry`, `killed_at`) VALUES ("
            + std::to_string(guidLow) + ", " + std::to_string(encounter) + ", "
            + std::to_string(uint32(GameTime::GetGameTime())) + ")");
    return true;
}

void DeleteKills(uint32 guidLow)
{
    DropKills(guidLow);
    if (KillTableReady())
        TbCharStore::Execute("DELETE FROM `tortoise_bots_hire_unlock_kills` WHERE `guid` = " + std::to_string(guidLow));
}

std::vector<uint32> RecordedKills(uint32 guidLow)
{
    std::vector<uint32> out;
    std::lock_guard<std::mutex> lock(g_killMutex);
    auto const it = g_kills.find(guidLow);
    if (it != g_kills.end())
        out.assign(it->second.begin(), it->second.end());
    return out;
}

// ---- contract page helpers ----

uint32 GuidLow(Player* player)
{
    return uint32(player->GetGUID().GetCounter());
}

// The quest-log value of one counter: the objective whose credit entry matches, read through the quest slot.
uint8 CounterHave(Player* player, UnlockCounter const& counter)
{
    uint32 const questId = QuestForTier(counter.tier);
    Quest const* quest = questId ? sObjectMgr->GetQuestTemplate(questId) : nullptr;
    if (!quest)
        return 0;
    for (QuestObjective const& objective : quest->GetObjectives())
        if (objective.Type == QUEST_OBJECTIVE_MONSTER && objective.ObjectID == int32(counter.creditEntry))
        {
            int32 const have = player->GetQuestObjectiveData(questId, objective.ID);
            return have <= 0 ? 0 : uint8(std::min<int32>(have, 255));
        }
    return 0;
}

void AddGossipLine(Player* player, std::string const& text, uint32 sender, uint32 action)
{
    GossipMenu& menu = player->PlayerTalkClass->GetGossipMenu();
    menu.AddMenuItem(0, -1, GossipOptionNpc::None, text, 0, GossipOptionFlags::None, std::nullopt, 0, 0,
        false, 0, "", std::nullopt, std::nullopt, sender, action);
}

// The contracts page's "< Back" row (sender 512): action 0 is the recruiter's front page. The page's own rows carry
// this sender as their action and refresh the contracts page instead.
constexpr uint32 kContractsActionRoot = 0;

// Only this branch's quest list, so the contracts page and the world-buff page never show each other's quests.
void FilterContractQuests(Player* player, Creature* recruiter)
{
    player->PrepareQuestMenu(recruiter->GetGUID());
    QuestMenu& menu = player->PlayerTalkClass->GetQuestMenu();
    std::vector<std::pair<uint32, uint8>> kept;
    for (uint8 i = 0; i < menu.GetMenuItemCount(); ++i)
    {
        QuestMenuItem const& item = menu.GetItem(i);
        if (item.QuestId >= kQuestFirst && item.QuestId <= kQuestLast)
            kept.emplace_back(item.QuestId, item.QuestIcon);
    }
    menu.ClearMenu();
    for (auto const& keep : kept)
        menu.AddMenuItem(keep.first, keep.second);
}

void ShowContractsCounterMenu(Player* player, Creature* recruiter, uint32 creditEntry)
{
    for (UnlockCounter const& counter : kUnlockCounters)
    {
        if (counter.creditEntry != creditEntry)
            continue;
        uint32 const questId = QuestForTier(counter.tier);
        if (!questId || player->GetQuestStatus(questId) != QUEST_STATUS_INCOMPLETE)
        {
            ShowContractsMenu(player, recruiter);
            return;
        }
        player->PlayerTalkClass->ClearMenus();
        std::vector<uint32> const recorded = RecordedKills(GuidLow(player));
        uint8 const have = CounterHave(player, counter);
        AddGossipLine(player, std::string(counter.label) + ": " + std::to_string(uint32(have)) + "/"
            + std::to_string(uint32(counter.bossCount)), kSenderContractsFirst + 2, kSenderContractsFirst + 2);
        uint32 shown = 0;
        for (uint8 i = 0; i < counter.bossCount && shown < 28; ++i)
        {
            if (std::find(recorded.begin(), recorded.end(), counter.bosses[i].entry) != recorded.end())
                continue;
            AddGossipLine(player, counter.bosses[i].name, kSenderContractsFirst + 2, kSenderContractsFirst + 2);
            ++shown;
        }
        AddGossipLine(player, "< Back", kSenderContractsFirst + 2, kSenderContractsFirst + 2);
        FilterContractQuests(player, recruiter);
        player->PlayerTalkClass->SendGossipMenu(recruiter->GetEntry(), recruiter->GetGUID());
        return;
    }
    ShowContractsMenu(player, recruiter);
}

// Syncs first so kills since the page was last opened show at once, then lists the incomplete counters of every
// open contract. A roster that would overflow one line opens as a sub-page naming the missing bosses.
void ShowContractsMenuImpl(Player* player, Creature* recruiter)
{
    SyncContracts(player);
    player->PlayerTalkClass->ClearMenus();
    std::vector<uint32> const recorded = RecordedKills(GuidLow(player));
    uint32 shown = 0;
    for (UnlockCounter const& counter : kUnlockCounters)
    {
        uint32 const questId = QuestForTier(counter.tier);
        if (!questId || player->GetQuestStatus(questId) != QUEST_STATUS_INCOMPLETE)
            continue;
        uint8 const have = CounterHave(player, counter);
        if (have >= counter.bossCount)
            continue;
        std::string line;
        if (CounterLine(counter, have, recorded.data(), recorded.size(), line))
            AddGossipLine(player, line, kSenderContractsFirst + 2, kSenderContractsFirst + 2);
        else
            AddGossipLine(player, line, kSenderContractsFirst + 1, counter.creditEntry);
        if (++shown >= 28)
            break;
    }
    if (!shown)
        AddGossipLine(player, "No contract in progress. Take one from this recruiter's quests.",
            kSenderContractsFirst + 2, kSenderContractsFirst + 2);
    AddGossipLine(player, "< Back", kSenderContractsFirst + 2, kContractsActionRoot);
    FilterContractQuests(player, recruiter);
    player->PlayerTalkClass->SendGossipMenu(recruiter->GetEntry(), recruiter->GetGUID());
}

uint32 RewardedMaskAccountWide(Player* player)
{
    uint32 mask = 0;
    WorldSession* session = player->GetSession();
    if (!session)
        return mask;
    uint32 const accountId = session->GetAccountId();
    if (!accountId)
        return mask;
    if (!TbCharStore::HasColumns("character_queststatus_rewarded", { "guid", "quest" })
        || !TbCharStore::HasColumns("characters", { "guid", "account" }))
        return mask;
    QueryResult rows = TbCharStore::Query("SELECT r.`quest` FROM `character_queststatus_rewarded` r INNER JOIN `characters` c ON c.`guid` = r.`guid`"
    " WHERE c.`account` = " + std::to_string(accountId) + " AND r.`quest` BETWEEN "
    + std::to_string(kQuestFirst) + " AND " + std::to_string(kQuestLast));
    if (rows)
        do
        {
            uint8 const tier = TierForQuest(rows->Fetch()[0].GetUInt32());
            if (tier >= 1 && tier <= kTierMax)
                mask |= 1u << (tier - 1);
        } while (rows->NextRow());
    return mask;
}

// All four Horsemen are one boss. The last one to die leaves his brothers' corpses in the same room; anything still
// alive near the corpse means this is not the last, so no credit yet.
struct HorsemanFilter
{
    Creature const* killed;

    bool operator()(Unit* unit) const
    {
        if (!unit || unit->GetGUID() == killed->GetGUID())
            return false;
        uint32 const entry = unit->GetEntry();
        for (uint32 member : kFourHorsemen)
            if (member == entry)
                return true;
        return false;
    }
};

bool HorsemenStillStanding(Creature* killed)
{
    std::list<Creature*> found;
    HorsemanFilter filter{ killed };
    Trinity::CreatureListSearcher<HorsemanFilter> searcher(killed, found, filter);
    Cell::VisitGridObjects(killed, searcher, 200.0f);
    for (Creature* creature : found)
        if (creature && creature->IsAlive())
            return true;
    return false;
}

void CreditKill(Player* member, uint32 encounter, UnlockCounter const& counter)
{
    if (!member)
        return;
    uint32 const questId = QuestForTier(counter.tier);
    if (!questId || member->GetQuestStatus(questId) != QUEST_STATUS_INCOMPLETE
        || member->GetQuestRewardStatus(questId))
        return;
    if (!AddKill(GuidLow(member), encounter))
        return;
    // The core walks the open quests and bumps the objective whose creature entry matches.
    member->KilledMonsterCredit(counter.creditEntry);
}

class HireContractKillScript final : public PlayerScript
{
public:
    HireContractKillScript() : PlayerScript("tortoisebots_hire_contract_kills") { }

    void OnCreatureKill(Player* killer, Creature* killed) override
    {
        if (!killer || !killed || !sPlayerbotAIConfig.hireGearTiersEnabled)
            return;
        UnlockBoss const* boss = nullptr;
        UnlockCounter const* counter = CounterForKill(killed->GetEntry(), &boss);
        if (!counter || !boss)
            return;
        uint32 const encounter = EncounterKey(killed->GetEntry());
        if (IsGroupedEncounter(encounter) && HorsemenStillStanding(killed))
            return;

        // The core calls this hook once, for the player who landed the blow. A bot or a pet landing it would leave
        // the real party uncredited, so fan out to every real group member in reward distance (TB's rule).
        std::vector<CreditCandidate> roster;
        std::vector<std::pair<uint32, Player*>> byLow;
        byLow.emplace_back(GuidLow(killer), killer);
        if (Group* group = killer->GetGroup())
            for (Group::MemberSlot const& slot : group->GetMemberSlots())
            {
                if (slot.guid == killer->GetGUID())
                    continue;
                Player* member = ObjectAccessor::FindConnectedPlayer(slot.guid);
                if (!member || !member->IsInWorld())
                    continue;
                CreditCandidate candidate;
                candidate.guidLow = uint32(slot.guid.GetCounter());
                candidate.isBot = BotMgr::Instance().IsBot(slot.guid);
                candidate.inRewardDistance = member->IsAtGroupRewardDistance(killed);
                roster.push_back(candidate);
                byLow.emplace_back(candidate.guidLow, member);
            }
        std::vector<uint32> targets;
        CreditTargets(GuidLow(killer), roster.data(), roster.size(), targets);
        for (uint32 guidLow : targets)
        {
            Player* member = nullptr;
            for (auto const& pair : byLow)
                if (pair.first == guidLow)
                {
                    member = pair.second;
                    break;
                }
            if (!member || BotMgr::Instance().IsBot(member->GetGUID()))
                continue;
            CreditKill(member, encounter, *counter);
            uint32 const linkedEntry = LinkedCreditFor(killed->GetEntry());
            if (linkedEntry == 0 || linkedEntry == encounter)
                continue;
            UnlockBoss const* linkedBoss = nullptr;
            if (UnlockCounter const* linked = CounterForKill(linkedEntry, &linkedBoss))
                CreditKill(member, linkedEntry, *linked);
        }
    }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (!player || BotMgr::Instance().IsBot(player->GetGUID()))
            return;
        if (!sPlayerbotAIConfig.hireGearTiersEnabled)
        {
            DropKills(GuidLow(player));
            return;
        }
        LoadKills(GuidLow(player));
        SyncContracts(player);
    }

    void OnLogout(Player* player) override
    {
        if (player)
            DropKills(GuidLow(player));
    }

    void OnDelete(ObjectGuid guid, uint32 /*accountId*/) override
    {
        if (!guid || !guid.IsPlayer())
            return;
        DeleteKills(uint32(guid.GetCounter()));
    }
};

// `AiPlayerbot.HireGearAllQuestsAvailable` is the strict tier-unlock chain or every contract at once. The core reads
// PrevQuestId at load, so the write lands now and takes effect on the next restart, as TortoiseBots' own chain sync
// does. Nothing is written when the row already reads the wanted value.
void ApplyUnlockChain()
{
    bool const allAvailable = sPlayerbotAIConfig.hireGearAllQuestsAvailable;
    uint32 changed = 0;
    for (uint8 tier = 1; tier <= kTierMax; ++tier)
    {
        uint32 const questId = QuestForTier(tier);
        int32 const want = ChainPrevQuest(tier, allAvailable);
        std::string const select = "SELECT `PrevQuestID` FROM `quest_template_addon` WHERE `ID` = " +
            std::to_string(questId);
        QueryResult result = TbSqlNames::Query(select.c_str());
        if (!result)
            continue;
        if (result->Fetch()[0].GetInt32() == want)
            continue;
        std::string const update = "UPDATE `quest_template_addon` SET `PrevQuestID` = " + std::to_string(want) +
            " WHERE `ID` = " + std::to_string(questId);
        if (TbSqlNames::ExecuteIfSchema("quest_template_addon", { "ID", "PrevQuestID" }, update))
            ++changed;
    }
    if (changed)
        LogAt("tortoisebots", LOG_LEVEL_INFO,
            "TortoiseBots: hire unlock chain set to {} for {} contract quest(s); live after the next restart",
            allAvailable ? "all contracts available" : "the strict tier chain", changed);
}

class HireUnlockChainSync : public WorldScript
{
public:
    HireUnlockChainSync() : WorldScript("tortoisebots_hire_unlock_chain") { }

    void OnWorldInitialized() override { ApplyUnlockChain(); }
    void OnConfigLoad(bool reload) override
    {
        if (reload)
            ApplyUnlockChain();
    }
};

} // namespace

void LoadAtStartup()
{
    std::vector<TierGearRow> rows;
    if (TbSqlNames::SchemaHas(kGearTable, GearColumns()))
    {
        QueryResult result = TbSqlNames::Query(kGearSelect);
        if (result)
            do
            {
                Field* fields = result->Fetch();
                TierGearRow row;
                row.classId = fields[0].GetUInt8();
                std::string const spec = fields[1].GetString();
                size_t const length = std::min(spec.size(), sizeof(row.spec) - 1);
                std::memcpy(row.spec, spec.data(), length);
                row.spec[length] = '\0';
                row.race = fields[2].GetUInt8();
                row.tier = fields[3].GetUInt8();
                row.slot = fields[4].GetUInt8();
                row.itemId = fields[5].GetUInt32();
                if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(row.itemId))
                    row.itemLevel = proto->GetBaseItemLevel();
                rows.push_back(row);
            } while (result->NextRow());
    }
    size_t const count = rows.size();
    {
        std::lock_guard<std::mutex> lock(g_gearMutex);
        g_gearRows.swap(rows);
    }
    if (count == 0)
        LogAt("tortoisebots", LOG_LEVEL_INFO, "TortoiseBots: no hire gear sets loaded; every hire keeps its levelled kit");
    else
        LogAt("tortoisebots", LOG_LEVEL_INFO, "TortoiseBots: loaded {} hire gear rows", count);
}

void RegisterScripts()
{
    new HireContractKillScript();
    new HireUnlockChainSync();
}

float TierCostMultiplier(uint8 gearTier)
{
    if (gearTier > kTierMax)
        gearTier = kTierMax;
    return sPlayerbotAIConfig.hireGearTierCostMult[gearTier];
}

uint8 HighestUnlockedTier(Player* hirer)
{
    uint8 const start = uint8(std::min<uint32>(sPlayerbotAIConfig.hireGearStartTier, kTierMax));
    if (!hirer)
        return start;
    uint32 mask = 0;
    if (sPlayerbotAIConfig.hireGearUnlockAccountWide)
        mask = RewardedMaskAccountWide(hirer);
    else
        for (uint8 tier = 1; tier <= kTierMax; ++tier)
            if (hirer->GetQuestRewardStatus(QuestForTier(tier)))
                mask |= 1u << (tier - 1);
    return HighestTierFromMask(start, mask);
}

namespace
{
// Finger and trinket rows are two slots of one kind; every other slot stands alone.
bool SameGearSlotKind(uint8 a, uint8 b)
{
    if (a == b)
        return true;
    if ((a == EQUIPMENT_SLOT_FINGER1 || a == EQUIPMENT_SLOT_FINGER2) &&
        (b == EQUIPMENT_SLOT_FINGER1 || b == EQUIPMENT_SLOT_FINGER2))
        return true;
    if ((a == EQUIPMENT_SLOT_TRINKET1 || a == EQUIPMENT_SLOT_TRINKET2) &&
        (b == EQUIPMENT_SLOT_TRINKET1 || b == EQUIPMENT_SLOT_TRINKET2))
        return true;
    return false;
}

// The set's spec key: the menu row the hire asked for, else the one spec read (talents plus a forced tab) the levelled
// kit and item scoring use, else the role's first menu row. Nullptr when this class has no set at this tier.
char const* ResolveSetKey(Player* bot, uint8 tier, int specIndex)
{
    uint8 const classId = bot->GetClass();
    char const* key = specIndex >= 0 ? HireGearSpecKey(classId, specIndex) : nullptr;
    if (key && HasSet(classId, key, tier))
        return key;
    uint8 const role = uint8(AiFactory::GetPlayerRoles(bot));
    char const* tabKey = TierSpecKeyForTab(classId, AiFactory::GetKitSpecTab(bot), role);
    if (tabKey && HasSet(classId, tabKey, tier))
        return tabKey;
    char const* roleKey = HireGearRoleFallbackKey(classId, role);
    if (roleKey && HasSet(classId, roleKey, tier))
        return roleKey;
    return nullptr;
}

Item* FindBagCopy(Player* bot, uint32 itemId)
{
    if (!bot || !itemId)
        return nullptr;
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            if (item->GetEntry() == itemId)
                return item;
    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Bag* container = static_cast<Bag*>(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bagSlot));
        if (!container)
            continue;
        for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
            if (Item* item = container->GetItemByPos(static_cast<uint8>(slot)))
                if (item->GetEntry() == itemId)
                    return item;
    }
    return nullptr;
}

// The copy of `itemId` worn in the paired ring/trinket slot, or nullptr. That copy is exactly what makes a max_count 1
// row refused for its own slot; the kit moves it instead of leaving the old spec's piece there.
Item* FindWornCopyInPair(Player* bot, uint32 itemId, uint8 slot, uint8& wornSlot)
{
    wornSlot = kTierNoSlot;
    if (!bot || !itemId)
        return nullptr;
    uint32 wornIds[kTierEquipSlotCount] = {};
    for (uint8 other = 0; other < kTierEquipSlotCount; ++other)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, other))
            wornIds[other] = item->GetEntry();
    wornSlot = TierWornCopySlot(wornIds, slot, itemId);
    if (wornSlot >= kTierEquipSlotCount)
        return nullptr;
    return bot->GetItemByPos(INVENTORY_SLOT_BAG_0, wornSlot);
}
} // namespace

uint32 TierKitPoolFillMask(Player* bot, uint8 tier, int specIndex, uint32 ilvlCap)
{
    if (!bot || !RecordedTierUsable(bot->GetLevel(), tier))
        return gear::kGearAllSlots;
    char const* key = ResolveSetKey(bot, tier, specIndex);
    if (!key)
        return gear::kGearAllSlots;
    std::vector<TierGearRow> const set = SetRows(bot->GetClass(), key, tier);
    return TierPoolFillSlotMask(set.data(), set.size(), bot->GetClass(), key, bot->GetRace(), tier, ilvlCap);
}

bool EquipTierSet(Player* bot, uint8 tier, int specIndex, gear::VarietyContext const& variety,
    uint32* outOwnedSlots, bool recordedTier, uint32 ilvlCap)
{
    if (outOwnedSlots)
        *outOwnedSlots = 0;
    bool const eligible = recordedTier
        ? RecordedTierUsable(bot ? bot->GetLevel() : 0, tier)
        : TierSetEligible(bot ? bot->GetLevel() : 0, sPlayerbotAIConfig.hireGearTiersEnabled, tier);
    if (!bot || !eligible)
        return false;
    uint32 ownedSlots = 0;
    auto own = [&ownedSlots](uint8 slot) { ownedSlots |= uint32(1) << slot; };
    uint8 const classId = bot->GetClass();

    char const* key = ResolveSetKey(bot, tier, specIndex);
    if (!key)
        return false;

    std::vector<TierGearRow> const set = SetRows(classId, key, tier);

    // Varied tier sets (issue #26): alternatives are the other rows of the same tier on a slot of the same kind, for
    // this race or no race, scored like the levelled kit. A set piece keeps its set bonus; another set's piece never
    // comes in.
    std::vector<TierGearRow> allRows;
    if (variety.on)
    {
        std::lock_guard<std::mutex> lock(g_gearMutex);
        allRows = g_gearRows;
    }
    uint32 specId = variety.on ? sRandomItemMgr.GetPlayerSpecId(bot) : 0;
    if (variety.on && !specId)
        specId = sRandomItemMgr.GetFallbackSpecId(classId);
    std::string const canonicalSpec = ai::CanonicalSpecName(classId, key);
    bool mainHandIsTwoHandedNow = false;
    if (Item* mainHand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
        if (ItemTemplate const* tpl = mainHand->GetTemplate())
            mainHandIsTwoHandedNow = tpl->GetInventoryType() == INVTYPE_2HWEAPON;
    gear::VarietyBudget tierBudget;
    std::vector<uint32> placed;

    for (TierGearRow const& row : set)
    {
        uint8 const slot = row.slot;
        if (slot >= EQUIPMENT_SLOT_END)
            continue;
        Item* oldItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (row.itemId == 0)
        {
            // A row with item 0 clears the slot (a two-handed set's off hand).
            if (oldItem)
                TortoiseBots::ReleaseReplacedItem(bot, oldItem);
            own(slot);
            continue;
        }
        // Shirts and tabards are cosmetic: re-rolling one the bot already wears only files the old copy in the bags, and
        // repeating the same gear pass must leave it alone. An empty cosmetic slot is still filled.
        if ((slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD) && oldItem)
        {
            placed.push_back(row.itemId);
            own(slot);
            continue;
        }
        // An above-cap row is not the kit's: the pool pass under the cap owns the slot, and this pass leaves it alone.
        if (ilvlCap && row.itemLevel > ilvlCap)
            continue;
        uint32 const wornEntry = oldItem ? oldItem->GetEntry() : 0;
        bool const regear = variety.on && variety.regear;
        // A normal pass keeps a tier piece it already wears. A regear looks at the slot's other candidates first: the
        // draw below decides, so the worn table item is not skipped before the candidates exist.
        if (!variety.on && wornEntry == row.itemId)
        {
            if (oldItem)
                gear::ApplyBotGearEnchant(bot, oldItem, slot);
            placed.push_back(row.itemId);
            own(slot);
            continue;
        }
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(row.itemId);
        if (!proto)
            continue;

        uint32 equipId = row.itemId;
        gear::VarietyItem tierBase{};
        gear::VarietyItem tierPick{};
        bool havePick = false;
        bool tableTaken = false;
        std::vector<gear::VarietyItem> items;
        if (variety.on)
        {
            std::vector<ai::GearItemCandidate> alternatives;
            for (TierGearRow const& alt : allRows)
            {
                if (alt.tier != row.tier || alt.itemId == 0 || alt.itemId == row.itemId)
                    continue;
                if (!SameGearSlotKind(alt.slot, slot))
                    continue;
                if (alt.race != 0 && alt.race != bot->GetRace())
                    continue;
                if (std::find(placed.begin(), placed.end(), alt.itemId) != placed.end())
                    continue;
                ai::GearItemCandidate const* cand = gear::FindCandidate(alt.itemId);
                if (!cand)
                    continue;
                if (!ai::CandidateFitsSlotPolicy(*cand, classId, canonicalSpec, 60, slot, 4, bot->CanDualWield(),
                        mainHandIsTwoHandedNow))
                    continue;
                if (cand->unique && bot->HasItemCount(alt.itemId, 1, true))
                    continue;
                alternatives.push_back(*cand);
            }
            for (ai::GearItemCandidate& cand : alternatives)
                if (ItemTemplate const* altProto = sObjectMgr->GetItemTemplate(cand.itemId))
                {
                    ItemSpecType itSpec;
                    cand.score = sRandomItemMgr.CalculateStatWeight(classId, static_cast<uint8>(specId), altProto, itSpec);
                }
                else
                    cand.score = 0;
            ai::SortCandidatesForSlot(alternatives);

            std::vector<uint32> altIds;
            altIds.reserve(alternatives.size());
            for (ai::GearItemCandidate const& cand : alternatives)
                altIds.push_back(cand.itemId);
            // Rings and trinkets share one slot kind: an item the other slot already placed is not a candidate here,
            // and when the other slot took this row's table item the slot starts from the best free alternative.
            std::vector<uint32> const ids = gear::TierSlotItems(row.itemId, placed, altIds);
            if (ids.empty())
                continue;

            ItemSpecType tableSpec;
            ItemTemplate const* tableProto = sObjectMgr->GetItemTemplate(row.itemId);
            tierBase = { row.itemId,
                (tableProto ? sRandomItemMgr.CalculateStatWeight(classId, static_cast<uint8>(specId), tableProto, tableSpec) : 0u),
                static_cast<uint16>(proto->GetBaseItemLevel()), static_cast<uint8>(proto->GetQuality()),
                proto->GetItemSet() != 0 };
            items.reserve(ids.size());
            for (uint32 id : ids)
            {
                if (id == row.itemId)
                {
                    items.push_back(tierBase);
                    continue;
                }
                auto const alt = std::find_if(alternatives.begin(), alternatives.end(),
                    [id](ai::GearItemCandidate const& cand) { return cand.itemId == id; });
                if (alt == alternatives.end())
                    continue;
                ItemTemplate const* altTemplate = sObjectMgr->GetItemTemplate(id);
                items.push_back({ id, alt->score, alt->itemLevel, alt->quality,
                    altTemplate && altTemplate->GetItemSet() != 0 });
            }
            if (items.empty())
                continue;

            tableTaken = items.front().itemId != row.itemId;

            std::vector<size_t> const tierSet = gear::VarietyCandidateSet(items, gear::kTierVarietyIlvlBand,
                gear::kTierVarietyScorePercent, true);
            gear::TierSlotChoice const choice = gear::TierSlotPick(items, tierSet, bot->GetGUID().GetCounter(), slot,
                variety.salt, tierBudget, wornEntry, regear);
            gear::VarietyItem const& held = items[choice.index];
            if (choice.keepWorn)
            {
                // The slot keeps what it wears. A kept alternative still belongs to the pass: the other ring or trinket
                // slot may not take it, and the guard measures it against the table item like any other pick.
                if (oldItem)
                    gear::ApplyBotGearEnchant(bot, oldItem, slot);
                placed.push_back(held.itemId);
                if (held.itemId != row.itemId)
                    gear::VarietyCommit(tierBudget, tierBase, held);
                own(slot);
                continue;
            }
            equipId = held.itemId;
            tierPick = held;
            havePick = equipId != row.itemId;
        }

        ItemTemplate const* chosenProto = sObjectMgr->GetItemTemplate(equipId);
        if (!chosenProto && !tableTaken)
        {
            equipId = row.itemId;
            chosenProto = proto;
            havePick = false;
        }
        if (!chosenProto)
            continue;

        // One slot-rule set for every gear path: a row the kit's spec would never wear in that slot (a shield in the
        // main hand, a second one-hander for a shield tank) is skipped, never equipped over the levelled kit. The kit
        // key decides the spec, not the live talents: a forced tank role can wear the tank kit on a DPS build.
        if (slot == EQUIPMENT_SLOT_MAINHAND || slot == EQUIPMENT_SLOT_OFFHAND || slot == EQUIPMENT_SLOT_RANGED)
            if (ai::GearItemCandidate const* cand = gear::FindCandidate(equipId))
                if (!ai::CandidateFitsSlotPolicy(*cand, classId, canonicalSpec, 60, slot, 4, bot->CanDualWield(),
                        mainHandIsTwoHandedNow))
                    continue;

        // The contract item keeps the old clear-the-off-hand behaviour; a varied alternative does not, so a refused
        // alternative cannot cost the bot its off hand.
        auto equipOne = [&](uint32 id, ItemTemplate const* idProto, bool mayClearOffhand) -> bool
        {
            uint8 wornSlot = kTierNoSlot;
            Item* owned = FindBagCopy(bot, id);
            // SwapItem refuses a dead player: a dead bot keeps the create-a-copy path.
            if (owned && !bot->IsAlive())
                owned = nullptr;
            Item* wornElsewhere = owned ? nullptr : FindWornCopyInPair(bot, id, slot, wornSlot);
            if (wornElsewhere && !bot->IsAlive())
                wornElsewhere = nullptr;

            uint16 dest = 0;
            if (wornElsewhere)
            {
                // The row's copy is worn in its paired slot (ring/trinket): a second copy is refused while that one is
                // counted, so move it here and let the pair's own row replace the piece that lands there.
                if (bot->CanEquipItem(slot, dest, wornElsewhere, true) != EQUIP_ERR_OK || (dest & 0xFF) != slot)
                    return false;
                bot->SwapItem(uint16((INVENTORY_SLOT_BAG_0 << 8) | wornSlot),
                    uint16((INVENTORY_SLOT_BAG_0 << 8) | slot));
                Item* nowWorn = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
                if (!nowWorn || nowWorn->GetEntry() != id)
                    return false;
            }
            else
            {
                bool const twoHanderInMainHand = mayClearOffhand && slot == EQUIPMENT_SLOT_MAINHAND &&
                    idProto->GetInventoryType() == INVTYPE_2HWEAPON;
                // Check the new piece first: the core reserves bag space for the worn off hand a main-hand two-hander
                // displaces, so a refusal must not have spent anything. That one failure is the displaced off hand
                // itself: the piece is kept (bags, then mailbox) and the check retried.
                InventoryResult res = owned
                    ? bot->CanEquipItem(slot, dest, owned, true)
                    : bot->CanEquipNewItem(slot, dest, id, oldItem != nullptr);
                if (res == EQUIP_ERR_CANT_SWAP && twoHanderInMainHand)
                {
                    if (Item* offhand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                        TortoiseBots::ReleaseReplacedItem(bot, offhand);
                    res = owned
                        ? bot->CanEquipItem(slot, dest, owned, true)
                        : bot->CanEquipNewItem(slot, dest, id, oldItem != nullptr);
                }
                if (res != EQUIP_ERR_OK || (owned && (dest & 0xFF) != slot))
                    return false;
                // The contract item takes the off hand with it; a varied alternative never does, so a refused
                // alternative cannot cost the bot its shield.
                if (twoHanderInMainHand)
                    if (Item* offhand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                        TortoiseBots::ReleaseReplacedItem(bot, offhand);
                if (oldItem)
                {
                    TortoiseBots::ReleaseReplacedItem(bot, oldItem);
                    oldItem = nullptr;
                }
                if (owned)
                {
                    // Re-equip the copy the bot already owns instead of making a second one: the duplicate would
                    // otherwise stay in the bags, and a max_count 1 row would be skipped while its copy sits there.
                    bot->SwapItem(owned->GetPos(), uint16((INVENTORY_SLOT_BAG_0 << 8) | slot));
                    Item* nowWorn = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
                    if (!nowWorn || nowWorn->GetEntry() != id)
                        return false;
                }
                else
                    bot->EquipNewItem(dest, id, ItemContext::NONE, true);
            }
            if (slot == EQUIPMENT_SLOT_MAINHAND)
                mainHandIsTwoHandedNow = idProto->GetInventoryType() == INVTYPE_2HWEAPON;
            return true;
        };

        bool equipped = equipOne(equipId, chosenProto, !havePick);
        if (!equipped && tableTaken)
        {
            // No contract fallback here (its item is on the other slot): try the free alternatives in order rather than
            // leave the slot on the levelled piece.
            for (gear::VarietyItem const& item : items)
            {
                if (item.itemId == equipId)
                    continue;
                ItemTemplate const* itemProto = sObjectMgr->GetItemTemplate(item.itemId);
                if (!itemProto || !equipOne(item.itemId, itemProto, false))
                    continue;
                equipId = item.itemId;
                tierPick = item;
                havePick = true;
                equipped = true;
                break;
            }
        }
        else if (!equipped && equipId != row.itemId)
        {
            // A core refusal falls back to the table item, which is what the contract promises.
            equipId = row.itemId;
            havePick = false;
            equipped = equipOne(equipId, proto, true);
        }
        if (!equipped)
            continue;
        if (Item* worn = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            gear::ApplyBotGearEnchant(bot, worn, slot);
        placed.push_back(equipId);
        own(slot);
        if (havePick)
            gear::VarietyCommit(tierBudget, tierBase, tierPick);
    }
    if (outOwnedSlots)
        *outOwnedSlots = ownedSlots;
    return true;
}

std::string TierName(uint8 tier)
{
    char const* name = TierDisplayName(tier);
    return name ? std::string(name) : std::string();
}

bool ContractsVisible(Player* player, Creature* recruiter)
{
    if (!player || !recruiter)
        return false;
    return ContractsVisibleFor(sPlayerbotAIConfig.hireGearTiersEnabled, IsCapitalRecruiter(recruiter->GetEntry()),
        BotMgr::Instance().IsBot(player->GetGUID()), player->GetLevel());
}

void ShowContractsMenu(Player* player, Creature* recruiter)
{
    if (!player || !recruiter)
        return;
    ShowContractsMenuImpl(player, recruiter);
}

bool OnContractsSelect(Player* player, Creature* recruiter, uint32 sender, uint32 action)
{
    if (!player || !recruiter || !ContractsVisible(player, recruiter))
        return false;
    if (sender == kSenderContractsFirst)
    {
        ShowContractsMenu(player, recruiter);
        return true;
    }
    if (sender == kSenderContractsFirst + 1)
    {
        ShowContractsCounterMenu(player, recruiter, action);
        return true;
    }
    if (sender == kSenderContractsFirst + 2)
    {
        if (action == kContractsActionRoot)
            recruiter->AI()->OnGossipHello(player);
        else
            ShowContractsMenu(player, recruiter);
        return true;
    }
    return false;
}

void SyncContracts(Player* player)
{
    if (!player || !sPlayerbotAIConfig.hireGearTiersEnabled)
        return;
    if (BotMgr::Instance().IsBot(player->GetGUID()))
        return;
    std::vector<uint32> const recorded = RecordedKills(GuidLow(player));
    if (recorded.empty())
        return;
    for (UnlockCounter const& counter : kUnlockCounters)
    {
        uint32 const questId = QuestForTier(counter.tier);
        if (!questId || player->GetQuestStatus(questId) != QUEST_STATUS_INCOMPLETE)
            continue;
        uint8 const current = CounterHave(player, counter);
        uint8 const target = CounterTarget(counter, recorded.data(), recorded.size(), current);
        for (uint8 i = current; i < target; ++i)
            player->KilledMonsterCredit(counter.creditEntry);
    }
}

} // namespace hire
} // namespace TortoiseBots

#else

namespace TortoiseBots
{
namespace hire
{

void LoadAtStartup() { }
void RegisterScripts() { }
float TierCostMultiplier(uint8) { return 1.0f; }
uint8 HighestUnlockedTier(Player*) { return 0; }
bool EquipTierSet(Player*, uint8, int, gear::VarietyContext const&, uint32*, bool, uint32) { return false; }
uint32 TierKitPoolFillMask(Player*, uint8, int, uint32) { return gear::kGearAllSlots; }
std::string TierName(uint8) { return std::string(); }
bool ContractsVisible(Player*, Creature*) { return false; }
void ShowContractsMenu(Player*, Creature*) { }
bool OnContractsSelect(Player*, Creature*, uint32, uint32) { return false; }
void SyncContracts(Player*) { }

} // namespace hire
} // namespace TortoiseBots

#endif
