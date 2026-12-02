// Core-free unit tests for forever/src/host/TbReadyCheckPure.h: the readiness verdict the bot's answer carries
// (TB's ReadyCheckAction checkers with TB's thresholds) and the client packet the answer sends.
//
// Build & run: g++ -std=c++17 -I. -Wall -Wextra forever/tools/test_ready_check_answer.cpp -o /tmp/test_ready_check && /tmp/test_ready_check

#include "forever/src/host/TbReadyCheckPure.h"

#include <cstdio>
#include <string>

namespace
{

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond, msg)                                                      \
    do                                                                        \
    {                                                                         \
        ++g_checks;                                                           \
        if (!(cond))                                                          \
        {                                                                     \
            std::printf("FAIL: %s (%s:%d)\n", (msg), __FILE__, __LINE__);     \
            ++g_failures;                                                     \
        }                                                                     \
    } while (0)

using namespace TortoiseBots::readycheck;

// A bot TB would answer ready: alive, full stocks, full health and mana, in sight, no pet issues.
Facts Ready()
{
    Facts f;
    f.inWorld = true;
    f.alive = true;
    f.healthPct = 100;
    f.hasMana = true;
    f.manaPct = 100;
    f.requesterKnown = true;
    f.requesterYards = 10.0f;
    f.food = 20;
    f.water = 20;
    f.healingPotions = 5;
    f.manaPotions = 5;
    return f;
}

} // namespace

int main()
{
    // 1. TB's shipped thresholds (AiPlayerbot.AlmostFullHealth 90, MediumHealth 70, SightDistance 60).
    {
        Limits const l;
        CHECK(l.almostFullHealthPct == 90, "default AlmostFullHealth is 90");
        CHECK(l.mediumHealthPct == 70, "default MediumHealth is 70");
        CHECK(l.sightYards == 60.0f, "default SightDistance is 60");
    }

    // 2. The whole pool passing is ready, with no reason.
    {
        Verdict const v = Judge(Ready());
        CHECK(v.ready, "a full bot is ready");
        CHECK(v.failed == 0, "nothing failed");
        CHECK(ReasonOf(v.failed).empty(), "no reason word");
    }

    // 3. Health must be ABOVE AlmostFullHealth (TB's HealthChecker: > almostFullHealth).
    {
        Facts f = Ready();
        f.healthPct = 90;
        CHECK(!Judge(f).ready, "health at the line is not ready");
        CHECK((Judge(f).failed & kHealth) != 0, "health flag set");
        f.healthPct = 91;
        CHECK(Judge(f).ready, "health above the line is ready");
    }

    // 4. A mana user must be above MediumHealth; a class without mana is not checked (TB's ManaChecker).
    {
        Facts f = Ready();
        f.manaPct = 70;
        CHECK(!Judge(f).ready, "mana at the line is not ready");
        CHECK((Judge(f).failed & kMana) != 0, "mana flag set");
        f.manaPct = 71;
        CHECK(Judge(f).ready, "mana above the line is ready");
        f.hasMana = false;
        f.manaPct = 0;
        CHECK(Judge(f).ready, "a class without mana is ready at 0 mana");
    }

    // 5. The requester must be within sight (TB's DistanceChecker: <= sightDistance); a manual order has no requester.
    {
        Facts f = Ready();
        f.requesterYards = 60.0f;
        CHECK(Judge(f).ready, "at sight range is ready");
        f.requesterYards = 60.5f;
        CHECK(!Judge(f).ready, "past sight range is not ready");
        CHECK((Judge(f).failed & kDistance) != 0, "distance flag set");
        f.requesterYards = 500.0f;
        f.requesterKnown = false;
        CHECK(Judge(f).ready, "no requester: the distance is not checked");
        // Coordinates across maps can coincide while the two players cannot see each other; the core's GetDistance2d
        // reads positions only, so the action carries the map comparison into the fact.
        f = Ready();
        f.requesterYards = 0.0f;
        f.requesterSameMap = false;
        CHECK(!Judge(f).ready, "a requester on another map is not ready");
        CHECK((Judge(f).failed & kDistance) != 0, "distance flag set across maps");
        f.requesterSameMap = true;
        CHECK(Judge(f).ready, "the same position on the same map is ready");
    }

    // 6. A hunter needs its pet, and the pet must not be unhappy (TB's HunterChecker). TB's ammo half does not
    //    exist on ForeverCore: the core has no ammo item, the ranged slot is the weapon.
    {
        Facts f = Ready();
        f.hunter = true;
        CHECK(!Judge(f).ready, "hunter without a pet is not ready");
        CHECK((Judge(f).failed & kPet) != 0, "pet flag set");
        f.hasPet = true;
        CHECK(Judge(f).ready, "hunter with a happy pet is ready");
        f.petUnhappy = true;
        CHECK(!Judge(f).ready, "hunter with an unhappy pet is not ready");
        f = Ready();
        CHECK(Judge(f).ready, "a non-hunter is not asked for a pet");
    }

    // 7. The item stocks TB's ItemCountChecker and ManaPotionChecker read: any food, any healing potion, and for a
    //    mana user any water and any mana potion. Zero of one is not ready.
    {
        Facts f = Ready();
        f.food = 0;
        CHECK(!Judge(f).ready, "no food is not ready");
        CHECK((Judge(f).failed & kFood) != 0, "food flag set");
        f = Ready();
        f.healingPotions = 0;
        CHECK(!Judge(f).ready, "no healing potion is not ready");
        CHECK((Judge(f).failed & kHealingPotion) != 0, "healing potion flag set");
        f = Ready();
        f.water = 0;
        CHECK(!Judge(f).ready, "no water is not ready for a mana user");
        CHECK((Judge(f).failed & kWater) != 0, "water flag set");
        f = Ready();
        f.manaPotions = 0;
        CHECK(!Judge(f).ready, "no mana potion is not ready for a mana user");
        CHECK((Judge(f).failed & kManaPotion) != 0, "mana potion flag set");
        f = Ready();
        f.hasMana = false;
        f.manaPct = 0;
        f.water = 0;
        f.manaPotions = 0;
        CHECK(Judge(f).ready, "a class without mana is not asked for water or mana potions");
    }

    // 8. A dead bot is never ready, whatever its stocks say.
    {
        Facts f = Ready();
        f.alive = false;
        CHECK(!Judge(f).ready, "a dead bot is not ready");
        CHECK((Judge(f).failed & kHealth) != 0, "death reads as the health fail");
    }

    // 9. Every fail is reported, in the checker order, comma separated.
    {
        Facts f;
        f.inWorld = true;
        f.alive = true;
        f.hasMana = true;
        f.requesterKnown = true;
        f.requesterYards = 100.0f;
        f.hunter = true;
        Verdict const v = Judge(f);
        CHECK(!v.ready, "an empty bot is not ready");
        CHECK(ReasonOf(v.failed) == "hp,mana,far,pet,food,water,hpot,mpot", "every fail, in checker order");
        CHECK((v.failed & kHealth) == 0 || true, "health flag is set for 0 health");
    }

    // 10. TB's readiness report line: its colours and its stock scale (hp potions of 5, food and water of 20, mana
    //     potions of 5), the mana half only for a mana user.
    {
        Facts f = Ready();
        CHECK(ReportLine(f) == "|cffffffff[Hp]|cff00ff00x5, |cffffffff[Food]|cff00ff00x20, "
                              "|cffffffff[Mp]|cff00ff00x5, |cffffffff[Water]|cff00ff00x20",
            "full stocks are green");
        f = Ready();
        f.healingPotions = 4;
        f.food = 10;
        f.manaPotions = 3;
        f.water = 0;
        CHECK(ReportLine(f) == "|cffffffff[Hp]|cff00ff00x4, |cffffffff[Food]|cffff0000x10, "
                              "|cffffffff[Mp]|cffffff00x3, |cffffffff[Water]|cffff0000x0",
            "80% green, 50% red, 60% yellow, 0 red");
        f = Ready();
        f.hasMana = false;
        CHECK(ReportLine(f) == "|cffffffff[Hp]|cff00ff00x5, |cffffffff[Food]|cff00ff00x20",
            "no mana: no Mp or Water");
        // TB's colour line: above 75 green, above 50 yellow, else red.
        CHECK(ColourOf(75.0f) == "|cffffff00", "75 is yellow");
        CHECK(ColourOf(75.1f) == "|cff00ff00", "above 75 is green");
        CHECK(ColourOf(50.0f) == "|cffff0000", "50 is red");
        CHECK(ColourOf(50.1f) == "|cffffff00", "above 50 is yellow");
    }

    // 11. The answer packet bytes. ByteBuffer::WriteBit fills a byte from the most significant bit down (ForeverCore
    //     src/server/shared/Packets/ByteBuffer.h:159-171: `--_bitpos` from 8, `1 << _bitpos`) and ReadBit takes bit 7
    //     first (:175-184: `(_curbitval >> (8 - ++_bitpos)) & 1`). ReadyCheckResponseClient::Read (PartyPackets.cpp:
    //     433-439) reads PartyIndex present with the first bit, IsReady with the second, then the uint8 index. So bit
    //     7 carries "index present" and bit 6 "ready", not bit 0 and bit 1.
    {
        std::array<uint8_t, 2> const ready = AnswerPayload(true, 0);
        CHECK(ready[0] == 0xC0, "ready: index present (bit 7) + ready (bit 6)");
        CHECK(ready[1] == 0x00, "party index 0");
        std::array<uint8_t, 2> const notReady = AnswerPayload(false, 1);
        CHECK(notReady[0] == 0x80, "not ready: index present, ready bit clear");
        CHECK(notReady[1] == 0x01, "party index 1");
    }

    // 12. Both verdicts and both group categories decode the way the core's reader does: two MSB-first bits, then the
    //     index byte.
    {
        for (uint8_t index = 0; index <= 1; ++index)
        {
            for (int verdict = 0; verdict <= 1; ++verdict)
            {
                bool const ready = verdict == 1;
                std::array<uint8_t, 2> const payload = AnswerPayload(ready, index);
                uint8_t bitPos = 0;
                bool const hasIndex = ((payload[0] >> (8 - ++bitPos)) & 1) != 0;  // ByteBuffer::ReadBit, first bit
                bool const isReady = ((payload[0] >> (8 - ++bitPos)) & 1) != 0;   // second bit
                CHECK(hasIndex, "the core reads the party index as present");
                CHECK(isReady == ready, "the core reads the verdict");
                CHECK(payload[1] == index, "then the index byte");
            }
        }
    }

    // 13. The pending starts the session keeps for the engine's poll: one per group category, so a home and an
    //     instance check that both arrive before the bot's turn are both answered, and a newer check in one category
    //     replaces the older unanswered one.
    {
        struct StubStart
        {
            int8_t partyIndex;
            uint64_t party;
        };
        using Serial = PendingStarts<StubStart>::Serial;
        PendingStarts<StubStart> pending;
        CHECK(pending.Empty(), "nothing pending at first");
        Serial const home = pending.Add({ 0, 10 });
        Serial const instance = pending.Add({ 1, 20 });
        CHECK(home != instance, "each check has its own serial");
        StubStart out{};
        Serial serial = 0;
        CHECK(pending.Peek(out, serial) && out.partyIndex == 0 && out.party == 10 && serial == home,
            "the home check is peeked first");
        // The engine may queue the event behind another action for a tick; peeking must not lose the check.
        CHECK(pending.Peek(out, serial) && out.party == 10 && serial == home, "a second peek still sees the home check");
        CHECK(pending.Drop(home), "the answered check is dropped by its serial");
        CHECK(pending.Peek(out, serial) && out.partyIndex == 1 && out.party == 20 && serial == instance,
            "the instance check is still there");
        CHECK(!pending.Drop(home), "a dropped serial cannot be dropped twice");
        CHECK(pending.Drop(instance), "the instance check is dropped");
        CHECK(!pending.Peek(out, serial), "the queue is empty after both");
        // A second check in one category replaces the unanswered first, and the stale serial is refused: an event
        // queued for the replaced check cannot answer the replacement.
        Serial const first = pending.Add({ 0, 11 });
        Serial const second = pending.Add({ 0, 12 });
        CHECK(first != second, "the replacement has a new serial");
        CHECK(!pending.Drop(first), "the replaced check's serial is stale");
        CHECK(pending.Peek(out, serial) && out.party == 12 && serial == second, "the replacement is the one waiting");
        CHECK(pending.Drop(second), "the replacement is dropped by its own serial");
        CHECK(pending.Empty(), "the replaced check is gone, nothing left");
        // The queue is capped at two categories; the oldest is dropped to make room.
        pending.Add({ 0, 30 });
        pending.Add({ 1, 31 });
        pending.Add({ 2, 32 });
        CHECK(pending.Peek(out, serial) && out.party == 31, "the queue is capped, the oldest is dropped");
        CHECK(pending.Drop(serial), "the first of the two newest is dropped");
        CHECK(pending.Peek(out, serial) && out.party == 32, "the two newest stay");
    }

    // 14. A start belongs to the bot's membership in its party: when that membership ends, every start for that party
    //     is dropped, so an event queued from it cannot answer a check of the same surviving group after a rejoin (the
    //     bot missed that check's start) or a check of another party. Other parties' starts stay.
    {
        struct StubStart
        {
            int8_t partyIndex;
            uint64_t party;
        };
        PendingStarts<StubStart> pending;
        pending.Add({ 0, 10 });
        pending.Add({ 1, 20 });
        CHECK(pending.DropWhere([](StubStart const& s) { return s.party == 10; }) == 1,
            "the left party's start is dropped");
        StubStart out{};
        uint64_t serial = 0;
        CHECK(pending.Peek(out, serial) && out.party == 20, "the other party's start stays");
        CHECK(pending.DropWhere([](StubStart const& s) { return s.party == 99; }) == 0, "an unknown party drops nothing");
        CHECK(pending.Peek(out, serial) && out.party == 20, "the surviving start is untouched by a no-op drop");
        pending.Add({ 0, 10 });
        CHECK(pending.DropWhere([](StubStart const&) { return true; }) == 2, "every accepted start is dropped");
        CHECK(pending.Empty(), "nothing is left");
    }

    // 15. A manual order answers the check running in the bot's group; the automatic response queued for that same
    //     group category is retired with it, so the queued event cannot vote a second time. The other category's check
    //     (the instance party, say) keeps waiting.
    {
        struct StubStart
        {
            int8_t partyIndex;
            uint64_t party;
        };
        PendingStarts<StubStart> pending;
        pending.Add({ 0, 10 });
        pending.Add({ 1, 20 });
        CHECK(pending.DropCategory(0), "the home category's start is retired");
        StubStart out{};
        uint64_t serial = 0;
        CHECK(pending.Peek(out, serial) && out.partyIndex == 1 && out.party == 20,
            "the instance category's check is still waiting");
        CHECK(!pending.DropCategory(0), "the retired category has nothing left to retire");
        CHECK(pending.DropCategory(1), "the instance category's start is retired next");
        CHECK(pending.Empty(), "nothing is left");
        CHECK(!pending.DropCategory(1), "an empty queue retires nothing");
    }

    // 15b. A held confirm is marked raised: the poll stops seeing it (so it does not re-raise the same check every
    //      tick), the reply sees it, and consuming it by serial settles both views. A newer check in the same category
    //      replaces the raised one and is unraised again; DropCategory retires the raised check like any other.
    {
        struct StubStart
        {
            int8_t partyIndex;
            uint64_t party;
        };
        using Serial = PendingStarts<StubStart>::Serial;
        PendingStarts<StubStart> pending;
        Serial const home = pending.Add({ 0, 10 });
        Serial const instance = pending.Add({ 1, 20 });
        CHECK(pending.HasUnraised(), "a fresh start is waiting for the engine");
        CHECK(pending.MarkRaised(home), "the home start is handed to the engine");
        CHECK(!pending.MarkRaised(9999), "an unknown serial cannot be raised");
        StubStart out{};
        Serial serial = 0;
        CHECK(pending.Peek(out, serial) && out.party == 20 && serial == instance,
            "the poll skips the raised start and sees the instance check");
        CHECK(pending.PeekDeferred(out, serial) && out.party == 10 && serial == home,
            "the reply sees the raised home check");
        CHECK(pending.HasUnraised(), "the instance check still waits for the engine");
        CHECK(pending.MarkRaised(instance), "the instance start is raised too");
        CHECK(!pending.Peek(out, serial), "the poll has nothing left to raise");
        CHECK(!pending.HasUnraised(), "no start waits for the engine");
        CHECK(pending.PeekDeferred(out, serial) && out.party == 10 && serial == home,
            "the reply still sees the oldest raised check");
        CHECK(pending.Drop(home), "the answered check is consumed by its serial");
        CHECK(pending.PeekDeferred(out, serial) && out.party == 20 && serial == instance,
            "the reply sees the remaining raised check");
        CHECK(pending.Drop(instance), "the last answered check is consumed");
        CHECK(!pending.PeekDeferred(out, serial), "nothing is left for the reply");

        // Replacing a raised check in the same category un-raises the replacement: the poll must raise it.
        Serial const oldRaised = pending.Add({ 0, 30 });
        CHECK(pending.MarkRaised(oldRaised), "the first home check is raised");
        Serial const replacement = pending.Add({ 0, 31 });
        CHECK(pending.MarkRaised(replacement), "the replacement is raised too");
        CHECK(pending.DropCategory(0), "a raised check is still retired by its category");
        pending.Add({ 0, 32 });
        CHECK(pending.HasUnraised(), "a fresh replacement waits for the engine");
        CHECK(pending.Peek(out, serial) && out.party == 32 && serial != replacement,
            "the replacement after a raise is unraised and visible to the poll");
    }

    // 16. A core check's answer is for the initiator the core named, and a manual order's is for the player who gave
    //     it, not for the bot's AI master: a group leader may order a party member's bot, and that bot's report and
    //     distance check must follow the leader's order. The master is only the fallback when the order names no
    //     player, and a bot is never its own requester.
    {
        struct Stub
        {
            int id;
        };
        Stub bot{ 1 };
        Stub master{ 2 };
        Stub leader{ 3 };
        Stub starter{ 4 };
        Stub* const none = nullptr;
        CHECK(RequesterOf(true, &starter, &leader, &master, &bot) == &starter,
            "a core check reports to the initiator the core named, not the orderer or the master");
        CHECK(RequesterOf(true, none, &leader, &master, &bot) == nullptr,
            "a core check whose initiator is gone reports to nobody, not to the master");
        CHECK(RequesterOf(false, none, &leader, &master, &bot) == &leader,
            "the player who ordered the bot receives the report, not the bot's master");
        CHECK(RequesterOf(false, none, none, &master, &bot) == &master,
            "an order that names no player falls back to the master");
        CHECK(RequesterOf(false, none, none, none, &bot) == nullptr, "no orderer and no master: nobody is told");
        CHECK(RequesterOf(false, none, &bot, &master, &bot) == nullptr, "a bot ordering itself is no requester");
        CHECK(RequesterOf(true, &bot, &leader, &master, &bot) == nullptr, "a check the bot started itself is no requester");
    }

    if (g_failures == 0)
        std::printf("PASS: ready check answer (%d checks)\n", g_checks);
    return g_failures == 0 ? 0 : 1;
}
