#include "host/TbCoreGlue.h"
#include "host/TbHostTravelPurposes.h"
#include "host/travel/TbClassTrainerSearch.h"
#include "host/travel/TbTrainerTripPlan.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/RandomBotFacade.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/policy/rpg/LocalPickPolicy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/actions/ChooseTravelTargetAction.h"
#include "playerbot/strategy/values/TravelValues.h"
#include "playerbot/strategy/values/TrainerValues.h"
#include "playerbot/policy/town/TownErrandPolicy.h"

#include "CreatureData.h"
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
// same checks as town::CanTeachTrainerSpell, the money compared against botMoney). ownClassLine holds by construction of
// ClassRows.
TrainerRowFacts ReadRow(Player const* bot, ClassRow const& spell, uint32_t botMoney = 0)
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
        bot->IsSpellFitByClassAndRace(spell.spellId), prereqsOk, spell.cost, 0.0f, botMoney);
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

uint32_t NextClassTrainerCost(Player const* bot)
{
    if (!bot)
        return 0;
    uint32_t total = 0;
    std::set<uint32_t> counted;
    for (ClassRow const& row : ClassRows(bot->GetClass()).rows)
    {
        // The price is the sum itself here, so a rank counts whatever the purse: UINT32_MAX never refuses it.
        if (!RowCountsForClassTrip(ReadRow(bot, row, UINT32_MAX)))
            continue;
        uint32_t const spellId = row.taught ? row.taught : row.spellId;
        if (!counted.insert(spellId).second)
            continue;   // every trainer of the class lists the same rank
        total += row.cost;
    }
    return total;
}

ai::PartitionedTravelList ClassTrainerSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    std::vector<int32> const& entries, float window)
{
    return sTravelMgr.GetPartitions(center, ai::travelPartitions, info, kTrainerPurpose, entries, false, window);
}

bool NamedPurposeNeeded(PlayerbotAI* ai, Player* bot, std::string const& qualifier, ai::TravelProbeCache& reachProbe)
{
    if (qualifier != "trainer class" || !ai || !bot)
        return false;

    TrainerTripFacts facts;
    facts.freeBot = sRandomBotFacade.IsFreeBot(bot);
    facts.realPlayerMaster = ai->HasRealPlayerMaster();

    // The park TrainerAction sets after a visit that taught nothing or could not pay (10 minutes, or until a level-up).
    if (ai::AiObjectContext* context = ai->GetAiObjectContext())
        if (ai::Value<time_t>* park = context->GetValue<time_t>("manual time", "no travel purpose until::" + qualifier))
            facts.parked = park->Get() > time(nullptr);

    if (!facts.freeBot || facts.realPlayerMaster || facts.parked)
        return false;

    // The cheapest learnable rank against the money the visit may spend (TrainerAction::Learn checks the same
    // TrainerSpendableMoney, `free money for::spells`), not the whole purse.
    ForEachLearnableClassSpell(bot, [&](ClassRow const& row) { FoldTrainerRow(facts, ReadRow(bot, row)); });
    facts.spendable = ai::TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS);
    if (!TrainerTripWorthProbing(facts))
        return false;

    // Reach, as the Turtle need asked (activeTrainerProbe): an active trainer of the payable ones that the chooser's own
    // search (ClassTrainerSearch: the same window, partitions and IsLocationLevelValid area rule) returns from here.
    // Without it a bot far from its trainers, or near one in an area rated above its level (a capital at 10, a starter
    // zone at 6-8 for a level 5-9 bot), asked, found nothing and parked a minute, every minute. Kept for
    // TravelProbeCache::kTtlSec.
    std::vector<int32_t> const entries = AvailableClassTrainers(bot, facts.spendable);
    float const window = ai::ClassTrainerRequestMaxDistance(facts.freeBot && !facts.realPlayerMaster, bot->GetLevel(),
        LearnableClassSpells(bot), 10000.0f);
    facts.trainerInReach = !entries.empty() && reachProbe.Get([&]()
    {
        ai::PlayerTravelInfo const info(bot);
        ai::PartitionedTravelList const found = ClassTrainerSearch(ai::WorldPosition(bot), info,
            std::vector<int32>(entries.begin(), entries.end()), window);
        for (auto const& [partition, points] : found)
            for (ai::TravelPoint const& point : points)
                if (ai::TravelDestination* trainer = std::get<0>(point); trainer && trainer->IsActive(bot, info))
                    return true;
        return false;
    });
    return TrainerTripNeeded(facts);
}

} // namespace travel
} // namespace tbhost
