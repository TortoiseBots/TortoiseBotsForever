#include "host/TbHostTravelPurposes.h"

#include "compat/botpch_forever.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/values/TravelValues.h"
#include "playerbot/policy/town/TownErrandPolicy.h"

#include "CreatureData.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Trainer.h"

#include <algorithm>
#include <ctime>
#include <limits>
#include <map>
#include <set>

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

// A spell of that trainer this bot can learn now, the price left out (the same rules as town::CanTeachTrainerSpell).
bool LearnableNow(Player const* bot, Trainer::Spell const& spell)
{
    bool prereqsOk = !spell.ReqSkillLine || bot->GetSkillValue(spell.ReqSkillLine) >= spell.ReqSkillRank;
    for (uint32_t req : spell.ReqAbility)
        if (req && !bot->HasSpell(req))
            prereqsOk = false;
    return ai::TrainerRankDueAndAffordable(bot->HasSpell(spell.SpellId), bot->GetLevel(), spell.ReqLevel,
        bot->IsSpellFitByClassAndRace(spell.SpellId), prereqsOk, spell.MoneyCost, 0.0f, 0);
}

// Calls `visit` for every learnable-now spell of every class trainer that teaches this bot's class.
template <class Visit>
void ForEachLearnableClassSpell(Player const* bot, Visit&& visit)
{
    if (!bot)
        return;
    for (auto const& [entry, trainerId] : ClassTrainerEntries())
    {
        Trainer::Trainer const* trainer = ObjectMgr::instance()->GetTrainer(trainerId);
        if (!trainer || !(trainer->GetClassMask() & bot->GetClassMask()))
            continue;
        for (Trainer::Spell const& spell : trainer->GetSpells())
            if (LearnableNow(bot, spell))
                visit(entry, spell);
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

std::vector<int32_t> AvailableClassTrainers(Player const* bot)
{
    std::set<int32_t> entries;
    ForEachLearnableClassSpell(bot, [&](uint32_t entry, Trainer::Spell const&) { entries.insert(int32_t(entry)); });
    return std::vector<int32_t>(entries.begin(), entries.end());
}

uint32_t LearnableClassSpells(Player const* bot)
{
    std::set<uint32_t> spells;
    ForEachLearnableClassSpell(bot, [&](uint32_t, Trainer::Spell const& spell) { spells.insert(spell.SpellId); });
    return uint32_t(spells.size());
}

bool NamedPurposeNeeded(PlayerbotAI* ai, Player* bot, std::string const& qualifier)
{
    if (qualifier != "trainer class" || !ai || !bot || ai->HasRealPlayerMaster())
        return false;

    // The park TrainerAction sets after a visit that taught nothing or could not pay (10 minutes, or until a level-up).
    if (ai::AiObjectContext* context = ai->GetAiObjectContext())
        if (ai::Value<time_t>* park = context->GetValue<time_t>("manual time", "no travel purpose until::" + qualifier))
            if (park->Get() > time(nullptr))
                return false;

    // Travel only when the cheapest learnable rank fits the purse (TrainerAction skips the ones it cannot pay once there).
    uint32_t cheapest = std::numeric_limits<uint32_t>::max();
    ForEachLearnableClassSpell(bot, [&](uint32_t, Trainer::Spell const& spell) { cheapest = std::min(cheapest, spell.MoneyCost); });
    return cheapest != std::numeric_limits<uint32_t>::max() && uint64_t(cheapest) <= bot->GetMoney();
}

} // namespace travel
} // namespace tbhost
