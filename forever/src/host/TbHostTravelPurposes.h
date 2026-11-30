#pragma once

// Travel destinations read from this world's data (issue #302): what a creature template can be visited for, and the bot's
// need for a trainer trip. Written against ForeverCore (ObjectMgr trainers, creature templates). Read by the native travel
// map (host/travel/TbTravelCore.cpp, which TravelMgr::LoadLocations walks), the travel value ShouldTravelNamedValue and the
// chooser. The pure trip rule is host/travel/TbTrainerTripPlan.h.

#include <cstdint>
#include <string>
#include <vector>

class Player;
class PlayerbotAI;
struct CreatureTemplate;

namespace ai
{
struct TravelProbeCache;
}

namespace tbhost
{
namespace travel
{

// The travel purpose bits (ai::TravelDestinationPurpose) this template adds on top of the reduced classic set: Trainer for a
// creature with the trainer npc flag and a trainer of its own in the world database. 0 for every other template.
uint32_t CreaturePurposes(CreatureTemplate const& info);

// The creature entries whose trainer teaches this bot at least one spell of its OWN class skill lines (SkillLine category
// SKILL_CATEGORY_CLASS; riding, profession and weapon rows never count, though on ForeverCore their trainers share
// Trainer::Type::None and an all-classes mask) that it can learn now (not known, its class and race, its level, the skill
// and ability prerequisites) at a price `spendable` covers (TrainerSpendableMoney). Ascending entry order.
std::vector<int32_t> AvailableClassTrainers(Player const* bot, uint32_t spendable);

// The own-class spells those trainers teach this bot now, counted once per spell id (the chooser's search range reads it).
uint32_t LearnableClassSpells(Player const* bot);

// What the bot's next class-trainer visit buys: the sum of the own-class ranks it can learn now (class, race, level and
// prerequisites), counted once per rank and counted whatever the purse (runtime/PoolMoneyTopUpPolicy.h's visit need).
uint32_t NextClassTrainerCost(Player const* bot);

// The named travel need ("should travel named::<qualifier>"). "trainer class": a free pool bot (sRandomBotFacade.IsFreeBot)
// with no real player master, not parked by its last trainer visit (the "no travel purpose until::trainer class" stamp
// TrainerAction sets), with a class trainer above that teaches it a spell the money its visit may spend pays for, and one
// such trainer active in what the chooser's own search returns (ClassTrainerSearch, through `reachProbe`, the value's 30 s cache). Every other
// qualifier: false (not ported on this core yet). The learnable list is cached per bot on its level, known spells and
// required skills.
bool NamedPurposeNeeded(PlayerbotAI* ai, Player* bot, std::string const& qualifier, ai::TravelProbeCache& reachProbe);

} // namespace travel
} // namespace tbhost
