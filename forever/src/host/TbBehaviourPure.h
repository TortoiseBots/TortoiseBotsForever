#pragma once
// Player behaviour baselines (#278): the kinds, the published player shares and the verdict maths, with no core,
// engine or database dependency so the standalone test can compile it alone.
//
// The player side is the aotc data set in forever/data/aotc/behaviour-stats.csv (three groups: deaths by cause,
// trips, items used). Its shares are kept exactly as published in per mille, never renormalised; the bot side is
// the live in-memory tally. A module table is compared against a player share per kind, and only kinds the engine
// can actually produce ("wired") take part in the share maths or the far-off note.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace TortoiseBots::behaviour
{

enum class Group : uint8_t { Deaths, Trips, Items };
constexpr size_t kGroups = 3;
constexpr size_t kMaxKinds = 8; // fixed arrays: the store is bounded by 3 x 8 counters

enum DeathKind : uint8_t { DMonster, DDungeonRaid, DPlayer, DEnvironment, DKinds }; // + Unknown kept apart
enum TripKind : uint8_t { TFlight, THearth, TSummon, TPortal, TKinds };
enum ItemKind : uint8_t
{
    IDrink, IFood, IHealthPotion, IBandage, IManaPotion, IElixir, IHealthstone, IKinds
};

struct KindInfo
{
    char const* id;
    char const* name;
    char const* csvName;
    uint16_t playerPm;
    bool wired;
    char const* why;
};

// The csv-pin test parses these rows, so keep exactly one row per line: { "id", "name", "csv name", pm, wired, "why" },
inline constexpr std::array<KindInfo, static_cast<size_t>(DKinds)> kDeathKinds = { {
    { "monster", "Monsters", "Monsters", 690, true, "" },
    { "dungeon_raid", "Dungeons and raids", "Dungeons and raids", 170, true, "" },
    { "player", "Other players", "Other players", 90, true, "" },
    { "environment", "Environment", "Environment", 40, true, "" },
} };

inline constexpr std::array<KindInfo, static_cast<size_t>(TKinds)> kTripKinds = { {
    { "flight", "Flight paths taken", "Flight paths taken", 700, true, "" },
    { "hearth", "Times hearthed", "Times hearthed", 280, true, "" },
    { "summon", "Summons accepted", "Summons accepted", 9, false, "a summon request is answered (host/TbHostSummonFlow.cpp), but the bot that accepts is one a player drives, and the baseline counts only bots playing on their own" },
    { "portal", "Mage portals taken", "Mage portals taken", 7, false, "ForeverCore has no portal-use handler for a bot (ai/playerbot/strategy/actions/MovementActions.cpp, portal leg refused)" },
} };

inline constexpr std::array<KindInfo, static_cast<size_t>(IKinds)> kItemKinds = { {
    { "drink", "Beverages drunk", "Beverages drunk", 500, true, "" },
    { "food", "Food eaten", "Food eaten", 300, true, "" },
    { "health_potion", "Health potions", "Health potions", 70, true, "" },
    { "bandage", "Bandages used", "Bandages used", 70, true, "" },
    { "mana_potion", "Mana potions", "Mana potions", 30, true, "" },
    { "elixir", "Elixirs", "Elixirs", 30, true, "" },
    { "healthstone", "Healthstones used", "Healthstones used", 10, true, "" },
} };

inline KindInfo const* Kinds(Group group)
{
    switch (group)
    {
        case Group::Deaths: return kDeathKinds.data();
        case Group::Trips: return kTripKinds.data();
        case Group::Items: return kItemKinds.data();
    }
    return kDeathKinds.data();
}

inline size_t CategorySize(Group group)
{
    switch (group)
    {
        case Group::Deaths: return kDeathKinds.size();
        case Group::Trips: return kTripKinds.size();
        case Group::Items: return kItemKinds.size();
    }
    return kDeathKinds.size();
}

inline char const* GroupId(Group group)
{
    switch (group)
    {
        case Group::Deaths: return "deaths";
        case Group::Trips: return "trips";
        case Group::Items: return "items";
    }
    return "deaths";
}

inline char const* GroupTitle(Group group)
{
    switch (group)
    {
        case Group::Deaths: return "Deaths by cause";
        case Group::Trips: return "Trips by kind";
        case Group::Items: return "Items used by kind";
    }
    return "Deaths by cause";
}

// A death with a known killer falls in exactly one bucket; the environment first (a fall, drowning, fatigue), then
// a player kill ("other players" beats the instance), an instance death to a creature ("died in a dungeon or raid"),
// and every creature outdoors. A death whose killer is not known returns false and goes to the unknown bucket.
inline bool ClassifyDeath(bool environment, bool killerKnown, bool killerIsPlayer, bool inInstance, DeathKind& out)
{
    if (environment)
    {
        out = DEnvironment;
        return true;
    }
    if (!killerKnown)
        return false;
    if (killerIsPlayer)
    {
        out = DPlayer;
        return true;
    }
    out = inInstance ? DDungeonRaid : DMonster;
    return true;
}

struct ItemFacts
{
    uint32_t itemClass;
    uint32_t subClass;
    bool isFood;
    bool isDrink;
    std::string_view action;
};

// The core's own enums, passed by the engine site from proto->Class / proto->SubClass: ITEM_CLASS_CONSUMABLE,
// ITEM_SUBCLASS_ELIXIR and ITEM_SUBCLASS_BANDAGE.
constexpr uint32_t kItemClassConsumable = 0;
constexpr uint32_t kItemSubclassElixir = 2;
constexpr uint32_t kItemSubclassBandage = 7;

// Flags first (the spell category decides food and drink whatever the subclass), then the action name, then the
// consumable subclass. Flasks, scrolls, protection potions and every other item are not counted.
inline bool ClassifyItem(ItemFacts const& facts, ItemKind& out)
{
    if (facts.isDrink)
    {
        out = IDrink;
        return true;
    }
    if (facts.isFood)
    {
        out = IFood;
        return true;
    }
    if (facts.action == "healthstone")
    {
        out = IHealthstone;
        return true;
    }
    if (facts.action == "healing potion")
    {
        out = IHealthPotion;
        return true;
    }
    if (facts.action == "mana potion")
    {
        out = IManaPotion;
        return true;
    }
    if (facts.itemClass == kItemClassConsumable && facts.subClass == kItemSubclassBandage)
    {
        out = IBandage;
        return true;
    }
    if (facts.itemClass == kItemClassConsumable && facts.subClass == kItemSubclassElixir)
    {
        out = IElixir;
        return true;
    }
    return false;
}

struct Tally
{
    uint64_t n[kGroups][kMaxKinds];
    uint64_t unknownDeaths;
    uint64_t cheatMeals;
};

// Sum over the wired kinds only: an unwired kind is not part of the share maths.
inline uint64_t GroupTotal(Tally const& tally, Group group)
{
    KindInfo const* kinds = Kinds(group);
    size_t const count = CategorySize(group);
    uint64_t total = 0;
    for (size_t kind = 0; kind < count; ++kind)
        if (kinds[kind].wired)
            total += tally.n[static_cast<size_t>(group)][kind];
    return total;
}

// Per mille inside the group, rounded half up; 0 when the group has no events.
inline uint16_t SharePm(Tally const& tally, Group group, size_t kind)
{
    uint64_t const total = GroupTotal(tally, group);
    if (total == 0)
        return 0;
    uint64_t const count = tally.n[static_cast<size_t>(group)][kind];
    return static_cast<uint16_t>((count * 1000 + total / 2) / total);
}

enum class Verdict : uint8_t { Ok, FarBelow, FarAbove, TooFew, NotWired };

// Events per group before any verdict: a share taken from a handful of events says nothing.
constexpr uint64_t kMinSample = 50;
// 10 points of share: a kind this far off is worth naming whatever the player share.
constexpr uint16_t kFarAbsPm = 100;
// A kind the players use at 5% or more must reach a third of it (and no more than three times it).
constexpr uint16_t kFarFloorPm = 50;
// The use check waits this long after counting started: before that a zero is the tally still filling, not a
// missing kind. A key that was off for hours and then turned on is checked an hour after it was turned on, not
// straight away.
constexpr uint32_t kUseCheckSec = 3600;

inline bool UseCheckDue(int64_t since, int64_t now)
{
    return since != 0 && now - since >= static_cast<int64_t>(kUseCheckSec);
}

inline Verdict Judge(uint64_t groupTotal, uint16_t botPm, uint16_t playerPm, bool wired)
{
    if (!wired)
        return Verdict::NotWired;
    if (groupTotal < kMinSample)
        return Verdict::TooFew;
    if (playerPm >= kFarFloorPm && uint32_t(botPm) * 3 < playerPm)
        return Verdict::FarBelow;
    if (playerPm > botPm && uint16_t(playerPm - botPm) >= kFarAbsPm)
        return Verdict::FarBelow;
    if (playerPm >= kFarFloorPm && uint32_t(botPm) > uint32_t(playerPm) * 3)
        return Verdict::FarAbove;
    if (botPm > playerPm && uint16_t(botPm - playerPm) >= kFarAbsPm)
        return Verdict::FarAbove;
    return Verdict::Ok;
}

inline char const* VerdictWord(Verdict verdict)
{
    switch (verdict)
    {
        case Verdict::Ok: return "ok";
        case Verdict::FarBelow: return "far_below";
        case Verdict::FarAbove: return "far_above";
        case Verdict::TooFew: return "too_few";
        case Verdict::NotWired: return "not_wired";
    }
    return "ok";
}

} // namespace TortoiseBots::behaviour
