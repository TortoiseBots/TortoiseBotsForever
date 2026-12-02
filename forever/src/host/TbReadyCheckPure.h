// The ready check's readiness verdict and answer, as TB's ReadyCheckAction decided them
// (ai/playerbot/strategy/actions/ReadyCheckAction.cpp: HealthChecker, ManaChecker, DistanceChecker, HunterChecker and
// the four item checkers), with TB's own thresholds (AiPlayerbot.AlmostFullHealth, MediumHealth, SightDistance).
//
// Standard library only, so forever/tools/test_ready_check_answer.cpp compiles it without a game header. The engine
// action reads the facts and the host (forever/src/host/TbReadyCheck.cpp) sends the answer through the core's own
// ready-check response handler; the pending-start queue here is the shape the session keeps until that handler runs.
//
// What ForeverCore does not have, so what is not checked: TB's ammo half of HunterChecker (the core has no ammo item,
// the ranged slot is the weapon itself) and TB's `has mana` read on a class whose power is not mana (the host passes
// hasMana false, and the mana, water and mana-potion checks do not apply).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace readycheck
{

// TB's shipped defaults, the values the code falls back to when the engine config has no line.
struct Limits
{
    uint32_t almostFullHealthPct = 90;   // AiPlayerbot.AlmostFullHealth: health must be strictly above this
    uint32_t mediumHealthPct = 70;       // AiPlayerbot.MediumHealth: mana must be strictly above this
    float sightYards = 60.0f;            // AiPlayerbot.SightDistance: the requester must be within it
};

// One bit per check that failed, in the order the checkers run.
enum CheckFlag : uint32_t
{
    kHealth = 1u << 0,
    kMana = 1u << 1,
    kDistance = 1u << 2,
    kPet = 1u << 3,
    kFood = 1u << 4,
    kWater = 1u << 5,
    kHealingPotion = 1u << 6,
    kManaPotion = 1u << 7,
};

// The facts the checkers read. The action fills them from the bot (health and mana through the engine's own values,
// the stocks through `item count`, the distance to the requester from the core).
struct Facts
{
    bool inWorld = false;
    bool alive = false;
    uint32_t healthPct = 0;
    bool hasMana = false;            // TB's `has mana` of the bot's own power type
    uint32_t manaPct = 0;
    bool requesterKnown = false;     // a real requester to measure to (the check's starter, or the player whose order it was)
    bool requesterSameMap = true;    // the requester is on the bot's map (GetDistance2d ignores maps)
    float requesterYards = 0.0f;
    bool hunter = false;
    bool hasPet = false;
    bool petUnhappy = false;
    uint32_t food = 0;               // items found by the engine's own "food" / "water" / potion item families
    uint32_t water = 0;
    uint32_t healingPotions = 0;
    uint32_t manaPotions = 0;
};

// Which player a check's answer is for. A core check names its initiator in the packet, so that player is the
// requester. A manual order (`.bot action ready`, the addon's button) is for the player who gave it (the engine
// event's owner), never the bot's AI master by default: a group leader may order a party member's bot, whose master is
// someone else, and the report must then go to the leader and the distance be judged from the leader. The master is
// only the fallback for an order that names no player. A bot is never its own requester: it has nobody to report to.
template <class PlayerT>
inline PlayerT* RequesterOf(bool fromCore, PlayerT* initiator, PlayerT* orderer, PlayerT* master, PlayerT* bot)
{
    PlayerT* requester = fromCore ? initiator : (orderer ? orderer : master);
    return requester == bot ? nullptr : requester;
}

struct Verdict
{
    bool ready = true;
    uint32_t failed = 0;             // CheckFlag bits
};

// TB's checkers, all of them: a dead bot reads as the health fail (its health is 0 anyway), and a check that does
// not apply to the bot (mana on a rage class, a pet on a non-hunter, distance with no requester) passes.
inline Verdict Judge(Facts const& f, Limits const& limits = Limits())
{
    Verdict v;
    if (!f.alive || f.healthPct <= limits.almostFullHealthPct)
        v.failed |= kHealth;
    if (f.hasMana && f.manaPct <= limits.mediumHealthPct)
        v.failed |= kMana;
    if (f.requesterKnown && (!f.requesterSameMap || f.requesterYards > limits.sightYards))
        v.failed |= kDistance;
    if (f.hunter && (!f.hasPet || f.petUnhappy))
        v.failed |= kPet;
    if (f.food == 0)
        v.failed |= kFood;
    if (f.hasMana && f.water == 0)
        v.failed |= kWater;
    if (f.healingPotions == 0)
        v.failed |= kHealingPotion;
    if (f.hasMana && f.manaPotions == 0)
        v.failed |= kManaPotion;
    v.ready = v.failed == 0;
    return v;
}

// The failed checks as words, in the checker order ("hp,mana,far,pet,food,water,hpot,mpot"); empty when ready.
inline std::string ReasonOf(uint32_t failed)
{
    struct Row
    {
        uint32_t flag;
        char const* word;
    };
    static Row const rows[] = {
        { kHealth, "hp" }, { kMana, "mana" }, { kDistance, "far" }, { kPet, "pet" },
        { kFood, "food" }, { kWater, "water" }, { kHealingPotion, "hpot" }, { kManaPotion, "mpot" },
    };
    std::string out;
    for (Row const& row : rows)
    {
        if (!(failed & row.flag))
            continue;
        if (!out.empty())
            out += ',';
        out += row.word;
    }
    return out;
}

// TB's formatPercent colour: above 75 green, above 50 yellow, else red.
inline std::string ColourOf(float percent)
{
    if (percent > 75.0f)
        return "|cff00ff00";
    if (percent > 50.0f)
        return "|cffffff00";
    return "|cffff0000";
}

// One `[Name]x<count>` stock of the readiness report: the colour is how full the stock is against the count TB calls
// full (5 potions, 20 food and water).
inline std::string StockOf(char const* name, uint32_t count, uint32_t full)
{
    std::ostringstream out;
    out << "|cffffffff[" << name << ']' << ColourOf(100.0f * float(count) / float(full)) << 'x' << count;
    return out.str();
}

// TB's ReportReadiness line, whispered to the requester: the healing potions and food always, the mana potions and
// water for a mana user.
inline std::string ReportLine(Facts const& f)
{
    std::string out = StockOf("Hp", f.healingPotions, 5);
    out += ", ";
    out += StockOf("Food", f.food, 20);
    if (f.hasMana)
    {
        out += ", ";
        out += StockOf("Mp", f.manaPotions, 5);
        out += ", ";
        out += StockOf("Water", f.water, 20);
    }
    return out;
}

// The CMSG_READY_CHECK_RESPONSE payload. ReadyCheckResponseClient::Read (ForeverCore
// src/server/game/Server/Packets/PartyPackets.cpp:433-439) reads 1 bit for OptionalInit(PartyIndex), 1 bit for
// IsReady, then the uint8 PartyIndex; ByteBuffer fills a byte from the most significant bit down (WriteBit:
// src/server/shared/Packets/ByteBuffer.h:159-171; ReadBit reads bit 7 first, :175-184). The first byte therefore
// carries both bits with the index present in bit 7 and ready in bit 6; the second byte is the index.
inline std::array<uint8_t, 2> AnswerPayload(bool ready, uint8_t partyIndex)
{
    uint8_t const bits = uint8_t(0x80 | (ready ? 0x40 : 0x00));
    return { bits, partyIndex };
}

// The ready checks a bot's session holds for the engine's poll: at most one per group category (a newer check in the
// same category replaces the one not answered yet) and kMax in all. The engine's trigger raises one event per bot
// turn, so an instance check that arrives in the same turn as a home check waits instead of being overwritten.
//
// A start stays held until its answer runs: the poll only Peeks, and the engine's queue may hold the event behind
// another action for a tick or more. If the poll removed the start, a second poll in that time could push the later
// check into the same queue entry, whose merge keeps the older event, and the later check would be lost. Every Add
// hands out a serial, so the answer drops the exact start its event came from and an event whose check a newer one
// replaced (or that was already answered) is refused instead of answering late.
//
// A start is also bound to the bot's membership in its party. The core only sends a check's start to the members it
// has at that moment; a bot that left a group and rejoined the surviving group has missed any check started while it
// was away, and its old start must not answer that stranger check. DropWhere (the session runs it on the core's
// "party destroyed for this player" update) ends the binding, and DropCategory retires the one automatic answer a
// manual order answered in its place.
//
// A start the engine holds for the top-off is marked raised: Peek skips it, so the poll does not raise the same check
// every tick, and PeekDeferred hands it to the reply that answers it. A newer check in the same category replaces it
// (Add), and a manual answer's DropCategory retires it like any other.
template <typename Start>
class PendingStarts
{
public:
    using Serial = uint64_t;
    static constexpr size_t kMax = 2;

    // The serial of the start now held for its category; replacing a start gives the replacement a new serial.
    Serial Add(Start const& next)
    {
        Serial serial = ++_serial;
        for (Held& held : _starts)
        {
            if (held.start.partyIndex == next.partyIndex)
            {
                held.start = next;
                held.serial = serial;
                held.raised = false;
                return serial;
            }
        }
        if (_starts.size() >= kMax)
            _starts.erase(_starts.begin());
        _starts.push_back(Held{ next, serial, false });
        return serial;
    }

    // The oldest start not yet handed to the engine, left in place. False when there is none.
    bool Peek(Start& out, Serial& serial) const
    {
        for (Held const& held : _starts)
        {
            if (held.raised)
                continue;
            out = held.start;
            serial = held.serial;
            return true;
        }
        return false;
    }

    // The oldest start the engine holds for its deferred reply, left in place. False when there is none.
    bool PeekDeferred(Start& out, Serial& serial) const
    {
        for (Held const& held : _starts)
        {
            if (!held.raised)
                continue;
            out = held.start;
            serial = held.serial;
            return true;
        }
        return false;
    }

    // Marks the start as handed to the engine (Peek stops returning it) and returns false when it is no longer held.
    bool MarkRaised(Serial serial)
    {
        for (Held& held : _starts)
        {
            if (held.serial != serial)
                continue;
            held.raised = true;
            return true;
        }
        return false;
    }

    // Whether any held start still waits for the engine (the cheap poll's answer).
    bool HasUnraised() const
    {
        for (Held const& held : _starts)
            if (!held.raised)
                return true;
        return false;
    }

    // Removes the start with this serial; false when it is no longer held (answered, or replaced).
    bool Drop(Serial serial)
    {
        for (typename std::vector<Held>::iterator it = _starts.begin(); it != _starts.end(); ++it)
        {
            if (it->serial != serial)
                continue;
            _starts.erase(it);
            return true;
        }
        return false;
    }

    // Removes every start the predicate accepts, and returns how many were removed. The bot's membership in a party is
    // what makes its starts answerable: when the membership ends, the starts it raised are dropped here, so a queued
    // answer cannot vote in a check the bot missed while away or in one of another party.
    template <class Pred>
    size_t DropWhere(Pred pred)
    {
        size_t removed = 0;
        for (typename std::vector<Held>::iterator it = _starts.begin(); it != _starts.end();)
        {
            if (!pred(it->start))
            {
                ++it;
                continue;
            }
            it = _starts.erase(it);
            ++removed;
        }
        return removed;
    }

    // Removes the start held for this group category, if any (the queue keeps at most one per category): a manual
    // answer votes in the check that start was waiting for, so that queued automatic answer is retired with it. The
    // other category's check is untouched. False when the category held nothing.
    bool DropCategory(int8_t partyIndex)
    {
        return DropWhere([partyIndex](Start const& start) { return start.partyIndex == partyIndex; }) != 0;
    }

    bool Empty() const { return _starts.empty(); }

private:
    struct Held
    {
        Start start;
        Serial serial = 0;
        bool raised = false;   // handed to the engine; the reply answers it, the poll leaves it alone
    };
    std::vector<Held> _starts;
    Serial _serial = 0;
};

} // namespace readycheck
} // namespace TortoiseBots
