"""Wiring pins for the item-push poll's memo and the test kit's own moves (issue #731).

The poll reads every item GUID that newly shows up in a bot's bags as a fresh pickup and sends the bot an `item push result`, which runs
`equip upgrades`; a commanded bot then puts a piece straight back on. So a move the test kit makes itself must be entered in the poll's
memo: `.tb unequip` after it stores the piece, and `.tb equip` for the piece (and off-hand) its swap displaces into the bags. Then the
next poll finds the instance already known, announces nothing, and the bot's AI does not re-equip it.

Run:
  python3 -m unittest forever/tools/test_itempush_memo_wiring.py
  python3 forever/tools/test_itempush_memo_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import re
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
LOOT = (ROOT / "forever/src/host/TbLootHelpers.h").read_text()
KIT = (ROOT / "forever/src/host/TbTestKit.cpp").read_text()
EQUIP_ACTION = (ROOT / "ai/playerbot/strategy/actions/EquipAction.cpp").read_text()
HOST_MOVED = (ROOT / "forever/src/host/TbHostMoved.h").read_text()


def function(text, signature):
    fn = text[text.index(signature):]
    return fn[:fn.index("\n}\n")]


def check(loot=LOOT, kit=KIT, equip_action=EQUIP_ACTION, moved_src=HOST_MOVED):
    # The host-side helper: a memo entry, and nothing before the poll has seeded the bot (its first poll takes the whole bag anyway).
    if "inline void NoteBagItem(Player* bot, ObjectGuid const& item)" not in loot:
        raise AssertionError("TbLootHelpers.h missing NoteBagItem(Player*, ObjectGuid const&)")
    note = function(loot, "inline void NoteBagItem(")
    if "if (!bot || item.IsEmpty())" not in note:
        raise AssertionError("NoteBagItem must ignore a missing bot and an empty GUID")
    if "Memo().find(bot->GetGUID())" not in note:
        raise AssertionError("NoteBagItem must look the memo up without creating one")
    if "!it->second.bagInit" not in note:
        raise AssertionError("NoteBagItem must do nothing before the poll has seeded the bot (bagInit)")
    if "it->second.bagItems.insert(item)" not in note:
        raise AssertionError("NoteBagItem must add the instance to the poll's bag memo")
    if "tbhost::hostmoved::Note(bot->GetGUID(), item)" not in note:
        raise AssertionError("NoteBagItem must also mark the instance as moved by the host, so no upgrade pass takes it back")
    if "Memo()[bot->GetGUID()]" in note:
        raise AssertionError("NoteBagItem must not create a memo entry (Memo()[...])")
    # The host-moved set: its own small header (the AI side includes it without the loot headers), pruned against the live bag.
    if '#include "host/TbHostMoved.h"' not in loot:
        raise AssertionError("TbLootHelpers.h must include the host-moved header")
    if "inline void Note(ObjectGuid const& botGuid, ObjectGuid const& item)" not in moved_src:
        raise AssertionError("TbHostMoved.h missing Note(ObjectGuid, ObjectGuid)")
    if "Moved()[botGuid].insert(item)" not in moved_src:
        raise AssertionError("hostmoved::Note must record the instance under the bot")
    if "inline bool Is(ObjectGuid const& botGuid, ObjectGuid const& item)" not in moved_src:
        raise AssertionError("TbHostMoved.h missing Is(ObjectGuid, ObjectGuid)")
    if "it->second.count(item) != 0" not in moved_src:
        raise AssertionError("hostmoved::Is must read the set")
    if "entry = live.count(*entry) ? std::next(entry) : it->second.erase(entry)" not in moved_src:
        raise AssertionError("hostmoved::Prune must drop entries the bags no longer hold")
    if "Moved().erase(it)" not in moved_src:
        raise AssertionError("hostmoved::Prune must forget a bot with no entries left")
    poll = function(loot, "inline void PollItemPush(")
    if "tbhost::hostmoved::Prune(bot->GetGUID(), live)" not in poll:
        raise AssertionError("PollItemPush must prune host-moved entries against the live bag")

    # The periodic equipment audit and a real pickup both scan the whole bag: the instance a test-kit move left there is skipped.
    if '#include "host/TbHostMoved.h"' not in equip_action:
        raise AssertionError("EquipAction.cpp must include the host-moved header")
    execute = function(equip_action, "bool EquipUpgradesAction::Execute(Event& event)")
    skip_at = execute.find("if (tbhost::hostmoved::Is(bot->GetGUID(), item->GetGUID()))")
    usage_at = execute.find('ItemUsage usage = AI_VALUE2(ItemUsage, "item usage"')
    if skip_at < 0 or "continue;" not in execute[skip_at:skip_at + 120]:
        raise AssertionError("EquipUpgradesAction must skip an instance the test kit moved into the bags")
    if usage_at < 0 or skip_at > usage_at:
        raise AssertionError("the host-moved skip must come before the item is scored as an upgrade")

    if '#include "host/TbLootHelpers.h"' not in kit:
        raise AssertionError("TbTestKit.cpp must include the loot helpers")

    # `.tb unequip`: the piece is in the bags only after StoreItem; the note goes between the store and the success answer.
    unequip = function(kit, "bool HandleUnequip(")
    store_at = unequip.find("bot->StoreItem(dest, worn, true)")
    note_at = unequip.find("tbhost::loot::NoteBagItem(bot, guid)")
    ok_at = unequip.find('say("unequipped"')
    if store_at < 0 or note_at < 0 or ok_at < 0 or not store_at < note_at < ok_at:
        raise AssertionError("HandleUnequip must call NoteBagItem(bot, guid) after StoreItem and before answering unequipped")

    # `.tb equip ... guid`: each displaced piece the swap re-resolves in the bags is noted, before the answer is built.
    guid_equip = function(kit, "bool EquipBagInstance(")
    if "tbhost::loot::NoteBagItem(bot, pieceGuid)" not in guid_equip:
        raise AssertionError("EquipBagInstance must note the displaced piece (and off-hand) it re-resolves in the bags")
    if guid_equip.index("tbhost::loot::NoteBagItem(bot, pieceGuid)") > guid_equip.index("say(answer)"):
        raise AssertionError("EquipBagInstance must note the displaced piece before it answers")

    # `.tb equip <item id>`: the swap's displaced piece and displaced off-hand are noted after the swap and before a replace destroys any.
    equip = function(kit, "bool HandleEquip(")
    swap_at = equip.find("bot->SwapItem(fresh->GetPos(), swapDest)")
    main_at = equip.find("tbhost::loot::NoteBagItem(bot, displacedGuid)")
    off_at = equip.find("tbhost::loot::NoteBagItem(bot, displacedOffGuid)")
    if swap_at < 0 or main_at < 0 or off_at < 0 or not swap_at < main_at or not swap_at < off_at:
        raise AssertionError("HandleEquip must note the displaced piece and off-hand after Player::SwapItem")


class ItemPushMemoWiring(unittest.TestCase):
    def test_wiring(self):
        check()

    def test_mutations_are_caught(self):
        with self.assertRaises(AssertionError):
            check(loot=LOOT.replace("if (!bot || item.IsEmpty())", "if (item.IsEmpty())"))
        with self.assertRaises(AssertionError):
            check(loot=LOOT.replace("!it->second.bagInit", "false"))
        with self.assertRaises(AssertionError):
            check(loot=LOOT.replace("it->second.bagItems.insert(item);", ";"))
        with self.assertRaises(AssertionError):
            check(loot=LOOT.replace("tbhost::hostmoved::Note(bot->GetGUID(), item);", ";"))
        with self.assertRaises(AssertionError):
            check(moved_src=HOST_MOVED.replace("Moved()[botGuid].insert(item)", ";"))
        with self.assertRaises(AssertionError):
            check(moved_src=HOST_MOVED.replace("it->second.count(item) != 0", "false"))
        with self.assertRaises(AssertionError):
            check(moved_src=HOST_MOVED.replace("entry = live.count(*entry) ? std::next(entry) : it->second.erase(entry);", ";"))
        with self.assertRaises(AssertionError):
            check(loot=LOOT.replace("tbhost::hostmoved::Prune(bot->GetGUID(), live)", ";"))
        with self.assertRaises(AssertionError):
            check(equip_action=EQUIP_ACTION.replace("if (tbhost::hostmoved::Is(bot->GetGUID(), item->GetGUID()))", "if (false)"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("tbhost::loot::NoteBagItem(bot, guid);", ";"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("tbhost::loot::NoteBagItem(bot, pieceGuid);", ";"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("tbhost::loot::NoteBagItem(bot, displacedGuid);", ";"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("tbhost::loot::NoteBagItem(bot, displacedOffGuid);", ";"))


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        try:
            check(kit=KIT.replace("tbhost::loot::NoteBagItem(bot, guid);", ";"))
        except AssertionError as e:
            print("mutation caught:", e)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
