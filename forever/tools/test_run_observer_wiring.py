#!/usr/bin/env python3
"""Wiring pins for proof-1 Part A (forever/docs/PROOF-1-NOTES.md). The narrow GM-observer exemption for `.tb run start|pause|resume|stop`:
one shared preflight (TbRun.cpp's `PreflightStart` / `PreflightRunControl`) asks CheckRunObserverAccess for the leader and every member,
and no other file may use it. The Lua provider reaches the same preflight with no handler, so a script gets the console's rule.

Run: python3 -m unittest forever/tools/test_run_observer_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
FOREVER = ROOT / "forever"


def text(rel):
    return (ROOT / rel).read_text()


class RunObserverWiring(unittest.TestCase):
    def test_start_preflight_uses_the_observer_guard(self):
        run = text("forever/src/host/run/TbRun.cpp")
        start = run[run.index("StartPreflight PreflightStart("):run.index("bool PreflightRunControl(")]
        self.assertIn("h3::CheckRunObserverAccess(handler, leader, code, detail)", start)
        self.assertIn("h3::CheckRunObserverAccess(handler, m, code, detail)", start)
        self.assertIn("h3::CheckPartyLeadAccess(handler, leader, code, detail)", start)

    def test_control_preflight_uses_the_observer_guard(self):
        run = text("forever/src/host/run/TbRun.cpp")
        control = run[run.index("bool PreflightRunControl("):run.index("StartOutcome StartRun(")]
        self.assertIn("h3::CheckRunObserverAccess(handler, rec->leader, code, detail)", control)
        self.assertIn('"no-run"', control)

    def test_the_commands_carry_no_copy_of_the_guard(self):
        # The `.tb run` handler parses and replies; the checks live in the one preflight both callers use.
        self.assertNotIn("CheckRunObserverAccess", text("forever/src/host/run/TbRunCommands.cpp"))
        for path in (FOREVER / "src/host/cmd").rglob("*"):
            if path.is_file() and path.suffix in (".cpp", ".h"):
                self.assertNotIn("CheckRunObserverAccess", path.read_text(), msg=str(path.relative_to(ROOT)))
    def test_the_commands_carry_no_copy_of_the_guard(self):
        # The `.tb run` handler parses and replies; the checks live in the one preflight both callers use.
        # The read-only `decisions` verb (#307) keeps its own check, so this pin allows exactly that one.
        cmds = text("forever/src/host/run/TbRunCommands.cpp")
        self.assertIn("PreflightStart(handler, leader, leaderName", cmds)
        self.assertIn("PreflightRunControl(handler, rec, leaderName, code, detail)", cmds)
        self.assertEqual(cmds.count("CheckRunObserverAccess"), 1)
        decisions = cmds[cmds.index('if (verb == "decisions")'):cmds.index('if (verb == "status")')]
        self.assertIn("h3::CheckRunObserverAccess(handler, leader, code, detail)", decisions)
        self.assertIn("h3::CheckFinishedRunAccess(handler, frozen, code, detail)", decisions)
        for path in (FOREVER / "src/host/cmd").rglob("*"):
            if path.is_file() and path.suffix in (".cpp", ".h"):
                self.assertNotIn("CheckRunObserverAccess", path.read_text(), msg=str(path.relative_to(ROOT)))
        run = text("forever/src/host/run/TbRun.cpp")
        self.assertEqual(run.count("CheckRunObserverAccess"), 3)   # start leader, start members, control

    def test_guard_rule(self):
        pure = text("forever/src/host/TbGuardPure.h")
        self.assertIn("ObserverMayControlRun(bool optionOn, bool senderIsGm, bool chainEndsAtPlayer)", pure)
        host = text("forever/src/host/TbH3.cpp")
        self.assertIn("CheckRunObserverAccess(ChatHandler* handler, Player const* bot", host)
        self.assertIn('sConfigMgr->GetBoolDefault("TortoiseBots.Run.GmObserver", true)', host)
        self.assertIn("SEC_GAMEMASTER", host)
        off = text("forever/src/host/TbH3Off.cpp")
        self.assertIn("bool CheckRunObserverAccess(", off)
        conf = text("forever/conf/tortoisebots.conf.dist")
        self.assertIn("TortoiseBots.Run.GmObserver = 1", conf)


if __name__ == "__main__":
    unittest.main()
