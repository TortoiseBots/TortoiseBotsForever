#!/usr/bin/env python3
"""Wiring pins for TBF #623: the `outfit`, `destroy`, `reward` and `r` whisper words.

The parser rule has its own C++ test (tools/test_outfit_command.cpp). This test pins what makes the words reach it in
a running bot, and the destroy word's refusal path:

  * the slice context registers the actions, triggers and the saved-set value (a missing key makes the word a no-op,
    which is the bug the issue reports);
  * the chat strategy has a row for `reward`; `r`'s existing row fires `reward`;
  * the whisper gate's owner-or-GM list names all four words (a stranger must be refused);
  * `destroy` resolves links *and* names like the other item words, says so when the bags hold none, and still
    leaves guild order stock alone;
  * the whisper page documents the words and no longer calls `outfit` not-ported.

Run: python3 -m unittest forever/tools/test_623_gear_words_wiring.py
"""
import os
import pathlib
import re
import sys
import unittest

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import slice_registry_check as chk  # noqa: E402

ROOT = pathlib.Path(chk.ROOT)
PLAYER_AI = "ai/playerbot/PlayerbotAI.cpp"
STRATEGY = "ai/playerbot/strategy/generic/ChatCommandHandlerStrategy.cpp"
DESTROY = "ai/playerbot/strategy/actions/DestroyItemAction.cpp"
OUTFIT = "ai/playerbot/strategy/actions/OutfitAction.cpp"
SLICE_LIST = "forever/SLICE-W4.txt"
WHISPERS = "docs/play/commands/whispers.md"


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


def registered(context_text):
    out = {}
    for entry in chk.parse_creators(str(ROOT / "forever/src/slice/SliceAiObjectContext.cpp")):
        out.setdefault(entry["kind"], {})[entry["key"]] = entry["expr"]
    return out


def function_body(text, signature):
    start = text.index(signature)
    depth = 0
    for i in range(text.index("{", start), len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    raise AssertionError("no end of " + signature)


class GearWordRegistrations(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = (ROOT / "forever/src/slice/SliceAiObjectContext.cpp").read_text(encoding="utf-8")
        cls.keys = registered(cls.text)

    def test_outfit_action_and_storage_are_registered(self):
        self.assertIn("outfit", self.keys["action"])
        self.assertIn("OutfitAction", self.keys["action"]["outfit"])
        self.assertIn("outfit", self.keys["trigger"])
        self.assertIn('"outfit"', self.keys["trigger"]["outfit"])
        self.assertIn("outfit list", self.keys["value"])
        self.assertIn("OutfitListValue", self.keys["value"]["outfit list"])

    def test_destroy_action_and_word_are_registered(self):
        self.assertIn("destroy", self.keys["action"])
        self.assertIn("DestroyItemAction", self.keys["action"]["destroy"])
        self.assertIn("destroy", self.keys["trigger"])

    def test_reward_aliases_the_quest_reward_action(self):
        self.assertIn("QuestRewardAction", self.keys["action"]["reward"])
        self.assertIn('"reward"', self.keys["action"]["reward"])
        self.assertIn("QuestRewardAction", self.keys["action"]["quest reward"])
        self.assertIn("r", self.keys["trigger"])
        self.assertIn('new ChatCommandTrigger(ai, "r")', self.keys["trigger"]["r"])

    def test_chat_strategy_has_a_reward_row(self):
        strategy = read(STRATEGY)
        for word in ("outfit", "destroy", "reward"):
            self.assertIn('supported.push_back("%s");' % word, strategy)
        self.assertRegex(strategy, r'"r",\s*NextAction::array\(0, new NextAction\("reward", relevance\), NULL\)\)\);')

    def test_owner_or_gm_gate_names_all_four_words(self):
        gate = function_body(read(PLAYER_AI), "PlayerbotAI::BotCommandAuthTier PlayerbotAI::AuthTierForCommand")
        owner = gate[gate.index("// Owner-or-GM"):gate.index("return BotCommandAuthTier::OwnerOrGm;")]
        for word in ('word == "destroy"', 'word == "outfit"', 'word == "r"', 'word == "reward"'):
            self.assertIn(word, owner)


class DestroyWordBehaviour(unittest.TestCase):
    def test_links_and_names_resolve_like_the_other_item_words(self):
        execute = function_body(read(DESTROY), "bool DestroyItemAction::Execute")
        self.assertIn("chat->parseItems(text)", execute)
        self.assertIn("ai->InventoryParseItems(text, IterateItemsMask::ITERATE_ITEMS_IN_BAGS)", execute)

    def test_nothing_carried_is_refused_in_chat(self):
        execute = function_body(read(DESTROY), "bool DestroyItemAction::Execute")
        self.assertIn('BOT_TEXT2("use_command_item_not_owned"', execute)
        self.assertIn("if (DestroyItem(&visitor, requester))", execute)
        destroy = function_body(read(DESTROY), "bool DestroyItemAction::DestroyItem(FindItemVisitor* visitor, Player* requester)")
        self.assertIn("return handled;", destroy)
        self.assertRegex(execute, r'if \(ids\.empty\(\)\)[\s\S]*?return true;')

    def test_order_stock_is_still_spared(self):
        destroy = function_body(read(DESTROY), "bool DestroyItemAction::DestroyItem(FindItemVisitor* visitor, Player* requester)")
        self.assertIn("GuildOrderConsumesItem", destroy)
        self.assertIn("is order stock; not destroyed", destroy)


class OutfitWordBehaviour(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = read(OUTFIT)

    def test_uses_the_pure_parser(self):
        self.assertIn("host/cmd/TbOutfitCommandPure.h", self.text)
        self.assertIn("TortoiseBots::outfit::Parse(", self.text)

    def test_reuses_the_existing_outfit_storage_and_item_parsing(self):
        self.assertIn('AI_VALUE(Outfit&, "outfit list")', self.text)
        self.assertIn("InventoryFindOutfitItems(", self.text)
        self.assertIn("InventoryParseOutfitItems(", self.text)
        self.assertIn("chat->parseItems(", self.text)
        self.assertNotIn("CREATE TABLE", self.text)

    def test_bare_name_equips_the_set(self):
        self.assertRegex(self.text, r"EquipItems\(requester, outfit\)")

    def test_the_parser_and_storage_sources_are_on_the_build_list(self):
        listed = read(SLICE_LIST)
        self.assertIn("ai/playerbot/strategy/actions/OutfitAction.cpp", listed)
        self.assertIn("ai/playerbot/strategy/values/OutfitListValue.cpp", listed)


class WhisperPage(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = read(WHISPERS)

    def test_documents_the_three_words(self):
        for word in ("`outfit`", "`destroy`", "`r` / `reward`"):
            self.assertIn("| " + word + " |", self.text)

    def test_outfit_is_no_longer_not_ported(self):
        not_porting = self.text[self.text.index("## Not on ForeverCore yet"):]
        self.assertNotIn("`outfit`", not_porting)

    def test_quest_reward_row_matches_the_action_it_aliases(self):
        row = next(line for line in self.text.splitlines() if line.startswith("| `quest reward` |"))
        self.assertIn("auto\\|list\\|ask\\|reset\\|?", row)


if __name__ == "__main__":
    unittest.main()
