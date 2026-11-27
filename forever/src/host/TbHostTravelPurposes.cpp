#include "host/TbCoreGlue.h"
#include "host/TbHostTravelPurposes.h"
#include "host/travel/TbTrainerTripPlan.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/RandomBotFacade.h"
#include "playerbot/strategy/AiObjectContext.h"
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

#include <ctime>
#include <map>
#include <set>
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

// One trainer row as the pure rule reads it (TbTrainerTripPlan.h): its price, whether it is a spell of the bot's own class,
// and whether the bot can learn it now (the same checks as town::CanTeachTrainerSpell, the price left out).
TrainerRowFacts ReadRow(Player const* bot, std::set<uint32_t> const& classSpells, Trainer::Spell const& spell)
{
    uint32_t const taught = TaughtSpell(spell.SpellId);
    TrainerRowFacts row;
    row.cost = spell.MoneyCost;
    row.ownClassLine = classSpells.count(spell.SpellId) || classSpells.count(taught);
    if (!row.ownClassLine)
        return row;
    bool prereqsOk = !spell.ReqSkillLine || bot->GetSkillValue(spell.ReqSkillLine) >= spell.ReqSkillRank;
    for (uint32_t req : spell.ReqAbility)
        if (req && !bot->HasSpell(req))
            prereqsOk = false;
    bool const known = bot->HasSpell(spell.SpellId) || bot->HasSpell(taught);
    row.learnableNow = ai::TrainerRankDueAndAffordable(known, bot->GetLevel(), spell.ReqLevel,
        bot->IsSpellFitByClassAndRace(spell.SpellId), prereqsOk, spell.MoneyCost, 0.0f, 0);
    return row;
}

// Calls `visit(entry, spell, row)` for every row of every trainer (npc flag + Trainer::Type::None, class mask matching)
// that counts for this bot's class trip (RowCountsForClassTrip). The need, the chooser's trainer list and its search
// range all read this one loop, so they cannot disagree.
template <class Visit>
void ForEachLearnableClassSpell(Player const* bot, Visit&& visit)
{
    if (!bot)
        return;
    std::set<uint32_t> const& classSpells = ClassLineSpells(bot->GetClass());
    if (classSpells.empty())
        return;
    for (auto const& [entry, trainerId] : ClassTrainerEntries())
    {
        Trainer::Trainer const* trainer = ObjectMgr::instance()->GetTrainer(trainerId);
        if (!trainer || !(trainer->GetClassMask() & bot->GetClassMask()))
            continue;
        for (Trainer::Spell const& spell : trainer->GetSpells())
        {
            TrainerRowFacts const row = ReadRow(bot, classSpells, spell);
            if (RowCountsForClassTrip(row))
                visit(entry, spell, row);
        }
    }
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
    ForEachLearnableClassSpell(bot, [&](uint32_t entry, Trainer::Spell const& spell, TrainerRowFacts const&)
    {
        if (RankFitsPurse(spell.MoneyCost, spendable))
            entries.insert(int32_t(entry));
    });
    return std::vector<int32_t>(entries.begin(), entries.end());
}

uint32_t LearnableClassSpells(Player const* bot)
{
    std::set<uint32_t> spells;
    ForEachLearnableClassSpell(bot, [&](uint32_t, Trainer::Spell const& spell, TrainerRowFacts const&) { spells.insert(spell.SpellId); });
    return uint32_t(spells.size());
}

bool NamedPurposeNeeded(PlayerbotAI* ai, Player* bot, std::string const& qualifier)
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
    ForEachLearnableClassSpell(bot, [&](uint32_t, Trainer::Spell const&, TrainerRowFacts const& row) { FoldTrainerRow(facts, row); });
    facts.spendable = ai::TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS);
    return TrainerTripNeeded(facts);
}

} // namespace travel
} // namespace tbhost
