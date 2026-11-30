#!/usr/bin/env python3
"""Every name in the shipped pool strategy lists must be a strategy the slice registers.

The pool lists (`AiPlayerbot.RandomBot*Strategies`) are applied when a free pool bot's engines are built and again
on every rotation. `Engine::addStrategy` skips a name the context does not know, so a shipped list entry that the
slice does not register is dropped without a word and the bot never runs it. The list values and the registry are
both files, so the pin reads them: the shipped template, the generated slice registry with the class contexts
compiled beside it, and the generator lists the registry is written from (a hand edit there is overwritten).

A qualified entry (`custom::say`) resolves by its base name, as `NamedObjectContext::Create` does.

Run: python3 -m unittest forever/tools/test_pool_strategy_lists_registered.py
"""
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import slice_gen_context as gen  # noqa: E402
import slice_registry_check as chk  # noqa: E402

CONF = os.path.join(chk.ROOT, "forever/conf/aiplayerbot.conf.dist")
LIST_KEYS = (
    "RandomBotCombatStrategies",
    "RandomBotNonCombatStrategies",
    "RandomBotReactStrategies",
    "RandomBotDeadStrategies",
)
LINE = re.compile(r"^AiPlayerbot\.(\w+)\s*=\s*(.*)$")


def shipped_pool_lists():
    """list key -> the names its shipped value adds, removes or toggles (the sign is dropped)."""
    lists = {key: [] for key in LIST_KEYS}
    with open(CONF, encoding="utf-8") as f:
        for line in f:
            m = LINE.match(line.strip())
            if not m or m.group(1) not in lists:
                continue
            for entry in m.group(2).split(","):
                entry = entry.strip().lstrip("+-~").strip()
                if entry:
                    lists[m.group(1)].append(entry)
    return lists


def registered_strategies():
    """Base names the slice build can create: the generated registry plus the class contexts it compiles."""
    keys = set(chk.slice_registry()["strategy"]) | set(chk.warrior_keys()["strategy"])
    return {chk.base(key) for key in keys}


def generated_strategies():
    """Base names `slice_gen_context.py` writes into the registry, plus the class contexts it leaves to the classes."""
    keys = set(gen.KEYS["strategy"]) | set(chk.warrior_keys()["strategy"])
    return {chk.base(key) for key in keys}


class ShippedPoolLists(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lists = shipped_pool_lists()
        cls.registered = registered_strategies()

    def test_the_pool_lists_are_found(self):
        # A parse change that found no entry would make every check below pass on an empty list.
        self.assertTrue(self.lists["RandomBotCombatStrategies"])
        self.assertTrue(self.lists["RandomBotNonCombatStrategies"])

    def test_every_name_in_a_shipped_pool_list_is_a_registered_strategy(self):
        for key, names in self.lists.items():
            for name in names:
                self.assertIn(chk.base(name), self.registered,
                              "%s names '%s', which the slice does not register" % (key, name))

    def test_the_generator_lists_every_shipped_pool_name(self):
        generated = generated_strategies()
        for key, names in self.lists.items():
            for name in names:
                self.assertIn(chk.base(name), generated,
                              "%s names '%s', which slice_gen_context.py does not list" % (key, name))

    def test_the_unported_fishing_and_crafting_names_stay_out(self):
        names = {chk.base(name) for name in self.lists["RandomBotNonCombatStrategies"]}
        self.assertNotIn("tfish", names)
        self.assertNotIn("rpg craft", names)


if __name__ == "__main__":
    unittest.main()
