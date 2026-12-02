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
struct GameObjectTemplate;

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

// The travel purpose bits a game object template adds: GatherMining / GatherHerbalism for a chest-type node whose lock
// needs that skill, and only when TortoiseBots.World.Professions = 1 (read once; the host gathers on arrival only then).
// 0 for every other template.
uint32_t GameObjectPurposes(GameObjectTemplate const& info);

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

// The purse a named trainer trip may spend. The visit pays a mount trainer from the class budget (ForeverCore's Trainer
// store has no mount type, so TrainerAction sees a class trainer); the other types use their own.
uint32_t TrainerTripSpendable(PlayerbotAI* ai, uint32_t type);

// The vendor entries that sell the bot's own race's mount of its current tier (normal below 60, epic at 60). Cached per
// race and tier: the world sells the same mounts to every bot of a race.
std::vector<int32_t> MountVendorEntries(Player* bot);

// Builds the static trainer catalog and the mount-vendor index at boot (the first named-trainer ask would otherwise scan
// every creature template on a bot tick). Cheap after the first call.
void WarmTravelErrandData();

// The named travel need ("should travel named::<qualifier>"). "trainer class": a free pool bot
// (sRandomBotFacade.IsFreeBot) with no real player master, not parked by its last trainer visit (the "no travel purpose
// until::trainer class" stamp TrainerAction sets), with a class trainer above that teaches it a spell the money its visit
// may spend pays for, and one such trainer active in what the chooser's own search returns (ClassTrainerSearch, through
// `reachProbe`, the value's 30 s cache). "trainer mount/trade/pet": the same trip for a trainer of that type, the mount
// one only while the bot still needs its riding skill. "city": auction business in the first 20 minutes of the hour.
// "guild meeting": the guild message of the day carries "Meeting: <location> <start> <end>" and the local clock is inside
// the window. "mount": the bot wants an affordable mount and a vendor of its own race's tier exists. Every other
// qualifier: false. The learnable lists are cached per bot on the level, known spells and required skills.
bool NamedPurposeNeeded(PlayerbotAI* ai, Player* bot, std::string const& qualifier, ai::TravelProbeCache& reachProbe);

// The numeric travel need ("need travel purpose::<purpose>") for the purposes the host answers: GatherMining and
// GatherHerbalism (host/travel/TbGatherTripPlan.h: Professions on, a free bot level 10+, skill headroom, and a node the
// chooser's own GatherNodeSearch returns and its pick would accept). The search runs in the background under a small
// budget and is never waited for on the caller's thread; the bot keeps its last answer (30 s) until a new one is in.
// Every other purpose: false here (the caller falls back to its own answer).
bool PurposeNeeded(PlayerbotAI* ai, Player* bot, uint32_t purpose);

// Reads every herb and ore spawn's area once, grid by grid, at boot (OnWorldInitialized, world thread, before any map or
// bot update). Only when the gather index is on.
void FillGatherSpawnAreasAtBoot();

// Logout: the bot's gather probe slots go; a search still running is kept until it ends (it is never waited for here).
void ForgetGatherProbes(uint64_t botGuidCounter);

// Shutdown: waits for every gather probe search still running, before TravelMgr goes.
void DrainGatherProbes();

} // namespace travel
} // namespace tbhost
