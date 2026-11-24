#!/usr/bin/env python3
"""Wiring pins for #22 round 1: the raid-consumable table, the mode gate and the `.tb state` read-outs.

The Codex review of PR #291 found three holes this test keeps shut, and the pure rules are exercised by
forever/tools/test_raid_consumable_policy.cpp, which is built and run here (nothing else compiles it):
  * a config value outside 0, 1 and 2 is parsed by the policy and logged as an error: it stays off, so a typo never turns
    on the item-free casts (the old host formula mapped every value above 1 to free);
  * a free cast takes a category, not a generated row: the host asks the checked index for the row of the bot's own role
    and category, so a row the startup check dropped can never be cast or hand out the wrong buff;
  * a food or weapon slot a role has no item for is declared in the table and printed as `consnotcovered=`, so an
    incomplete role is never read as ready.

Run: python3 -m unittest forever/tools/test_raid_consumables_wiring.py
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
POLICY = "ai/playerbot/policy/raid/RaidConsumablePolicy.h"
POLICY_TEST = "forever/tools/test_raid_consumable_policy.cpp"
HOST = "forever/src/host/TbRaidConsumables.cpp"
HOST_H = "forever/src/host/TbRaidConsumables.h"
STATE = "forever/src/host/TbPartyState.cpp"
COMPAT_F = "forever/src/compat/TbCompat_RaidCons.h"
COMPAT_T = "ai/cmangos-compat-raidcons.h"
CSV = "forever/data/raid/consumables.csv"
CONF = "forever/conf/tortoisebots.conf.dist"


def read(rel):
    return (ROOT / rel).read_text()


def func(text, signature):
    """The text of the function whose definition line contains `signature` (up to its closing brace)."""
    i = text.index(signature)
    j = text.index("{", i)
    depth = 0
    for k in range(j, len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError("unbalanced braces after %r" % signature)


class RaidConsumablesWiring(unittest.TestCase):
    def test_the_pure_test_compiles_and_passes(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        exe = pathlib.Path(tempfile.mkdtemp()) / "test_raid_consumable_policy"
        build = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), str(ROOT / POLICY_TEST), "-o", str(exe)],
            capture_output=True, text=True, timeout=300)
        self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("0 failed", run.stdout)

    def test_the_policy_owns_the_mode_and_the_free_cast_choice(self):
        text = read(POLICY)
        self.assertIn("inline bool ModeFromInt(std::int32_t value, Mode& mode)", text)
        self.assertIn("mode = Mode::Off;\n    return false;", text)
        self.assertIn("inline RowView const* FreeCastRow(Role role, Category category, std::uint32_t level, bool held,",
                      text)
        self.assertIn("inline std::vector<std::uint8_t> NotCoveredCategories(Role role, NotCovered const* declared",
                      text)

    def test_the_config_value_is_parsed_by_the_policy_and_logged(self):
        body = func(read(HOST), "void LoadConfig()")
        self.assertIn("ai::raidcons::ModeFromInt(mode, config.mode)", body)
        self.assertIn("LOG_LEVEL_ERROR", body)
        self.assertIn("TortoiseBots.RaidConsumables = {} is not a mode", body)
        self.assertNotIn("? Mode::Free", body)

    def test_the_free_cast_takes_a_category_and_casts_an_index_row(self):
        self.assertIn("bool ApplyFree(Player* bot, ai::raidcons::Category category);", read(HOST_H))
        body = func(read(HOST), "bool ApplyFree(Player* bot, ai::raidcons::Category category)")
        self.assertIn("ai::raidcons::FreeCastRow(role, category, bot->GetLevel()", body)
        self.assertIn("indexViews.data()", body)
        # The generated table's cells never reach the casting boundary: a dropped row cannot be cast.
        self.assertNotIn("tbdata::raidcons::ConsumableRow", body)
        self.assertNotIn("CategoryFromWord", body)

    def test_the_index_views_are_built_with_the_index(self):
        body = func(read(HOST), "void BuildIndex()")
        self.assertIn("indexViews.clear();", body)
        self.assertIn("indexViews.push_back(view);", body)
        self.assertIn("indexViews.data()", func(read(HOST), "std::vector<std::string> MissingCategories(Player* bot)"))

    def test_the_state_read_out_names_the_uncovered_slots(self):
        state = read(STATE)
        self.assertIn('"consnotcovered"', state)
        self.assertIn("TortoiseBots::raidcons::NotCoveredCategories(bot)", state)
        self.assertIn("std::vector<std::string> NotCoveredCategories(Player* bot);", read(HOST_H))

    def test_the_compat_pair_takes_a_category(self):
        forever = read(COMPAT_F)
        turtle = read(COMPAT_T)
        self.assertIn("inline bool RaidConsApplyFreeCompat(Player* bot, int category)", forever)
        self.assertIn("inline bool RaidConsApplyFreeCompat(Player*, int)", turtle)
        self.assertIn("return false;", func(turtle, "inline bool RaidConsApplyFreeCompat(Player*, int)"))
        self.assertNotIn("RaidConsRowCompat", forever + turtle)

    def test_the_table_declares_the_uncovered_slots(self):
        text = read(CSV)
        section = text.split("role,category,reason\n", 1)
        self.assertEqual(len(section), 2, "the table has no not-covered section")
        lines = [line for line in section[1].splitlines() if line.strip() and not line.startswith("#")]
        self.assertEqual(len(lines), 4)
        for pair in ("tank,food,", "tank,weapon,", "ranged,weapon,", "healer,food,"):
            self.assertTrue(any(line.startswith(pair) for line in lines), pair)

    def test_the_conf_documents_the_modes_and_the_read_out(self):
        conf = read(CONF)
        self.assertIn("TortoiseBots.RaidConsumables = 0", conf)
        self.assertIn("A value outside 0, 1 and 2 is a config error", conf)
        self.assertIn("consnotcovered=", conf)


if __name__ == "__main__":
    unittest.main()
