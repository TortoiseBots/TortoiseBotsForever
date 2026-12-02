#!/usr/bin/env python3
"""Pins for the ForeverCore 0.1.40 compatibility slice.

The core moved to 0.1.40 (forever-bots). Three of its changes touch the module, and nothing else in the tree checks
that the module answers them:

  1 the core's world file 2026_10_31_20_world_forever_hire_brokers.sql spawns PlayerbotV2's sellsword brokers on the
    spots our <Mercenary Hire> recruiters already stand on. Our world migration deletes exactly those (guid, entry)
    spawn rows and nothing else, and the delete is a no-op on a 0.1.39.1 database, which records the file: the core
    update comes later and the updater skips ours as unchanged, so the same pairs also go at world start
    (host/TbCoreHireBrokers.h). The upgrade-order tests below stage both orders;
  2 0.1.40's Player::PruneDeadLootViews must run before every walk of GetAELootView. The 0.1.39.1 headers have no
    such member, so the call sits behind a compile-time check that has to stay dependent (tools/test_loot_view_compat.cpp
    builds and runs both shapes);
  3 a SIGTERM stop sets World::IsStopped without IsShuttingDown, and the alt-bot slot restore must not log a pool bot
    back in during it.

Run:
  python3 -m unittest forever/tools/test_core_0140_compat.py
  FOREVERCORE_DIR=/path/to/ForeverCore python3 forever/tools/test_core_0140_compat.py   # also compares the row list
"""
import os
import pathlib
import re
import sqlite3
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MIGRATION = ROOT / "forever/sql/world/2026_12_01_00_tortoisebots_core_hire_brokers_off.sql"
RECRUITERS = ROOT / "forever/sql/world/2026_11_25_01_tortoisebots_hire_recruiters.sql"
COMPAT = ROOT / "forever/src/host/TbLootViewCompat.h"
COMPAT_TEST = ROOT / "tools/test_loot_view_compat.cpp"
LOOT_HELPERS = ROOT / "forever/src/host/TbLootHelpers.h"
FISHING = ROOT / "forever/src/host/TbHostFishing.cpp"
ALTBOTS = ROOT / "forever/src/host/TbHostAltBots.cpp"
BROKER_START_PASS = ROOT / "forever/src/host/TbCoreHireBrokers.h"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
# The core's own file, by the name the updater records: the world-start pass covers the upgrade its skip leaves behind.
CORE_BROKERS_FILE_NAME = "2026_10_31_20_world_forever_hire_brokers.sql"

# The (guid, entry) rows 2026_10_31_20_world_forever_hire_brokers.sql inserts: 30 sellsword captains, six veteran
# recruiters, three black-market brokers (spawn guids 61100000-61100038).
CORE_BROKER_ROWS = (
    [(61100000 + i, 6110000 + i) for i in range(30)]
    + [(61100030 + i, 6110100 + i) for i in range(6)]
    + [(61100036 + i, 6110200 + i) for i in range(3)]
)
# A spawn of the broker guid range the core file does not insert: the Westfall sellsword.
WESTFALL = (61100039, 6110030)


def read(path):
    return path.read_text(encoding="utf-8")


def statements(text):
    """The migration's SQL statements, comments removed."""
    body = "\n".join(line for line in text.splitlines() if not line.strip().startswith("--"))
    return [part.strip() for part in body.split(";") if part.strip()]


def recruiter_guids(text):
    return {int(m.group(1)) for m in re.finditer(r"^\((4\d{6}),", text, re.MULTILINE)}


class BrokerMigration(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = read(MIGRATION)
        cls.sql = statements(cls.text)

    def test_deletes_only_the_core_files_own_guid_entry_pairs(self):
        self.assertEqual(len(self.sql), 1, "the migration owns exactly one statement")
        m = re.fullmatch(r"DELETE FROM `creature` WHERE \(`guid`, `id`\) IN \((.*)\)", self.sql[0], re.S)
        self.assertIsNotNone(m, self.sql[0])
        pairs = [(int(a), int(b)) for a, b in re.findall(r"\((\d+), (\d+)\)", m.group(1))]
        self.assertEqual(pairs, CORE_BROKER_ROWS)

    def test_leaves_the_core_templates_and_every_other_spawn_alone(self):
        self.assertNotIn("creature_template", self.sql[0], "only spawn rows go; the core's templates stay")
        self.assertNotIn("gossip", self.sql[0])
        self.assertNotIn(str(WESTFALL[0]), self.sql[0], "the Westfall sellsword keeps its spawn")
        self.assertNotIn("4000", self.sql[0], "our recruiter guids are never named")

    def test_applied_twice_is_a_noop_and_our_recruiters_survive(self):
        db = sqlite3.connect(":memory:")
        db.execute("CREATE TABLE `creature` (`guid` INTEGER PRIMARY KEY, `id` INTEGER)")
        # A broker-range guid reused for an unrelated creature must survive the pair-matched delete.
        reused = (CORE_BROKER_ROWS[20][0], 12345)
        for guid, entry in CORE_BROKER_ROWS:
            if (guid, entry) != CORE_BROKER_ROWS[20]:
                db.execute("INSERT INTO `creature` VALUES (?, ?)", (guid, entry))
        recruiters = recruiter_guids(read(RECRUITERS))
        self.assertEqual(len(recruiters), 55)
        for guid in sorted(recruiters):
            db.execute("INSERT INTO `creature` VALUES (?, ?)", (guid, 1000000))
        for guid, entry in [WESTFALL, reused, (12345, 6110000)]:
            db.execute("INSERT INTO `creature` VALUES (?, ?)", (guid, entry))

        for statement in self.sql:
            db.execute(statement)
        first = sorted(db.execute("SELECT `guid`, `id` FROM `creature`"))
        expected = sorted([(guid, 1000000) for guid in recruiters] + [WESTFALL, reused, (12345, 6110000)])
        self.assertEqual(first, expected)

        for statement in self.sql:
            db.execute(statement)
        self.assertEqual(sorted(db.execute("SELECT `guid`, `id` FROM `creature`")), first,
                         "a second application changes nothing")

    def test_is_a_noop_on_a_database_without_the_brokers(self):
        db = sqlite3.connect(":memory:")
        db.execute("CREATE TABLE `creature` (`guid` INTEGER PRIMARY KEY, `id` INTEGER)")
        recruiters = recruiter_guids(read(RECRUITERS))
        for guid in sorted(recruiters):
            db.execute("INSERT INTO `creature` VALUES (?, ?)", (guid, 1000000))
        reused = (CORE_BROKER_ROWS[0][0], 12345)
        db.execute("INSERT INTO `creature` VALUES (?, ?)", reused)
        before = sorted(db.execute("SELECT `guid`, `id` FROM `creature`"))
        for statement in self.sql:
            db.execute(statement)
        self.assertEqual(sorted(db.execute("SELECT `guid`, `id` FROM `creature`")), before)


@unittest.skipUnless(os.environ.get("FOREVERCORE_DIR"), "set FOREVERCORE_DIR to compare against the core's file")
class BrokerRowsMatchTheCoreFile(unittest.TestCase):
    def test_core_insert_and_our_delete_list_the_same_pairs(self):
        core_file = pathlib.Path(os.environ["FOREVERCORE_DIR"]) / \
            "sql/custom/world/2026_10_31_20_world_forever_hire_brokers.sql"
        if not core_file.exists():
            self.skipTest("the core checkout has no %s" % core_file.name)
        inserted = [(int(g), int(e)) for g, e in re.findall(r"^\((\d{8}),(\d{7}),", read(core_file), re.MULTILINE)]
        self.assertEqual(inserted, CORE_BROKER_ROWS)


def start_pass_pairs(text):
    """The (spawn, entry) rows the module's world-start pass deletes, in its own table."""
    return [(int(a), int(b)) for a, b in re.findall(r"\{\s*(\d{8}),\s*(\d{7})\s*\}", text)]


def updater_pass(db, recorded, files):
    """One world-database updater run: every available file by name, applied when its name is new or its text changed.

    The module's directory is outside the fork's later-custom-file replay chain, so a file the database already holds
    with the same text is skipped (UpdateFetcher.cpp), and that is the whole reason a migration that deleted nothing on
    the old core never runs again on the new one.
    """
    for name in sorted(files):
        text = files[name]
        if recorded.get(name) == text:
            continue
        for statement in statements(text):
            db.execute(statement)
        recorded[name] = text


def skeletons():
    """A copy of the test databases' rows: the spawn table, our 55 recruiter spawns and the two spawns of the core's
    guid range that are not broker rows."""
    db = sqlite3.connect(":memory:")
    db.execute("CREATE TABLE `creature` (`guid` INTEGER PRIMARY KEY, `id` INTEGER)")
    for guid in sorted(recruiter_guids(read(RECRUITERS))):
        db.execute("INSERT INTO `creature` VALUES (?, ?)", (guid, 1000000))
    reused = (61100050, 12345)   # a spawn in the brokers' guid range that the core file does not insert
    for guid, entry in [WESTFALL, reused]:
        db.execute("INSERT INTO `creature` VALUES (?, ?)", (guid, entry))
    return db


def spawns(db):
    return sorted(tuple(row) for row in db.execute("SELECT `guid`, `id` FROM `creature`"))


def broker_rows(db):
    return sorted(set(spawns(db)) & set(CORE_BROKER_ROWS))


def apply_start_pass(db, pairs):
    """The world-start pass's delete, as the module builds it from its pair table."""
    db.execute("DELETE FROM `creature` WHERE (`guid`, `id`) IN (" + ", ".join("(%d, %d)" % pair for pair in pairs) + ")")


# What the core's file leaves in a world database when the updater applies it (it inserts the 39 spawn rows).
CORE_BROKERS_FILE = "INSERT INTO `creature` (`guid`, `id`) VALUES " + \
    ", ".join("(%d, %d)" % pair for pair in CORE_BROKER_ROWS) + ";\n"


class UpgradeOrder(unittest.TestCase):
    """The migration's no-op is recorded before the core's file inserts a single row.

    Our files and the core's are applied by the same updater but at different moments: a 0.1.39.1 server applies our
    delete first (it removes nothing, and the file is recorded), and the move to 0.1.40 applies the core's new file
    while ours is skipped as unchanged. The module's world-start pass must delete the same exact pairs after the core's
    update, in both orders and on a database whose migration did delete what it could.
    """

    def setUp(self):
        self.pairs = start_pass_pairs(read(BROKER_START_PASS))
        self.assertEqual(sorted(self.pairs), sorted(CORE_BROKER_ROWS),
                         "the world-start pass deletes exactly the core file's own (guid, entry) rows")

    def test_an_upgrade_from_0_1_39_1_removes_the_brokers_the_skipped_migration_missed(self):
        db = skeletons()
        before = spawns(db)
        recorded = {}
        # 0.1.39.1: the module's file is applied and recorded; the core's brokers do not exist yet.
        updater_pass(db, recorded, {MIGRATION.name: read(MIGRATION)})
        self.assertEqual(spawns(db), before, "the migration deletes nothing on the old core")
        # 0.1.40: the core's file is new and inserts the brokers; ours is skipped (same name, same text).
        updater_pass(db, recorded, {CORE_BROKERS_FILE_NAME: CORE_BROKERS_FILE, MIGRATION.name: read(MIGRATION)})
        self.assertEqual(broker_rows(db), sorted(CORE_BROKER_ROWS),
                         "the updater skip leaves all 39 broker spawns in place")
        # The world-start pass after the core's update.
        apply_start_pass(db, self.pairs)
        self.assertEqual(spawns(db), before, "the brokers are gone; Westfall, the recruiters and the reused guid stay")
        # A second start repeats the pass on the same database.
        apply_start_pass(db, self.pairs)
        self.assertEqual(spawns(db), before)

    def test_a_fresh_0_1_40_install_loses_the_brokers_whoever_applies_first(self):
        db = skeletons()
        before = spawns(db)
        recorded = {}
        # The core's file is new in the same run; the module's file sorts after it by name and deletes the rows.
        updater_pass(db, recorded, {CORE_BROKERS_FILE_NAME: CORE_BROKERS_FILE, MIGRATION.name: read(MIGRATION)})
        self.assertEqual(spawns(db), before, "the module migration alone covers the fresh install")
        apply_start_pass(db, self.pairs)
        self.assertEqual(spawns(db), before, "and the world-start pass changes nothing more")

    def test_the_world_start_pass_runs_from_the_world_script(self):
        self.assertIn("corecompat::RemoveCoreHireBrokers()", read(SCRIPTS),
                      "the pass is part of the module's world start, after the core's database update")
        self.assertIn("DeleteCreatureData", read(BROKER_START_PASS),
                      "the loaded spawn goes too, so no map spawns a broker this run")
        self.assertIn("cleanup.submitted = TbSqlNames::ExecuteIfSchema(", read(BROKER_START_PASS),
                      "the guarded write's answer is kept, so the log never claims a delete it did not queue")


class LootViewPrune(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.helpers = read(LOOT_HELPERS)
        cls.fishing = read(FISHING)
        cls.compat = read(COMPAT)

    def test_every_loot_view_walk_in_the_helpers_prunes_first(self):
        matches = list(re.finditer(r"for \([^\n]*bot->GetAELootView\(\)\)", self.helpers))
        self.assertEqual(len(matches), 4, "the four walks the core asks to prune in TbLootHelpers.h")
        for match in matches:
            before = self.helpers[:match.start()].rstrip()
            self.assertTrue(before.endswith("lootview::PruneDeadViews(bot);"),
                            "no prune directly before: %s" % match.group(0))

    def test_the_fishing_loot_search_prunes_first(self):
        match = re.search(r"for \(auto const& entry : bot->GetAELootView\(\)\)", self.fishing)
        self.assertIsNotNone(match)
        before = self.fishing[:match.start()].rstrip()
        self.assertTrue(before.endswith("lootview::PruneDeadViews(bot);"))

    def test_the_guard_stays_a_dependent_template(self):
        self.assertEqual(self.compat.count("bot->PruneDeadLootViews()"), 1,
                         "the core call is made in one place only")
        self.assertIn("template <class T>", self.compat,
                      "a non-template function checks the discarded branch on the old pin")
        self.assertIn("if constexpr (detail::HasPruneDeadLootViews<T>::value)", self.compat)
        self.assertIn("std::void_t", self.compat)
        body = self.compat[self.compat.index("inline void PruneDeadViews"):]
        self.assertLess(body.index("if (!bot)"), body.index("if constexpr"),
                        "the null check runs on both pins")

    def test_both_shapes_have_a_compiled_test(self):
        text = read(COMPAT_TEST)
        self.assertIn("HasPruneDeadLootViews<WithPrune>::value", text)
        self.assertIn("!tbhost::lootview::detail::HasPruneDeadLootViews<WithoutPrune>::value", text)
        self.assertIn("PruneDeadViews(&without)", text)

    def test_both_walkers_include_the_compat_header(self):
        self.assertIn('#include "host/TbLootViewCompat.h"', self.helpers)
        self.assertIn('#include "host/TbLootViewCompat.h"', self.fishing)


class ShutdownGuard(unittest.TestCase):
    def test_slot_restore_stops_on_a_full_stop_before_logging_in(self):
        text = read(ALTBOTS)
        self.assertIn('#include "World.h"', text)
        start = text.index("void RestoreDisplacedPoolBot(")
        body = text[start:text.index("\n}\n", start)]
        self.assertIn("sWorld->IsShuttingDown()", body)
        self.assertIn("World::IsStopped()", body)
        self.assertLess(body.index("World::IsStopped()"), body.index("manager.Login("),
                        "the check is part of the early return")


if __name__ == "__main__":
    unittest.main()
