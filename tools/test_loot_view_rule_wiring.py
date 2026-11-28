"""The bot's loot entitlement follows the core's loot-view rule (TB #1307).

The rule is pure (ai/playerbot/policy/loot/LootViewRulePolicy.h, tested in
tools/test_loot_view_rule_policy.cpp). This pins the glue, which only builds
against the core:
- LootObject::MayLootCorpse resolves the round-robin turn and then ends in the
  per-viewer personal-item test (Loot::hasItemFor, which is exactly what
  ai::HasVisiblePersonalItemFor answers on this core); a corpse the bot has no
  personal copy of must not make it walk there and open an empty window.
- ai::HasVisiblePersonalItemFor (ai/playerbot/policy/loot/CorpseLootPolicy.h)
  asks the rule for the quest and the conditional list, with the holder key
  taken from roundRobinPlayer and looked up in the same list as the viewer's;
  the FFA list is always shown by the core, so it never asks the rule.
- LootAccess::GetLootContentFor feeds "should loot object" and delegates to
  the native loot window, which only lists what the core says this player may
  take, so the same hidden copies are skipped and the bot does not re-add a
  reserved corpse.
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
STACK = (ROOT / "ai/playerbot/LootObjectStack.cpp").read_text()
VALUES = (ROOT / "ai/playerbot/strategy/values/LootValues.cpp").read_text()
HELPER = (ROOT / "ai/playerbot/policy/loot/CorpseLootPolicy.h").read_text()
HOST = (ROOT / "forever/src/host/TbLootInspect.h").read_text()
# Slice 2 (V2): the walk over the loot's item lists and the refusal facts are inlined into the
# native code path (LootObjectStack.cpp, forever/src/host/TbLootInspect.h).


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class LootViewRuleWiringTest(unittest.TestCase):
    def test_the_corpse_gate_uses_the_visible_personal_items(self):
        fn = body(STACK, "static bool MayLootCorpse(", "\n}\n")
        lines = [line.strip() for line in fn.splitlines() if line.strip()]
        # The helper is inlined into the gate; on this core its rule is exactly this Loot::hasItemFor
        # call, so the gate ends in the per-viewer copy test.
        self.assertTrue(lines[-1].startswith("return loot && loot->hasItemFor(bot);"), lines[-1])
        self.assertIn("ObjectGuid const turn = loot ? loot->roundRobinPlayer : ObjectGuid::Empty;", fn)
        self.assertIn("if (turn.IsEmpty() || turn == bot->GetGUID())", fn)
        self.assertIn("return PersonalItemVisibleCompat(loot, viewer,", HELPER)

    def test_the_helper_asks_the_rule_for_quest_and_conditional(self):
        fn = body(HELPER, "inline bool HasVisiblePersonalItemFor(", "\n    }\n")
        self.assertIn("PersonalCopyVisible(it.freeforall, turn, mine, has(q, holder))", fn)
        self.assertIn("PersonalCopyVisible(it.freeforall, turn, mine, has(c, holder))", fn)
        # The holder is the round-robin player, never the viewer's key.
        self.assertIn("uint32 const holder = ObjectGuid(loot.roundRobinPlayer).GetCounter();", fn)
        self.assertNotIn("PersonalCopyVisible(it.freeforall, turn, mine, has(q, me))", fn)
        self.assertNotIn("PersonalCopyVisible(it.freeforall, turn, mine, has(c, me))", fn)
        # The quest copy is read from the quest store, like the quest map it sits in.
        self.assertIn("loot.m_questItems[qi.index]", fn)

    def test_the_helper_leaves_free_for_all_copies_shown(self):
        fn = body(HELPER, "inline bool HasVisiblePersonalItemFor(", "\n    }\n")
        ffa = body(fn, "if (has(f, me))", "if (has(c, me))")
        self.assertIn("loot.items[fi.index].is_looted", ffa)
        self.assertNotIn("PersonalCopyVisible", ffa)

    def test_the_loot_content_skips_the_same_hidden_copies(self):
        # The accessor hands the walk to the native loot window: an item is included only when the
        # core's own per-player UI type says this player may take it, which folds in the personal
        # copies, the round-robin turn and the loot right.
        wrapper = body(VALUES, "std::vector<LootItem*> LootAccess::GetLootContentFor(", "\n}\n")
        self.assertIn("return TortoiseBots::loot::LootContentFor(loot, player);", wrapper)
        fn = body(HOST, "inline std::vector<LootItem*> LootContentFor(", "\n}\n")
        self.assertIn("for (LootItem const& item : loot->items)", fn)
        # The takeable test is the core's answer for this player, never a fixed slot type: a
        # constant admits every slot, including locked, reserved and other players' copies.
        self.assertEqual(fn.count("GetUiTypeForPlayer("), 1)
        self.assertIn("Optional<LootSlotType> const uiType = item.GetUiTypeForPlayer(player, *loot);", fn)
        # Exactly one add, and it is the single statement of the takeable test: move it out of that
        # branch or invert the test and a reserved, locked or other player's slot enters the list.
        self.assertEqual(fn.count("content.push_back("), 1)
        self.assertRegex(fn,
                         r"if \(uiType && \(\*uiType == LOOT_SLOT_TYPE_ALLOW_LOOT \|\| \*uiType == LOOT_SLOT_TYPE_OWNER\)\)\n"
                         r"            content\.push_back\(const_cast<LootItem\*>\(&item\)\);")
        self.assertNotIn("else", fn)
        self.assertNotIn("!uiType", fn)

    def test_the_refusal_line_reports_the_reservation(self):
        fn = body(STACK, "void LootObject::Refresh(", "\n}\n")
        self.assertIn("bool const otherTurn = loot && !loot->roundRobinPlayer.IsEmpty() && loot->roundRobinPlayer != bot->GetGUID();", fn)
        call = fn.index("ai::CorpseRefusalReason(")
        args = fn[call:fn.index('"debug loot");', call)]
        self.assertIn("otherTurn, false)", args)


if __name__ == "__main__":
    unittest.main()
