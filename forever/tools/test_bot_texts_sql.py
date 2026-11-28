#!/usr/bin/env python3
"""Pins for the bot text table (TBF #305 R1): the delivered rows and the pure lookup.

The engine asks `PlayerbotTextMgr` for 46 text names; 44 of them have rows in the Turtle-era seed (52 rows in all, because
`hello`, `goodbye`, `wait_travel_close` and `wait_travel_medium` have several variants). `wandering` and
`wait_travel_combat` never had a row and still answer empty, so they are the allow list.

Checks:
  * forever/sql/world/2026_11_27_00_tortoisebots_bot_texts.sql: an `INSERT ... SELECT` guarded by `NOT EXISTS` on
    (name, English text) of exactly 52 rows over 44 names, no fixed row id (so an existing id cannot hide a reply), the
    CREATE in utf8mb4 with no `_chance` table, the item-use row carrying `%target`, and the file ends with a statement
    and one newline;
  * every name the engine asks for is either in the file or on the two-name allow list (mutation: drop a used row);
  * every locale cell keeps exactly the English placeholders (`%quest`, `%item`, `%target`, ...), so no client sees a
    raw key or a placeholder the engine never fills (mutation: the French `%quête` spelling, or a dropped `%quest`);
  * the file is UTF-8 and no cell carries a raw tab, newline or NUL byte;
  * the generator reproduces the file byte for byte (`--check`; mutation: hand-edit the rows);
  * the loader is a guarded single-table query with the 20000-row cap (mutation: a direct WorldDatabase query, which
    ForeverCore aborts on a database without the table);
  * forever/tools/test_bot_texts_pure.cpp builds and passes: the switch-off answer, the loaded row, the random pick, the
    locale fallback, the placeholder form of a missing key, and ReplaceAll terminating on a replacement that carries the
    search text (mutation: the placeholder loop restarts at 0 and hangs).

Run:
  python3 forever/tools/test_bot_texts_sql.py
"""
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SQL = ROOT / "forever" / "sql" / "world" / "2026_11_27_00_tortoisebots_bot_texts.sql"
GEN = ROOT / "forever" / "tools" / "gen_bot_texts_sql.py"
PURE_TEST = ROOT / "forever" / "tools" / "test_bot_texts_pure.cpp"
LOADER = ROOT / "forever" / "src" / "host" / "text" / "TbBotTexts.cpp"
PURE_H = ROOT / "forever" / "src" / "host" / "text" / "TbBotTextsPure.h"
USE_ITEM = ROOT / "ai" / "playerbot" / "strategy" / "actions" / "UseItemAction.cpp"

ROW_COUNT = 52
NAME_COUNT = 44
USED_KEYS = 46
ALLOW_MISSING = {"wandering", "wait_travel_combat"}

KEY_CALL = re.compile(r'(?:\bBOT_TEXT2?|\bGetBotText(?:OrDefault)?)\s*\(\s*"([^"]*)"')
KEY_NAME = re.compile(r"[A-Za-z][A-Za-z0-9_]*")
ROW_LINE = re.compile(r"^\t(?:UNION ALL )?SELECT (.*)$", re.M)
ALIAS = re.compile(r" AS `[^`]+`")
PLACEHOLDER = re.compile(r"%[A-Za-z_]+")


def read(path):
    return Path(path).read_text(encoding="utf-8", errors="replace") if Path(path).exists() else ""


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def used_keys():
    """The identifier-like names the engine passes to BOT_TEXT/BOT_TEXT2 in ai/. Literal prose passed to BOT_TEXT2 (the
    item-usage explanations) is not a key and never matches a seed name."""
    listed = subprocess.run(["git", "grep", "-l", "-E", "BOT_TEXT", "--", "ai"], cwd=ROOT,
                            capture_output=True, text=True, check=True).stdout.split()
    keys = set()
    for rel in listed:
        text = (ROOT / rel).read_text(encoding="utf-8", errors="replace")
        keys.update(k for k in KEY_CALL.findall(text) if KEY_NAME.fullmatch(k))
    return keys


def parse_rows(text):
    """[(name, text, say_type, reply_type, text_loc1..text_loc8)] of the file's single INSERT ... SELECT."""
    at = text.find("INSERT INTO `ai_playerbot_texts`")
    if at < 0:
        raise AssertionError("no INSERT INTO `ai_playerbot_texts`")
    end = text.find(") AS `seed`", at)
    if end < 0:
        raise AssertionError("no derived seed table")
    rows = []
    for match in ROW_LINE.finditer(text[at:end]):
        values = parse_values(ALIAS.sub("", match.group(1)))
        if len(values) != 12:
            raise AssertionError("row has %d values, want 12" % len(values))
        rows.append(tuple(values))
    if not rows:
        raise AssertionError("no seed row")
    return rows


def parse_values(text):
    values = []
    i = 0
    while i < len(text):
        while i < len(text) and text[i] in " \t\r\n,":
            i += 1
        if i >= len(text):
            break
        if text[i] == "'":
            value, i = parse_string(text, i)
        else:
            start = i
            while i < len(text) and text[i] != ",":
                i += 1
            value = int(text[start:i].strip())
        values.append(value)
    return values


def simulate_insert(existing_pairs, rows):
    """The delivered statement's rule: insert a seed row when its (name, English text) pair is absent."""
    present = set(existing_pairs)
    inserted = 0
    for name, text, *_ in rows:
        if (name, text) not in present:
            present.add((name, text))
            inserted += 1
    return inserted


def parse_string(text, i):
    assert text[i] == "'"
    i += 1
    out = []
    while i < len(text):
        c = text[i]
        if c == "\\":
            out.append(text[i + 1])
            i += 2
        elif c == "'":
            if i + 1 < len(text) and text[i + 1] == "'":
                out.append("'")
                i += 2
            else:
                return "".join(out), i + 1
        else:
            out.append(c)
            i += 1
    raise AssertionError("unterminated string")


def run_pure_test():
    gxx = shutil.which("g++")
    if not gxx:
        return True, "skipped (no g++)"
    with tempfile.TemporaryDirectory(prefix="bot-texts-pure-") as tmp:
        exe = Path(tmp) / "test_bot_texts_pure"
        built = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), "-I", str(ROOT / "forever" / "src"),
             str(PURE_TEST), "-o", str(exe)],
            capture_output=True, text=True, timeout=120)
        if built.returncode != 0:
            return False, built.stdout + built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
        return ran.returncode == 0, ran.stdout + ran.stderr


class BotTextsSql(unittest.TestCase):
    def setUp(self):
        self.sql = read(SQL)
        if not self.sql:
            self.fail("missing %s: run forever/tools/gen_bot_texts_sql.py" % SQL.relative_to(ROOT))

    def test_rows_and_names(self):
        rows = parse_rows(self.sql)
        self.assertEqual(len(rows), ROW_COUNT, "row count")
        self.assertEqual(len({name for name, *_ in rows}), NAME_COUNT, "name count")
        pairs = {(name, text) for name, text, *_ in rows}
        self.assertEqual(len(pairs), ROW_COUNT, "each name and English text pair must be unique")
        by_name = {}
        for name, text, *_ in rows:
            by_name.setdefault(name, []).append(text)
        self.assertEqual(by_name["quest_accept"], ["Quest accepted"])

    def test_insert_cannot_be_hidden_by_an_existing_row_id(self):
        insert = self.sql[self.sql.find("INSERT INTO `ai_playerbot_texts`"):]
        self.assertNotRegex(insert, r"`id`", "the insert must not name a fixed row id")
        self.assertNotIn("INSERT IGNORE", insert)
        self.assertIn("WHERE NOT EXISTS", insert)
        self.assertIn("`have`.`name` = `seed`.`name`", insert)
        self.assertIn("`have`.`text` = `seed`.`text`", insert)

        # The shipped statement inserts a row exactly when its name and English text are absent. A server whose own
        # rows occupy every seed id (1285..1696) therefore still receives all 52 replies; a re-application adds none.
        rows = parse_rows(self.sql)
        occupied = {("server_own_%d" % rid, "server text %d" % rid) for rid in range(1285, 1697)}
        self.assertEqual(simulate_insert(occupied, rows), ROW_COUNT)
        self.assertEqual(simulate_insert(occupied | {(name, text) for name, text, *_ in rows}, rows), 0)

    def test_use_reply_carries_the_placeholder_the_action_fills(self):
        rows = parse_rows(self.sql)
        supplied = set(re.findall(r'replyArgs\["([^"]+)"\]', read(USE_ITEM)))
        self.assertIn("%target", supplied)

        use = [text for name, text, *_ in rows if name == "use_command"]
        self.assertEqual(use, ["Using %target"])
        rendered = use[0]
        for key in supplied:
            rendered = rendered.replace(key, "%s-link" % key.strip("%"))
        self.assertEqual(rendered, "Using target-link")

        for name, text, _say, _reply, *locales in rows:
            for cell in [text, *locales]:
                self.assertNotIn("<target>", cell, "%s carries the seed's raw <target>" % name)

    def test_every_locale_cell_keeps_the_english_placeholders(self):
        for name, text, _say, _reply, *locales in parse_rows(self.sql):
            english = set(PLACEHOLDER.findall(text))
            for index, cell in enumerate(locales, 1):
                if not cell:
                    continue
                self.assertEqual(set(PLACEHOLDER.findall(cell)), english,
                                 "%s text_loc%d placeholders differ from English" % (name, index))

    def test_cells_are_utf8_without_raw_control_characters(self):
        text = SQL.read_bytes().decode("utf-8")
        self.assertNotIn("\ufffd", text)
        for name, english, _say, _reply, *locales in parse_rows(text):
            for index, cell in enumerate([english, *locales]):
                self.assertNotRegex(cell, r"[\t\r\n\x00]",
                                    "%s cell %d carries a raw control character" % (name, index))

    def test_insert_is_idempotent_and_file_ends_with_one_newline(self):
        self.assertIn("INSERT INTO `ai_playerbot_texts`", self.sql)
        self.assertIn("CREATE TABLE IF NOT EXISTS `ai_playerbot_texts`", self.sql)
        self.assertIn("DEFAULT CHARSET=utf8mb4", self.sql)
        self.assertNotIn("ai_playerbot_texts_chance", self.sql)
        self.assertTrue(self.sql.endswith(";\n"), "the file must end with a statement and one newline")
        self.assertFalse(self.sql.endswith("\n\n"), "trailing blank line")

    def test_every_used_key_is_present_or_allow_listed(self):
        keys = used_keys()
        self.assertEqual(len(keys), USED_KEYS, "used engine keys")
        names = {name for name, *_ in parse_rows(self.sql)}
        missing = sorted(keys - names - ALLOW_MISSING)
        self.assertEqual(missing, [], "used keys with no row: %s" % missing)
        for key in ALLOW_MISSING:
            self.assertNotIn(key, names, "%s must stay empty (no seed row)" % key)

    def test_generator_reproduces_the_file(self):
        ran = subprocess.run([sys.executable, str(GEN), "--check"], cwd=ROOT,
                             capture_output=True, text=True, timeout=120)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_loader_is_guarded_and_capped(self):
        loader = strip_comments(read(LOADER))
        self.assertIn("TbSqlNames::Query", loader)
        self.assertNotRegex(loader, r"\bWorldDatabase\s*\.\s*(?:P?Query|P?Execute)")
        self.assertIn("20000", loader)
        self.assertIn("playerbot texts loaded", loader)

    def test_loader_normalizes_legacy_placeholders(self):
        loader = strip_comments(read(LOADER))
        self.assertIn("NormalizeEntry(", loader,
                      "TbBotTexts::Load must normalize legacy placeholders on loaded entries")
        pure = strip_comments(read(PURE_H))
        self.assertIn("void NormalizeEntry(", pure)
        self.assertIn('ReplaceAll(cell, "%quête", "%quest")', pure)
        self.assertIn('name == "use_command"', pure)

        # Simulate applying the migration to a database that already holds the donor seed row ('Using <target>').
        # Both rows exist side-by-side because (name, text) differs; normalizing on load must make both render %target.
        seed = read(ROOT / "data" / "sql" / "world" / "20260913090000_world.sql")
        m = re.search(r"\(\d+,\s*'use_command',\s*'([^']*)'.*?\)", seed)
        self.assertIsNotNone(m, "donor seed missing legacy use_command row")
        legacy_text = m.group(1)
        self.assertIn("<target>", legacy_text)
        rows = parse_rows(self.sql)
        db_pairs = {("use_command", legacy_text)}
        inserted = simulate_insert(db_pairs, rows)
        self.assertEqual(inserted, ROW_COUNT)

    def test_pure_test_builds_and_passes(self):
        self.assertTrue(PURE_H.exists(), "missing %s" % PURE_H.relative_to(ROOT))
        ok, out = run_pure_test()
        self.assertTrue(ok, out)


if __name__ == "__main__":
    unittest.main()
