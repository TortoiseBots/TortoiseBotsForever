"""Wiring pins for `.tb equip [<character>] guid <guid>` and the worn instance GUIDs of `.tb gear ... show` (issue #526).

The bench gives a trial's kit to a pool bot and must wear exactly the copy it gave: the instance form takes that bag instance (never a new copy,
never by entry/count/slot), puts the piece it displaces into the bags and names both instances; the gear read then lists each worn piece's
GUID so teardown can put the bot's own piece back with `.tb unequip ... guid`.

Run:
  python3 -m unittest forever/tools/test_equip_guid_wiring.py
  python3 forever/tools/test_equip_guid_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
KIT = (ROOT / "forever/src/host/TbTestKit.cpp").read_text()
PARTY = (ROOT / "forever/src/host/TbPartyState.cpp").read_text()
PURE = (ROOT / "forever/src/host/cmd/TbTestTargetPure.h").read_text()
DOCS = (ROOT / "forever/docs/TB-COMMANDS.md").read_text()
ADMIN = (ROOT / "docs/server/admin-commands.md").read_text()

GEAR_GUID = 'S("guid", std::to_string(item->GetGUID().GetCounter()))'


def function(text, signature):
    fn = text[text.index(signature):]
    return fn[:fn.index("\n}\n")]


def check(scripts=SCRIPTS, kit=KIT, party=PARTY, pure=PURE, docs=DOCS, admin=ADMIN):
    if not re.search(r'\{\s*"equip"\s*,\s*TortoiseBots::h3::HandleEquip\s*,\s*rbac::RBAC_PERM_COMMAND_GM,\s*Console::Yes\s*\}', scripts):
        raise AssertionError('TbScripts.cpp missing the "equip" GM row -> HandleEquip')

    equip = function(kit, "bool HandleEquip(")
    if 'TargetArg(handler, args, "equip", start, target::IsEquipWord)' not in equip:
        raise AssertionError("equip must resolve its target through TargetArg(..., target::IsEquipWord) so `.tb equip guid <guid>` targets sender")
    if 'Lower(args.w[start]) == "guid"' not in equip or "EquipBagInstance(handler, args, bot, start)" not in equip:
        raise AssertionError("HandleEquip must route the `guid` form to EquipBagInstance")

    # An open trade refuses the move: the core sets Item::IsInTrade only while an offer is accepted, so a piece merely offered still
    # reads as a bag stack and an equip would bind it for good.
    if "bot->GetTradeData()" not in equip or equip.index("bot->GetTradeData()") > equip.index("bot->CanEquipNewItem("):
        raise AssertionError("the item-id form must refuse an open trade before it changes anything")
    if '"in-trade"' not in equip:
        raise AssertionError("the item-id form lacks the refusal reason in-trade")

    fn = function(kit, "bool EquipBagInstance(")
    # The instance is found by GUID, never by entry, count or slot, and only out of the bags.
    if "bot->GetItemByGuid(instance)" not in fn:
        raise AssertionError("equip-by-guid must find the instance with Player::GetItemByGuid")
    if "target::IsBagStack(" not in fn or "IsInTrade()" not in fn:
        raise AssertionError("equip-by-guid must take only a bag stack (target::IsBagStack, no traded piece)")
    if "bot->GetTradeData()" not in fn or '"in-trade"' not in fn:
        raise AssertionError("equip-by-guid must refuse while the target has an open trade (Player::GetTradeData, in-trade)")
    swap_at = fn.find("bot->SwapItem(from, dest)")
    if swap_at < 0 or fn.index("bot->GetTradeData()") > swap_at:
        raise AssertionError("equip-by-guid checks the open trade after Player::SwapItem")
    # The core's own equip and move calls: the check names the slot, SwapItem does the move (no hand-moved slots, no destroy).
    if "bot->CanEquipItem(NULL_SLOT, dest, bagged, true)" not in fn:
        raise AssertionError("equip-by-guid must ask Player::CanEquipItem for the slot and the refusal (swap = true)")
    if "bot->CanStoreItem(bagged->GetBagSlot(), bagged->GetSlot(), room, displacedItem, true)" not in fn:
        raise AssertionError("equip-by-guid must check the displaced piece's bag room with Player::CanStoreItem before the swap")
    if "bot->SwapItem(from, dest)" not in fn:
        raise AssertionError("equip-by-guid must move the instance with Player::SwapItem")
    if re.search(r'\bDestroyItem\(|\bEquipNewItem\(|\bRemoveItem\(|\bStoreItem\(', fn):
        raise AssertionError("equip-by-guid must not destroy anything or hand-move the piece: SwapItem alone moves it")
    # The reasons the caller can act on.
    for code in ("bad-guid", "no-such-item", "not-in-bags", "bags-full", "swap-failed"):
        if '"%s"' % code not in fn:
            raise AssertionError("equip-by-guid lacks the refusal reason %s" % code)
    if "ParseGuidText(" not in fn or "target::ParseGuidCounterWord(" not in fn:
        raise AssertionError("equip-by-guid must accept the created= decimal low part and the 32-hex GUID text")
    # The one record: the requested instance, the worn instance and the displaced instances (re-resolved after the swap).
    if not re.search(r'Rec\("equip"\)', fn) or 'Reply reply(handler, args, "equip")' not in fn:
        raise AssertionError("equip-by-guid reply must be an `equip` record")
    if "bot->GetItemByGuid(pieceGuid)" not in fn or "locate(displacedGuid, answer.displaced)" not in fn:
        raise AssertionError("equip-by-guid must re-resolve the displaced piece by the GUID it kept before the swap")
    for key in ('S("bot"', 'S("guid"', 'N("item"', 'S("result"', 'S("why"', 'S("worn"', 'S("displaced"'):
        if key not in fn:
            raise AssertionError("equip-by-guid record lacks %s" % key)
    for key in ('N("displaced_bag"', 'N("displaced_slot"'):
        if key not in fn:
            raise AssertionError("equip-by-guid record must name where the displaced piece landed (%s)" % key)

    # `.tb gear ... show` lists each worn piece's instance low part.
    if GEAR_GUID not in party:
        raise AssertionError("gear show must print the worn instance's GUID low part")
    if party.index(GEAR_GUID) < party.index('if (verb == "show")'):
        raise AssertionError("the worn instance GUID must be printed by the gear show form")

    if "bool IsEquipWord(" not in pure or 'word == "guid" || IsIdWord(word)' not in pure.replace("\n", " "):
        raise AssertionError("TbTestTargetPure.h missing IsEquipWord (an item id or the guid keyword)")

    line = next((l for l in docs.splitlines() if l.startswith("* `.tb equip [<character>] guid <guid>`")), "")
    if not line:
        raise AssertionError("TB-COMMANDS.md has no `.tb equip ... guid <guid>` contract line")
    for needle in ("equip bot=.. guid=<guid low part>", "worn=<guid low part>", "displaced=<guid low part>", "no-such-item", "not-in-bags", "bags-full", "in-trade"):
        if needle not in line:
            raise AssertionError("TB-COMMANDS.md equip-by-guid line must carry %s" % needle)
    # item= and name= are absent when the instance is unknown: the contract must bracket them, not promise them on every record.
    if "[item=<id>] [name=..]" not in line:
        raise AssertionError("TB-COMMANDS.md equip-by-guid line must bracket item= and name= (no-such-item omits them)")
    item_line = next((l for l in docs.splitlines() if l.startswith("* `.tb equip [<character>] <item id>")), "")
    if not item_line:
        raise AssertionError("TB-COMMANDS.md has no `.tb equip ... <item id>` contract line")
    if "[name=..]" not in item_line or "in-trade" not in item_line:
        raise AssertionError("TB-COMMANDS.md item-id line must bracket name= and carry in-trade")
    gear_line = next((l for l in docs.splitlines() if l.startswith("* `.tb gear <bot|party [leader]> show")), "")
    if "guid=<item instance low part>" not in gear_line:
        raise AssertionError("TB-COMMANDS.md gear show line must carry the worn instance's GUID")
    if "`.tb equip <bot> guid <guid>`" not in admin:
        raise AssertionError("docs/server/admin-commands.md must list `.tb equip <bot> guid <guid>`")


class EquipGuidWiring(unittest.TestCase):
    def test_wiring(self):
        check()

    def test_mutations_are_caught(self):
        with self.assertRaises(AssertionError):
            check(scripts=SCRIPTS.replace('"equip",  TortoiseBots', '"equipX",  TortoiseBots'))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace(", target::IsEquipWord)", ")"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace('Lower(args.w[start]) == "guid"', 'Lower(args.w[start]) == "guidX"'))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("bot->GetItemByGuid(instance)", "bot->GetItemByGuid(ObjectGuid::Empty)"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("bot->SwapItem(from, dest)", "bot->RemoveItem(from, 0, true)"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("target::IsBagStack(", "Player::IsInventoryPos("))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace('"not-in-bags"', '"not-worn"'))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("bot->GetTradeData()", "bot->GetItemByGuid(ObjectGuid::Empty)"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace('"bags-full"', '"full"'))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace('N("displaced_bag"', 'N("bag"'))
        with self.assertRaises(AssertionError):
            check(party=PARTY.replace(GEAR_GUID, ""))
        with self.assertRaises(AssertionError):
            check(docs=DOCS.replace("worn=<guid low part>", "worn=<item id>"))
        with self.assertRaises(AssertionError):
            check(admin=ADMIN.replace("`.tb equip <bot> guid <guid>`", "`.tb equip`"))

    def test_self_target_cpp(self):
        cxx = shutil.which("g++")
        if not cxx:
            self.skipTest("no g++ on PATH")
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_tb_self_target"
            built = subprocess.run(
                [cxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT),
                 str(ROOT / "forever/tools/test_tb_self_target.cpp"), "-o", str(exe)],
                capture_output=True, text=True,
            )
            self.assertEqual(built.returncode, 0, built.stderr)
            ran = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        try:
            check(kit=KIT.replace("bot->SwapItem(from, dest)", "bot->RemoveItem(from, 0, true)"))
        except AssertionError as e:
            print("mutation caught:", e)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
