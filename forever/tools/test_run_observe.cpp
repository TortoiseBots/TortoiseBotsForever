// Standalone check of package #809 (run observability, forever/src/host/run/TbRunObservePure.h): no game types, no server.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_observe.cpp -o /tmp/test_run_observe && /tmp/test_run_observe
//
// What it pins: the death-cause table (recorded once, taken once, capped so a server full of deaths cannot grow it), the text of a
// death event (killer name, entry and guid, the unknown and environment cases, the position), the cc event's target (entry, name and
// low guid), the wipe rule (every member in the world dead and at least one in the world; a party all out of the world is no wipe),
// the seen-dead marks across an absence, the members that really left the world, the one-event-per-absence mark, and the text of a
// member that left.
#include "forever/src/host/run/TbRunObservePure.h"

#include <cstdio>
#include <set>
#include <string>

using namespace TortoiseBots::run;

namespace
{
int failures = 0;
int checks = 0;

void Check(bool ok, std::string const& what)
{
    ++checks;
    if (!ok)
    {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

void Reset()
{
    DeathCauseTable().clear();
    DeathCauseSeq() = 0;
}

DeathCause Creature(std::string const& name, std::uint32_t entry, std::string const& guid)
{
    DeathCause c;
    c.killerKnown = true;
    c.killerName = name;
    c.killerEntry = entry;
    c.killerGuid = guid;
    return c;
}
} // namespace

int main()
{
    // ---- the table: recorded once, taken once ----
    Reset();
    {
        DeathCause out;
        Check(!TakeDeathCause(7, 1000, out), "an unrecorded victim has no cause");
        RecordDeathCause(7, Creature("Defias Pillager", 644, "Creature-0-1-2-644-0000000001"));
        Check(TakeDeathCause(7, 1000, out) && out.killerName == "Defias Pillager" && out.killerEntry == 644, "the recorded cause comes back with its entry");
        Check(out.killerGuid == "Creature-0-1-2-644-0000000001", "the recorded guid comes back");
        Check(!TakeDeathCause(7, 1000, out), "a cause is taken once");
    }
    // a second death of the same victim replaces the first (the newer blow is the one the run reads)
    {
        RecordDeathCause(9, Creature("Old", 1, "g1"));
        RecordDeathCause(9, Creature("New", 2, "g2"));
        DeathCause out;
        Check(TakeDeathCause(9, 1000, out) && out.killerName == "New", "the newer death replaces the older cause");
        Check(!TakeDeathCause(9, 1000, out), "the replaced cause is gone");
    }
    // a record older than the age limit is no cause for a later death (its hook was missed); one at the limit still is
    {
        DeathCause old = Creature("Old", 1, "g");
        old.atMs = 1000;
        RecordDeathCause(11, old);
        DeathCause out;
        Check(!TakeDeathCause(11, 1000 + kDeathCauseMaxAgeMs + 1, out), "a cause older than the age limit is not taken");
        DeathCause edge = Creature("Edge", 2, "g");
        edge.atMs = 5000;
        RecordDeathCause(12, edge);
        Check(TakeDeathCause(12, 5000 + kDeathCauseMaxAgeMs, out) && out.killerName == "Edge", "a cause at the age limit is taken");
        DeathCause later = Creature("Later", 3, "g");
        later.atMs = 9000;
        RecordDeathCause(13, later);
        Check(!TakeDeathCause(13, 8000, out), "a record newer than the clock reads is not taken");
    }
    // ---- the table is capped: the oldest record goes, a re-record of a kept victim evicts nothing ----
    Reset();
    for (std::uint64_t v = 1; v <= kDeathCauseKeep; ++v)
        RecordDeathCause(v, Creature("K", 1, ""));
    Check(DeathCauseTable().size() == kDeathCauseKeep, "the table fills to its cap");
    RecordDeathCause(1, Creature("K", 1, ""));
    Check(DeathCauseTable().size() == kDeathCauseKeep, "re-recording a kept victim does not evict");
    RecordDeathCause(kDeathCauseKeep + 1, Creature("K", 1, ""));
    {
        DeathCause out;
        Check(DeathCauseTable().size() == kDeathCauseKeep, "one past the cap keeps the table at the cap");
        Check(!TakeDeathCause(2, 1000, out), "the oldest record (victim 2, the first not re-recorded) is dropped");
        Check(TakeDeathCause(1, 1000, out), "the re-recorded victim 1 is kept");
        Check(TakeDeathCause(kDeathCauseKeep + 1, 1000, out), "the newest record is kept");
    }
    Reset();

    // ---- the death text ----
    {
        DeathCause c = Creature("Defias Pillager", 644, "Creature-0-1-2-644-0000000001");
        Check(DescribeDeath("Mtank", c, true, 1.26f, -3.0f, 40.0f) ==
                "Mtank killed by Defias Pillager (entry 644, guid Creature-0-1-2-644-0000000001) at 1.3 -3.0 40.0",
            "a creature killer: name, entry, guid and the position");
    }
    {
        DeathCause c;
        c.killerKnown = true;
        c.killerIsPlayer = true;
        c.killerName = "Mdps";
        c.killerGuid = "Player-1-2";
        Check(DescribeDeath("Mhealer", c, true, 0, 0, 0) == "Mhealer killed by Mdps (player, guid Player-1-2) at 0.0 0.0 0.0",
            "a player killer has no entry");
    }
    {
        DeathCause c = Creature("Hogger", 448, "");
        Check(DescribeDeath("Mtank", c, true, 0, 0, 0) == "Mtank killed by Hogger (entry 448, guid unknown) at 0.0 0.0 0.0",
            "the last-attacker fallback names the killer and says its guid is unknown");
    }
    {
        DeathCause c;
        Check(DescribeDeath("Mtank", c, true, 2, 2, 2) == "Mtank killed by unknown at 2.0 2.0 2.0", "no cause recorded: unknown");
    }
    {
        DeathCause c;
        c.environment = true;
        Check(DescribeDeath("Mtank", c, true, 0, 0, 0) == "Mtank killed by the environment at 0.0 0.0 0.0", "a fall or lava is the environment");
    }
    {
        DeathCause c = Creature("Hogger", 448, "g");
        Check(DescribeDeath("Mtank", c, false, 0, 0, 0) == "Mtank killed by Hogger (entry 448, guid g) at unknown",
            "a member the world cannot find: the position is unknown");
    }

    // ---- the cc text: the order plus the unit the mark went on, with its entry, name and low guid ----
    {
        Check(DescribeCcTarget("cc polymorph 45 Mage1", 10470, "Scholomance Neophyte", 0x6E) ==
                "cc polymorph 45 Mage1 on 10470 Scholomance Neophyte guid 6E",
            "a cc event names the marked unit: entry, name and low guid in hex");
        Check(DescribeCcTarget("cc polymorph 45 Mage1", 10470, "Scholomance Neophyte", 0xD7) ==
                "cc polymorph 45 Mage1 on 10470 Scholomance Neophyte guid D7",
            "two members of one entry are told apart by their low guid");
        Check(DescribeCcTarget("cc sap 6 Rogue2", 10470, "Scholomance Neophyte", 0x6E) ==
                "cc sap 6 Rogue2 on 10470 Scholomance Neophyte guid 6E",
            "any cc family keeps the order's text ahead of the unit");
    }

    // ---- the wipe rule ----
    Check(PartyWiped(5, 0, 0), "5 members, all dead: a wipe");
    Check(!PartyWiped(5, 0, 1), "5 members, one alive: no wipe");
    Check(PartyWiped(5, 2, 0), "5 members, 2 out of the world and 3 dead: a wipe");
    Check(!PartyWiped(5, 5, 0), "5 members, all out of the world (logout or between maps): no wipe");
    Check(!PartyWiped(0, 0, 0), "an empty party is no wipe");
    Check(PartyWiped(1, 0, 0), "a party of one, dead: a wipe");

    // ---- the seen-dead marks: an absent member keeps its mark, so a dead logout is no second death on return ----
    {
        std::set<std::string> const seen{ "Mtank", "Mdps" };
        std::set<std::string> const deadInWorld{ "Mhealer" };
        std::set<std::string> const absent{ "Mtank", "Mage" };
        std::set<std::string> const next = SeenDeadNext(seen, deadInWorld, absent);
        Check(next == (std::set<std::string>{ "Mtank", "Mhealer" }),
            "an absent member keeps its mark, a present dead one gets one, an absent one never seen dead gets none, a living member's goes");
        Check(!SeenDeadNext(seen, {}, {}).count("Mtank"), "a member back in the world alive drops its mark");
        Check(SeenDeadNext(seen, {}, { "Mtank" }).count("Mtank"), "a member out of the world keeps its mark");
    }
    // a member that leaves and comes back dead: its mark is still there, so the tick counts no second death (the Observe loop skips it)
    {
        std::set<std::string> const seen{ "Mtank" };
        std::set<std::string> const deadInWorld{};     // it is absent, so the facts list it in deadNames but not here
        std::set<std::string> const absent{ "Mtank" };
        Check(SeenDeadNext(seen, deadInWorld, absent).count("Mtank"), "the dead member absent keeps its mark");
    }

    // ---- the members that really left the world: a connected member between maps did not leave ----
    {
        std::set<std::string> const absent{ "Mtank", "Mhealer" };
        std::set<std::string> const connected{ "Mhealer" };
        Check(GoneFromWorld(absent, connected) == (std::set<std::string>{ "Mtank" }),
            "only the absent member the core no longer has connected left");
        Check(GoneFromWorld(absent, absent).empty(), "a zone-in or teleport of every member writes no left");
        Check(GoneFromWorld({}, {}).empty(), "nobody absent writes no left");
    }

    // ---- the left text ----
    Check(LeftWorldText("Mmage") == "member left the world: Mmage", "a member that left the world");

    // ---- one left event per absence: the tick and the logout hook share the mark ----
    {
        std::set<std::string> seen;
        Check(LeftOnce(seen, "Mmage"), "the first absence of a member writes the left event");
        Check(!LeftOnce(seen, "Mmage"), "a second read of the same absence writes none");
        Check(LeftOnce(seen, "Mtank"), "another member's absence is its own event");
        seen.erase("Mmage");    // the tick drops a member's mark once it is back in the world
        Check(LeftOnce(seen, "Mmage"), "a later absence writes a new left event");
        Check(!LeftOnce(seen, "Mtank"), "the other member's mark is untouched");
    }

    std::printf("%s: %d checks, %d failed\n", failures ? "FAIL" : "RESULT: PASS", checks, failures);
    return failures ? 1 : 0;
}
