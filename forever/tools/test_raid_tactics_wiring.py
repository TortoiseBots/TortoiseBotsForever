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


def function_body(source, signature):
    start = source.index(signature)
    end = source.index("\n}\n", start)
    return source[start:end]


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
    end = after_status.index("std::uint32_t const now")
    if "tactics::Enabled()" in after_status[:end]:
        raise AssertionError("raid status is read-only and must answer even when the orders are off")


def check_cooldown(actions_src):
    body = raid_branch_body(actions_src)
    if "if (!RaidCooldownOk(" not in body:
        raise AssertionError("tankface/douse must ask the per-requester cooldown")
    if "raidtactics::pure::CooldownOk" not in actions_src:
        raise AssertionError("the cooldown must use the tested pure rule")


def check_tankface_real_path(host_src):
    body = function_body(host_src, "Outcome TankFace(")
    # A missing navmesh tile comes back as PATHFIND_NORMAL | PATHFIND_NOT_USING_PATH with a straight two-point line: a
    # type test that only rejects NOPATH and INCOMPLETE accepts that fallback, and the tank walks across the gap.
    if "PATHFIND_NOT_USING_PATH" not in body:
        raise AssertionError("tankface must name the straight-line fallback it refuses")
    if "path.GetPathType() == PATHFIND_NORMAL" not in body:
        raise AssertionError("tankface must accept only a plain PATHFIND_NORMAL route")
    if "PathOk(path.GetPathLength(), straight, navigable)" not in body:
        raise AssertionError("the accepted route must be the one passed to the pure path rule")
    # The checked route itself must be the one walked. A destination-only order paths again at launch and after an
    # interrupt, and its generator takes the straight-line fallback the preflight just refused.
    if "MoveCharge(path" not in body:
        raise AssertionError("tankface must walk the accepted path points, not path to the landing again")
    if "MovePoint(" in body:
        raise AssertionError("MovePoint re-paths at launch and after an interrupt and loses the checked route")


def check_tankface_control(host_src):
    body = function_body(host_src, "Outcome TankFace(")
    # Fear, confusion and stun all set UNIT_STATE_CONTROLLED and a charm or possession means the bot is not its own; the
    # charge would replace the core's control movement at equal top priority, so the gate must read them through the
    # tested rule before it moves anything.
    if "pure::TankFaceAllowed(" not in body:
        raise AssertionError("tankface must ask the tested gate before it moves the tank")
    if "HasUnitState(UNIT_STATE_CONTROLLED)" not in body:
        raise AssertionError("tankface must refuse a tank under fear, confusion or stun")
    for token in ("bot->IsCharmed()", "bot->isPossessed()", "HasUnitState(UNIT_STATE_ROOT)"):
        if token not in body:
            raise AssertionError("tankface must refuse a tank that is not its own to walk (%s)" % token)


def check_douse_confirmation(host_src):
    body = function_body(host_src, "Outcome Douse(")
    # The rune is a button that re-arms: only the owning instance script's record says whether a rune is out, and only a
    # not-done -> done move counts. A button state, a spent item or a started cast is not proof.
    if "script->GetHeader() != tbdata::douse::kDouseInstanceHeader" not in body:
        raise AssertionError("douse must read the rune record only in the instance script that owns the ids")
    if "script->GetData(" not in body:
        raise AssertionError("douse must read the instance's own rune record")
    if "pure::RuneEligible(done(" not in body:
        raise AssertionError("douse must skip a rune the instance already records as done")
    if "pure::RuneDoused(doneBefore, done(pick.object))" not in body:
        raise AssertionError("douse counts a bot only through the instance record's not-done -> done change")
    for token in ("GetGoState()", "GetGameObject(runeGuid)", "HasAura(spellId)", "GetSpellHistory()",
                  "GetItemCount(pick.item, false) <"):
        if token in body:
            raise AssertionError("a transient button state, a vanished object or a started cast is not a douse (%s)" % token)


def check_refusal_details(actions_src):
    body = raid_branch_body(actions_src)
    if "outcome.detail" not in body:
        raise AssertionError("the ERR text must carry the refusal's own words")
    if "pure::RefusalText(" not in body:
        raise AssertionError("the refused bots' text must come from the tested rule")


def check_wrap_safe_clock(actions_src):
    body = raid_branch_body(actions_src)
    if "std::uint32_t const now = getMSTime();" not in body:
        raise AssertionError("the raid cooldown must keep getMSTime() 32 bits")
    if "int64_t" in body:
        raise AssertionError("a widened getMSTime() stamp is negative after the 49.7-day wrap")
    start = actions_src.index("bool RaidCooldownOk(")
    end = actions_src.index("\n}\n", start)
    cooldown = actions_src[start:end]
    if "getMSTimeDiff(" not in cooldown:
        raise AssertionError("the wait must be the core's wrap-safe getMSTimeDiff")
    if cooldown.count("pure::CooldownOk(getMSTimeDiff(") < 2:
        raise AssertionError("admission and pruning must both use the wrap-safe wait")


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

    def test_wrap_safe_clock(self):
        check_wrap_safe_clock(ACTIONS.read_text())

    def test_refusal_details(self):
        check_refusal_details(ACTIONS.read_text())

    def test_tankface_real_path(self):
        check_tankface_real_path(HOST.read_text())

    def test_tankface_control(self):
        check_tankface_control(HOST.read_text())

    def test_douse_confirmation(self):
        check_douse_confirmation(HOST.read_text())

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

    # 3. The tankface path test goes back to the NOPATH/INCOMPLETE check that accepts the straight-line fallback.
    mutated = host.replace("path.GetPathType() == PATHFIND_NORMAL",
                           "!(path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE))")
    try:
        check_tankface_real_path(mutated)
        print("MUTATION NOT CAUGHT: tankface-path", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: tankface-path")

    # 4. The checked route is thrown away for a destination-only order that paths again at launch.
    mutated = host.replace("bot->GetMotionMaster()->MoveCharge(path, bot->GetSpeed(MOVE_RUN));",
                           "bot->GetMotionMaster()->MovePoint(0, landing.x, landing.y, landZ, true);")
    if mutated == host:
        print("MUTATION NOT APPLIED: tankface-move", file=sys.stderr)
        return 1
    try:
        check_tankface_real_path(mutated)
        print("MUTATION NOT CAUGHT: tankface-move", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: tankface-move")

    # 5. The douse goes back to counting the rune button's transient state as success.
    mutated = host.replace("if (!pure::RuneDoused(doneBefore, done(pick.object)))",
                           "if (!pure::RuneDoused(rune->GetGoState() != GO_STATE_READY, true))")
    if mutated == host:
        print("MUTATION NOT APPLIED: douse-rune", file=sys.stderr)
        return 1
    try:
        check_douse_confirmation(mutated)
        print("MUTATION NOT CAUGHT: douse-rune", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: douse-rune")

    # 6. The refusal's detail is dropped from the ERR text again.
    mutated = actions.replace('outcome.code.empty() ? "failed" : outcome.code, outcome.detail });',
                              'outcome.code.empty() ? "failed" : outcome.code, std::string() });')
    if mutated == actions:
        print("MUTATION NOT APPLIED: refusal-detail", file=sys.stderr)
        return 1
    try:
        check_refusal_details(mutated)
        print("MUTATION NOT CAUGHT: refusal-detail", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: refusal-detail")

    # 7. The clock is widened to 64 bits again.
    mutated = actions.replace("std::uint32_t const now = getMSTime();",
                              "std::int64_t const now = static_cast<std::int64_t>(getMSTime());")
    try:
        check_wrap_safe_clock(mutated)
        print("MUTATION NOT CAUGHT: wrap-clock", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: wrap-clock")

    # 8. The cooldown goes back to a plain subtraction of the wrapped clock.
    mutated = actions.replace("pure::CooldownOk(getMSTimeDiff(found->second, now))",
                              "pure::CooldownOk(now - found->second)")
    try:
        check_wrap_safe_clock(mutated)
        print("MUTATION NOT CAUGHT: wrap-diff", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: wrap-diff")

    # 9. The status branch is put behind the tactical gate.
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

    # 10. The control gate stops reading the states the core owns, so a feared tank is ordered again.
    mutated = host.replace("bot->HasUnitState(UNIT_STATE_CONTROLLED) || bot->IsCharmed() || bot->isPossessed()",
                           "false")
    if mutated == host:
        print("MUTATION NOT APPLIED: tankface-control", file=sys.stderr)
        return 1
    try:
        check_tankface_control(mutated)
        print("MUTATION NOT CAUGHT: tankface-control", file=sys.stderr)
        return 1
    except AssertionError:
        print("MUTATION CAUGHT: tankface-control")
    return 0


if __name__ == "__main__":
    if "--mutate" in sys.argv or os.environ.get("RAIDTACTICS_MUTATE") == "1":
        sys.exit(mutation_proof())
    unittest.main(argv=[sys.argv[0]])
