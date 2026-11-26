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
import sys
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
        "gear::SetGearForTarget(bot, specArg, pending.level, -1, variety)",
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


class GearVarietyWiring(unittest.TestCase):
    def test_pure_core(self):
        check_pure(PURE)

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
