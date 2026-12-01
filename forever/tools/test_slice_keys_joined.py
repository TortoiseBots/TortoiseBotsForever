#!/usr/bin/env python3
"""Every *_KEYS block of slice_gen_context.py must reach the generated context.

A merge once left several `KEYS = _join(...)` lines; the last one won and dropped two blocks, so their creators vanished
from SliceAiObjectContext.cpp while `--check` still passed.
"""
import pathlib
import re
import sys
import unittest

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import slice_gen_context as gen  # noqa: E402

OUTPUT = HERE.parent / "src" / "slice" / "SliceAiObjectContext.cpp"


def names(block):
    result = {}
    for kind in gen.KIND_ORDER:
        value = block.get(kind, "")
        items = value.split(",") if isinstance(value, str) else value
        result[kind] = {n.strip() for n in items if n.strip()}
    return result


class SliceKeysJoined(unittest.TestCase):
    def blocks(self):
        return {k: v for k, v in vars(gen).items() if k.endswith("_KEYS") and isinstance(v, dict)}

    def test_keys_is_assigned_once(self):
        text = (HERE / "slice_gen_context.py").read_text(encoding="utf-8")
        self.assertEqual(1, len(re.findall(r"^KEYS\s*=", text, flags=re.M)))

    def test_every_block_is_joined(self):
        joined = names(gen.KEYS)
        for block, value in self.blocks().items():
            for kind, wanted in names(value).items():
                self.assertEqual(set(), wanted - joined[kind], "%s %s missing from KEYS" % (block, kind))

    def test_dropped_values_are_registered(self):
        output = OUTPUT.read_text(encoding="utf-8")
        for name in ("line target", "near leader", "has reagents for"):
            self.assertIn('creators["%s"]' % name, output)


if __name__ == "__main__":
    unittest.main()
