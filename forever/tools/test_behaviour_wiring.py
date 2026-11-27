"""Pins for the player behaviour baselines (#278): the pure table against the aotc csv, the engine hooks, the
switch and the feed, and the counter store's JSON.

Run: python3 forever/tools/run_tools_tests.py test_behaviour
"""
import csv
import json
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever" / "src" / "host"
PURE = HOST / "TbBehaviourPure.h"
STATS_H = HOST / "TbBehaviourStats.h"
STATS_C = HOST / "TbBehaviourStats.cpp"
DASHBOARD = ROOT / "forever" / "src" / "TbDashboard.cpp"
CONF = ROOT / "forever" / "conf" / "tortoisebots.conf.dist"
DOCS = ROOT / "docs" / "server" / "dashboard.md"
CSV_PATH = ROOT / "forever" / "data" / "aotc" / "behaviour-stats.csv"
ENGINE = {
    "PlayerbotAI.cpp": ROOT / "ai" / "playerbot" / "PlayerbotAI.cpp",
    "UseItemAction.cpp": ROOT / "ai" / "playerbot" / "strategy" / "actions" / "UseItemAction.cpp",
    "UseItemAction.h": ROOT / "ai" / "playerbot" / "strategy" / "actions" / "UseItemAction.h",
    "MoveToTravelTargetAction.cpp": ROOT / "ai" / "playerbot" / "strategy" / "actions" / "MoveToTravelTargetAction.cpp",
    "RpgSubActions.cpp": ROOT / "ai" / "playerbot" / "strategy" / "actions" / "RpgSubActions.cpp",
}

# One table row per line, exactly: { "id", "name", "csv name", player pm, wired, "why" },
ROW_RE = re.compile(r'^\s*\{ "([a-z_]+)", "([^"]*)", "([^"]*)", (\d+), (true|false), "([^"]*)" \},?\s*$', re.MULTILINE)

TABLES = {
    "deaths": ("kDeathKinds", "death_cause_normal", 4),
    "trips": ("kTripKinds", "travel", 4),
    "items": ("kItemKinds", "consume", 7),
}

DRIVER = r'''
#include "host/TbBehaviourStats.h"

#include <cstdio>
#include <string>

int main()
{
    using namespace TortoiseBots::behaviour;
    std::printf("%s\n", BuildJson(7200).c_str());
    SetEnabled(true);
    NoteDeath(true, false, true, false, false);
    NoteDeath(true, false, false, false, false);
    NoteTrip(true, TFlight);
    NoteItem(true, ItemFacts{0, 7, false, false, ""});
    NoteItem(true, ItemFacts{0, 1, false, false, "healing potion"});
    NoteItem(false, ItemFacts{0, 1, false, false, "mana potion"});
    NoteCheatMeal(true, IFood);
    std::string const first = BuildJson(7200);
    NoteItem(false, ItemFacts{0, 7, false, false, ""});
    NoteCheatMeal(false, IDrink);
    std::string const second = BuildJson(7200);
    std::printf("%s\n%s\n", first.c_str(), second.c_str());
    return first == second ? 0 : 1;
}
'''

FAKE_LOG = """#pragma once
#define TC_LOG_INFO(...) do { } while (0)
#define TC_LOG_WARN(...) do { } while (0)
#define TC_LOG_ERROR(...) do { } while (0)
"""

FAKE_DEFINE = """#pragma once
#include <cstdint>
"""


def read(path):
    return path.read_text(encoding="utf-8")


def table_rows(declaration):
    text = read(PURE)
    start = text.index(declaration)
    end = text.index("} };", start)
    return ROW_RE.findall(text[start:end])


class Baseline(unittest.TestCase):
    def test_baseline_matches_csv(self):
        """The pure table and the aotc csv stay one data set: same names, same player per mille."""
        for group, (declaration, what, expected_count) in TABLES.items():
            rows = table_rows(declaration)
            self.assertEqual(len(rows), expected_count, f"{group}: one row per kind")
            by_csv = {row[2]: int(row[3]) for row in rows}
            with CSV_PATH.open(newline="", encoding="utf-8") as handle:
                published = [row for row in csv.DictReader(handle) if row["what"] == what]
            self.assertEqual(set(by_csv), {row["name"] for row in published}, f"{group}: names")
            for row in published:
                self.assertEqual(by_csv[row["name"]], round(float(row["pct"]) * 10),
                                 f"{group}/{row['name']}: player share is pct x 10")
        # The two kinds the engine cannot do on this build are rows, not omissions.
        wired = {row[0]: row[4] for row in table_rows("kTripKinds")}
        self.assertEqual(wired["summon"], "false")
        self.assertEqual(wired["portal"], "false")
        self.assertEqual(wired["flight"], "true")


class Hooks(unittest.TestCase):
    def test_hooks_once_each(self):
        """One call per event, at the named anchor; no second count in the action classes."""
        ai = read(ENGINE["PlayerbotAI.cpp"])
        self.assertEqual(ai.count("tbhost::behaviour::NoteDeath("), 1)
        death_at = ai.index("tbhost::behaviour::NoteDeath(")
        handled_at = ai.index("deathHandled_ = true;")
        stop_at = ai.index("StopMoving();", handled_at)
        self.assertLess(handled_at, death_at)
        self.assertLess(death_at, stop_at)

        items_cpp = read(ENGINE["UseItemAction.cpp"])
        self.assertEqual(items_cpp.count("tbhost::behaviour::NoteItem("), 1)
        note_at = items_cpp.index("tbhost::behaviour::NoteItem(")
        casts_at = items_cpp.index("if (successCasts > 0)")
        reset_at = items_cpp.index('RESET_AI_VALUE2(uint32, "item count", itemId);')
        self.assertLess(casts_at, note_at)
        self.assertLess(note_at, reset_at)
        self.assertEqual(items_cpp.count("tbhost::behaviour::NoteTrip(counted, tbhost::behaviour::THearth)"), 1)
        self.assertGreater(items_cpp.index("tbhost::behaviour::NoteTrip(counted, tbhost::behaviour::THearth)"),
                           items_cpp.index('logEvent(ai, "UseHearthStoneAction"'))

        items_h = read(ENGINE["UseItemAction.h"])
        self.assertEqual(items_h.count("tbhost::behaviour::NoteCheatMeal("), 6)
        branch_re = re.compile(r"if \(ai->HasCheat\(BotCheatMask::item\)\)\n(.*?)\n            \}", re.DOTALL)
        branches = branch_re.findall(items_h)
        self.assertEqual(len(branches), 2, "DrinkAction and EatAction each have one cheat branch")
        self.assertEqual([branch.count("tbhost::behaviour::NoteCheatMeal(") for branch in branches], [3, 3])

        taxi = read(ENGINE["MoveToTravelTargetAction.cpp"])
        self.assertEqual(taxi.count("tbhost::behaviour::NoteTrip(counted, tbhost::behaviour::TFlight)"), 1)
        self.assertGreater(taxi.index("tbhost::behaviour::NoteTrip(counted, tbhost::behaviour::TFlight)"),
                           taxi.index('logEvent(ai, "TaxiFlight"'))

    def test_every_behaviour_enum_is_qualified(self):
        """The store's kinds live in tbhost::behaviour; an engine hook that passes one unqualified does not build."""
        names = ("TFlight", "THearth", "TSummon", "TPortal",
                 "IDrink", "IFood", "IHealthPotion", "IBandage", "IManaPotion", "IElixir", "IHealthstone")
        bare = re.compile(r"(?<!tbhost::behaviour::)\b(?:" + "|".join(names) + r")\b")
        for name in ENGINE:
            for index, line in enumerate(read(ENGINE[name]).splitlines(), 1):
                self.assertIsNone(bare.search(line), f"{name}:{index}: {line.strip()}")

    def test_every_autonomous_taxi_activation_counts_one_flight(self):
        """A flight is a successful taxi activation by a counted bot: the travel-target and RPG routes each record one.
        The companion route requires an active player master, so it is not a counted bot and records none."""
        for name in ("MoveToTravelTargetAction.cpp", "RpgSubActions.cpp"):
            text = read(ENGINE[name])
            activations = text.count("ActivateTaxiPathTo(")
            flights = text.count("tbhost::behaviour::NoteTrip(counted, tbhost::behaviour::TFlight)")
            self.assertGreater(activations, 0, f"{name}: the anchor moved")
            self.assertEqual(flights, activations, f"{name}: one flight recorded per taxi activation")
            self.assertGreater(text.index("tbhost::behaviour::NoteTrip(counted, tbhost::behaviour::TFlight)"),
                               text.index("ActivateTaxiPathTo("))

        companion = read(ENGINE["PlayerbotAI.cpp"])
        self.assertEqual(companion.count("ActivateTaxiPathTo("), 1)
        self.assertNotIn("NoteTrip(", companion,
                         "the companion flight has an active player master, so a flight there would never count")

    def test_cheat_meal_kinds_follow_the_aura(self):
        """A combined meal records the kind of the aura it adds: 24005 is food, 24355 is drink."""
        kinds = {"24005": "IFood", "24355": "IDrink"}
        lines = read(ENGINE["UseItemAction.h"]).splitlines()
        seen = 0
        for index, line in enumerate(lines):
            match = re.search(r"NoteCheatMeal\(counted, (?:tbhost::behaviour::)?(I\w+)\)", line)
            if not match:
                continue
            aura = next((found for back in range(index - 1, -1, -1)
                         for found in re.findall(r"\b(24005|24355)\b", lines[back])), None)
            self.assertIsNotNone(aura, f"{index + 1}: no aura above the meal")
            self.assertEqual(match.group(1), kinds[aura],
                             f"UseItemAction.h:{index + 1}: {aura} is not {match.group(1)}")
            seen += 1
        self.assertEqual(seen, 6)

    def test_death_killer_feed(self):
        """The death hook classifies from the AI's last killer, so the slice host feeds it at death and keeps the last
        attacker for the Spirit of Redemption fallback."""
        scripts = read(ROOT / "forever" / "src" / "TbScripts.cpp")
        unit = scripts[scripts.index("class tortoisebots_unit"):]
        unit = unit[:unit.index("\n};")]
        # The unit script must not include the AI itself: TbScripts compiles in both builds and the AI exists only in the
        # slice build. The feed is a slice host call like the alt-bot death hook beside it.
        for want in ("tbhost::botai::NoteDamager(victim, attacker);", "tbhost::botai::NoteKiller(victim, killer);"):
            self.assertEqual(unit.count(want), 1, f"TbScripts.cpp: {want}")
            before = unit[:unit.index(want)]
            self.assertIn("TORTOISEBOTS_SLICE1", before[before.rindex("#if"):],
                          f"TbScripts.cpp: {want} is outside the slice-1 guard")
        self.assertLess(unit.index("tbhost::botai::NoteKiller(victim, killer);"),
                        unit.index("TortoiseBots::cmd::NoteDeath("))
        self.assertNotIn("PlayerbotAI.h", scripts)

        feed = read(HOST / "TbHostBehaviourFeed.cpp")
        for want in ("ai->NoteDamager(attacker);", "ai->SetLastKiller(killer);"):
            self.assertEqual(feed.count(want), 1, f"TbHostBehaviourFeed.cpp: {want}")

    def test_no_database_no_core_headers(self):
        """The new files stay free of the database, the engine and the module's compats."""
        for path in (PURE, STATS_H, STATS_C):
            text = read(path)
            for banned in ("WorldDatabase", "CharacterDatabase", "LoginDatabase", "HotfixDatabase",
                           "PreparedStatement", "->Query(", ".Query("):
                self.assertNotIn(banned, text, f"{path.name}: {banned}")
            for line in text.splitlines():
                if not line.startswith("#include"):
                    continue
                for banned in ('"ai/', '"Player.h"', '"Item.h"', '"ObjectMgr.h"'):
                    self.assertNotIn(banned, line, f"{path.name}: {line.strip()}")


class Wiring(unittest.TestCase):
    def test_switch_and_feed(self):
        """The key is read on the reload path, the block rides SERVER_INFO, nothing else moves."""
        dashboard = read(DASHBOARD)
        self.assertIn('GetBoolDefault("TortoiseBots.Dashboard.Behaviour", true)', dashboard)
        self.assertIn('\\"behaviour\\":', dashboard)
        start = dashboard.index("void SendServerInfo()")
        self.assertLess(start, dashboard.index('\\"behaviour\\":'))
        self.assertIn("constexpr int ProtocolVersion = 12;", dashboard)
        self.assertIn("TortoiseBots.Dashboard.Behaviour", read(CONF))
        self.assertIn("TortoiseBots.Dashboard.Behaviour", read(DOCS))
        # Every event hook is engine-only: the option-OFF build must keep the store off, or it would draw a zero
        # panel and, after an hour, name potions no bot could have been counted using.
        load = dashboard[dashboard.index("void LoadConfig()"):]
        load = load[:load.index('GetIntDefault("TortoiseBots.Dashboard.IntervalMs"')]
        self.assertIn("#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1", load)
        self.assertIn("SetEnabled(false);", load)

    def test_json_shape(self):
        """The store's JSON: empty while off, and a counted=False call changes nothing."""
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory() as tmp:
            work = pathlib.Path(tmp)
            (work / "fakes").mkdir()
            (work / "fakes" / "Log.h").write_text(FAKE_LOG, encoding="utf-8")
            (work / "fakes" / "Define.h").write_text(FAKE_DEFINE, encoding="utf-8")
            driver = work / "driver.cpp"
            driver.write_text(DRIVER, encoding="utf-8")
            exe = work / "driver"
            build = subprocess.run([gxx, "-std=c++17", "-O1", "-Wall", "-Wextra",
                                    "-I", str(ROOT / "forever" / "src"), "-I", str(work / "fakes"),
                                    str(driver), str(STATS_C), "-o", str(exe)],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            lines = run.stdout.splitlines()
            self.assertEqual(lines[0], "", "a disabled store sends no block")
            info = json.loads(lines[-1])
            # counted_s moves with the wall clock; the rest of the block must not.
            strip = lambda text: re.sub(r'"counted_s":\d+', '"counted_s":0', text)
            self.assertEqual(strip(lines[1]), strip(lines[2]), "a counted=False call must change nothing")
            for key in ("groups", "far_off", "use_check", "unknown_deaths", "cheat_meals", "source", "since",
                        "counted_s"):
                self.assertIn(key, info)
            self.assertEqual([group["id"] for group in info["groups"]], ["deaths", "trips", "items"])
            self.assertEqual(info["unknown_deaths"], 1)
            self.assertEqual(info["cheat_meals"], 1)
            kinds = {kind["id"]: kind for kind in info["groups"][2]["kinds"]}
            self.assertEqual(kinds["bandage"]["bots"], 1)
            self.assertEqual(kinds["bandage"]["player_pm"], 70)
            self.assertEqual(kinds["bandage"]["verdict"], "too_few")
            self.assertEqual(info["far_off"], [])
            self.assertEqual(info["use_check"]["bandage"], 1)
            self.assertEqual(info["use_check"]["health_potion"], 1)
            self.assertEqual(info["use_check"]["mana_potion"], 0)
            # The use check counts from the switch, not from world uptime: 7200 s of uptime on a tally seconds old
            # must not report a kind as missing.
            self.assertEqual(info["use_check"]["checked"], 0)
            self.assertEqual(info["use_check"]["missing"], [])

    def test_pure_maths_is_compiled_and_run(self):
        """The verdict and classifier maths has its own binary; compile and run it, so it cannot rot unexecuted."""
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_behaviour_pure"
            build = subprocess.run([gxx, "-std=c++17", "-O1", "-Wall", "-Wextra",
                                    "-I", str(ROOT / "forever" / "src"),
                                    str(ROOT / "forever" / "tools" / "test_behaviour_pure.cpp"), "-o", str(exe)],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("checks passed", run.stdout)


if __name__ == "__main__":
    unittest.main()
