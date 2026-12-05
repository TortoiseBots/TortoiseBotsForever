#pragma once

// Battleground data ids (protocol and world data, never positions): the maps, the queues, the game object entries and the world
// state ids the module reads. Every number carries the pinned core file it was read from; the wiring test
// (forever/tools/test_bg1_wiring.py) greps the pinned core text for the same number, so a core change breaks the test instead of
// a live run. Positions are NOT here: they come from the core's spawn data at boot (host/bg/TbBgMapData).
//
// Core paths are under src/server/ on the pin in forever/PINNED_CORE.

#include <cstdint>

namespace TortoiseBots
{
namespace bg
{

// ---- the two maps the round plays by default, and Alterac Valley at the end of this file ----
// battleground_warsong_gulch.cpp:614 `MapId = 489`
inline constexpr std::uint32_t kWsgMapId = 489;
// battleground_arathi_basin.cpp: `MapId = 529`
inline constexpr std::uint32_t kAbMapId = 529;

// BattlemasterList ids, which are also the BattlegroundTypeId values and the queue's BattlemasterListId (SharedDefines.h:6948-6949).
inline constexpr std::uint32_t kWsgListId = 2;
inline constexpr std::uint32_t kAbListId = 3;
// SharedDefines.h: `BATTLEGROUND_RB             = 32`. BattlegroundMgr::IsRandomBattleground reads it (BattlegroundMgr.cpp:614);
// CreateNewBattleground (:370) picks one of the list's maps with GetRandomBG (:845) and sets the picked map's template on the new
// battleground while the queue id stays 32 (Battleground.h:279), so inside a random match Battleground::GetTypeID() is the
// picked map's list id and GetQueueID().BattlemasterListId is this one.
inline constexpr std::uint32_t kRandomListId = 32;

// ---- Warsong Gulch, map 489 (battleground_warsong_gulch.cpp:638-668) ----
inline constexpr std::uint32_t kWsgSilverwingFlag = 179830;   // Alliance's stand, taken by the Horde
inline constexpr std::uint32_t kWsgWarsongFlag = 179831;      // Horde's stand, taken by the Alliance
inline constexpr std::uint32_t kWsgSilverwingFlagDropped = 179785;
inline constexpr std::uint32_t kWsgWarsongFlagDropped = 179786;

inline constexpr std::int32_t kWsgFlagTakenAlliance = 1545;   // 0 at base, 1 carried, -1 on the ground
inline constexpr std::int32_t kWsgFlagTakenHorde = 1546;
inline constexpr std::int32_t kWsgCapturesAlliance = 1581;
inline constexpr std::int32_t kWsgCapturesHorde = 1582;

// The flag a player carries is an aura on him (battleground_warsong_gulch.cpp:647-648, the carrier spell of the OTHER side's flag): an
// Alliance player carries the Horde's Warsong flag (23333), a Horde player the Alliance's Silverwing flag (23335).
inline constexpr std::uint32_t kWsgCarrierAuraWarsong = 23333;
inline constexpr std::uint32_t kWsgCarrierAuraSilverwing = 23335;

// Which side's player carries which of the two, as the core casts it: PickUpFlag does `player->CastSpell(player, CarrierSpell(flagTeam), true)`
// (battleground_warsong_gulch.cpp:925) and CarrierSpell answers TEAM_ALLIANCE -> SPELL_SILVERWING_FLAG, TEAM_HORDE -> SPELL_WARSONG_FLAG
// (there, :706; the ids :51-54 and :647-648): the picker-upper fights the OTHER side, so `WsgCarrierAuraOf(side)` is the aura a player
// OF `side` carries. ForeverCore b441bf74e0. Tested standalone by forever/tools/test_bg_flag_carrier.cpp.
enum class BgSide : std::uint8_t
{
    Alliance = 0,
    Horde = 1,
};

inline constexpr BgSide BgOtherSide(BgSide side)
{
    return side == BgSide::Alliance ? BgSide::Horde : BgSide::Alliance;
}

// The carrier aura a player of `carrier` holds: an Alliance player the Horde's Warsong flag, a Horde player the Alliance's Silverwing flag.
inline constexpr std::uint32_t WsgCarrierAuraOf(BgSide carrier)
{
    return carrier == BgSide::Alliance ? kWsgCarrierAuraWarsong : kWsgCarrierAuraSilverwing;
}

// The carrier aura an ENEMY of a bot on `botSide` holds (its own side's flag), and the one its own carrier holds (the enemy's flag).
inline constexpr std::uint32_t WsgEnemyCarrierAura(BgSide botSide)
{
    return WsgCarrierAuraOf(BgOtherSide(botSide));
}

inline constexpr std::uint32_t WsgOwnCarrierAura(BgSide botSide)
{
    return WsgCarrierAuraOf(botSide);
}

// Both a carrier can hold in a match (the dropped-flag auras 23334/23336 are not "carried": the flag lies on the ground then).
inline constexpr bool IsWsgCarrierAura(std::uint32_t aura)
{
    return aura == kWsgCarrierAuraWarsong || aura == kWsgCarrierAuraSilverwing;
}

// ---- Arathi Basin, map 529 (battleground_arathi_basin.cpp:706-723) ----
// Node order is the core's NodeData order: 0 Stables, 1 Blacksmith, 2 Farm, 3 Lumber Mill, 4 Gold Mine.
inline constexpr std::uint32_t kAbNodeBannerCount = 5;
inline constexpr std::uint32_t kAbNodeBanners[kAbNodeBannerCount] =
    { 180087, 180088, 180089, 180090, 180091 };
// The faction and contested banners the core puts the same click script on (battleground_arathi_basin.cpp, go_classic_ab_banner:
// "180087 - 180091 neutral, 180058 - 180061 faction / contested").
inline constexpr std::uint32_t kAbOtherBanners[4] = { 180058, 180059, 180060, 180061 };
// NodeData[i].StateWorldState; the state is the id + 0 alliance, +1 horde, +2 alliance contested, +3 horde contested.
inline constexpr std::int32_t kAbNodeStateWorldStates[kAbNodeBannerCount] =
    { 1767, 1782, 1772, 1792, 1787 };
inline constexpr std::int32_t kAbResourcesAlliance = 1776;
inline constexpr std::int32_t kAbResourcesHorde = 1777;

// The bracket table has one row per level range per map (PVPDifficulty.db2 via DB2Manager::GetBattlegroundBracketByLevel); the
// module never keeps a table of its own (D9).
inline constexpr std::uint32_t kMaxBrackets = 16;

// ---- Alterac Valley, map 30, list 1 (R1 of the AV spec; played only when Bg.Maps lists it) ----
// SharedDefines.h: `BATTLEGROUND_AV = 1`; the map script registers `battleground_alterac_valley` and
// `battleground_classic_alterac_valley` on 30 (battleground_alterac_valley.cpp:2632/2635) and the battleground_scripts row of
// 2026_10_12_40_world_classic_battleground_spawn_groups.sql:2377 picks the classic one.
inline constexpr std::uint32_t kAvMapId = 30;
inline constexpr std::uint32_t kAvListId = 1;

// The entries the core puts `go_classic_av_banner` on (that SQL file, the `UPDATE gameobject_template ... WHERE entry IN (...)`).
// One entry covers a graveyard or tower in one state; the node and state come from the spawn group below.
inline constexpr std::uint32_t kAvBanners[9] =
    { 178364, 178365, 178925, 178940, 178943, 179286, 179287, 179435, 180418 };

// The classic script's GroupBase (battleground_alterac_valley.cpp:1380) and NodesMax (:1382). A banner's spawn group is
// `300000 + node*10 + state`; GetSpawnEvent (:1620-1630) decodes `(groupId - GroupBase) / 10` as the node.
inline constexpr std::uint32_t kAvGroupBase = 300000;
inline constexpr std::uint32_t kAvNodeCount = 15;

inline constexpr std::uint32_t kAvDrekThar = 11946;   // BG_AV_CREATURE_DREKTHAR (Horde's general)
inline constexpr std::uint32_t kAvVanndar = 11948;    // BG_AV_CREATURE_VANNDAR (Alliance's general)

// CAV_WS_SCORE_ALLIANCE / CAV_WS_SCORE_HORDE (the resources the core keeps per side).
inline constexpr std::int32_t kAvScoreAlliance = 3127;
inline constexpr std::int32_t kAvScoreHorde = 3128;

// NodeWorldStates (battleground_alterac_valley.cpp, the classic namespace), in the core's own column order
//   "alliance assaulted, alliance controlled, horde assaulted, horde controlled (index team * 2 + state)".
// UpdateNodeWorldState writes 1 on the one column of the node's owner and state and 0 on the others, so a node's state is the
// column that reads 1. The rows are the core's node order (0 Stormpike Aid Station ... 14 West Frostwolf Tower) and its node
// indices are the ones the policy's lists use.
inline constexpr std::int32_t kAvNodeWorldStates[kAvNodeCount][4] =
{
    { 1326, 1325, 1328, 1327 },                         // Stormpike Aid Station
    { 1335, 1333, 1336, 1334 },                         // Stormpike Graveyard
    { 1304, 1302, 1303, 1301 },                         // Stonehearth Graveyard
    { 1343, 1341, 1344, 1342 },                         // Snowfall Graveyard
    { 1348, 1346, 1349, 1347 },                         // Iceblood Graveyard
    { 1339, 1337, 1340, 1338 },                         // Frostwolf Graveyard
    { 1331, 1329, 1332, 1330 },                         // Frostwolf Relief Hut
    { 1375, 1361, 1378, 1370 },                         // Dun Baldar South Bunker
    { 1374, 1362, 1379, 1371 },                         // Dun Baldar North Bunker
    { 1376, 1363, 1380, 1372 },                         // Icewing Bunker
    { 1377, 1364, 1381, 1373 },                         // Stonehearth Bunker
    { 1390, 1368, 1395, 1385 },                         // Iceblood Tower
    { 1389, 1367, 1394, 1384 },                         // Tower Point
    { 1388, 1366, 1393, 1383 },                         // East Frostwolf Tower
    { 1387, 1365, 1392, 1382 }                          // West Frostwolf Tower
};

// The node of an AV banner's spawn group, -1 when the group is not one of the 15 nodes. The core reads the same way, so a
// banner clicked through the core and a banner the module walks to name the same node.
inline constexpr int AvNodeOfSpawnGroup(std::uint32_t group)
{
    if (group < kAvGroupBase || group >= kAvGroupBase + kAvNodeCount * 10)
        return -1;
    return int((group - kAvGroupBase) / 10);
}

} // namespace bg
} // namespace TortoiseBots
