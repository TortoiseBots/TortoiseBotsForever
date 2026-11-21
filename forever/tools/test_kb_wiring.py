#!/usr/bin/env python3
"""Wiring pins for S3 (throws, falls and forced speed).

The decision is pure (forever/src/host/TbThrownPure.h, tested by test_thrown.cpp); the host watcher watches every
bot's EFFECT_MOTION spline, the engine's NoteThrown keeps IsJumping up, and the landing goes through the core's
own fall code. Run:
  python3 -m unittest forever/tools/test_kb_wiring.py
  python3 forever/tools/test_kb_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PURE = (ROOT / "forever/src/host/TbThrownPure.h").read_text()
THROWN = (ROOT / "forever/src/host/TbThrown.cpp").read_text()
THROWN_H = (ROOT / "forever/src/host/TbThrown.h").read_text()
KB_COMPAT = (ROOT / "forever/src/compat/TbCompat_KB.h").read_text()
UNPORTED_COMPAT = (ROOT / "forever/src/compat/TbCompat_Unported.h").read_text()
BRAIN = (ROOT / "forever/src/host/TbEngineBrain.cpp").read_text()
BRAIN_H = (ROOT / "forever/src/host/TbEngineBrain.h").read_text()
MGR = (ROOT / "forever/src/TbBotMgr.cpp").read_text()
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
PARTY_STATE = (ROOT / "forever/src/host/TbPartyState.cpp").read_text()
AI_H = (ROOT / "ai/playerbot/PlayerbotAI.h").read_text()
FEATURES = (ROOT / "ai/playerbot/UnportedFeatures.h").read_text()
UNPORTED = (ROOT / "forever/docs/UNPORTED.md").read_text()
COMMANDS = (ROOT / "forever/docs/TB-COMMANDS.md").read_text()
LIST = (ROOT / "forever/SLICE-KB.txt").read_text()
PURE_TEST = (ROOT / "forever/tools/test_thrown.cpp").read_text()


def check_pure(pure):
    for needle in ("enum class Kind", "Start", "Flying", "Land", "struct State", "jumpUntilMs",
                   "Step Observe(State& state, bool effectMotion, bool splineDone, float z, uint32_t nowMs, uint32_t remainingMs)"):
        if needle not in pure:
            raise AssertionError("TbThrownPure.h misses " + needle)
    if "state.jumpUntilMs = nowMs + remainingMs + 1000;" not in pure:
        raise AssertionError("a start does not set the jump deadline")
    if "int32_t(until - state.jumpUntilMs) > 0" not in pure:
        raise AssertionError("a refresh can lower the jump deadline")
    if "bool const flyingNow = effectMotion && !splineDone;" not in pure:
        raise AssertionError("the flight test is not generator and spline")
    if "if (state.flying && !state.landed)" not in pure:
        raise AssertionError("a landing needs a start and is reported once")


def check_watcher(thrown, compat):
    if "GetCurrentMovementGeneratorType() == EFFECT_MOTION_TYPE" not in thrown:
        raise AssertionError("TbThrown.cpp does not watch EFFECT_MOTION")
    if "bot->movespline->Finalized()" not in thrown or "bot->movespline->timeRemaining()" not in thrown:
        raise AssertionError("TbThrown.cpp does not read the spline")
    if "Observe(record.flight" not in thrown:
        raise AssertionError("TbThrown.cpp does not use the pure decision")
    if "engine::NoteThrown(brain, step.jumpUntilMs, true)" not in thrown:
        raise AssertionError("a start is not handed to the engine")
    if "tbcompat::FallLandCompat(bot, step.apexZ)" not in thrown:
        raise AssertionError("a landing does not take the core fall damage")
    if "record.falldmg" not in thrown or "++record.thrown" not in thrown:
        raise AssertionError("the state counters are not kept")
    # The core reads its own position and last-fall z; both must be put where its handler leaves them, in this order.
    for needle in ("bot->m_movementInfo.pos.Relocate(", "bot->SetFallInformation(0, apexZ);", "bot->HandleFall();",
                   "bot->SetFallInformation(0, bot->GetPositionZ());"):
        if needle not in compat:
            raise AssertionError("TbCompat_KB.h misses " + needle)
    if compat.index("Relocate(") > compat.index("HandleFall()"):
        raise AssertionError("m_movementInfo.pos is relocated after the fall is calculated")
    if compat.index("SetFallInformation(0, apexZ)") > compat.index("HandleFall()"):
        raise AssertionError("the apex is set after the fall is calculated")


def check_engine(brain, ai_h, brain_h):
    stub = brain[brain.index("#else   // not built with the slice"):]
    if "void NoteThrown(Brain*, uint32, bool) {}" not in stub:
        raise AssertionError("the OFF build has no NoteThrown stub")
    body = brain[brain.index("void NoteThrown(Brain* brain"):]
    body = body[:body.index("\n}\n")]
    if "pai->InterruptSpell(false, \"knockback\")" not in body or "pai->ResetJumpDestination()" not in body:
        raise AssertionError("a start does not stop the cast and the old jump target")
    if "if (int32(jumpUntilMs - pai->GetJumpTime()) > 0)" not in body:
        raise AssertionError("the jump deadline can be lowered")
    if "pai->SetJumpTime(jumpUntilMs);" not in body:
        raise AssertionError("the jump deadline is not set")
    if "uint32 GetJumpTime() const { return jumpTime; }" not in ai_h:
        raise AssertionError("PlayerbotAI.h has no jump-time getter")
    if "void NoteThrown(Brain* brain, uint32 jumpUntilMs, bool start);" not in brain_h:
        raise AssertionError("TbEngineBrain.h does not declare NoteThrown")


def check_wiring(mgr, scripts, party_state, unported_compat):
    if "kb::Update(me, bot.brain.get());" not in mgr:
        raise AssertionError("BotMgr::Update does not run the watcher for every bot")
    if "kb::Forget(leaving);" not in mgr:
        raise AssertionError("BotMgr::OnPlayerLogout does not drop the state")
    if '{ "knock",  TortoiseBots::kb::HandleKnock' not in scripts:
        raise AssertionError(".tb knock is not registered")
    if '{ "speed",  TortoiseBots::kb::HandleSpeed' not in scripts:
        raise AssertionError(".tb speed is not registered")
    if "kb::AppendThrownState(rec, bot);" not in party_state:
        raise AssertionError(".tb state does not print the thrown keys")
    if "inline void SetFallInformationCompat(Player* player, float z) { player->SetFallInformation(0, z); }" not in unported_compat:
        raise AssertionError("SetFallInformationCompat is still a no-op on ForeverCore")


def check_rows(features, unported, commands, listing):
    if "X(IncomingSpeedChange," not in features or "| incoming: forced speed change |" not in unported:
        raise AssertionError("the forced-speed row is gone although the legacy packet path names it")
    if "nothing to ack: ForeverCore applies `SetSpeedRate` at once (the ack only clears the core's resend bookkeeping)" not in unported:
        raise AssertionError("the forced-speed row is not reworded for S3")
    if "IncomingKnockBack" not in features or "incoming: knock back" not in unported:
        raise AssertionError("the knock-back row is still referenced by the legacy packet path")
    if "jump, fall and knockback" not in features or "jump, fall and knockback" not in unported:
        raise AssertionError("the jump/fall row is gone")
    if "no bot-started jumps (D5); thrown landings take the core's fall damage" not in unported:
        raise AssertionError("the jump/fall row is not reworded")
    if ".tb knock <bot> <speedXY> <speedZ>" not in commands or ".tb speed <bot> run|walk|swim <rate>" not in commands:
        raise AssertionError("TB-COMMANDS does not document the two commands")
    for key in ("thrown=", "falldmg=", "runrate="):
        if key not in commands:
            raise AssertionError("TB-COMMANDS does not document " + key)
    w1 = (ROOT / "forever/SLICE-W1.txt").read_text()
    if not listing.startswith(w1.splitlines()[0] + "\n") and not listing.startswith("#"):
        raise AssertionError("SLICE-KB.txt is not built on SLICE-W1.txt")
    if "forever/src/host/TbThrownPure.h" not in listing or "forever/src/compat/TbCompat_KB.h" not in listing:
        raise AssertionError("SLICE-KB.txt misses the round's files")


class KbWiring(unittest.TestCase):
    def test_pure(self):
        check_pure(PURE)
        self.assertIn("knockback_off_ledge_lands_once_with_apex", PURE_TEST)
        self.assertIn("TestRefreshNeverLowers", PURE_TEST)

    def test_watcher(self):
        check_watcher(THROWN, KB_COMPAT)

    def test_engine(self):
        check_engine(BRAIN, AI_H, BRAIN_H)

    def test_wiring(self):
        check_wiring(MGR, SCRIPTS, PARTY_STATE, UNPORTED_COMPAT)

    def test_rows(self):
        check_rows(FEATURES, UNPORTED, COMMANDS, LIST)

    def test_header_names(self):
        for decl in ("void Update(Player* bot, engine::Brain* brain);", "void Forget(ObjectGuid guid);",
                     "void AppendThrownState(h3::Rec& rec, Player* bot);"):
            self.assertIn(decl, THROWN_H)

    def test_mutation_fails(self):
        with self.assertRaises(AssertionError):
            check_engine(BRAIN.replace("if (int32(jumpUntilMs - pai->GetJumpTime()) > 0)", "if (true)"), AI_H, BRAIN_H)
        with self.assertRaises(AssertionError):
            check_pure(PURE.replace("state.jumpUntilMs = nowMs + remainingMs + 1000;", "state.jumpUntilMs = nowMs;"))


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        check_engine(BRAIN.replace("if (int32(jumpUntilMs - pai->GetJumpTime()) > 0)", "if (true)"), AI_H, BRAIN_H)
        sys.exit(0)
    unittest.main()
