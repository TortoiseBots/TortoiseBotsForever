#!/usr/bin/env python3
"""Wiring pins for #351: a raid group may start a run on a raid map (AiPlayerbot.DungeonRunRaid).

The pure half is forever/src/host/run/TbRunRaidPure.h (checked by forever/tools/test_run_raid_check.cpp); this file pins where the run
start, the facts reader and the run record use it, and that nothing of the shared policy, the shared command list or the compat layer moved.

Run: python3 -m unittest forever/tools/test_run_raid_wiring.py        (or python3 forever/tools/test_run_raid_wiring.py --mutate)
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
RUN_CPP_PATH = ROOT / "forever/src/host/run/TbRun.cpp"
RUN_H_PATH = ROOT / "forever/src/host/run/TbRun.h"
FACTS_CPP_PATH = ROOT / "forever/src/host/run/TbRunFacts.cpp"
HEADER_PATH = ROOT / "forever/src/host/run/TbRunRaidPure.h"
CHECK_CPP = ROOT / "forever/tools/test_run_raid_check.cpp"

REFUSALS = ["group-bg", "group-raid", "group-too-large", "raid-map", "mixed-faction"]


def read(path):
    return path.read_text() if path.exists() else ""


RUN_CPP = read(RUN_CPP_PATH)
RUN_H = read(RUN_H_PATH)
FACTS_CPP = read(FACTS_CPP_PATH)
HEADER = read(HEADER_PATH)


def region(text, start, end):
    begin = text.index(start)
    return text[begin:text.index(end, begin)]


def start_run_body(run_cpp=None):
    return region(run_cpp if run_cpp is not None else RUN_CPP, "StartOutcome StartRun(", "StartOutcome StartPlayerLedRun(")


def check_group_kind_is_wired(run_cpp=None):
    """W1: the unconditional raid refusal is gone; the knob, the pure check and its five codes are in its place, before the role commit."""
    body = start_run_body(run_cpp)
    if re.search(r'if\s*\(\s*group->isRaidGroup\(\)\s*\)\s*\n\s*return refuse\("group-raid"', body):
        raise AssertionError("StartRun still refuses every raid group before anything else looks at it")
    if "sPlayerbotAIConfig.dungeonRunRaid" not in body:
        raise AssertionError("StartRun does not read AiPlayerbot.DungeonRunRaid")
    if "raidrun::CheckGroupKind(" not in body:
        raise AssertionError("StartRun does not call the raid group-kind check")
    prepare = body.index("CommitStartRoles(leader")
    for code in REFUSALS:
        literal = 'refuse("%s"' % code
        if literal not in body:
            raise AssertionError("StartRun lost the refusal " + code)
        if body.index(literal) >= prepare:
            raise AssertionError(code + " reads only the world: it goes before the role commit")


def check_record_flag(run_cpp=None):
    """W2: the record says the run is a raid run."""
    body = start_run_body(run_cpp)
    create = body.index("Create(")
    if "rec->raid = " not in body:
        raise AssertionError("StartRun never sets RunRec::raid")
    if body.index("rec->raid = ") < create:
        raise AssertionError("RunRec::raid is set before the record exists")


def check_facts_rollup(facts_cpp=None):
    """W3: the raid roll-up follows the party one, only for a raid run."""
    body = region(facts_cpp if facts_cpp is not None else FACTS_CPP, "void ReadParty(", "// Both objects stand on the SAME Map object")
    party = body.index("fx::RollUpParty(")
    if "fx::RollUpRaid(" not in body:
        raise AssertionError("ReadParty never rolls the raid facts up")
    rollup = body.index("fx::RollUpRaid(")
    if rollup < party:
        raise AssertionError("the raid roll-up comes before the party one: the raid floor would be overwritten")
    guard = body[party:rollup]
    if "raid" not in guard or "isRaidGroup()" not in body:
        raise AssertionError("ReadParty rolls a raid up without checking that the run is a raid run on a raid group")
    if not re.search(r"if\s*\([^)]*raid", guard):
        raise AssertionError("the raid roll-up is not guarded by a condition naming the raid flag")


def check_party_path_isolated(facts_cpp=None):
    """A party run reads no raid-only fact: the dead member's role reads are a raid run's."""
    body = region(facts_cpp if facts_cpp is not None else FACTS_CPP, "void ReadParty(", "// Both objects stand on the SAME Map object")
    dead = body.index("if (!e.alive)")
    block = body[dead:body.index("party.push_back(e);", dead)]
    if "IsTankMember(" not in block or "PlayerbotAI::IsHeal(" not in block:
        raise AssertionError("the dead member's role reads moved: update this pin")
    if "if (raidRun)" not in block:
        raise AssertionError("a dead party member gets role reads only a raid run needs: gate them on raidRun")


def check_los_shortcut(facts_cpp=None):
    """W4: a raid tick makes no healer line-of-sight query."""
    body = facts_cpp if facts_cpp is not None else FACTS_CPP
    at = body.index("m.healerSight = ")
    line_end = body.index("\n", at)
    line = body[at:line_end]
    if "IsWithinLOSInMapCompat" not in line:
        raise AssertionError("the healer sight read moved: update this pin")
    if "raid" not in line[:line.index("IsWithinLOSInMapCompat")]:
        raise AssertionError("the healer sight read runs on a raid tick: the raid flag must short-circuit it first")


def check_record_group(run_cpp=None):
    """W5: only a raid run's record carries the group kind, so party records stay byte-identical."""
    body = region(run_cpp if run_cpp is not None else RUN_CPP, "h3::Rec RunRecord(", "h3::Rec EventRecord(")
    if body.count('out.S("group"') != 1:
        raise AssertionError("RunRecord writes the group kind %d times" % body.count('out.S("group"'))
    if not re.search(r'if\s*\(rec\.raid\)\s*\n\s*out\.S\("group", "raid"\)\.N\("members"', body):
        raise AssertionError("the group kind and the member count are not one `if (rec.raid)` statement")


def check_player_led_unchanged(run_cpp=None):
    """W6: a player-led raid run is still refused by its own check."""
    body = region(run_cpp if run_cpp is not None else RUN_CPP, "StartOutcome StartPlayerLedRun(", "StopOutcome StopRun(")
    if "obs.raid" not in body or "DecideStart(" not in body:
        raise AssertionError("StartPlayerLedRun no longer hands its group facts to the player-led policy")


def check_boundaries():
    """W7: no compat file, no shared policy file, no DB query in the files this change touches."""
    def git(*args):
        return subprocess.run(["git", *args], cwd=str(ROOT), capture_output=True, text=True)

    if git("rev-parse", "--verify", "--quiet", "tbf/dev").returncode != 0:
        return "tbf/dev is not a ref here"
    # The branch's own change, not every commit tbf/dev took since it forked: the merge base is what the review reads.
    base = git("merge-base", "tbf/dev", "HEAD")
    if base.returncode != 0 or not base.stdout.strip():
        return "no merge base with tbf/dev"
    names = set()
    for args in (("diff", "--name-only", base.stdout.strip()), ("ls-files", "--others", "--exclude-standard")):
        out = git(*args)
        if out.returncode != 0:
            raise AssertionError("git %s failed: %s" % (" ".join(args), out.stderr.strip()))
        names.update(line.strip() for line in out.stdout.splitlines() if line.strip())
    for name in sorted(names):
        if name.startswith("forever/src/compat/"):
            raise AssertionError("a compat file changed: " + name)
        if name.startswith(("runtime/", "ai/", "commands/")):
            raise AssertionError("a shared file changed: " + name)
    for name in sorted(names):
        if not name.startswith("forever/src/host/"):
            continue
        text = read(ROOT / name)
        for token in ("WorldDatabase", "CharacterDatabase", "QueryResult"):
            if token in text:
                raise AssertionError("%s reads the database (%s)" % (name, token))
    return None


def _compiler():
    return shutil.which("g++") or shutil.which("c++")


def check_pure(header_text=None):
    gxx = _compiler()
    if not gxx:
        return "no C++ compiler"
    with tempfile.TemporaryDirectory() as tmp:
        args = [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra"]
        if header_text is not None:
            shadow = pathlib.Path(tmp) / "forever/src/host/run"
            shadow.mkdir(parents=True)
            (shadow / "TbRunRaidPure.h").write_text(header_text)
            args += ["-I", tmp]
        args += ["-I", str(ROOT), str(CHECK_CPP), "-o", str(pathlib.Path(tmp) / "test_run_raid_check")]
        build = subprocess.run(args, capture_output=True, text=True)
        if build.returncode != 0:
            raise AssertionError("test_run_raid_check.cpp does not compile:\n" + build.stderr[-3000:])
        run = subprocess.run([str(pathlib.Path(tmp) / "test_run_raid_check")], capture_output=True, text=True)
        if run.returncode != 0 or "RESULT: PASS" not in run.stdout:
            raise AssertionError("the raid run check failed:\n" + run.stdout + run.stderr)
    return None


class RaidStart(unittest.TestCase):
    def test_group_kind_check_is_wired(self):
        check_group_kind_is_wired()

    def test_record_flag(self):
        check_record_flag()

    def test_record_group_kind(self):
        check_record_group()

    def test_player_led_unchanged(self):
        check_player_led_unchanged()


class RaidFacts(unittest.TestCase):
    def test_raid_rollup_after_the_party_one(self):
        check_facts_rollup()

    def test_no_los_query_on_a_raid_tick(self):
        check_los_shortcut()

    def test_party_path_reads_no_raid_fact(self):
        check_party_path_isolated()


class Boundaries(unittest.TestCase):
    def test_no_compat_policy_or_database_touch(self):
        skipped = check_boundaries()
        if skipped:
            self.skipTest(skipped)


class PureCheck(unittest.TestCase):
    def test_pure_check_runs(self):
        skipped = check_pure()
        if skipped:
            self.skipTest(skipped)

    def test_header_is_pure(self):
        for core in ("Player.h", "ObjectGuid.h", "Define.h", "Group.h", "Map.h", "compat/"):
            if core in HEADER:
                raise AssertionError("the raid group-kind header carries " + core)
        if "namespace raidrun" not in HEADER:
            raise AssertionError("the raid group-kind check lives in namespace raidrun")


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        def swap_conditions(header):
            a, b = "if (o.isBg)", "if (o.isRaid && !o.knobOn)"
            return header.replace(a, "\x00").replace(b, a).replace("\x00", b)

        mutations = [
            ("knob-ignored", lambda: check_pure(HEADER.replace("!o.knobOn", "false"))),
            ("no-raid-rollup", lambda: check_facts_rollup(FACTS_CPP.replace("fx::RollUpRaid(", "fx::RollUpRaidDisabled("))),
            ("no-los-shortcut", lambda: check_los_shortcut(re.sub(r"raidRun \|\| ", "", FACTS_CPP, count=1))),
            ("bg-after-raid", lambda: check_pure(swap_conditions(HEADER))),
            ("dead-party-roles", lambda: check_party_path_isolated(
                re.sub(r"\n\s*if \(raidRun\)\n\s*\{\n", "\n", FACTS_CPP, count=1))),
        ]
        missed = 0
        for name, run in mutations:
            try:
                run()
            except AssertionError:
                print("mutate caught: " + name)
            else:
                print("MUTATE MISSED: " + name)
                missed += 1
        sys.exit(1 if missed else 0)
    unittest.main()
