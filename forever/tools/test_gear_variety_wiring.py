#!/usr/bin/env python3
"""Wiring pins for varied companion gear and `.bot regear` (issue #26, `forever/src/host/gear/TbGearVarietyPure.h`).

The pure rules live in `TbGearVarietyPure.h` (checked by `forever/tools/test_gear_variety_pure.cpp`); these pins prove the
live half uses them:
  * the switch is read off by default and the wait is configurable;
  * hire provisioning hands a VarietyContext to both gear calls;
  * the autogear pass takes the varied pick and ends a slot on a "no" (never walks to a better candidate);
  * `.bot regear` is dispatched and checks the run, pool, combat, ownership and cooldown rules;
  * `.tb gear set` (the GM path) stays deterministic.

Run:
  python3 -m unittest forever/tools/test_gear_variety_wiring.py
  python3 forever/tools/test_gear_variety_wiring.py --mutate   # must catch every mutation (exit 0 only then)
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PURE = (ROOT / "forever/src/host/gear/TbGearVarietyPure.h").read_text()
CONFIG_H = (ROOT / "ai/playerbot/PlayerbotAIConfig.h").read_text()
CONFIG_CPP = (ROOT / "ai/playerbot/PlayerbotAIConfig.cpp").read_text()
AUTOGEAR = (ROOT / "forever/src/host/TbAutogear.cpp").read_text()
AUTOGEAR_H = (ROOT / "forever/src/host/TbAutogear.h").read_text()
PROVISION = (ROOT / "forever/src/host/hire/TbHireProvision.cpp").read_text()
PARTY = (ROOT / "forever/src/host/TbPartyState.cpp").read_text()
TIERS = (ROOT / "forever/src/host/hire/TbHireTiers.cpp").read_text()
GEARGEN = (ROOT / "forever/src/host/gear/TbGearGen.cpp").read_text()
GEARGEN_H = (ROOT / "forever/src/host/gear/TbGearGen.h").read_text()
PLAYER_CMD = (ROOT / "forever/src/host/player/TbPlayerCmd.cpp").read_text()


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


def check_pure(src):
    for needle in (
        "% set.size()",
        "kGuardIlvlTotal = 16;",
        "kGuardScorePercent = 96;",
        "kAutoSwapPercent = 110;",
        "if (lockSets && ranked[0].inItemSet)",
        "if (lockSets && c.inItemSet)",
        "struct TierSlotChoice",
        "inline TierSlotChoice TierSlotPick(",
        "inline std::uint32_t RegearSalt(",
        "score * 100" if "score * 100" in src else "scorePercent",
    ):
        if needle not in src:
            raise AssertionError("TbGearVarietyPure.h missing: %s" % needle)


def check_config(config_cpp, config_h):
    for needle in (
        'config.GetBoolDefault("AiPlayerbot.VariedCompanionGear", false)',
        'config.GetIntDefault("AiPlayerbot.CompanionRegearCooldown", 300)',
    ):
        if needle not in config_cpp:
            raise AssertionError("PlayerbotAIConfig.cpp missing: %s" % needle)
    for needle in ("bool variedCompanionGear = false;", "uint32 companionRegearCooldown = 300;"):
        if needle not in config_h:
            raise AssertionError("PlayerbotAIConfig.h missing: %s" % needle)


def check_provision(src):
    provision = body(src, "void Provision(Player* bot, Pending const& pending)", "\nvoid SendIntro(")
    for needle in (
        "gear::VarietyContext const variety{ sPlayerbotAIConfig.variedCompanionGear, 0, false, false };",
        "TierKitPoolFillMask(bot, pending.gearTier, pending.specIndex, 0)",
        "gear::SetGearForTarget(bot, specArg, pending.level, -1, variety, poolSlots)",
        "EquipTierSet(bot, pending.gearTier, pending.specIndex, variety)",
    ):
        if needle not in provision:
            raise AssertionError("Provision missing: %s" % needle)


def check_autogear(src):
    for needle in (
        "gear::VarietyCandidateSet(",
        "gear::ChooseVaried(",
        "std::rotate(candidates.begin()",
        "gear::AutoPassSwap(slotOccupied, currentScore, cand.score)",
        "gear::RegearReplaces(slotOccupied, wornEntry, currentScore, varietyBestScore, cand.itemId)",
        "OwnedBotAcceptRangedPick(",
        "if (!want)\n                    break;",
    ):
        if needle not in src:
            raise AssertionError("TbAutogear.cpp missing: %s" % needle)


def check_regear(src, player_cmd):
    if 'verb == "regear"' not in player_cmd:
        raise AssertionError("TbPlayerCmd.cpp must dispatch the regear verb")
    if "autogear::HandleBotRegear(player, caller.gm, scope, AfterFirstWord(rest))" not in player_cmd:
        raise AssertionError("TbPlayerCmd.cpp must call autogear::HandleBotRegear")
    if "bool HandleBotRegear(" not in (ROOT / "forever/src/host/TbAutogear.h").read_text():
        raise AssertionError("TbAutogear.h must declare HandleBotRegear")
    regear = body(src, "bool HandleBotRegear(", "\nvoid AddScripts()")
    for needle in (
        "run::BotInRunningRun(bot)",
        "BotMgr::Instance().IsPoolBot(bot->GetGUID())",
        "bot->IsInCombat()",
        "player::SummonCooldownLeft(nowMs, RegearStampOf(bot->GetGUID().GetCounter()),",
        "sPlayerbotAIConfig.companionRegearCooldown, callerGm, left)",
        "player::OwnsGameAccount(scope, entry->AccountId)",
        "HireLifecycle::Instance().GetMaster(bot->GetGUID()) == caller->GetGUID()",
        "sPlayerbotAIConfig.ownedBotAutogearEnabled",
        'Varied companion gear is off (AiPlayerbot.VariedCompanionGear = 0).',
        "gear::RegearSalt(static_cast<uint32>(GameTime::GetGameTime()), NextRegearSequence())",
        "RegearCompanion: caller=",
    ):
        if needle not in regear:
            raise AssertionError("HandleBotRegear missing: %s" % needle)


def check_tier_offhand(src):
    for needle in (
        "equipOne(equipId, chosenProto, !havePick)",
        "equipOne(equipId, proto, true)",
        "if (mayClearOffhand && slot == EQUIPMENT_SLOT_MAINHAND &&",
    ):
        if needle not in src:
            raise AssertionError("TbHireTiers.cpp missing: %s" % needle)


def check_gm_deterministic(party_src):
    set_path = body(party_src, 'if (verb == "set")', '// Form 4:')
    if "SetGearForTarget(target, specArg, levelArg, qualityArg)" not in set_path:
        raise AssertionError("`.tb gear set` must call SetGearForTarget without a VarietyContext")
    if "VarietyContext" in party_src:
        raise AssertionError("`.tb gear set` must stay deterministic (no VarietyContext)")


def check_pure_test_passes():
    if not shutil.which("g++"):
        return
    src = ROOT / "forever/tools/test_gear_variety_pure.cpp"
    with tempfile.TemporaryDirectory() as tmp:
        exe = pathlib.Path(tmp) / "test_gear_variety_pure"
        build = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I.", str(src), "-o", str(exe)],
            cwd=ROOT, capture_output=True, text=True)
        if build.returncode != 0:
            raise AssertionError("test_gear_variety_pure does not compile:\n" + build.stderr[-2000:])
        run = subprocess.run([str(exe)], capture_output=True, text=True)
    if run.returncode != 0:
        raise AssertionError("test_gear_variety_pure failed:\n" + run.stdout[-2000:] + run.stderr[-2000:])


def check_tier_slots(src):
    equip = body(src, "bool EquipTierSet(", "std::string TierName(")
    for needle in (
        "std::vector<uint32> const ids = gear::TierSlotItems(row.itemId, placed, altIds);",
        "if (ids.empty())",
        "tableTaken = items.front().itemId != row.itemId;",
        "havePick = equipId != row.itemId;",
        "if (!equipped && tableTaken)",
        "else if (!equipped && equipId != row.itemId)",
    ):
        if needle not in equip:
            raise AssertionError("EquipTierSet missing: %s" % needle)
    if "items.push_back({ row.itemId," in equip:
        raise AssertionError("EquipTierSet must drop the table item when the other slot of its kind placed it")


def check_tier_regear_reroll(src):
    equip = body(src, "bool EquipTierSet(", "std::string TierName(")
    for needle in (
        "bool const regear = variety.on && variety.regear;",
        "if (!variety.on && wornEntry == row.itemId)",
        "gear::TierSlotChoice const choice = gear::TierSlotPick(items, tierSet, bot->GetGUID().GetCounter(), slot,",
        "variety.salt, tierBudget, wornEntry, regear)",
        "if (choice.keepWorn)",
        "placed.push_back(held.itemId);",
        "gear::VarietyCommit(tierBudget, tierBase, held);",
        "havePick = equipId != row.itemId;",
    ):
        if needle not in equip:
            raise AssertionError("EquipTierSet missing: %s" % needle)
    if "TierSkipSlot(" in equip:
        raise AssertionError("EquipTierSet must decide after the draw (TierSlotPick), never skip a regear first")


def check_tier_canonical_spec(src):
    equip = body(src, "bool EquipTierSet(", "std::string TierName(")
    for needle in (
        "std::string const canonicalSpec = ai::CanonicalSpecName(classId, key);",
        "ai::CandidateFitsSlotPolicy(*cand, classId, canonicalSpec, 60, slot, 4, bot->CanDualWield(),",
    ):
        if needle not in equip:
            raise AssertionError("EquipTierSet missing: %s" % needle)


def check_regear_contract_hire(src):
    regear = body(src, "bool HandleBotRegear(", "\nvoid AddScripts()")
    for needle in (
        "uint8 const tier = HireLifecycle::Instance().GearTier(bot->GetGUID());",
        "uint32 ownedSlots = 0;",
        "if (tier == 0 || !hire::EquipTierSet(bot, tier, -1, variety, &ownedSlots, true))",
        "uint32 const levelledSlots = gear::kGearAllSlots & ~ownedSlots;",
        'gear::SetGearForTarget(bot, "", bot->GetLevel(), -1, variety, levelledSlots);',
    ):
        if needle not in regear:
            raise AssertionError("HandleBotRegear missing: %s" % needle)
    if regear.index("hire::EquipTierSet(") > regear.index("uint32 const levelledSlots"):
        raise AssertionError("a contract hire must place the set before the levelled slots are redrawn")
    if "if (levelledSlots)" not in regear:
        raise AssertionError("a hire whose contract set fills every slot runs no levelled pass")


def check_gear_slot_mask(src):
    fn = body(src, "GearSetOutcome SetGearForTarget(", "} // namespace gear")
    for needle in (
        "uint32 slotMask",
        "if ((slotMask & (uint32(1) << slot)) == 0)\n            continue;",
        "if ((slotMask & (uint32(1) << slot)) == 0)\n            if (Item* kept = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))",
        "if ((slotMask & (uint32(1) << EQUIPMENT_SLOT_MAINHAND)) == 0)",
        "if (slot == EQUIPMENT_SLOT_MAINHAND)\n                    mainHandIsTwoHanded = cand.inventoryType == INVTYPE_2HWEAPON;",
    ):
        if needle not in fn:
            raise AssertionError("SetGearForTarget missing: %s" % needle)


def check_gear_all_slots(gen_h):
    # Slots 0-17, no more: the levelled pass's complement mask must be empty when a contract set fills every slot.
    if "inline constexpr uint32 kGearAllSlots = 0x3FFFFu;" not in gen_h:
        raise AssertionError("TbGearGen.h must define kGearAllSlots as the 18 equipment-slot bits")
    if "uint32 slotMask = kGearAllSlots" not in gen_h:
        raise AssertionError("SetGearForTarget must default to kGearAllSlots")


def check_tier_owned_slots(src):
    equip = body(src, "bool EquipTierSet(", "std::string TierName(")
    for needle in (
        "if (outOwnedSlots)\n        *outOwnedSlots = 0;",
        "auto own = [&ownedSlots](uint8 slot) { ownedSlots |= uint32(1) << slot; };",
        "if (outOwnedSlots)\n        *outOwnedSlots = ownedSlots;",
    ):
        if needle not in equip:
            raise AssertionError("EquipTierSet missing: %s" % needle)
    if equip.count("own(slot);") != 5:
        raise AssertionError("EquipTierSet must mark every slot it leaves with a set piece or a kept cosmetic (five sites)")


def check_tier_main_hand_before_offhand(src):
    equip = body(src, "bool EquipTierSet(", "std::string TierName(")
    fn = body(equip, "auto equipOne = [&]", "};")
    check_at = fn.find("bot->CanEquipNewItem(slot, dest, id, oldItem != nullptr)")
    clear_at = fn.find("DestroyItem(offhand->GetBagSlot()")
    if check_at < 0 or clear_at < 0 or clear_at < check_at:
        raise AssertionError("equipOne must check the main hand before clearing the off hand")


def check_equip_replaces_after_check(src):
    fn = body(src, "bool EquipCandidateInSlot(", "\n} // namespace")
    check_at = fn.find("target->CanEquipNewItem(slot, dest, itemId, true)")
    destroy_at = fn.find("target->DestroyItem(existing->GetBagSlot()")
    if "if (existing && destroyReplaced)" not in fn:
        raise AssertionError("EquipCandidateInSlot must keep the destroyReplaced branch")
    if check_at < 0 or destroy_at < 0 or destroy_at < check_at:
        raise AssertionError("EquipCandidateInSlot must check the equip before destroying the worn piece")


class GearVarietyWiring(unittest.TestCase):
    def test_pure_core(self):
        check_pure(PURE)

    def test_pure_rules_compile_and_pass(self):
        check_pure_test_passes()

    def test_switch_and_cooldown_keys(self):
        check_config(CONFIG_CPP, CONFIG_H)

    def test_provision_variety(self):
        check_provision(PROVISION)

    def test_autogear_variety(self):
        check_autogear(AUTOGEAR)

    def test_regear_rules(self):
        check_regear(AUTOGEAR, PLAYER_CMD)

    def test_gm_gear_set_is_deterministic(self):
        check_gm_deterministic(PARTY)

    def test_a_refused_varied_two_hander_keeps_the_off_hand(self):
        check_tier_offhand(TIERS)

    def test_two_rings_never_take_one_item(self):
        check_tier_slots(TIERS)

    def test_a_regear_redraws_a_worn_table_item(self):
        check_tier_regear_reroll(TIERS)

    def test_the_tier_slot_check_gets_the_canonical_spec(self):
        check_tier_canonical_spec(TIERS)

    def test_a_replaced_piece_is_checked_before_it_is_destroyed(self):
        check_equip_replaces_after_check(GEARGEN)

    def test_a_hire_regear_redraws_the_set_and_the_slots_it_cannot_fill(self):
        check_regear_contract_hire(AUTOGEAR)

    def test_the_levelled_pass_honours_its_slot_mask(self):
        check_gear_slot_mask(GEARGEN)

    def test_the_levelled_pass_mask_covers_only_equipment_slots(self):
        check_gear_all_slots(GEARGEN_H)

    def test_the_set_reports_the_slots_it_covers(self):
        check_tier_owned_slots(TIERS)

    def test_a_two_hand_pick_checks_before_it_clears_the_off_hand(self):
        check_tier_main_hand_before_offhand(TIERS)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        mutations = [
            ("hash pick", check_pure, (PURE.replace("% set.size()", "0"),)),
            ("item-level guard", check_pure, (PURE.replace("kGuardIlvlTotal = 16;", "kGuardIlvlTotal = 160;"),)),
            ("set lock", check_pure, (PURE.replace("if (lockSets && c.inItemSet)\n            continue;", ""),)),
            ("autogear break", check_autogear, (AUTOGEAR.replace("if (!want)\n                    break;",
                                                                 "if (!want)\n                    continue;"),)),
            ("cooldown exemption", check_regear,
             (AUTOGEAR.replace("sPlayerbotAIConfig.companionRegearCooldown, callerGm, left)",
                               "sPlayerbotAIConfig.companionRegearCooldown, false, left)"), PLAYER_CMD)),
            ("tier off-hand", check_tier_offhand, (TIERS.replace("equipOne(equipId, chosenProto, !havePick)",
                                                                "equipOne(equipId, chosenProto, true)"),)),
            ("tier slot exclusion", check_tier_slots,
             (TIERS.replace("gear::TierSlotItems(row.itemId, placed, altIds)",
                            "gear::TierSlotItems(row.itemId, {}, altIds)"),)),
            ("tier regear skip", check_tier_regear_reroll,
             (TIERS.replace("        if (!variety.on && wornEntry == row.itemId)",
                            "        if (wornEntry == row.itemId)"),)),
            ("tier kept piece not recorded", check_tier_regear_reroll,
             (TIERS.replace("                placed.push_back(held.itemId);",
                            "                placed.push_back(row.itemId);"),)),
            ("regear salt repeats", check_regear,
             (AUTOGEAR.replace(
                 "gear::RegearSalt(static_cast<uint32>(GameTime::GetGameTime()), NextRegearSequence())",
                 "static_cast<uint32>(GameTime::GetGameTime())"), PLAYER_CMD)),
            ("tier canonical spec", check_tier_canonical_spec,
             (TIERS.replace("ai::CandidateFitsSlotPolicy(*cand, classId, canonicalSpec,",
                            "ai::CandidateFitsSlotPolicy(*cand, classId, key,"),)),
            ("hire regear order", check_regear_contract_hire,
             (AUTOGEAR.replace("hire::EquipTierSet(bot, tier, -1, variety, &ownedSlots)",
                               "hire::EquipTierSet(bot, tier, -1, variety)"),)),
            ("hire regear kit first", check_regear_contract_hire,
             (AUTOGEAR.replace("""            uint32 ownedSlots = 0;
            if (tier == 0 || !hire::EquipTierSet(bot, tier, -1, variety, &ownedSlots))
                ownedSlots = 0;
            uint32 const levelledSlots = gear::kGearAllSlots & ~ownedSlots;
            if (levelledSlots)
                gear::SetGearForTarget(bot, "", bot->GetLevel(), -1, variety, levelledSlots);""",
                 """            if (tier == 0)
                gear::SetGearForTarget(bot, "", bot->GetLevel(), -1, variety);
            else
                hire::EquipTierSet(bot, tier, -1, variety);"""),)),
            ("hire regear no levelled pass", check_regear_contract_hire,
             (AUTOGEAR.replace("            if (levelledSlots)\n", "            if (false)\n"),)),
            ("levelled mask ignored", check_gear_slot_mask,
             (GEARGEN.replace("        if ((slotMask & (uint32(1) << slot)) == 0)\n            continue;\n", ""),)),
            ("two-hand flag only rises", check_gear_slot_mask,
             (GEARGEN.replace("""                if (slot == EQUIPMENT_SLOT_MAINHAND)
                    mainHandIsTwoHanded = cand.inventoryType == INVTYPE_2HWEAPON;""",
                 """                if (slot == EQUIPMENT_SLOT_MAINHAND && cand.inventoryType == INVTYPE_2HWEAPON)
                    mainHandIsTwoHanded = true;"""),)),
            ("mask covers too many slots", check_gear_all_slots,
             (GEARGEN_H.replace("kGearAllSlots = 0x3FFFFu;", "kGearAllSlots = ~uint32(0);"),)),
            ("two-hand seed ignores the mask", check_gear_slot_mask,
             (GEARGEN.replace("    if ((slotMask & (uint32(1) << EQUIPMENT_SLOT_MAINHAND)) == 0)\n", "    if (true)\n"),)),
            ("set slots not reported", check_tier_owned_slots,
             (TIERS.replace("        own(slot);\n", ""),)),
            ("tier off-hand cleared first", check_tier_main_hand_before_offhand,
             (TIERS.replace(
                 """            uint16 dest = 0;
            // Check the new main hand first: the core reserves bag space for the worn off hand here, so a refusal must
            // not have cleared it.
            if (bot->CanEquipNewItem(slot, dest, id, oldItem != nullptr) != EQUIP_ERR_OK)
                return false;
            if (mayClearOffhand && slot == EQUIPMENT_SLOT_MAINHAND &&
                idProto->GetInventoryType() == INVTYPE_2HWEAPON)
                if (Item* offhand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                    bot->DestroyItem(offhand->GetBagSlot(), offhand->GetSlot(), true);""",
                 """            if (mayClearOffhand && slot == EQUIPMENT_SLOT_MAINHAND &&
                idProto->GetInventoryType() == INVTYPE_2HWEAPON)
                if (Item* offhand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                    bot->DestroyItem(offhand->GetBagSlot(), offhand->GetSlot(), true);
            uint16 dest = 0;
            if (bot->CanEquipNewItem(slot, dest, id, oldItem != nullptr) != EQUIP_ERR_OK)
                return false;"""),)),
            ("destroy before check", check_equip_replaces_after_check,
             (GEARGEN.replace(
                 "    if (existing && destroyReplaced)\n    {\n        if (target->CanEquipNewItem(slot, dest, itemId, true) != EQUIP_ERR_OK)\n        {\n            outStatus = \"refused\";\n            outCode = \"core-refused\";\n            return false;\n        }\n        target->DestroyItem(existing->GetBagSlot(), existing->GetSlot(), true);\n        existing = nullptr;\n    }",
                 "    if (existing && destroyReplaced)\n    {\n        target->DestroyItem(existing->GetBagSlot(), existing->GetSlot(), true);\n        existing = nullptr;\n    }"),)),
        ]
        for name, fn, sources in mutations:
            try:
                fn(*sources)
            except AssertionError:
                print("MUTATION CAUGHT: %s" % name)
                continue
            print("ERROR: %s mutation survived" % name, file=sys.stderr)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
