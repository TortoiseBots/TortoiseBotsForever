"""Wiring pins for TBF #442: a roster transfer into a live run's party cannot take a bot another live run holds.

`SyncBinding` used to bind every commanded bot that appeared in the party mid-run. A bot transferred in from another
party's run kept that run's orders and temporary role, and the second run bound it too: two runs over one bot, and the
run that changed its role could put it back under the other one. The joiner path now asks the same hold question the
start asks (a live run's leader, the bots it bound, and the bots whose temporary role its end still has to put back).
`forever/tools/test_run_binding.cpp` proves the pure rule; this file pins the glue that no standalone test can run.

Run: python3 -m unittest forever/tools/test_run_442_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"


def text(rel):
    return (SRC / rel).read_text()


def block(source, marker, end_marker):
    start = source.index(marker)
    end = source.index(end_marker, start)
    return source[start:end]


class RosterTransferOwnership(unittest.TestCase):
    def test_the_joiner_bind_asks_who_holds_the_bot(self):
        run = text("host/run/TbRun.cpp")
        sync = block(run, "void SyncBinding(", "void BaselineOrders(")
        self.assertIn("if (boundByRun)\n            continue;", sync)
        self.assertIn("BindJoiner(!h3::CommanderGuid(slot.guid).IsEmpty(), HeldByOtherRun(rec, slot.guid))", sync)
        self.assertLess(sync.index("HeldByOtherRun(rec, slot.guid)"), sync.index("BindMember(rec, bot, lead);"))

    def test_the_hold_covers_every_way_a_live_run_holds_a_bot(self):
        run = text("host/run/TbRun.cpp")
        hold = block(run, "bool HeldByOtherRun(", "void SyncBinding(")
        self.assertIn("if (other == &rec || Ended(*other))", hold)
        self.assertIn("other->leader == bot || other->bound.count(bot)", hold)
        self.assertIn("for (RunRec::RoleChange const& change : other->roleChanges)", hold)
        self.assertIn("if (change.guid == bot)", hold)

    def test_the_rule_is_the_pure_one(self):
        pure = text("host/run/TbRunBindingPure.h")
        self.assertIn("inline bool BindJoiner(bool commanded, bool heldByLiveRun)", pure)
        self.assertIn("return commanded && !heldByLiveRun;", pure)
        run = text("host/run/TbRun.cpp")
        self.assertIn('#include "host/run/TbRunBindingPure.h"', run)


if __name__ == "__main__":
    unittest.main()
