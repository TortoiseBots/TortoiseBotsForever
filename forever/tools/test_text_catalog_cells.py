#!/usr/bin/env python3
"""Catalog cell checks for bot texts (#43): pure Python, no build.

Run: python3 -m unittest forever/tools/test_text_catalog_cells.py
Every non-empty non-enUS cell keeps the enUS placeholder set, stays within the
byte cap, has no tabs/newlines, and its row carries a source/draft comment.
"""
import re
import unittest
from pathlib import Path

CATALOG = Path(__file__).resolve().parents[1] / "src" / "host" / "TbTextCatalog.h"
ROW = re.compile(r'^\s*\{\s*"(\w+)"\s*,\s*\{(.*)\}\s*\}\s*,?(.*)$')
CELL = re.compile(r'"((?:[^"\\]|\\.)*)"')
PH = re.compile(r"\{\d\}")
COMMANDS = re.compile(r"\.bot \w+(?: \w+)?")


def rows():
    for line in CATALOG.read_text(encoding="utf-8").splitlines():
        m = ROW.match(line)
        if m:
            yield m.group(1), CELL.findall(m.group(2)), m.group(3)


class CatalogCells(unittest.TestCase):
    def test_cells(self):
        n = 0
        for key, cells, tail in rows():
            n += 1
            self.assertEqual(len(cells), 12, key)
            self.assertEqual(cells[9], "", key)
            en = cells[0]
            for i, c in enumerate(cells[1:], 1):
                if not c:
                    continue
                self.assertEqual(sorted(PH.findall(c)), sorted(PH.findall(en)), f"{key}[{i}] placeholders")
                self.assertLessEqual(len(c.encode("utf-8")), 200, f"{key}[{i}] bytes")
                self.assertNotRegex(c, r"[\t\n]", f"{key}[{i}]")
                for cmd in COMMANDS.findall(en):
                    self.assertIn(cmd, c, f"{key}[{i}] command word")
                self.assertTrue("//" in tail or tail.strip(), f"{key} needs a source/draft comment")
        self.assertGreater(n, 40)


if __name__ == "__main__":
    unittest.main()
