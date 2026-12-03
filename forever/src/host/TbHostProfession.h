#pragma once

#include "ObjectGuid.h"

#include <cstdint>
#include <string>
#include <vector>

class Creature;
class GameObject;
class Player;

namespace tbhost
{
namespace prof
{

struct SkillView
{
    uint32_t skillId = 0;
    uint16_t value = 0;
    uint16_t maxValue = 0;
    uint16_t step = 0;
    std::string name;
};

// Read bot's learned professions (primary + supported secondary, excluding fishing).
std::vector<SkillView> GetSkills(Player const* bot);
std::string FormatStateProf(Player const* bot);

// Learn a profession (or next rank) from a nearby tradeskill trainer (creature_trainer Type 2).
bool LearnProfession(Player* bot, uint32_t skillId, std::string& code, std::string& detail);

// Gather a specific node (or skinnable corpse) in sight using GatherNodePolicy + core spells / slice-9 object path.
bool OpenNode(Player* bot, ObjectGuid const& guid, float maxDistYd, std::string& code, std::string& detail);
bool GatherNearestInSight(Player* bot, float maxDistYd, std::string& code, std::string& detail);
bool LootOpenNode(Player* bot, ObjectGuid const& guid);

// Craft a recipe spell (up to `count` times) using CraftForSelfPolicy + HandleCastSpellOpcode.
bool Craft(Player* bot, uint32_t spellId, uint32_t count, std::string& code, std::string& detail);

// Multi-tick gather/craft errand lifecycle (ordered gather/craft and W9 guild orders).
bool StartGatherNearest(Player* bot, float maxDistYd, uint32_t orderSeq, std::string& stateOut, std::string& detail, uint32_t targetItemId = 0);
bool StartCraft(Player* bot, uint32_t spellId, uint32_t count, uint32_t orderSeq, std::string& stateOut, std::string& detail);
void TickErrands(Player* bot, uint32_t diffMs);
bool PollOrderErrand(Player const* bot, uint32_t orderSeq, std::string& outResult);
void CancelOrderErrand(Player const* bot);
bool HasActiveErrand(Player const* bot);
std::string ActiveErrandPhase(Player const* bot);

// Helpers for guild orders (W9) and AH trade-good reserve (W8).
bool HasGatherableNodeInSight(Player* bot, float maxDistYd, uint32_t targetItemId = 0);
// The spell that could start now: recipe known, skill and tool in hand, and
// its reagents and a free bag slot are there too.
uint32_t FindCraftSpellForItem(Player* bot, uint32_t itemId);
// The spell the bot owns for the item (recipe, skill and tool), whether or not
// its reagents are in the bags: a craft order's leg sources those first.
uint32_t FindCraftRecipeForItem(Player* bot, uint32_t itemId);
bool IsReagentForBotProfessions(Player const* bot, uint32_t itemId);
// The direct reagents of any recipe that creates `craftedItemId`, from the
// all-profession recipe cache. Read-only static data, so the order keep set
// can walk the tree on any thread without a bot's spell map.
std::vector<uint32_t> RecipeReagentsFor(uint32_t craftedItemId);

// (The automatic node sweep is the engine's: the `gather` strategy in every bot's non-combat kit, gated by
// TortoiseBots.World.Professions. The errands below are the explicit orders and the guild orders.)
void ClearBotErrands(ObjectGuid const& botGuid);
// The order ticket this bot's gather/craft errand still owes at logout: `orderSeq` is the order that started it (0 = none) and
// `result` its own finished word when the errand ended before the record was cleared (empty while it is still running, so the
// caller ends it `fail:logged-out`). Read before ClearBotErrands, which erases the state.
bool OrderErrandAtLogout(ObjectGuid const& botGuid, uint32_t& orderSeq, std::string& result);

} // namespace prof
} // namespace tbhost
