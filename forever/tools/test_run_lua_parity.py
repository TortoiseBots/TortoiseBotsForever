#!/usr/bin/env python3
"""Parity pins: the Lua provider's run verbs and `.tb run` share ONE preflight.

A script acts with the server console's authority, not a player's: the provider calls the console's preflight with no handler, so
every player-only access rule (may this player control that bot?) passes exactly as it does for the console, while every check the
console still applies (bot exists and is a bot, the leader may lead bots, party/run state, plan loaded, battleground/instance rules,
an existing run on that party) is made once, in the same function, with the same refusal codes.

Run: python3 -m unittest forever/tools/test_run_lua_parity.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def text(rel):
    return (ROOT / rel).read_text()


RUN_H = text("forever/src/host/run/TbRun.h")
RUN_CPP = text("forever/src/host/run/TbRun.cpp")
RUN_CMDS = text("forever/src/host/run/TbRunCommands.cpp")
LUA = text("forever/src/host/TbLuaBots.cpp")
HOST = text("forever/src/host/TbH3.cpp")


def body_of(src, signature):
    at = src.index(signature)
    return src[at:src.index("\n}\n", at)]


class RunParity(unittest.TestCase):
    def test_one_preflight_is_declared_and_defined(self):
        self.assertIn("StartPreflight PreflightStart(", RUN_H)
        self.assertIn("bool PreflightRunControl(", RUN_H)
        body_of(RUN_CPP, "StartPreflight PreflightStart(")
        body_of(RUN_CPP, "bool PreflightRunControl(")

    def test_console_start_calls_the_shared_preflight(self):
        start = RUN_CMDS[RUN_CMDS.index('if (verb == "start")'):RUN_CMDS.index("// ---- status all ----")]
        self.assertIn("PreflightStart(handler", start)
        self.assertIn('return Fail(handler, args, "run", check.code, check.detail);', start)
        # No copy of the preflight in the command: the checks live in the one function.
        for token in ("MayLeadBots(", "CheckRunObserverAccess(", "CheckPartyLeadAccess(", "GetDungeonPlans()",
                      "FindPlan(", "ResolvePlacedStart("):
            self.assertNotIn(token, start, f"the console's start copies the preflight: {token}")

    def test_console_control_verbs_call_the_shared_preflight(self):
        tail = RUN_CMDS[RUN_CMDS.index("// ---- the verbs that name an existing run ----"):]
        self.assertIn("PreflightRunControl(handler, rec", tail)
        for token in ('if (verb == "stop")', "PauseRun(*rec, nowMs)", "ResumeRun(*rec, nowMs)"):
            self.assertIn(token, tail)
        # The one preflight runs before every control verb's action.
        self.assertLess(tail.index("PreflightRunControl(handler, rec"), tail.index('if (verb == "stop")'))
        # The read-only `decisions` verb keeps its own access check; the verbs that change the run must not carry a copy of the guard.
        control = tail[tail.index("// One preflight for every verb that changes an existing run"):]
        self.assertNotIn("CheckRunObserverAccess(", control)

    def test_provider_run_verbs_call_the_shared_preflight(self):
        start = body_of(LUA, "void submitRunStart(fl::OrderRequest const& order")
        self.assertIn("run::PreflightStart(", start)
        self.assertIn("nullptr, leader,", start)   # no player: the console's authority
        self.assertIn("refuseVerdict(verdict, check.code, check.detail);", start)
        self.assertLess(start.index("run::PreflightStart("), start.index("run::StartRun("))
        for sig, action in (("void submitRunStop(fl::OrderRequest const& order", "run::StopRun("),
                            ("void submitRunState(fl::OrderRequest const& order", "luabots::ApplyRunState(")):
            body = body_of(LUA, sig)
            self.assertIn("run::PreflightRunControl(nullptr,", body)
            self.assertIn("refuseVerdict(verdict, code, detail);", body)
            self.assertLess(body.index("run::PreflightRunControl(nullptr,"), body.index(action))
        # The provider carries no copy of the checks it must not make for itself (its comments may name the preflight's own calls).
        code = "\n".join(line.split("//")[0] for line in LUA.splitlines())
        for token in ("GetDungeonPlans", "run::FindPlan", "ResolveScriptStart", "ResolvePlacedStart", "MayLeadBots",
                      "CheckRunObserverAccess", "CheckPartyLeadAccess"):
            self.assertNotIn(token, code, f"the provider duplicates the preflight: {token}")

    def test_start_preflight_is_the_console_check_list_in_order(self):
        body = body_of(RUN_CPP, "StartPreflight PreflightStart(")
        checks = [
            "!leader || !leader->IsInWorld()",                   # bot exists (the console's FindOnline)
            "h3::IsHostBot(leader)",                             # and is a bot
            "h3::MayLeadBots(handler",                           # the leader may lead bots (the console, no sender: host bots only)
            "h3::CheckRunObserverAccess(handler, leader",        # the leader's own access rule
            "h3::CheckPartyLeadAccess(handler, leader",          # the party-lead rule
            "h3::CheckRunObserverAccess(handler, m",             # every host-bot member's access rule
            "ai::GetDungeonPlans()",                             # plan loaded
            "FindPlan(table, planName)",                         # the plan
            "facts::ResolvePlacedStart(*plan, from, fromValue",  # the placed step
        ]
        positions = []
        for token in checks:
            self.assertIn(token, body, f"the shared start preflight lost {token}")
            positions.append(body.index(token))
        self.assertEqual(positions, sorted(positions), "the shared start preflight reorders the console's checks")
        for code in ('"not-bot"', '"not-loaded"', '"no-plan"', '"no-step"'):
            self.assertIn(code, body + RUN_CPP[RUN_CPP.index("StartOutcome StartRun("):])

    def test_run_control_preflight_keeps_no_run_and_access(self):
        body = body_of(RUN_CPP, "bool PreflightRunControl(")
        no_run = body.index('"no-run"')
        access = body.index("h3::CheckRunObserverAccess(handler, rec->leader")
        self.assertLess(no_run, access)

    def test_every_refusal_code_is_the_same_for_both_callers(self):
        # case -> the one body both callers reach (the preflight, or the action both hand the request to).
        parity = {
            "start": {
                "not-bot": "PreflightStart", "not-loaded": "PreflightStart",
                "no-plan": "PreflightStart", "no-step": "PreflightStart",
                "foreign-bot": "PreflightStart", "foreign-lead": "PreflightStart",
                "not-leader": "StartRun", "group-raid": "StartRun", "group-bg": "StartRun", "group-too-large": "StartRun",
                "raid-map": "StartRun", "mixed-faction": "StartRun",
                "already-running": "StartRun",
                "wrong-map": "StartRun", "player-in-group": "StartRun", "no-tank": "StartCheck",
                "no-engine": "StartCheck", "bags": "StartRun", "loot-method": "StartRun",
            },
            "stop": {"no-run": "PreflightRunControl", "not-running": "StopRun",
                     "foreign-bot": "PreflightRunControl"},
            "pause": {"no-run": "PreflightRunControl", "not-running": "PauseRun",
                      "stopping": "PauseRun", "foreign-bot": "PreflightRunControl"},
            "resume": {"no-run": "PreflightRunControl", "not-running": "ResumeRun",
                       "not-paused": "ResumeRun", "stopping": "ResumeRun",
                       "player-in-group": "ResumeRun", "loot-method": "ResumeRun",
                       "foreign-bot": "PreflightRunControl"},
        }
        bodies = {
            "PreflightStart": body_of(RUN_CPP, "StartPreflight PreflightStart("),
            "PreflightRunControl": body_of(RUN_CPP, "bool PreflightRunControl("),
            "StartRun": body_of(RUN_CPP, "StartOutcome StartRun("),
            "StopRun": body_of(RUN_CPP, "StopOutcome StopRun("),
            "PauseRun": body_of(RUN_CPP, "StateOutcome PauseRun("),
            "ResumeRun": body_of(RUN_CPP, "StateOutcome ResumeRun("),
            "StartCheck": body_of(text("forever/src/host/run/TbRunOrders.cpp"), "bool StartCheck(ObjectGuid leader"),
        }
        for verb, cases in parity.items():
            for code, owner in cases.items():
                if code.startswith("foreign-"):
                    # The access codes are the guard's own: both callers pass them through unchanged from the one check.
                    self.assertIn("h3::CheckRunObserverAccess(", bodies[owner])
                    continue
                self.assertIn('"%s"' % code, bodies[owner], f"{verb}: {owner} lost the code {code}")

    def test_console_and_provider_use_the_same_preflight_signatures(self):
        self.assertIn("PreflightStart(handler, leader, leaderName,", RUN_CMDS)
        self.assertIn("nullptr, leader, runLabel(order.bot.guid), order.arg,", LUA)
        self.assertIn("PreflightRunControl(handler, rec, leaderName", RUN_CMDS)
        self.assertIn("PreflightRunControl(nullptr,", LUA)


if __name__ == "__main__":
    unittest.main()
