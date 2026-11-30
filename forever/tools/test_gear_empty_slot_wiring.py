#!/usr/bin/env python3
"""The gear generator runs the empty-slot backstop after the normal pass (#592).

The pure rule is runtime/policy/gear/EmptySlotFillPolicy.h; this pins that
TbGearGen.cpp actually includes it and calls its ranking helper from
FillEmptySlots, which TopUpGearForTarget runs before it records the kit.

Run: python3 -m unittest forever/tools/test_gear_empty_slot_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
GEN = ROOT / "forever/src/host/gear/TbGearGen.cpp"
POLICY = ROOT / "runtime/policy/gear/EmptySlotFillPolicy.h"


def read(path):
    return path.read_text(encoding="utf-8")


def body(text, signature):
    i = text.index(signature)
    depth = 0
    for k in range(text.index("{", i), len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


class EmptySlotBackstopIsWired(unittest.TestCase):
    def test_the_policy_exists(self):
        policy = read(POLICY)
        self.assertIn("bool EmptySlotAccepts(", policy)
        self.assertIn("RankEmptySlotCandidates(", policy)
        self.assertIn("kEmptySlotItemLevelWindow", policy)

    def test_the_generator_includes_the_policy(self):
        self.assertIn('#include "runtime/policy/gear/EmptySlotFillPolicy.h"', read(GEN))

    def test_the_helper_uses_the_pure_rule(self):
        helper = body(read(GEN), "uint32 FillEmptySlots(")
        self.assertIn("EmptySlotGates gates", helper)
        self.assertIn("RankEmptySlotCandidates(gates, cands)", helper)
        self.assertIn("HasRealEffect(", helper)
        self.assertIn("CanEquipNewItem(", helper)

    def test_the_top_up_pass_runs_it_before_recording(self):
        topup = body(read(GEN), "GearSetOutcome TopUpGearForTarget(")
        call = topup.index("FillEmptySlots(target, outcome,")
        self.assertLess(call, topup.index("NoteSpawnKit(target, outcome)"))
        self.assertIn("win.maxIlvl", topup[call:call + 300])


if __name__ == "__main__":
    unittest.main()
