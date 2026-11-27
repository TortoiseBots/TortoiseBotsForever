"""Wiring pins for the item-instance GUIDs `.tb additem` answers (issue #398).

The bench records the GUID low parts a grant created, so its teardown removes exactly those item instances and never one it did not
create. `.tb additem` keeps its answer (the carried count `Player::GetItemCount(entry, false)`) and appends `created=<low part;...>`: the
low parts of the instances the grant created, in the order the character holds them (the equipment slots, then the bags), and the empty
value when nothing new was created (the store merged into a stack the bot already had and the core kept that stack's GUID).

Run:
  python3 -m unittest forever/tools/test_additem_created_wiring.py
  python3 forever/tools/test_additem_created_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import re
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
ITEMS = (ROOT / "forever/src/host/TbTestKitItems.h").read_text()
DOCS = (ROOT / "forever/docs/TB-COMMANDS.md").read_text()


def function(text, signature):
    fn = text[text.index(signature):]
    return fn[:fn.index("\n}\n")]


def check(scripts=SCRIPTS, items=ITEMS, docs=DOCS):
    add = function(scripts, "static bool HandleAddItem(")
    # The answer keeps what additem already said: the item and the count it now carries.
    if "GetItemCount(entry, false)" not in add:
        raise AssertionError("additem must keep its answer: GetItemCount(entry, false) is the count itemscan reads back as inv=")
    if "now has %u of item %u" not in add:
        raise AssertionError("additem must keep its existing answer text")
    # The grant goes through the host half, which names the instances it created.
    if "items::Grant(" not in add:
        raise AssertionError("additem must create through host/TbTestKitItems.h's items::Grant")
    if "StoreNewItemInBestSlots(" in add:
        raise AssertionError("additem must not call StoreNewItemInBestSlots itself: only the host half can say what it created")
    if "items::CreatedValue(" not in add:
        raise AssertionError("additem must answer the created instances through items::CreatedValue")
    if " created=%s" not in add:
        raise AssertionError("additem must APPEND created=<low part;...> to its existing answer")
    if "created=" in add.split(" created=%s")[0]:
        raise AssertionError("created= is the only new field: the old answer fields stay as they were")
    if "the item was not stored (bags full?). created=%s" not in add:
        raise AssertionError("a refused grant must still name the instances it created: the core equips before the bags can refuse")

    # The host half: the core call is unchanged, and the new instances are the counters the character holds now and did not hold before.
    if "StoreNewItemInBestSlots(entry, amount, context)" not in items:
        raise AssertionError("the host half must make the core's own Player::StoreNewItemInBestSlots call")
    if "HeldInstances(player, entry)" not in items:
        raise AssertionError("the host half must read the held instances before and after the grant")
    if "std::find(before.begin(), before.end(), counter) == before.end()" not in items:
        raise AssertionError("created instances are the counters held after the call that the character did not hold before")
    for loc in ("ItemSearchLocation::Equipment", "ItemSearchLocation::Inventory", "ItemSearchLocation::ReagentBank"):
        if loc not in items:
            raise AssertionError("HeldInstances must walk %s: the stores GetItemCount(entry, false) counts" % loc)
    if "ItemSearchLocation::Bank" in items:
        raise AssertionError("HeldInstances must not walk the bank: additem never stores there")
    if ".GetCounter()" not in items:
        raise AssertionError("created= carries the GUID low parts (GetCounter())")
    if "return {};" not in items:
        raise AssertionError("a grant that stored nothing must return no created instance")
    if "value += ';';" not in items:
        raise AssertionError("created= separates the low parts with ';'")
    if "value += std::to_string(counter);" not in items:
        raise AssertionError("created= prints the low part as a decimal number")

    line = next((l for l in docs.splitlines() if l.startswith("* `.tb additem ")), "")
    if not line:
        raise AssertionError("TB-COMMANDS.md has no `.tb additem` contract line")
    for needle in ("created=<guid;guid;...>", "low part", "empty when"):
        if needle not in line:
            raise AssertionError("TB-COMMANDS.md `.tb additem` line must carry %s" % needle)


class AddItemCreatedWiring(unittest.TestCase):
    def test_the_answer_names_the_instances_it_created(self):
        check()

    def test_mutations_are_caught(self):
        with self.assertRaises(AssertionError):
            check(scripts=SCRIPTS.replace("items::Grant(", "items::Store(", 1))
        with self.assertRaises(AssertionError):
            check(scripts=SCRIPTS.replace(" created=%s", " created=%%s"))
        with self.assertRaises(AssertionError):
            check(items=ITEMS.replace("std::find(before.begin(), before.end(), counter) == before.end()", "true"))
        with self.assertRaises(AssertionError):
            check(items=ITEMS.replace("ItemSearchLocation::ReagentBank", "ItemSearchLocation::Bank"))
        with self.assertRaises(AssertionError):
            check(items=ITEMS.replace("value += ';';", "value += ',';"))
        with self.assertRaises(AssertionError):
            check(docs=DOCS.replace("created=<guid;guid;...>", "created=<count>"))
        with self.assertRaises(AssertionError):
            check(scripts=SCRIPTS.replace('(bags full?). created=%s', '(bags full?).'))


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        try:
            check(items=ITEMS.replace("std::find(before.begin(), before.end(), counter) == before.end()", "true"))
        except AssertionError as e:
            print("mutation caught:", e)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
