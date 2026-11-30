#include "host/TbCoreGlue.h"
#include "host/TbHostTravelPurposes.h"
#include "host/TbHostAltBots.h"
#include "host/TbHostAuction.h"
#include "host/TbHostCapitalErrands.h"
#include "host/TbMountShop.h"
#include "host/TbHostTown.h"
#include "host/TbTownHelpers.h"
#include "host/travel/TbClassTrainerSearch.h"
#include "host/travel/TbTrainerTripPlan.h"

#include "runtime/HireLifecycle.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/RandomBotFacade.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/policy/ah/AhBuyerPolicy.h"
#include "playerbot/policy/rpg/LocalPickPolicy.h"
#include "playerbot/policy/travel/MountShopPolicy.h"
#include "playerbot/policy/travel/TravelErrandPolicy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/actions/ChooseTravelTargetAction.h"
#include "playerbot/strategy/values/TravelValues.h"
#include "playerbot/strategy/values/MaintenanceValues.h"
#include "playerbot/strategy/values/TrainerValues.h"
#include "playerbot/policy/town/TownErrandPolicy.h"

#include "CreatureData.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "DB2Stores.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Trainer.h"

#include <algorithm>
#include <array>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>

namespace tbhost
{
namespace travel
{

namespace
{

constexpr uint32_t kTrainerPurpose = 1u << 7;
static_assert(kTrainerPurpose == uint32_t(ai::TravelDestinationPurpose::Trainer), "TravelValues.h: Trainer purpose bit");

// Every creature entry with the trainer npc flag and a class trainer (Trainer::Type::None, the type IsTrainerOf reads with
// the class mask) of its own, read once from ObjectMgr: entry -> trainer id.
std::map<uint32_t, uint32_t> const& ClassTrainerEntries()
{
    static std::map<uint32_t, uint32_t> const entries = []()
    {
        std::map<uint32_t, uint32_t> out;
        for (auto const& [entry, info] : ObjectMgr::instance()->GetCreatureTemplates())
        {
            if (!(info.npcflag & UNIT_NPC_FLAG_TRAINER))
                continue;
            uint32_t const trainerId = ObjectMgr::instance()->GetCreatureDefaultTrainer(entry);
            Trainer::Trainer const* trainer = trainerId ? ObjectMgr::instance()->GetTrainer(trainerId) : nullptr;
            if (trainer && trainer->GetType() == Trainer::Type::None)
                out.emplace(entry, trainerId);
        }
        return out;
    }();
    return entries;
}

// The spells of each class's own skill lines (SkillLine category SKILL_CATEGORY_CLASS, the class in its race/class info,
// the SkillLineAbility row's class mask), read once from the DB2 stores: index = class id. The same lines `.tb train`'s
// class pass and the spell chains read (host/TbSpellChains.cpp). Riding, professions and weapon skills are other
// categories, so their trainer rows never count.
std::set<uint32_t> const& ClassLineSpells(uint8_t classId)
{
    static std::vector<std::set<uint32_t>> const byClass = []()
    {
        std::vector<std::set<uint32_t>> out(MAX_CLASSES);
        for (SkillLineEntry const* line : sSkillLineStore)
        {
            if (!line || line->CategoryID != SKILL_CATEGORY_CLASS)
                continue;
            uint32_t lineClasses = 0;
            for (SkillRaceClassInfoEntry const* info : sDB2Manager.GetSkillRaceClassInfo(line->ID))
                lineClasses |= uint32_t(info->ClassMask);
            std::vector<SkillLineAbilityEntry const*> const* abilities = sDB2Manager.GetSkillLineAbilitiesBySkill(line->ID);
            if (!abilities)
                continue;
            for (uint32_t classId = 1; classId < MAX_CLASSES; ++classId)
            {
                uint32_t const classBit = 1u << (classId - 1);
                if (!(lineClasses & classBit))
                    continue;
                for (SkillLineAbilityEntry const* row : *abilities)
                    if (row->Spell > 0 && (!row->ClassMask || (uint32_t(row->ClassMask) & classBit)))
                        out[classId].insert(uint32_t(row->Spell));
            }
        }
        return out;
    }();
    static std::set<uint32_t> const none;
    return classId < byClass.size() ? byClass[classId] : none;
}

// The spell a trainer row gives: the row's spell itself, or for a learn-spell row the spell its effect teaches.
uint32_t TaughtSpell(uint32_t rowSpellId)
{
    if (SpellInfo const* si = sSpellMgr->GetSpellInfo(rowSpellId, DIFFICULTY_NONE))
        for (SpellEffectInfo const& effect : si->GetEffects())
            if (effect.Effect == SPELL_EFFECT_LEARN_SPELL && effect.TriggerSpell)
                return effect.TriggerSpell;
    return rowSpellId;
}

// One trainer row that teaches a spell of the class's own skill lines, with what the per-bot check needs. Static data.
struct ClassRow
{
    uint32_t entry = 0;
    uint32_t spellId = 0;
    uint32_t taught = 0;
    uint32_t cost = 0;
    uint8_t reqLevel = 0;
    uint32_t reqSkillLine = 0;
    uint32_t reqSkillRank = 0;
    std::array<uint32_t, 3> reqAbility = {};
};

struct ClassTable
{
    std::vector<ClassRow> rows;          // own-class-line rows of every trainer (npc flag + Trainer::Type::None, class mask)
    std::vector<uint32_t> requiredSkills; // the distinct ReqSkillLine values of those rows (the cache key reads them)
};

// Built once, for every class: the walk over every trainer and row, the class-line test and the learn-spell lookup are
// paid here and never again per bot (review of 1da79fe7b: the per-tick scan of every trainer row, riding and profession
// trainers included, with a spell lookup per row).
ClassTable const& ClassRows(uint8_t classId)
{
    static std::vector<ClassTable> const byClass = []()
    {
        std::vector<ClassTable> out(MAX_CLASSES);
        for (uint32_t classId = 1; classId < MAX_CLASSES; ++classId)
        {
            std::set<uint32_t> const& classSpells = ClassLineSpells(uint8_t(classId));
            if (classSpells.empty())
                continue;
            uint32_t const classBit = 1u << (classId - 1);
            std::set<uint32_t> skills;
            for (auto const& [entry, trainerId] : ClassTrainerEntries())
            {
                Trainer::Trainer const* trainer = ObjectMgr::instance()->GetTrainer(trainerId);
                if (!trainer || !(trainer->GetClassMask() & classBit))
                    continue;
                for (Trainer::Spell const& spell : trainer->GetSpells())
                {
                    uint32_t const taught = TaughtSpell(spell.SpellId);
                    if (!classSpells.count(spell.SpellId) && !classSpells.count(taught))
                        continue;   // riding, profession and weapon rows: not this class's lines
                    ClassRow row;
                    row.entry = entry;
                    row.spellId = spell.SpellId;
                    row.taught = taught;
                    row.cost = spell.MoneyCost;
                    row.reqLevel = spell.ReqLevel;
                    row.reqSkillLine = spell.ReqSkillLine;
                    row.reqSkillRank = spell.ReqSkillRank;
                    for (std::size_t i = 0; i < row.reqAbility.size() && i < spell.ReqAbility.size(); ++i)
                        row.reqAbility[i] = spell.ReqAbility[i];
                    if (row.reqSkillLine)
                        skills.insert(row.reqSkillLine);
                    out[classId].rows.push_back(row);
                }
            }
            out[classId].requiredSkills.assign(skills.begin(), skills.end());
        }
        return out;
    }();
    static ClassTable const none;
    return classId < byClass.size() ? byClass[classId] : none;
}

// One own-class row as the pure rule reads it (TbTrainerTripPlan.h): its price and whether the bot can learn it now (the
// same checks as town::CanTeachTrainerSpell, the price left out). ownClassLine holds by construction of ClassRows.
TrainerRowFacts ReadRow(Player const* bot, ClassRow const& spell)
{
    TrainerRowFacts row;
    row.cost = spell.cost;
    row.ownClassLine = true;
    bool prereqsOk = !spell.reqSkillLine || bot->GetSkillValue(spell.reqSkillLine) >= spell.reqSkillRank;
    for (uint32_t req : spell.reqAbility)
        if (req && !bot->HasSpell(req))
            prereqsOk = false;
    bool const known = bot->HasSpell(spell.spellId) || bot->HasSpell(spell.taught);
    row.learnableNow = ai::TrainerRankDueAndAffordable(known, bot->GetLevel(), spell.reqLevel,
        bot->IsSpellFitByClassAndRace(spell.spellId), prereqsOk, spell.cost, 0.0f, 0);
    return row;
}

TrainerStateKey KeyOf(Player const* bot, ClassTable const& table)
{
    TrainerStateKey key;
    key.level = bot->GetLevel();
    key.knownSpells = uint32_t(bot->GetSpellMap().size());
    for (uint32_t skill : table.requiredSkills)
        key.requiredSkills = key.requiredSkills * 1000003u + bot->GetSkillValue(skill);
    return key;
}

// The learnable own-class rows of one bot, cached on TrainerStateKey (level, known spells, the required skills): the
// Turtle side kept the same answer behind TrainerStateSignature. A fully trained bot, the common steady state, pays one
// key read per ask. Bot AI can run on map update threads, so the table is behind a mutex.
struct BotLearnable
{
    TrainerStateKey key;
    std::vector<ClassRow const*> rows;
};

std::mutex& CacheLock()
{
    static std::mutex lock;
    return lock;
}

std::unordered_map<uint64_t, BotLearnable>& Cache()
{
    static std::unordered_map<uint64_t, BotLearnable> cache;
    return cache;
}

std::vector<ClassRow const*> LearnableRows(Player const* bot)
{
    if (!bot)
        return {};
    ClassTable const& table = ClassRows(bot->GetClass());
    if (table.rows.empty())
        return {};
    TrainerStateKey const now = KeyOf(bot, table);
    std::lock_guard<std::mutex> guard(CacheLock());
    auto found = Cache().find(bot->GetGUID().GetCounter());
    bool const cached = found != Cache().end();
    if (!TrainerStateStale(cached, cached ? found->second.key : TrainerStateKey(), now))
        return found->second.rows;
    BotLearnable fresh;
    fresh.key = now;
    for (ClassRow const& row : table.rows)
        if (RowCountsForClassTrip(ReadRow(bot, row)))
            fresh.rows.push_back(&row);
    std::vector<ClassRow const*> rows = fresh.rows;
    Cache()[bot->GetGUID().GetCounter()] = std::move(fresh);
    return rows;
}

// Calls `visit(row)` for every own-class row this bot can learn now. The need, the chooser's trainer list and its search
// range all read this one list, so they cannot disagree.
template <class Visit>
void ForEachLearnableClassSpell(Player const* bot, Visit&& visit)
{
    for (ClassRow const* row : LearnableRows(bot))
        visit(*row);
}


// =====================================================================================================================
// The other trainer trips (mount, tradeskill, pet): one catalog of every trainer's own rows, read once, and a per-bot
// cache of the rows that are due now (the price is compared on every ask, as the class list does).
// =====================================================================================================================

struct CatalogRow
{
    uint32_t entry = 0;
    uint32_t spellId = 0;
    uint32_t taught = 0;
    uint32_t cost = 0;
    uint32_t reqSkillLine = 0;
    uint32_t reqSkillRank = 0;
    uint8_t reqLevel = 0;
    std::array<uint32_t, 3> reqAbility = {};
    Trainer::Type kind = Trainer::Type::None;
    bool riding = false;
    bool pet = false;
};

struct TrainerCatalog
{
    std::vector<CatalogRow> rows;
    std::set<uint32_t> requiredSkills;
};

// A row that teaches a pet ability, read from the spell's own effects (the trainer's helper asserts the spell exists,
// which a stale trainer row must not do at boot).
bool TeachesPetAbilitySafe(SpellInfo const* info)
{
    if (!info)
        return false;
    for (SpellEffectInfo const& effect : info->GetEffects())
        if ((effect.Effect == SPELL_EFFECT_LEARN_SPELL || effect.Effect == SPELL_EFFECT_LEARN_PET_SPELL) &&
            effect.TriggerSpell && sSpellMgr->IsPetAbility(effect.TriggerSpell))
            return true;
    return false;
}

bool IsRidingSpellRow(uint32_t spellId)
{
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!info)
        return false;
    for (SpellEffectInfo const& effect : info->GetEffects())
        if (effect.IsEffect(SPELL_EFFECT_SKILL) && effect.MiscValue == SKILL_RIDING)
            return true;
    return false;
}

TrainerCatalog const& Catalog()
{
    static TrainerCatalog const catalog = []()
    {
        TrainerCatalog out;
        for (auto const& [entry, info] : ObjectMgr::instance()->GetCreatureTemplates())
        {
            if (!(info.npcflag & UNIT_NPC_FLAG_TRAINER))
                continue;
            uint32_t const trainerId = ObjectMgr::instance()->GetCreatureDefaultTrainer(entry);
            Trainer::Trainer const* trainer = trainerId ? ObjectMgr::instance()->GetTrainer(trainerId) : nullptr;
            if (!trainer)
                continue;
            for (Trainer::Spell const& spell : trainer->GetSpells())
            {
                CatalogRow row;
                row.entry = entry;
                row.spellId = spell.SpellId;
                row.taught = TaughtSpell(spell.SpellId);
                row.cost = spell.MoneyCost;
                row.reqLevel = spell.ReqLevel;
                row.reqSkillLine = spell.ReqSkillLine;
                row.reqSkillRank = spell.ReqSkillRank;
                for (std::size_t i = 0; i < row.reqAbility.size() && i < spell.ReqAbility.size(); ++i)
                    row.reqAbility[i] = spell.ReqAbility[i];
                row.kind = trainer->GetType();
                SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spell.SpellId, DIFFICULTY_NONE);
                row.riding = IsRidingSpellRow(spell.SpellId);
                row.pet = TeachesPetAbilitySafe(spellInfo);
                if (row.reqSkillLine)
                    out.requiredSkills.insert(row.reqSkillLine);
                if (row.riding)
                    out.requiredSkills.insert(SKILL_RIDING);
                out.rows.push_back(row);
            }
        }
        return out;
    }();
    return catalog;
}

bool RowDueIgnoringMoney(Player const* bot, CatalogRow const& row)
{
    bool const known = bot->HasSpell(row.spellId) || (row.taught && bot->HasSpell(row.taught));
    bool const classRaceOk = bot->IsSpellFitByClassAndRace(row.spellId);
    bool prereqsOk = !row.reqSkillLine || bot->GetSkillValue(row.reqSkillLine) >= row.reqSkillRank;
    for (uint32_t req : row.reqAbility)
        if (req && !bot->HasSpell(req))
            prereqsOk = false;
    return ai::TrainerRankDueAndAffordable(known, bot->GetLevel(), row.reqLevel, classRaceOk, prereqsOk,
        row.cost, 1.0f, UINT32_MAX);
}

bool RowMatchesTrainerType(CatalogRow const& row, TrainerType type)
{
    switch (type)
    {
    case TRAINER_TYPE_MOUNTS:
        return row.riding && row.kind != Trainer::Type::Pet;
    case TRAINER_TYPE_TRADESKILLS:
        return row.kind == Trainer::Type::Tradeskill;
    case TRAINER_TYPE_PETS:
        return row.kind == Trainer::Type::Pet || row.pet;
    default:
        return false;
    }
}

bool TradeRowFitsBot(Player const* bot, CatalogRow const& row)
{
    if (!row.reqSkillLine)
        return true;
    if (bot->HasSkill(row.reqSkillLine))
        return true;
    // A first-rank primary the bot could still take up, but never a third (the factory grants two).
    return row.reqSkillRank == 0 && IsPrimaryProfessionSkill(row.reqSkillLine) &&
        bot->GetFreePrimaryProfessionPoints() > 0;
}

TrainerStateKey GenericStateKey(Player const* bot)
{
    TrainerStateKey key;
    key.level = bot->GetLevel();
    key.knownSpells = uint32_t(bot->GetSpellMap().size());
    for (uint32_t skill : Catalog().requiredSkills)
        key.requiredSkills = key.requiredSkills * 1000003u + bot->GetSkillValue(skill);
    return key;
}

struct GenericKindRows
{
    TrainerStateKey key;
    bool built = false;
    std::vector<std::pair<int32_t, uint32_t>> rows; // entry, cheapest due price
};

std::mutex& GenericCacheLock()
{
    static std::mutex lock;
    return lock;
}

std::unordered_map<uint64_t, GenericKindRows>& GenericCache()
{
    static std::unordered_map<uint64_t, GenericKindRows> cache;
    return cache;
}

uint64_t GenericCacheKey(Player const* bot, TrainerType type)
{
    return uint64_t(bot->GetGUID().GetCounter()) * 8u + uint64_t(type);
}

// The trainer entries of one type with a row this bot can learn now, the price left out (the ask compares it against the
// purse it may spend). Cached per bot and type on the level, the known spells and the skills the catalog names.
std::vector<std::pair<int32_t, uint32_t>> GenericTrainerRows(Player const* bot, TrainerType type)
{
    std::lock_guard<std::mutex> guard(GenericCacheLock());
    if (GenericCache().size() > 4096) // a long-lived realm drops the states of bots that logged out long ago
        GenericCache().clear();
    GenericKindRows& cached = GenericCache()[GenericCacheKey(bot, type)];
    TrainerStateKey const now = GenericStateKey(bot);
    if (cached.built && cached.key == now)
        return cached.rows;

    cached.key = now;
    cached.built = true;
    cached.rows.clear();
    std::map<int32_t, uint32_t> cheapest;
    for (CatalogRow const& row : Catalog().rows)
    {
        if (!RowMatchesTrainerType(row, type))
            continue;
        if (type == TRAINER_TYPE_TRADESKILLS && !TradeRowFitsBot(bot, row))
            continue;
        if (!RowDueIgnoringMoney(bot, row))
            continue;
        auto found = cheapest.find(int32_t(row.entry));
        if (found == cheapest.end() || row.cost < found->second)
            cheapest[int32_t(row.entry)] = row.cost;
    }
    cached.rows.assign(cheapest.begin(), cheapest.end());
    return cached.rows;
}

bool ManualBool(ai::AiObjectContext* context, std::string const& key)
{
    if (!context)
        return false;
    if (ai::Value<bool>* value = context->GetValue<bool>("manual bool", key))
        return value->Get();
    return false;
}

time_t ManualTime(ai::AiObjectContext* context, std::string const& key)
{
    if (!context)
        return 0;
    if (ai::Value<time_t>* value = context->GetValue<time_t>("manual time", key))
        return value->Get();
    return 0;
}

bool ContextBool(ai::AiObjectContext* context, char const* name)
{
    if (!context)
        return false;
    if (ai::Value<bool>* value = context->GetValue<bool>(name))
        return value->Get();
    return false;
}

// The four trip kinds a named-trainer request can ask for; class keeps its own table above.
TrainerType TrainerTypeOfName(std::string const& name, bool& classTrip)
{
    classTrip = name == "trainer class";
    if (name == "trainer mount")
        return TRAINER_TYPE_MOUNTS;
    if (name == "trainer trade")
        return TRAINER_TYPE_TRADESKILLS;
    if (name == "trainer pet")
        return TRAINER_TYPE_PETS;
    return TRAINER_TYPE_CLASS;
}

float TrainerTripWindow(Player const* bot, PlayerbotAI* ai, TrainerType type)
{
    bool const masterless = sRandomBotFacade.IsFreeBot(bot) && !ai->HasRealPlayerMaster();
    if (type == TRAINER_TYPE_CLASS)
        return ClassTrainerRequestMaxDistance(masterless, bot->GetLevel(), LearnableClassSpells(bot), 10000.0f);
    return CampRequestMaxDistance(masterless, bot->GetLevel(), 10000.0f);
}

bool AnyActiveTrainerInReach(Player* bot, std::vector<int32_t> const& entries, float window,
    ai::TravelProbeCache& reachProbe)
{
    if (entries.empty())
        return false;
    return reachProbe.Get([&]()
    {
        ai::PlayerTravelInfo const info(bot);
        // Same search the chooser runs for the request: one acceptance rule for the need and the pick.
        ai::PartitionedTravelList const found = sTravelMgr.GetPartitions(ai::WorldPosition(bot),
            ai::travelPartitions, info, (uint32_t)ai::TravelDestinationPurpose::Trainer, entries, false, window);
        for (auto const& [partition, points] : found)
            for (ai::TravelPoint const& point : points)
                if (ai::TravelDestination* trainer = std::get<0>(point); trainer && trainer->IsActive(bot, info))
                    return true;
        return false;
    });
}

} // namespace

uint32_t CreaturePurposes(CreatureTemplate const& info)
{
    if (!(info.npcflag & UNIT_NPC_FLAG_TRAINER))
        return 0;
    uint32_t const trainerId = ObjectMgr::instance()->GetCreatureDefaultTrainer(info.Entry);
    return trainerId && ObjectMgr::instance()->GetTrainer(trainerId) ? kTrainerPurpose : 0;
}

std::vector<int32_t> AvailableClassTrainers(Player const* bot, uint32_t spendable)
{
    std::set<int32_t> entries;
    ForEachLearnableClassSpell(bot, [&](ClassRow const& row)
    {
        if (RankFitsPurse(row.cost, spendable))
            entries.insert(int32_t(row.entry));
    });
    return std::vector<int32_t>(entries.begin(), entries.end());
}

uint32_t LearnableClassSpells(Player const* bot)
{
    std::set<uint32_t> spells;
    ForEachLearnableClassSpell(bot, [&](ClassRow const& row) { spells.insert(row.spellId); });
    return uint32_t(spells.size());
}


void WarmTravelErrandData()
{
    (void)Catalog();
}

std::vector<int32_t> AvailableTrainerEntries(Player* bot, uint32_t type, uint32_t spendable)
{
    std::vector<int32_t> entries;
    if (!bot || type == TRAINER_TYPE_CLASS)
        return entries;
    for (auto const& [entry, cost] : GenericTrainerRows(bot, TrainerType(type)))
        if (cost <= spendable)
            entries.push_back(entry);
    return entries;
}

std::vector<int32_t> MountVendorEntries(Player* bot)
{
    if (!bot)
        return {};
    MountShopPolicy::MountTier const tier =
        mountshop::IsEpicTier(bot->GetLevel()) ? MountShopPolicy::MountTier::Epic : MountShopPolicy::MountTier::Normal;
    uint32_t const key = (uint32_t(bot->GetRace()) << 8) | (tier == MountShopPolicy::MountTier::Epic ? 1u : 0u);

    static std::mutex mutex;
    static std::map<uint32_t, std::vector<int32_t>> cache;
    {
        std::lock_guard<std::mutex> guard(mutex);
        auto found = cache.find(key);
        if (found != cache.end())
            return found->second;

        MountShopPolicy::MountItemSpan const mounts = MountShopPolicy::GetRacialMounts(bot->GetRace(), tier);
        std::set<int32_t> entries;
        for (auto const& [entry, info] : ObjectMgr::instance()->GetCreatureTemplates())
        {
            if (!(info.npcflag & UNIT_NPC_FLAG_VENDOR))
                continue;
            VendorItemData const* items = ObjectMgr::instance()->GetNpcVendorItemList(entry);
            if (!items)
                continue;
            for (uint32_t slot = 0; slot < items->GetItemCount(); ++slot)
            {
                VendorItem const* item = items->GetItem(slot);
                if (item && mounts.contains(item->item))
                {
                    entries.insert(int32_t(entry));
                    break;
                }
            }
        }
        cache[key] = std::vector<int32_t>(entries.begin(), entries.end());
        return cache[key];
    }
}

ai::PartitionedTravelList ClassTrainerSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    std::vector<int32> const& entries, float window)
{
    return sTravelMgr.GetPartitions(center, ai::travelPartitions, info, kTrainerPurpose, entries, false, window);
}

bool NamedPurposeNeeded(PlayerbotAI* ai, Player* bot, std::string const& qualifier, ai::TravelProbeCache& reachProbe)
{
    if (!ai || !bot)
        return false;

    ai::AiObjectContext* const context = ai->GetAiObjectContext();
    bool const freeBot = sRandomBotFacade.IsFreeBot(bot);
    bool const realPlayerMaster = ai->HasRealPlayerMaster();
    bool const autonomousAlt = tbhost::altbots::IsAutonomous(bot->GetGUID());
    bool const hired = TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID());

    if (qualifier == "city")
    {
        if (!freeBot || realPlayerMaster)
            return false;

        // The capital's business is the auction house: stock worth listing, or the organic shopping trip. The seller
        // leg has no phase gate of its own; the buyer leg does (AhBuyerTripNeeded) and the city errand shares the
        // first 20 minutes of the hour, as on the Turtle side.
        uint32_t const rpgPhase = ai->GetFixedBotNumber(BotTypeNumber::RPG_PHASE_NUMBER, ai::kBuyerTripPhaseMax, 1);
        bool const auctionBusiness =
            (tbhost::ah::IsWorldAuctionEnabled() && tbhost::errands::AhSellableItemCount(bot) > 0) ||
            (ai::BuyerTripPhaseOpen(rpgPhase) && ai::AhBuyerTripNeeded(ai));

        return ai::travel_errand::CityTripAllowed(bot->GetLevel(), autonomousAlt, ai::WorldPosition(bot).isOverworld(),
            ManualBool(context, "is travel refresh"), auctionBusiness, rpgPhase);
    }

    if (qualifier == "guild meeting")
    {
        if (!bot->GetGuildId())
            return false;
        Guild* guild = sGuildMgr.GetGuildById(bot->GetGuildId());
        if (!guild)
            return false;

        std::string location;
        uint32_t startMinute = 0, endMinute = 0;
        if (!ai::travel_errand::ParseGuildMeetingMotd(guild->GetMOTD(), location, startMinute, endMinute))
            return false;

        time_t const now = time(nullptr);
        tm const local = *localtime(&now);
        return ai::travel_errand::MeetingWindowOpen(uint32_t(local.tm_hour * 60 + local.tm_min), startMinute, endMinute);
    }

    if (qualifier == "mount")
    {
        return ai::travel_errand::MountVendorTripAllowed(freeBot, realPlayerMaster, autonomousAlt, hired,
            ContextBool(context, "can buy mount"), !MountVendorEntries(bot).empty());
    }

    if (qualifier.compare(0, 7, "trainer") != 0)
        return false;

    bool classTrip = false;
    TrainerType const type = TrainerTypeOfName(qualifier, classTrip);
    bool const parked = ManualTime(context, "no travel purpose until::" + qualifier) > time(nullptr);

    if (classTrip)
    {
        TrainerTripFacts facts;
        facts.freeBot = freeBot;
        facts.realPlayerMaster = realPlayerMaster;
        facts.parked = parked;
        if (!facts.freeBot || facts.realPlayerMaster || facts.parked)
            return false;

        // The cheapest learnable rank against the money the visit may spend (TrainerAction::Learn checks the same
        // TrainerSpendableMoney, `free money for::spells`), not the whole purse.
        ForEachLearnableClassSpell(bot, [&](ClassRow const& row) { FoldTrainerRow(facts, ReadRow(bot, row)); });
        facts.spendable = ai::TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS);
        if (!TrainerTripWorthProbing(facts))
            return false;

        // Reach, as the Turtle need asked (activeTrainerProbe): an active trainer of the payable ones that the chooser's
        // own search (ClassTrainerSearch: the same window, partitions and IsLocationLevelValid area rule) returns from
        // here. Without it a bot far from its trainers, or near one in an area rated above its level, asked, found
        // nothing and parked a minute, every minute (live on the Turtle side: ~1000 empty searches in 20 minutes).
        std::vector<int32_t> const entries = AvailableClassTrainers(bot, facts.spendable);
        float const window = TrainerTripWindow(bot, ai, TRAINER_TYPE_CLASS);
        facts.trainerInReach = AnyActiveTrainerInReach(bot, entries, window, reachProbe);
        return TrainerTripNeeded(facts);
    }

    if (!ai::travel_errand::TrainerTripAllowed(freeBot, realPlayerMaster, parked, autonomousAlt, classTrip, true))
        return false;

    // A riding trip only exists while the bot still needs its riding skill; the mount itself is the "mount" errand.
    if (type == TRAINER_TYPE_MOUNTS && mountshop::NeedOf(bot) != mountshop::Need::TrainRiding)
        return false;
    // Pet abilities train the hunter's own pet, so a bot without one has nothing to learn there.
    if (type == TRAINER_TYPE_PETS && (bot->GetClass() != CLASS_HUNTER || !bot->GetPet()))
        return false;

    std::vector<int32_t> const entries = AvailableTrainerEntries(bot, type, ai::TrainerSpendableMoney(ai, type));
    if (!ai::travel_errand::TrainerTripAllowed(freeBot, realPlayerMaster, parked, autonomousAlt, classTrip,
        AnyActiveTrainerInReach(bot, entries, TrainerTripWindow(bot, ai, type), reachProbe)))
        return false;
    return true;
}

} // namespace travel
} // namespace tbhost
