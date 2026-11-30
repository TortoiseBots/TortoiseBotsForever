#!/usr/bin/env python3
"""No module query may bypass the world-database schema guard (ForeverCore port, slice 5 review fix N5, item 1).

On ForeverCore a query that names a missing table or column ABORTS THE SERVER after about ten seconds (MySQLConnection.cpp: ER_NO_SUCH_TABLE /
ER_BAD_FIELD_ERROR). Every module query therefore goes through `WorldQueryCompat` (forever/src/host/TbWorldQueryHelpers.h), which asks information_schema first.
This test greps forever/src and the S5 loader files for a direct Query / PQuery / Execute call on a database object and fails on any outside the guard's own
implementation (and the one documented legacy exception below).
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

SCANNED = list((ROOT / "forever" / "src").rglob("*.cpp")) + list((ROOT / "forever" / "src").rglob("*.h")) + [
    ROOT / "ai" / "playerbot" / "DungeonPlanMgr.cpp",
    ROOT / "ai" / "playerbot" / "BossTacticsMgr.cpp",
]

# A direct call on a core database pool: WorldDatabase.Query(...), CharacterDatabase.PQuery(...), LoginDatabase.Execute(...) ...
DIRECT = re.compile(r"\b(?:World|Character|Login|Hotfix)Database\s*(?:\.|->)\s*"
                    r"(?:Query|PQuery|AsyncQuery|AsyncPQuery|Execute|PExecute|DirectExecute|DirectPExecute|GetPreparedStatement)\b")

# The guard's own implementation: the schema probe and the guarded query itself (two calls, nothing else).
GUARD_FILE = "forever/src/host/TbWorldQueryHelpers.h"
# The native home of the same guard (forever/src/host/TbSqlNames.h): the probe and the guarded world query, two calls.
NATIVE_GUARD_FILE = "forever/src/host/TbSqlNames.h"
NATIVE_GUARD_CALLS = 2
GUARD_CALLS = 2
# The other place: the character-database shims of the unported-feature layer, `CharacterPQueryCompat` (a read) and `SaveSummonedPetNumberCompat` (the
# `characters.summonedPetNumber` write the pet host makes). Both serve the legacy engine's character database (core tables that always exist), not a plan
# or module table, and are outside slice 5; the count is named here so it cannot grow unnoticed.
LEGACY_EXCEPTION = {"forever/src/host/TbUnported.h": 2}
# The characters-database guard of the commander binding store (package P2, forever/docs/CMD-P2-NOTES.md). ForeverCore's abort rule covers every pool,
# so the store asks information_schema the same way on the characters database; its raw calls are the probe, one guarded SELECT, one guarded
# synchronous statement and one queued statement, and the one information_schema size read of the pool health panel. The auction-house buyout
# journal and its settlement evidence go through the same helpers, so they add none. The stores themselves make none, and
# forever/tools/test_cmd_p2_wiring.py pins where every one of them stands.
CHAR_GUARD_FILE = "forever/src/host/TbCharStore.h"
CHAR_GUARD_CALLS = 5
# W0-A + surnames: the core's own prepared statements for the realm's character count (LOGIN_REP_REALM_CHARACTERS)
# and character surname (CHAR_UPD_CHAR_SURNAME), both core tables the server cannot run without, appended to the
# transactions in BotMgr exactly as CharacterHandler.cpp does. Two calls, in forever/src/TbBotMgr.cpp.
REALM_COUNT_FILE = "forever/src/TbBotMgr.cpp"
REALM_COUNT_CALLS = 2
# The travel slice's saver (W4-A1): its probe is WorldSchemaHasCompat (the S5 guard) for the three node tables, and the one raw
# statement is the one-way write that follows a passing probe; the second creates the three empty tables before the first-start
# generation (CREATE TABLE IF NOT EXISTS, only with AiPlayerbot.GenerateTravelNodes on). The pair is forever/src/host/TbTravelNodeHelpers.h.
TRAVEL_SAVE_FILE = "forever/src/host/TbTravelNodeHelpers.h"
TRAVEL_SAVE_CALLS = 2
# The same node store in its native home (`forever/src/host/travel/TbTravelNodeCore.h`), which the loader and the saver call: the three reads go
# through NodeQuery (WorldQueryCompat), and the two raw calls are the same guarded pair as the compat twin above, the saver's write statement
# (NodeExecute, only reached after the passing WorldSchemaHasCompat probe of NodeStoreWritable) and the first-start CREATE TABLE IF NOT EXISTS.
TRAVEL_NODE_FILE = "forever/src/host/travel/TbTravelNodeCore.h"
TRAVEL_NODE_CALLS = 2
# The module's one world write: it runs only after the same schema check the reads use.
WORLD_WRITE_FILE = "forever/src/host/TbWorldWrite.h"
WORLD_WRITE_CALLS = 1


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def direct_calls(text: str):
    return [text.count("\n", 0, m.start()) + 1 for m in DIRECT.finditer(strip_comments(text))]


class NoDirectQueries(unittest.TestCase):
    def test_scanner_finds_what_it_should(self):
        # the scanner itself is not vacuous
        self.assertEqual(direct_calls("auto r = WorldDatabase.Query(sql);"), [1])
        self.assertEqual(direct_calls("x;\nCharacterDatabase . PQuery(\"a\");"), [2])
        self.assertEqual(direct_calls("LoginDatabase->Execute(stmt);"), [1])
        self.assertEqual(direct_calls("// WorldDatabase.Query(sql)\n/* CharacterDatabase.Execute(x) */"), [])
        self.assertEqual(direct_calls("WorldDatabase.EscapeString(plan); auto t = CharacterDatabase.BeginTransaction();"), [])

    def test_scanned_files_exist(self):
        names = {str(p.relative_to(ROOT)) for p in SCANNED}
        for must in ("forever/src/host/run/TbPlanUnits.cpp", "forever/src/host/run/TbPlanCommands.cpp", GUARD_FILE, CHAR_GUARD_FILE,
                     "ai/playerbot/DungeonPlanMgr.cpp", "ai/playerbot/BossTacticsMgr.cpp"):
            self.assertIn(must, names)

    def test_no_query_bypasses_the_guard(self):
        found = {}
        for path in SCANNED:
            lines = direct_calls(path.read_text(encoding="utf-8", errors="replace"))
            if lines:
                found[str(path.relative_to(ROOT))] = lines
        allowed = dict(LEGACY_EXCEPTION)
        allowed[GUARD_FILE] = GUARD_CALLS
        allowed[NATIVE_GUARD_FILE] = NATIVE_GUARD_CALLS
        allowed[CHAR_GUARD_FILE] = CHAR_GUARD_CALLS
        allowed[REALM_COUNT_FILE] = REALM_COUNT_CALLS
        allowed[TRAVEL_SAVE_FILE] = TRAVEL_SAVE_CALLS
        allowed[TRAVEL_NODE_FILE] = TRAVEL_NODE_CALLS
        allowed[WORLD_WRITE_FILE] = WORLD_WRITE_CALLS
        for name, lines in sorted(found.items()):
            self.assertIn(name, allowed, f"{name}:{lines}: a direct database query: route it through WorldQueryCompat (the schema guard)")
            self.assertEqual(len(lines), allowed[name], f"{name}: {len(lines)} direct calls at lines {lines}, expected {allowed[name]}")
        for name, count in allowed.items():
            self.assertEqual(len(found.get(name, [])), count, f"{name}: the allowed direct calls changed (expected {count})")

    def test_the_plan_readers_use_the_guard(self):
        for name in ("forever/src/host/run/TbPlanUnits.cpp", "forever/src/host/run/TbPlanCommands.cpp", "ai/playerbot/DungeonPlanMgr.cpp",
                     "ai/playerbot/BossTacticsMgr.cpp"):
            text = strip_comments((ROOT / name).read_text())
            self.assertTrue("WorldQueryCompat(" in text or "TbSqlNames::Query(" in text, name)
            self.assertNotRegex(text, r"\bWorldDatabase\s*\.\s*(?:Query|PQuery)", name)

    def test_the_guard_validates_names_in_the_where_clause_too(self):
        text = (ROOT / GUARD_FILE).read_text()
        self.assertIn("TbSqlNames::SelectNames(text, table, columns)", text)
        self.assertIn("bool* schemaMissing", text)
        native = (ROOT / NATIVE_GUARD_FILE).read_text()
        self.assertIn("inline QueryResult Query(char const* sql, bool* schemaMissing = nullptr)", native)


if __name__ == "__main__":
    unittest.main()
