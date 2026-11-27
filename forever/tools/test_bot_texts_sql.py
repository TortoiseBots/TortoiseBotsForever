#!/usr/bin/env python3
"""Pins for the bot text table (TBF #305 R1): the delivered rows and the pure lookup.

The engine asks `PlayerbotTextMgr` for 46 text names; 44 of them have rows in the Turtle-era seed (52 rows in all, because
`hello`, `goodbye`, `wait_travel_close` and `wait_travel_medium` have several variants). `wandering` and
`wait_travel_combat` never had a row and still answer empty, so they are the allow list.

Checks:
  * forever/sql/world/2026_11_27_00_tortoisebots_bot_texts.sql: `INSERT IGNORE` of exactly 52 rows over 44 names, TB's
    ids kept, the CREATE in utf8mb4 with no `_chance` table, and the file ends with a statement and one newline;
  * every name the engine asks for is either in the file or on the two-name allow list (mutation: drop a used row);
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

ROW_COUNT = 52
NAME_COUNT = 44
USED_KEYS = 46
ALLOW_MISSING = {"wandering", "wait_travel_combat"}

KEY_CALL = re.compile(r'(?:\bBOT_TEXT2?|\bGetBotText(?:OrDefault)?)\s*\(\s*"([^"]*)"')
KEY_NAME = re.compile(r"[A-Za-z][A-Za-z0-9_]*")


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


def parse_insert(text):
    """[(id, name, text)] of the file's single INSERT IGNORE, parsed as SQL string literals."""
    at = text.find("INSERT IGNORE INTO `ai_playerbot_texts`")
    if at < 0:
        raise AssertionError("no INSERT IGNORE INTO `ai_playerbot_texts`")
    at = text.find("VALUES", at)
    rows = []
    i = at + len("VALUES")
    while i < len(text):
        while i < len(text) and text[i] in " \t\r\n,":
            i += 1
        if i >= len(text) or text[i] == ";":
            break
        if text[i] != "(":
            raise AssertionError("expected a row at offset %d" % i)
        i += 1
        values = []
        while i < len(text) and text[i] != ")":
            while i < len(text) and text[i] in " \t\r\n,":
                i += 1
            if text[i] == "'":
                value, i = parse_string(text, i)
            else:
                start = i
                while text[i] not in ",)":
                    i += 1
                value = text[start:i].strip()
            values.append(value)
        if len(values) != 13:
            raise AssertionError("row has %d values, want 13" % len(values))
        rows.append((int(values[0]), values[1], values[2]))
        i += 1
    return rows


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
        rows = parse_insert(self.sql)
        self.assertEqual(len(rows), ROW_COUNT, "row count")
        self.assertEqual(len({name for _, name, _ in rows}), NAME_COUNT, "name count")
        self.assertEqual(len({rid for rid, _, _ in rows}), ROW_COUNT, "ids must be unique")
        by_name = {}
        for _, name, text in rows:
            by_name.setdefault(name, []).append(text)
        self.assertEqual(by_name["quest_accept"], ["Quest accepted"])

    def test_insert_is_ignore_and_file_ends_with_one_newline(self):
        self.assertIn("INSERT IGNORE INTO `ai_playerbot_texts`", self.sql)
        self.assertIn("CREATE TABLE IF NOT EXISTS `ai_playerbot_texts`", self.sql)
        self.assertIn("DEFAULT CHARSET=utf8mb4", self.sql)
        self.assertNotIn("ai_playerbot_texts_chance", self.sql)
        self.assertTrue(self.sql.endswith(";\n"), "the file must end with a statement and one newline")
        self.assertFalse(self.sql.endswith("\n\n"), "trailing blank line")

    def test_every_used_key_is_present_or_allow_listed(self):
        keys = used_keys()
        self.assertEqual(len(keys), USED_KEYS, "used engine keys")
        names = {name for _, name, _ in parse_insert(self.sql)}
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

    def test_pure_test_builds_and_passes(self):
        self.assertTrue(PURE_H.exists(), "missing %s" % PURE_H.relative_to(ROOT))
        ok, out = run_pure_test()
        self.assertTrue(ok, out)


if __name__ == "__main__":
    unittest.main()
