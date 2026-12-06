"""Wiring pins for the dead lead's corpse regroup pack read (#904 review round 2).

tools/test_dungeon_run_policy.cpp proves the tick: no walk on an unread scan, no walk on a read that puts a pack by the
body or the way to it, the walk on a clear read, and the cap on a read that never answers. The pins here prove the glue
no standalone test can run:

  * the corpse read is its own request (Run::corpseScanWanted), serviced around the lead bot's body even when the lead
    is dead, and answered in the run's own guid handles;
  * its searcher is a living member (the lead is dead: the scan is keyed to the member's map and attack distance);
  * the policy gates the walk on that read (never on the flee chase's scan) and the movement-owner helper covers the
    summon paths and a route return a pause remembered.

Run: python3 -m unittest forever/tools/test_904_corpse_pack_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"


def repo(rel):
    return (ROOT / rel).read_text()


def text(rel):
    return (SRC / rel).read_text()


def block(source, marker, end_marker):
    start = source.index(marker)
    end = source.index(end_marker, start)
    return source[start:end]


class CorpsePackGlue(unittest.TestCase):
    def test_the_glue_answers_the_corpse_read_with_a_living_member_when_the_lead_is_dead(self):
        facts = text("host/run/TbRunFacts.cpp")
        read = block(facts, "void ReadCorpseFacts(", "fx::Config ReadConfig()")
        self.assertIn("for (Player* bot : c.bots)", read)
        self.assertIn("bot->IsAlive()", read)
        self.assertIn("ReadRunnerPacksImpl(searcher, ObjectGuid(), x, y, z, DungeonRun::kCorpseScanYd, packs)", read)
        self.assertIn("reach.guid = c.H(p.guid);", read)
        self.assertIn("f.corpseReach.push_back(reach);", read)
        self.assertIn("f.corpseRead = true;", read)
        call = block(facts, "// The corpse regroup's own pack read around the dead lead bot's body",
                     '// The stand pull\'s shot (#942')
        self.assertIn("rec.run.corpseScanWanted && c.lead->IsInWorld()", call)
        self.assertNotIn("c.lead->IsAlive()", call)  # the lead is dead: the read is serviced for it
        self.assertIn("ReadCorpseFacts(c, rec.run.corpseScanX, rec.run.corpseScanY, rec.run.corpseScanZ, f);", call)

    def test_the_policy_asks_for_its_own_read_and_never_reads_the_flee_scan(self):
        policy = repo("runtime/DungeonRunPolicy.h")
        tick = block(policy, "inline bool LeadCorpseTick(", "// The run's named events of this tick")
        self.assertIn("r.corpseScanWanted = true;", tick)
        self.assertIn("if (!f.corpseRead)", tick)
        self.assertIn("PackOnTheWay(r, f, f.corpseReach,", tick)
        self.assertNotIn("f.fleeReach", tick)
        # The shared distance rule samples the caller's own read, not one fixed field.
        way = block(policy, "inline bool PackOnTheWay(", "// Whether the glue's own read proves")
        self.assertIn("const std::vector<StandPackReach>& reach", way)
        self.assertIn("reach, pulled", way)
        # One movement owner per bot: the summon paths and a remembered route return count too.
        owner = block(policy, "inline bool MemberMovedByAnotherRule(", "inline void StartSummonWalk")
        self.assertIn("HasActiveSummonWalk(r, name)", owner)
        self.assertIn("r.routeReturnResume.count(name) > 0", owner)

    def test_the_walk_executor_checks_the_corpse_route_against_the_read(self):
        # The policy's straight-line test cannot see a stair's detour: the corpse read's live, unpulled packs travel to
        # the executor (Run::corpseWayPacks), which checks the route it really walks before queuing the `come`.
        policy = repo("runtime/DungeonRunPolicy.h")
        tick = block(policy, "inline bool LeadCorpseTick(", "// The run's named events of this tick")
        self.assertIn("r.corpseWayPacks.push_back(pack);", tick)
        self.assertIn("if (!FightPackPulled(r, f, pack.guid))", tick)
        orders = text("host/run/TbRunOrders.cpp")
        walk = block(orders, "OrderAnswer DoWalk(", "// One member's teleport of an approach skip")
        self.assertIn("order == ctx.runRec->run.leadCorpseOrder", walk)  # only the corpse walk itself, never a stale read
        self.assertIn("ctx.runRec->run.corpseWayPacks", walk)
        self.assertIn("ai::RunnerBesidePack(", walk)
        self.assertIn('Refuse("pack"', walk)
        # And its way must stay inside the read around the body, or no walk goes out blind.
        self.assertIn("DungeonRun::kFleeScanYd", walk)
        self.assertIn('Refuse("unread"', walk)


if __name__ == "__main__":
    unittest.main()
