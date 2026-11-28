#!/usr/bin/env python3
"""Wiring pins for the remembered gear mode (issue #407).

The decisions themselves are the pure half's (forever/tools/test_gear_refit_policy.cpp and the pool-mask cases in
test_hire_tiers_pure.cpp, compiled and run below when g++ is there). This file pins what a source read can: the table
and its migration, where a mode is written, the refit on an explicit spec/talent change, and the kit-slot mask at every
pool path before a tier kit.
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
checks = 0
failed = 0


def read(relative):
    with open(os.path.join(ROOT, relative), encoding="utf-8") as handle:
        return handle.read()


def check(condition, message):
    global checks, failed
    checks += 1
    if condition:
        print("ok: " + message)
    else:
        failed += 1
        print("FAIL: " + message)


def run_test(name):
    compiler = shutil.which("g++")
    if not compiler:
        print("ok: g++ absent; " + name + " was not compiled")
        return
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, name)
        build = subprocess.run(
            [compiler, "-std=c++20", "-O1", "-Wall", "-Wextra", "-I", ROOT, "-I", os.path.join(ROOT, "forever", "src"),
             os.path.join(ROOT, "forever", "tools", name + ".cpp"), "-o", exe],
            capture_output=True, text=True)
        check(build.returncode == 0, name + " compiles")
        if build.returncode == 0:
            run = subprocess.run([exe], capture_output=True, text=True)
            check(run.returncode == 0 and "PASS" in run.stdout, name + " passes")


def main():
    sql = read("forever/sql/characters/2026_11_28_00_tb_gear_mode.sql")
    store = read("forever/src/host/gear/TbGearMode.cpp")
    scripts = read("forever/src/TbScripts.cpp")
    lifecycle = read("forever/src/host/hire/TbHireLifecycle.cpp")
    reset = read("forever/src/host/pool/TbPoolReset.cpp")
    provision = read("forever/src/host/hire/TbHireProvision.cpp")
    autogear = read("forever/src/host/TbAutogear.cpp")
    orders = read("forever/src/host/TbOrders.cpp")
    talents = read("forever/src/host/TbTalents.cpp")
    party = read("forever/src/host/TbPartyState.cpp")
    tiers = read("forever/src/host/hire/TbHireTiersPure.h")

    check("CREATE TABLE IF NOT EXISTS `tortoise_bots_gear_mode`" in sql, "the migration creates the gear-mode table")
    for column in ["guid", "tier", "ilvl_cap", "updated"]:
        check("`" + column + "`" in sql, "the table has " + column)
    check("CREATE TABLE IF NOT EXISTS `tortoise_bots_gear_mode`" in store, "the module can create its own table")
    check('kTable = "tortoise_bots_gear_mode"' in store, "the store owns the table name")
    check("void LoadGearModes()" in store, "the store loads at startup")
    check("void RememberGearMode(" in store, "the store writes a mode")
    check("void ForgetGearMode(" in store, "the store forgets a mode synchronously")

    check("gear::LoadGearModes();" in scripts, "world start loads the remembered modes")
    check("gear::ForgetGearMode(guidLow);" in lifecycle, "deleting a hire drops its gear mode")
    check("gear::ForgetGearMode(static_cast<std::uint32_t>(guid));" in reset, "a pool reset drops its gear mode")
    check("gear::RememberGearMode(" in provision, "provisioning a hire records its tier")
    check("TierKitPoolFillMask(bot, pending.gearTier, pending.specIndex, 0)" in provision,
          "the pool pass before a hire kit fills only unclaimed slots")
    check("gear::RememberGearMode(" in autogear, "autogear records the cap")
    check("TierKitPoolFillMask(bot, tier, -1, parsed.ilvlCap)" in autogear,
          "autogear leaves a hire's kit slots to the kit")
    check("MoveAboveCapWorn(bot, parsed.ilvlCap)" in autogear, "autogear moves above-cap worn pieces to the bags")
    check("void RefitRecordedGearMode(Player* bot)" in autogear, "the refit lives with the gear passes")
    check("EquipTierSet(bot, mode.tier, -1, gear::VarietyContext{}, nullptr, true, mode.ilvlCap)" in autogear,
          "a recorded kit refits even with the tier switch off")
    check("autogear::RefitRecordedGearMode(bot);" in orders, "an explicit spec change refits")
    check("autogear::RefitRecordedGearMode(bot);" in talents, "an explicit talent change refits")
    check("gear::RememberGearMode(" in party, "`.tb gear set` records the pool mode")

    check("TierPoolFillSlotMask(" in tiers, "the pure half computes the kit-slot mask")
    check("TierWornCopySlot(" in tiers, "the pure half finds a paired worn copy")
    check("RecordedTierUsable(" in tiers, "a recorded tier survives the master switch")

    run_test("test_gear_refit_policy")
    run_test("test_hire_tiers_pure")

    print("PASS: gear mode wiring" if not failed else "FAIL: gear mode wiring")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
