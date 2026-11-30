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

// The trainer entries of one named-trainer type (mount, tradeskill, pet) with a row this bot can learn now at a price
// `spendable` covers. TRAINER_TYPE_CLASS answers empty (it has its own table above). Ascending entry order.
std::vector<int32_t> AvailableTrainerEntries(Player* bot, uint32_t type, uint32_t spendable);

// The vendor entries that sell the bot's own race's mount of its current tier (normal below 60, epic at 60). Cached per
// race and tier: the world sells the same mounts to every bot of a race.
std::vector<int32_t> MountVendorEntries(Player* bot);

// Builds the static trainer catalog at boot (the first named-trainer ask would otherwise scan every creature template on
// a bot tick). Cheap after the first call.
void WarmTravelErrandData();

// The named travel need ("should travel named::<qualifier>"):
//  * city: a free bot whose auction-house business (stock to list, or the phase-gated buyer trip) justifies the walk,
//    in the overworld, in the first 20 minutes of the hour;
//  * guild meeting: the guild message of the day carries "Meeting: <location> <start> <end>" and the local clock is
//    inside the window (it opens half an hour early);
//  * mount: the bot wants a mount ("can buy mount") and a vendor of its own race's tier sells one;
//  * trainer class/mount/trade/pet: a free bot with no real player master, not parked by its last visit, with a trainer
//    of that type teaching it a rank it can learn now and pay for, and one such trainer active in what the chooser's
//    own search returns (`reachProbe`, the value's 30 s cache).
// Every other qualifier: false. The learnable lists are cached per bot on the level, known spells and required skills.
bool NamedPurposeNeeded(PlayerbotAI* ai, Player* bot, std::string const& qualifier, ai::TravelProbeCache& reachProbe);

} // namespace travel
} // namespace tbhost
