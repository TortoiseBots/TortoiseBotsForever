"""Wiring pins for `.tb unequip [<character>] guid <guid>` (issue #398).

The bench deletes a trial's worn copy first: it names the instance GUID the give recorded and the module takes exactly that piece off the
body into the bags with the core's own unequip/store calls. Refused with a reason when the bot does not wear it or the bags are full.

Run:
  python3 -m unittest forever/tools/test_unequip_wiring.py
  python3 forever/tools/test_unequip_wiring.py --mutate   # must FAIL (exit non-zero)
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
H3_HDR = (ROOT / "forever/src/host/TbH3.h").read_text()
H3_OFF = (ROOT / "forever/src/host/TbH3Off.cpp").read_text()
KIT = (ROOT / "forever/src/host/TbTestKit.cpp").read_text()
PURE = (ROOT / "forever/src/host/cmd/TbTestTargetPure.h").read_text()
DOCS = (ROOT / "forever/docs/TB-COMMANDS.md").read_text()
ADMIN = (ROOT / "docs/server/admin-commands.md").read_text()


def function(text, signature):
    fn = text[text.index(signature):]
    return fn[:fn.index("\n}\n")]


def check(scripts=SCRIPTS, hdr=H3_HDR, off=H3_OFF, kit=KIT, pure=PURE, docs=DOCS, admin=ADMIN):
    if not re.search(r'\{\s*"unequip"\s*,\s*TortoiseBots::h3::HandleUnequip\s*,\s*rbac::RBAC_PERM_COMMAND_GM,\s*Console::Yes\s*\}', scripts):
        raise AssertionError('TbScripts.cpp missing the "unequip" GM row -> HandleUnequip')
    if scripts.find('"unequip"') < scripts.find('"removeitem"') or scripts.find('"unequip"') > scripts.find('"use"'):
        raise AssertionError('"unequip" row must sit next to "removeitem"')
    if "bool HandleUnequip(" not in hdr:
        raise AssertionError("TbH3.h missing HandleUnequip")
    if not re.search(r'bool HandleUnequip\([^)]*\)\s*\{\s*return NotBuilt\(handler,\s*args,\s*"unequip"\);\s*\}', off):
        raise AssertionError("TbH3Off.cpp missing the NotBuilt stub")

    fn = function(kit, "bool HandleUnequip(")
    # The test kit's target rule and its reply grammar: `.tb unequip guid <guid>` omits the name and targets the sender.
    if 'TargetArg(handler, args, "unequip", start, target::IsUnequipWord)' not in fn:
        raise AssertionError("unequip must resolve its target through TargetArg(..., target::IsUnequipWord) so `.tb unequip guid <guid>` targets sender")
    targ = function(kit, "Player* TargetArg(")
    if "noNameFirst(lower)" not in targ or "Lower(args.w[0])" not in targ:
        raise AssertionError("TargetArg must check noNameFirst(Lower(args.w[0])) so keyword-leading commands switch to start = 0")
    if "RequireBuilt(handler, args, \"unequip\")" not in fn:
        raise AssertionError("unequip must answer engine-not-built in a build without the engine")
    # The instance is found by GUID, never by entry, count or slot.
    if "GetItemByGuid(guid)" not in fn:
        raise AssertionError("unequip must find the instance with Player::GetItemByGuid")
    # An open trade refuses the move: the core sets Item::IsInTrade only while an offer is accepted, so an offered worn piece is unflagged.
    if "bot->GetTradeData()" not in fn or '"in-trade"' not in fn:
        raise AssertionError("unequip must refuse while the target has an open trade (Player::GetTradeData, in-trade)")
    remove_at = fn.find("bot->RemoveItem(")
    if remove_at < 0 or fn.index("bot->GetTradeData()") > remove_at:
        raise AssertionError("unequip checks the open trade after Player::RemoveItem")
    if not re.search(r'Player::IsEquipmentPos\(', fn):
        raise AssertionError("unequip must refuse an instance that is not worn (Player::IsEquipmentPos)")
    # The core's own unequip and store calls, the ones `.bot item ... unequip` makes (TbAddonInv.cpp).
    for call in ("bot->CanUnequipItem(", "bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, worn, false)", "bot->RemoveItem(", "bot->StoreItem(dest, worn, true)"):
        if call not in fn:
            raise AssertionError("unequip must move the instance with the core's own call %s" % call)
    if re.search(r'DestroyItem|SwapItem', fn):
        raise AssertionError("unequip must not destroy or swap the piece: it moves exactly that instance into the bags")
    # Reasons the caller can act on, and the one record the bench reads.
    for code in ("no-such-item", "not-worn", "bags-full"):
        if '"%s"' % code not in fn:
            raise AssertionError("unequip lacks the refusal reason %s" % code)
    if not re.search(r'Rec\("unequip"\)', fn):
        raise AssertionError('unequip reply must be an `unequip` record')
    for key in ('S("bot"', 'S("guid"', 'N("item"', 'S("result"', 'S("why"'):
        if key not in fn:
            raise AssertionError("unequip record lacks %s" % key)
    if "ParseGuidText(" not in fn or "target::ParseGuidCounterWord(" not in fn:
        raise AssertionError("unequip must accept the created= decimal low part and the 32-hex GUID text")

    if "bool ParseGuidCounterWord(" not in pure:
        raise AssertionError("TbTestTargetPure.h missing the decimal low-part parser ParseGuidCounterWord")
    if "bool IsUnequipWord(" not in pure or 'word == "guid"' not in pure:
        raise AssertionError("TbTestTargetPure.h missing IsUnequipWord for the no-name `guid` keyword")

    line = next((l for l in docs.splitlines() if l.startswith("* `.tb unequip ")), "")
    if not line:
        raise AssertionError("TB-COMMANDS.md has no `.tb unequip` contract line")
    for needle in ("unequip bot=..", "guid=<guid low part>", "not-worn", "bags-full", "in-trade"):
        if needle not in line:
            raise AssertionError("TB-COMMANDS.md `.tb unequip` line must carry %s" % needle)
    if "`.tb unequip" not in admin:
        raise AssertionError("docs/server/admin-commands.md must list `.tb unequip`")


class UnequipWiring(unittest.TestCase):
    def test_wiring(self):
        check()

    def test_mutations_are_caught(self):
        for old, new in (('"unequip", TortoiseBots', '"unequipX", TortoiseBots'),):
            with self.assertRaises(AssertionError):
                check(scripts=SCRIPTS.replace(old, new))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace('TargetArg(handler, args, "unequip"', 'BotArg(handler, args, "unequip"'))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace(", target::IsUnequipWord)", ")"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("bot->CanUnequipItem(", "bot->CanEquipItem("))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, worn, false)", "bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, worn, true)"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("Player::IsEquipmentPos(", "Player::IsInventoryPos("))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace('"bags-full"', '"full"'))
        with self.assertRaises(AssertionError):
            check(docs=DOCS.replace("not-worn", "unworn"))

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
            check(kit=KIT.replace("Player::IsEquipmentPos(", "Player::IsInventoryPos("))
        except AssertionError as e:
            print("mutation caught:", e)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
