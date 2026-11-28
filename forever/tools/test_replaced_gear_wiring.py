"""Wiring pins for the replaced-gear rule (issue #406).

`runtime/policy/provision/ReplacedGearPolicy.h` holds the two decisions (who keeps a replaced piece, what is throwaway
gear of the running operation); `forever/tools/test_replaced_gear_pure.cpp` checks them. This file proves the live gear
paths go through the one seam (`runtime/ReplacedGear.h`, `forever/src/host/gear/TbReplacedGear.cpp`) instead of
destroying what they take off a bot:

  * the pure policy compiles and passes;
  * the seam keeps a player's piece (bags, then the bot's own 30-day mail) and clears a masterless pool bot's;
  * the seed, level top-up, hire tier kit, hire provisioning and both autogear passes use it for every piece they remove;
  * no gear path destroys a worn piece directly any more.

Run:
  python3 -m unittest forever/tools/test_replaced_gear_wiring.py
"""
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SEAM_H = (ROOT / "runtime/ReplacedGear.h").read_text()
SEAM_CPP = (ROOT / "forever/src/host/gear/TbReplacedGear.cpp").read_text()
GEARGEN = (ROOT / "forever/src/host/gear/TbGearGen.cpp").read_text()
TIERS = (ROOT / "forever/src/host/hire/TbHireTiers.cpp").read_text()
AUTOGEAR = (ROOT / "forever/src/host/TbAutogear.cpp").read_text()
PROVISION = (ROOT / "forever/src/host/hire/TbHireProvision.cpp").read_text()
POOL_SPAWN = (ROOT / "forever/src/host/pool/TbPoolSpawn.cpp").read_text()
PURE_TEST = "forever/tools/test_replaced_gear_pure.cpp"


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


def check_seam(hdr, src):
    for needle in (
        "enum class ReplacedGearOutcome",
        "class ThrowawayGearScope",
        "ReplacedGearOutcome ReleaseReplacedItem(Player* bot, Item* item);",
    ):
        if needle not in hdr:
            raise AssertionError("ReplacedGear.h missing: %s" % needle)
    for needle in (
        "KeepsReplacedGear(",
        "DiscardsReplacedGear(",
        "BotMgr::Instance().IsBot(botGuid)",
        "BotMgr::Instance().IsPoolBot(botGuid)",
        "HasLiveRealPlayerMaster(botGuid)",
        "HireLifecycle::Instance().IsHired(botGuid)",
        "ClaimLifecycle::Instance().IsClaimed(",
        "GroupHasRealPlayer(bot)",
        "bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false)",
        "MailDraft(\"Replaced equipment\"",
        "MAIL_STATIONERY_GM",
    ):
        if needle not in src:
            raise AssertionError("TbReplacedGear.cpp missing: %s" % needle)
    if "0xFFFFFFFF" in src or "expire_delay" in src:
        raise AssertionError("the replaced-gear mail must keep the core's default 30-day expiry")


def check_gear_paths(tiers, geargen, autogear, provision, pool_spawn):
    topup = body(geargen, "GearSetOutcome TopUpGearForTarget(", "struct GearEnchantCandidate")
    seed = body(geargen, "GearSetOutcome SeedGearForTarget(", "GearSetOutcome SetGearForTarget(")
    equip = body(geargen, "bool EquipCandidateInSlot(", "\n} // namespace")
    for fn, name in ((topup, "TopUpGearForTarget"), (seed, "SeedGearForTarget")):
        if fn.count("ReleaseReplacedItem(") < 2:
            raise AssertionError("%s must release the worn piece and the displaced off hand" % name)
        if "DestroyItem(worn->GetBagSlot()" in fn or "DestroyItem(off->GetBagSlot()" in fn:
            raise AssertionError("%s still destroys a worn piece" % name)
    if equip.count("ReleaseReplacedItem(") < 2:
        raise AssertionError("EquipCandidateInSlot must release the displaced off hand and the worn piece")
    if "DestroyItem(existing->GetBagSlot()" in equip:
        raise AssertionError("EquipCandidateInSlot must never destroy the worn piece")

    equip_one = body(tiers, "auto equipOne = [&]", "};")
    if equip_one.count("ReleaseReplacedItem(") < 2:
        raise AssertionError("the tier kit must release the displaced off hand and the worn piece")
    if "bot->DestroyItem(" in tiers:
        raise AssertionError("the tier kit must not destroy what a slot held")

    if "StoreOrMailReplacedItem" in autogear:
        raise AssertionError("autogear must use the shared replaced-gear seam, not its own store/mail copy")
    if autogear.count("ReleaseReplacedItem(") < 2:
        raise AssertionError("autogear must release the worn piece and the displaced off hand")
    if "DestroyItem(" in autogear:
        raise AssertionError("autogear must not destroy a worn piece")

    if "ThrowawayGearScope throwawayGear(bot, true);" not in provision:
        raise AssertionError("hire provisioning must treat the starting outfit and levelled kit as throwaway")
    if "ThrowawayGearScope throwawayGear(bot, true);" not in pool_spawn:
        raise AssertionError("the spawn kit must treat a fresh character's starting outfit as throwaway")


class ReplacedGearWiring(unittest.TestCase):
    def test_seam_is_shared_policy(self):
        check_seam(SEAM_H, SEAM_CPP)

    def test_every_gear_path_uses_the_seam(self):
        check_gear_paths(TIERS, GEARGEN, AUTOGEAR, PROVISION, POOL_SPAWN)

    @unittest.skipUnless(shutil.which("g++"), "g++ unavailable")
    def test_pure_policy_compiles_and_passes(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_replaced_gear_pure"
            build = subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", PURE_TEST, "-o", str(exe)],
                cwd=ROOT, capture_output=True, text=True)
            if build.returncode != 0:
                raise AssertionError("test_replaced_gear_pure does not compile:\n" + build.stderr[-2000:])
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            if run.returncode != 0:
                raise AssertionError("test_replaced_gear_pure failed:\n" + run.stdout[-2000:] + run.stderr[-2000:])
            self.assertIn("14 checks, 0 failed", run.stdout)


if __name__ == "__main__":
    unittest.main()
