#!/usr/bin/env python3
"""Wiring pins for the player raid tactics verbs (TBF #357).

The rules themselves are core-free and unit-tested (forever/tools/test_raid_tactics_pure.cpp); this file builds and runs
that test and pins the wiring that makes the verbs reach the game:
  * `.bot raid <sub>` is a player verb that routes to the same executor as `.bot action raid <sub>`;
  * the addon executor runs the raid kind after the toggle branch, and `raid status` answers before the
    `TortoiseBots.Orders.Tactical` gate (it is read-only) while tankface/douse sit behind it and behind one wait per
    requester;
  * the new host logic reads no database store and calls no legacy compat header, and it never changes a strategy;
  * no raid id is hard-coded outside the data file, its generated header and the test;
  * the generated douse header is current, the CSV keeps the Eternal row first, and `raid custom` stays out of the
    advertised intents.

Run:
    python3 -m unittest forever/tools/test_raid_tactics_wiring.py
    RAIDTACTICS_MUTATE=1 python3 forever/tools/test_raid_tactics_wiring.py   # each pin above must catch a hand edit
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]

PURE = ROOT / "forever/src/host/TbRaidTacticsPure.h"
HOST_H = ROOT / "forever/src/host/TbHostRaidTactics.h"
HOST = ROOT / "forever/src/host/TbHostRaidTactics.cpp"
ACTIONS = ROOT / "forever/src/host/TbAddonActions.cpp"
ACTIONS_PURE = ROOT / "forever/src/host/TbAddonActionsPure.h"
PLAYER_CMD = ROOT / "forever/src/host/player/TbPlayerCmd.cpp"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
CSV = ROOT / "forever/data/raid/douse.csv"
HEADER = ROOT / "forever/src/host/data/TbDouseData.gen.h"
PURE_TEST = ROOT / "forever/tools/test_raid_tactics_pure.cpp"

NEW_FILES = (PURE, HOST_H, HOST)

# The raid ids live in the data file and its generated header only.
RAID_ID = re.compile(r"(?<!\d)(?:17695[1-7]|17333|22754|409|249)(?!\d)")


def raid_branch_body(actions_src):
    start = actions_src.index("void HandleRaid(")
    end = actions_src.index("\n}\n", start)
    return actions_src[start:end]


def check_chat_verb(player_cmd_src):
    pattern = (r'verb == "raid"[^\n]*\n\s*return playerops::HandleAction\(player,\s*std::string\("raid "\)'
               r'\s*\+\s*std::string\(AfterFirstWord\(rest\)\)\)')
    if not re.search(pattern, player_cmd_src):
        raise AssertionError('.bot raid must route to playerops::HandleAction with the "raid " prefix')


def check_exec_branch(actions_src):
    raid = actions_src.index("if (Classify(intent) == ExecKind::Raid)")
    toggle = actions_src.index("if (Classify(intent) == ExecKind::Toggle)")
    if raid < toggle:
        raise AssertionError("the raid branch must run after the toggle branch")
    window = actions_src[raid:raid + 260]
    if "HandleRaid(requester, intent, scope, single, hadCandidates)" not in window:
        raise AssertionError("the raid branch must call HandleRaid with the built scope")


def check_status_before_gate(actions_src):
    body = raid_branch_body(actions_src)
    gate = body.index('if (sub != "status" && !tactics::Enabled())')
    status = body.index('if (sub == "status")')
    if gate > status:
        raise AssertionError("the tactical gate must stand before the status branch")
    if "HandleToggle" in body:
        raise AssertionError("the raid handler must not route a toggle")
    after_status = body[status:]
    end = after_status.index("std::int64_t const now")
    if "tactics::Enabled()" in after_status[:end]:
        raise AssertionError("raid status is read-only and must answer even when the orders are off")


def check_cooldown(actions_src):
    body = raid_branch_body(actions_src)
    if "if (!RaidCooldownOk(" not in body:
        raise AssertionError("tankface/douse must ask the per-requester cooldown")
    if "raidtactics::pure::CooldownOk" not in actions_src:
        raise AssertionError("the cooldown must use the tested pure rule")


def check_no_store_queries(source, name):
    for token in ("compat/", "Database", "QueryResult", "WorldDatabase", "CharacterDatabase"):
        if token in source:
            raise AssertionError("%s must not touch %s" % (name, token))


def check_no_strategy_change(source, name):
    for token in ("SetStrategy", "ChangeStrategy"):
        if token in source:
            raise AssertionError("%s must not change a strategy (%s)" % (name, token))


def check_no_raid_ids(source, name):
    found = RAID_ID.findall(source)
    if found:
        raise AssertionError("%s hard-codes raid id(s) %s; they belong in forever/data/raid/douse.csv"
                             % (name, ", ".join(found)))


def check_supported_intents(pure_src):
    intents = re.search(r"intents = \{(.*?)\};", pure_src, re.S).group(1)
    for token in ("raid status", "raid tankface", "raid douse"):
        if '"%s"' % token not in intents:
            raise AssertionError("%s must be advertised" % token)
    if "raid custom" in intents:
        raise AssertionError("raid custom must not be advertised")


def check_csv_order(text):
    lines = [line.strip() for line in text.splitlines() if line.strip() and not line.strip().startswith("#")]
    cells = [line.split(",") for line in lines][1:]
    rows = [(int(cell[0]), int(cell[1])) for cell in cells]
    if [item for item, _ in rows[:7]] != [22754] * 7:
        raise AssertionError("the Eternal Quintessence rows must come first")
    if [item for item, _ in rows[7:]] != [17333] * 7:
        raise AssertionError("the Aqual Quintessence rows must come second")
    objects = [176951, 176952, 176953, 176954, 176955, 176956, 176957]
    if [obj for _, obj in rows[:7]] != objects or [obj for _, obj in rows[7:]] != objects:
        raise AssertionError("the seven rune objects must be the same set for both items")


def build_and_run_pure(workdir):
    binary = pathlib.Path(workdir) / "test_raid_tactics_pure"
    built = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I.", "-Iforever/src", str(PURE_TEST),
                            "-o", str(binary)], cwd=str(ROOT), capture_output=True, text=True)
    if built.returncode != 0:
        raise AssertionError("the pure test does not build:\n" + built.stdout + built.stderr)
    ran = subprocess.run([str(binary)], cwd=str(ROOT), capture_output=True, text=True)
    if ran.returncode != 0 or "test_raid_tactics_pure:" not in ran.stdout:
        raise AssertionError("the pure test failed:\n" + ran.stdout + ran.stderr)
    return ran.stdout.strip()


class RaidTacticsWiring(unittest.TestCase):
    def test_pure_checks_run(self):
        with tempfile.TemporaryDirectory() as tmp:
            line = build_and_run_pure(tmp)
        self.assertIn("checks passed", line)

    def test_chat_verb(self):
        check_chat_verb(PLAYER_CMD.read_text())

    def test_exec_branch(self):
        check_exec_branch(ACTIONS.read_text())

    def test_status_before_gate(self):
        check_status_before_gate(ACTIONS.read_text())

    def test_cooldown(self):
        check_cooldown(ACTIONS.read_text())

    def test_new_files_are_native(self):
        for path in NEW_FILES:
            source = path.read_text()
            check_no_store_queries(source, path.name)
            check_no_strategy_change(source, path.name)
            check_no_raid_ids(source, path.name)

    def test_advertised_intents(self):
        check_supported_intents(ACTIONS_PURE.read_text())

    def test_generated_header_is_current(self):
        result = subprocess.run([sys.executable, str(ROOT / "forever/tools/gen_data_tables.py"), "--check"],
                                cwd=str(ROOT), capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("kDouseRows", HEADER.read_text())

    def test_csv_order(self):
        check_csv_order(CSV.read_text())

    def test_startup_index_in_the_slice(self):
        scripts = SCRIPTS.read_text()
        self.assertIn("TortoiseBots::raidtactics::BuildIndex();", scripts)
        self.assertIn('#include "host/TbHostRaidTactics.h"', scripts)


def mutation_proof():
    actions = ACTIONS.read_text()
    host = HOST.read_text()

    # 1. The cooldown call is dropped from the handler.
    mutated = actions.replace("if (!RaidCooldownOk(requester->GetGUID().GetCounter(), now))", "if (false)")
    try:
        check_cooldown(mutated)
        print("MUTATION NOT CAUGHT: cooldown", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: cooldown")

    # 2. A raid id is hard-coded in the host logic.
    try:
        check_no_raid_ids(host + "\nauto const rune = 176951;\n", "TbHostRaidTactics.cpp")
        print("MUTATION NOT CAUGHT: raid-id", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: raid-id")

    # 3. The status branch is put behind the tactical gate.
    status_block = '    if (sub == "status")\n    {\n'
    status_start = actions.index(status_block)
    inserted = status_block + ('        if (!tactics::Enabled())\n        {\n'
                               '            ReplyErr(requester, intent, "disabled", "TortoiseBots.Orders.Tactical is 0");\n'
                               '            return;\n        }\n')
    mutated = actions[:status_start] + inserted + actions[status_start + len(status_block):]
    try:
        check_status_before_gate(mutated)
        print("MUTATION NOT CAUGHT: gate", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: gate")
    return 0


if __name__ == "__main__":
    if "--mutate" in sys.argv or os.environ.get("RAIDTACTICS_MUTATE") == "1":
        sys.exit(mutation_proof())
    unittest.main(argv=[sys.argv[0]])
