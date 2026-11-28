#!/usr/bin/env python3
"""Wiring pin for `.tb equip` on a character that already wears the slot (issue #482).

The hand-equip path asked the core for a FREE slot: `Player::CanEquipNewItem(NULL_SLOT, dest, id, swap = false)`. For a
single-slot item type whose slot is worn (chest, feet, legs, ...) the core's `FindEquipSlot` returns NULL_SLOT, and
`CanEquipItem` answers `EQUIP_ERR_NOT_EQUIPPABLE` before it ever reaches its `EQUIP_ERR_NO_SLOT_AVAILABLE` branch. So every
piece a geared bot already had in that slot read as unwearable and `.tb equip` refused it, while `.tb gear set` equipped the
same item through the same core calls with `swap = true`.

The command now asks the question its siblings ask: `CanEquipNewItem(..., swap = true)`, the check `.tb itemscan` makes. A
free slot is equipped directly; a taken one is swapped (the item into the bags, the core's `Player::SwapItem` puts it on and
the worn piece into the bags); a two-hander whose off hand cannot be stored releases the off hand and asks again. `replace`
no longer decides whether a swap happens; it decides whether a disposable displaced piece is destroyed.

Run:
  python3 -m unittest forever/tools/test_equip_taken_slot_wiring.py
  python3 forever/tools/test_equip_taken_slot_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
KIT = (ROOT / "forever" / "src" / "host" / "TbTestKit.cpp").read_text()
DOC = (ROOT / "forever" / "docs" / "TB-COMMANDS.md").read_text()

SWAP_CHECK = "InventoryResult result = bot->CanEquipNewItem(NULL_SLOT, dest, item, true);"
SWAP_CALL = "bot->CanEquipNewItem(NULL_SLOT, dest, item, true);"
FREE_CHECK = "CanEquipNewItem(NULL_SLOT, dest, item, false)"
DESTROY_GATE = "bool const mayDestroy = replace && replace::MayDestroyReplacedItem("


def handler(text):
    i = text.index("bool HandleEquip(")
    return text[i:text.index("\n}\n", i)]


def code(text):
    """The handler without its `//` comments: the comment names the answers the code no longer branches on."""
    return "\n".join(line.split("//", 1)[0].rstrip() for line in text.splitlines())


def check(equip_src):
    fn = code(handler(equip_src))
    at = fn.find(SWAP_CALL)
    if at < 0:
        raise AssertionError(".tb equip does not ask the core with swap = true")
    if FREE_CHECK in fn:
        raise AssertionError(".tb equip still asks for a FREE slot (NOT_EQUIPPABLE for every worn slot)")
    for answer in ("EQUIP_ERR_NOT_EQUIPPABLE", "EQUIP_ERR_NO_SLOT_AVAILABLE"):
        if answer in fn:
            raise AssertionError(".tb equip still treats %s as the refusal instead of asking with swap = true" % answer)

    free_at = fn.find("Item* worn = bot->EquipNewItem(dest, item, ItemContext::NONE, true);", at)
    if free_at < 0:
        raise AssertionError(".tb equip lost the direct equip of a free slot")
    guard_at = fn.find("GetItemByPos(INVENTORY_SLOT_BAG_0, slot)", at)
    if guard_at < 0 or guard_at > free_at:
        raise AssertionError(".tb equip equips without first proving the slot free")

    store_at = fn.find("bot->StoreNewItemInBestSlots(item, 1, ItemContext::NONE)", free_at)
    swap_at = fn.find("bot->SwapItem(fresh->GetPos(), swapDest);", free_at)
    if store_at < 0 or swap_at < store_at:
        raise AssertionError(".tb equip no longer swaps a taken slot (store then Player::SwapItem)")

    retry = fn.find("result == EQUIP_ERR_CANT_SWAP", at)
    if retry < 0 or retry > free_at:
        raise AssertionError(".tb equip has no two-hander off-hand release before the free-slot test")
    release = fn.find("ReleaseReplacedItem(bot, off)", retry)
    if release < 0 or release > free_at:
        raise AssertionError(".tb equip does not release the displaced off hand of a two-hander")
    if fn.find(SWAP_CALL, release) < 0:
        raise AssertionError(".tb equip does not retry the check after releasing the off hand")

    if DESTROY_GATE not in fn:
        raise AssertionError(".tb equip destroys a displaced piece without `replace`")


class EquipTakenSlot(unittest.TestCase):
    def test_the_hand_equip_asks_the_core_with_swap(self):
        check(KIT)

    def test_the_command_doc_describes_the_swap_and_the_replace_destroy(self):
        self.assertIn("`Player::CanEquipNewItem` with swap = true", DOC)
        self.assertIn("With `replace`, a displaced piece is DESTROYED", DOC)

    def test_mutation_free_slot_check_fails(self):
        mutated = KIT.replace(SWAP_CHECK, "InventoryResult result = bot->CanEquipNewItem(NULL_SLOT, dest, item, false);")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_unconditional_destroy_fails(self):
        mutated = KIT.replace(DESTROY_GATE, "bool const mayDestroy = replace::MayDestroyReplacedItem(")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_missing_offhand_release_fails(self):
        mutated = KIT.replace("ReleaseReplacedItem(bot, off)", "ConsumeNothing(bot, off)")
        with self.assertRaises(AssertionError):
            check(mutated)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        # The pre-fix shape: a free-slot check with the NOT_EQUIPPABLE answer taken as a refusal.
        try:
            check(KIT.replace(SWAP_CHECK, "InventoryResult result = bot->CanEquipNewItem(NULL_SLOT, dest, item, false);"))
        except AssertionError as e:
            print("mutation caught:", e)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
