#!/usr/bin/env python3
"""Wiring pins for the downtime town errand (`.bot downtime`, host/TbHostDowntime.{h,cpp}).

The rules are in host/TbHostDowntimePure.h and proven by forever/tools/test_downtime_policy.cpp. This
file pins the seams a later edit could quietly unhook: the command reaches the host instead of the old
`unsupported` refusal, the engine's downtime gate forwards to it, the engine is paused and Think stands
down while the window walks the bot, the tick runs for owned bots, the config defaults and the docs.

Run:
  python3 -m unittest forever/tools/test_downtime_wiring.py
  python3 forever/tools/test_downtime_wiring.py --mutate
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


PLAYER_OPS = read("forever/src/host/player/TbPlayerOps.cpp")
STUBS = read("forever/src/slice/SliceLinkStubs.cpp")
BOTMGR = read("forever/src/TbBotMgr.cpp")
SCRIPTS = read("forever/src/TbScripts.cpp")
CONF = read("forever/conf/tortoisebots.conf.dist")
HOST_CPP = read("forever/src/host/TbHostDowntime.cpp")
HOST_H = read("forever/src/host/TbHostDowntime.h")
PURE = read("forever/src/host/TbHostDowntimePure.h")


def check_command(player_ops):
    if "unsupported" in player_ops.split("bool HandleDowntime")[1].split("}")[0]:
        raise AssertionError("HandleDowntime still refuses `unsupported`")
    if "downtime::Start(" not in player_ops:
        raise AssertionError("HandleDowntime must call tbhost::downtime::Start")


def check_stub(stubs):
    if "tbhost::downtime::IsActive" not in stubs:
        raise AssertionError("the DowntimeService::IsDowntimeActive stand-in must forward to the host")


def check_pause(botmgr):
    if "downtime::IsActive" not in botmgr:
        raise AssertionError("pauseEngineForErrand must include the downtime window")


def check_tick_owned(botmgr):
    if "bot.owned" not in botmgr or "downtime::Tick(" not in botmgr:
        raise AssertionError("the world tick must run downtime::Tick for owned bots")


def check_think_early_return(botmgr):
    active = botmgr.find("if (tbhost::downtime::IsActive(me->GetGUID()))")
    catchup = botmgr.find("bool const sameMap = me->GetMap() == master->GetMap();")
    want_party = botmgr.find("if (bot.wantParty)")
    if active < 0:
        raise AssertionError("Think must stand down while the bot is on its errands")
    if catchup < 0:
        raise AssertionError("the catch-up block moved; update this pin")
    if want_party < 0 or not want_party < active < catchup:
        raise AssertionError("Think's downtime return must sit after the master/party blocks and before the catch-up")


def check_config(conf):
    for key, value in (
        ("TortoiseBots.World.Downtime", "0"),
        ("TortoiseBots.World.Downtime.MaxDistance", "300"),
        ("TortoiseBots.World.Downtime.MaxMinutes", "15"),
    ):
        if f"{key} = {value}" not in conf:
            raise AssertionError(f"{key} must ship as {value}")


def check_scripts(scripts, botmgr):
    if "tbhost::downtime::LoadConfig(" not in botmgr:
        raise AssertionError("BotMgr::LoadConfig must read the downtime keys")
    if "tbhost::downtime::BuildIndex(" not in scripts:
        raise AssertionError("TbScripts must build the downtime index at world init")


def check_owner_gate(cpp):
    if "AddingOwnerBnetOf" not in cpp:
        raise AssertionError("the start must compare the requester's Battle.net account with the bot's adding owner")


def check_combat_gate(botmgr):
    window = botmgr.split("bool const pauseEngineForErrand")[1].split(";")[0]
    if "bot.owned && !me->IsInCombat() && tbhost::downtime::IsActive(guid)" not in window:
        raise AssertionError("the downtime pause must be off in combat")


def check_map_guard(cpp):
    if "window.mapId != bot->GetMapId()" not in cpp:
        raise AssertionError("a window must end when the bot lands on another map")


def check_repair_money(cpp):
    if "GetMoney() > 0" not in cpp:
        raise AssertionError("repair must need money as well as damage")


def check_no_sql_or_compat(cpp):
    for token in ("SELECT ", "INSERT ", "UPDATE ", "WorldDatabase", "CharacterDatabase", "compat/"):
        if token in cpp:
            raise AssertionError(f"TbHostDowntime.cpp must hold no SQL and no compat include ({token!r})")
    for name, text in (("TbHostDowntime.h", HOST_H), ("TbHostDowntimePure.h", PURE)):
        if "compat/" in text:
            raise AssertionError(f"{name} must not include a compat file")


class DowntimeWiring(unittest.TestCase):
    def test_command_reaches_the_host(self):
        check_command(PLAYER_OPS)
        self.assertIn("std::string Start(", HOST_H)

    def test_engine_gate_forwards(self):
        check_stub(STUBS)

    def test_engine_is_paused(self):
        check_pause(BOTMGR)
        check_combat_gate(BOTMGR)

    def test_tick_runs_for_owned_bots(self):
        check_tick_owned(BOTMGR)

    def test_think_stands_down_before_catch_up(self):
        check_think_early_return(BOTMGR)

    def test_config_defaults(self):
        check_config(CONF)

    def test_lifecycle_hooks(self):
        check_scripts(SCRIPTS, BOTMGR)
        self.assertIn("downtime::OnBotLogout", BOTMGR)
        self.assertIn("downtime::OnOwnerLogout", BOTMGR)

    def test_eligibility(self):
        check_owner_gate(HOST_CPP)
        check_repair_money(HOST_CPP)
        check_map_guard(HOST_CPP)

    def test_bounds(self):
        check_no_sql_or_compat(HOST_CPP)
        # One 20 yd search per arm, at most three destination probes.
        self.assertIn("kMaxCandidates", HOST_CPP)
        self.assertIn("20.0f", HOST_CPP)

    def test_docs_updated(self):
        self.assertNotIn("downtime` is refused", read("docs/play/commands/party-actions.md"))
        self.assertNotIn("Refused: the bot town errand", read("docs/play/commands/README.md"))
        self.assertIn("TortoiseBots.World.Downtime", read("docs/server/configuration.md"))


def mutations():
    return [
        ("command-still-refused", check_command, PLAYER_OPS.replace("downtime::Start(", "something::Else(")),
        ("stub-not-forwarding", check_stub, STUBS.replace("tbhost::downtime::IsActive", "false")),
        ("pause-ignores-window", check_pause, BOTMGR.replace("downtime::IsActive", "never")),
        ("think-after-catch-up", check_think_early_return,
         BOTMGR.replace("if (tbhost::downtime::IsActive(me->GetGUID()))", "if (false)")
             .replace("bool const sameMap = me->GetMap() == master->GetMap();",
                      "bool const sameMap = me->GetMap() == master->GetMap();\n    if (tbhost::downtime::IsActive(me->GetGUID())) return;")),
        ("config-default-on", check_config, CONF.replace("TortoiseBots.World.Downtime = 0", "TortoiseBots.World.Downtime = 1")),
        ("no-sql", check_no_sql_or_compat, HOST_CPP + "\n// SELECT 1;\n"),
        ("owner-gate-dropped", check_owner_gate, HOST_CPP.replace("AddingOwnerBnetOf", "0")),
        ("pause-in-combat", check_combat_gate, BOTMGR.replace("bot.owned && !me->IsInCombat() && tbhost::downtime::IsActive(guid)", "bot.owned && tbhost::downtime::IsActive(guid)")),
        ("repair-without-money", check_repair_money, HOST_CPP.replace("GetMoney() > 0", "GetMoney() >= 0")),
        ("map-guard-dropped", check_map_guard, HOST_CPP.replace("window.mapId != bot->GetMapId()", "false")),
    ]


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        failed = False
        for name, check, mutated in mutations():
            try:
                check(mutated)
            except AssertionError:
                print("MUTATION CAUGHT: " + name)
            else:
                print("ERROR: mutation survived: " + name, file=sys.stderr)
                failed = True
        sys.exit(1 if failed else 0)
    unittest.main(argv=[sys.argv[0]])
