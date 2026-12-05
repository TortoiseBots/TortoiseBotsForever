#!/usr/bin/env python3
"""Wiring pins for the pool/free-bot charter answer (TBF #607).

No build, no network, no core. The pure decision is compiled and run here, and the integration points are pinned
in the source text:

  1 the policy test builds and passes (sign, guilded, standing invite, hired, refused stranger, no AI, no charter,
    no captured sender)
  2 the charter sink is on for a non-owned bot at login and on a config reload, and only while guilds are on
  3 the session copies a petition offer under the charter sink and a guild invite only under the alt sink
  4 the charter tick runs for a non-owned bot only, and only with guilds on; the alt tick stays owned-only
  5 the packet hook records non-owned offers only while guilds are on and leaves the owner's proof rules intact
  6 the tick takes the captured offer plus its sender proof and requires the proof to match the charter
  7 the decision asks the bot's own security check with the guild level and the same arguments as TortoiseBots
  8 the declines are the bot's guild, its standing guild invite and the hire ledger
  9 the signature goes through the guild host seam
 10 both player-facing docs and the host-service index name the new path

Run:
  python3 -m unittest forever/tools/test_charter_sign_wiring.py
  python3 forever/tools/test_charter_sign_wiring.py
  python3 forever/tools/test_charter_sign_wiring.py --mutate
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PURE_H = ROOT / "forever/src/host/TbHostCharterSignPure.h"
HOST_H = ROOT / "forever/src/host/TbHostCharterSign.h"
HOST_CPP = ROOT / "forever/src/host/TbHostCharterSign.cpp"
ALT_H = ROOT / "forever/src/host/TbHostAltGuild.h"
ALT_CPP = ROOT / "forever/src/host/TbHostAltGuild.cpp"
POLICY_TEST = ROOT / "tools/test_charter_sign_policy.cpp"
SESSION_H = ROOT / "forever/src/TbBotSession.h"
SESSION_CPP = ROOT / "forever/src/TbBotSession.cpp"
BOTMGR = ROOT / "forever/src/TbBotMgr.cpp"
SOCIAL = ROOT / "docs/world/social.md"
FEATURES = ROOT / "docs/play/features.md"
HOST_API = ROOT / "docs/developers/host-api.md"

NAMES = {
    "pure_h": PURE_H,
    "host_h": HOST_H,
    "host_cpp": HOST_CPP,
    "alt_h": ALT_H,
    "alt_cpp": ALT_CPP,
    "session_h": SESSION_H,
    "session_cpp": SESSION_CPP,
    "botmgr": BOTMGR,
    "social": SOCIAL,
    "features": FEATURES,
    "host_api": HOST_API,
}

MUTATE = "--mutate" in sys.argv or os.environ.get("CHARTER_SIGN_MUTATE") == "1"


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def strip_comments(text):
    return re.sub(r"//[^\n]*", "", text)


def check(src):
    code_host = strip_comments(src["host_cpp"])
    code_botmgr = strip_comments(src["botmgr"])
    code_alt_cpp = strip_comments(src["alt_cpp"])
    code_session_cpp = strip_comments(src["session_cpp"])

    # ---- 2: the sink is on for a non-owned bot, at login and on a reload, with guilds on ----
    if "bot.session->SetCharterOfferSink(_guildsEnabled);" not in code_botmgr:
        raise AssertionError("a non-owned login must turn the charter sink on while guilds are on")
    if "SetCharterOfferSink(!entry.second.owned && _guildsEnabled)" not in code_botmgr:
        raise AssertionError("a config reload must re-apply the charter sink from the owned flag and guilds")
    login = code_botmgr.split("bot.ownerBnet = ownerBnet;", 1)
    if len(login) != 2:
        raise AssertionError("TbBotMgr.cpp lost the login field block")
    login = login[1].split("#endif", 1)[0]
    if "if (owned)\n        bot.session->SetGuildOfferSink(tbhost::altguild::Enabled());\n    else\n    {\n        bot.session->SetCharterOfferSink(_guildsEnabled);" not in login:
        raise AssertionError("an owned login must keep the alt sink; every other bot gets the charter sink")

    # ---- 3: the session copies a petition under the charter sink, a guild invite under the alt sink ----
    body = code_session_cpp.split("void BotSession::SendPacket", 1)
    if len(body) != 2:
        raise AssertionError("TbBotSession.cpp lost BotSession::SendPacket")
    body = body[1].split("void BotSession::CaptureCastResult", 1)[0]
    for needle in ("_guildOfferSink.load(std::memory_order_relaxed)",
                   "_charterOfferSink.load(std::memory_order_relaxed)",
                   "SMSG_GUILD_INVITE", "SMSG_PETITION_SHOW_SIGNATURES",
                   "tbhost::altguild::NoteGuildInvite(", "tbhost::altguild::NotePetitionOffer("):
        if needle not in body:
            raise AssertionError("SendPacket must forward the offers (%s)" % needle)
    if "guildOffers && opcode == SMSG_GUILD_INVITE" not in body:
        raise AssertionError("the guild invite is an owned-alt offer, not a pool one")
    if "charterOffers && opcode == SMSG_PETITION_SHOW_SIGNATURES" not in body:
        raise AssertionError("the petition offer must also answer under the charter sink")
    for forbidden in ("AcceptInvite(", "DeclineInvite(", "SignPetition("):
        if forbidden in body:
            raise AssertionError("SendPacket must take no game action (%s)" % forbidden)
    if "std::atomic<bool> _charterOfferSink" not in src["session_h"]:
        raise AssertionError("BotSession must hold an atomic charter offer sink")
    if "void SetCharterOfferSink(bool on)" not in src["session_h"]:
        raise AssertionError("BotSession must expose SetCharterOfferSink")

    # ---- 4: the tick runs for a non-owned bot only, with guilds on; the alt tick stays owned-only ----
    if "if (bot.owned)\n            tbhost::altguild::Tick(me);\n        else if (_guildsEnabled)\n            tbhost::charter::Tick(me);" not in code_botmgr:
        raise AssertionError("the update must tick the charter service for a non-owned bot while guilds are on")
    update = code_botmgr.split("void BotMgr::Update(uint32 diff)", 1)
    if len(update) != 2:
        raise AssertionError("TbBotMgr.cpp lost BotMgr::Update")
    update_body = update[1].split("\nvoid ", 1)[0]
    if update_body.index("tbhost::charter::Tick(me);") > update_body.index("engine::Tick(bot.brain.get(), aiElapsed);"):
        raise AssertionError("the charter tick must run before the engine step")
    if "tbhost::charter::Tick" in code_alt_cpp:
        raise AssertionError("the alt service must not run the pool charter tick")

    # ---- 5: the packet hook accepts a non-owned target while guilds are on ----
    hook = code_alt_cpp.split("void OnPacket", 1)
    if len(hook) != 2:
        raise AssertionError("TbHostAltGuild.cpp lost OnPacket")
    hook = hook[1].split("void LoadConfig", 1)[0]
    if "bots.IsBot(target)" not in hook:
        raise AssertionError("the capture must accept every bot target, not only an owned alt")
    if "owned ? !g_enabled : !bots.GuildsEnabled()" not in hook:
        raise AssertionError("the alt switch must gate owned targets and the guilds key the others")
    if "detail::RecordProof(slots.charters[target.GetCounter()], item, offerer->GetGUID(), authorized, NowMs())" not in hook:
        raise AssertionError("the captured sender must be recorded as the offer's authorization")
    if "session->GetBattlenetAccountId() == ownerBnet" not in hook:
        raise AssertionError("the owned-alt account test must stay")
    if "petition->OwnerGuid == offerer->GetGUID()" not in hook:
        raise AssertionError("the owned-alt owner test must stay")

    # ---- 6: the tick takes the captured offer and its sender proof ----
    if "altguild::TakePetitionOffer(bot->GetGUID(), offer, proof)" not in code_host:
        raise AssertionError("the charter tick must take the captured offer and proof")
    if "proof.valid && proof.item == offer.item && !proof.sender.IsEmpty()" not in code_host:
        raise AssertionError("the proof must name the same charter and a sender")
    if "altguild::CharterProofFresh(NowMs(), proof.atMs)" not in code_host:
        raise AssertionError("an old sender proof must not sign a later signature list")
    if "sPetitionMgr->GetPetition(offer.item)" not in code_host:
        raise AssertionError("the charter named by the offer must still exist")

    # ---- 7: the bot's own security check chooses the inviter ----
    if "PlayerbotAIStorage::Instance().GetAI(bot)" not in code_host:
        raise AssertionError("the tick must use the bot's engine AI for the security check")
    if "GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_GUILD, true, inviter, true)" not in code_host:
        raise AssertionError("the inviter must pass the guild-level security check as TortoiseBots does")
    if "ObjectAccessor::FindConnectedPlayer(proof.sender)" not in code_host:
        raise AssertionError("the captured sender must be resolved on the world thread")
    if "DecideOffer(facts)" not in code_host or "DecideOffer(" not in src["pure_h"]:
        raise AssertionError("the decision must come from the pure header")

    # ---- 8: the declines ----
    for needle in ("bot->GetGuildId() != 0", "bot->GetGuildIdInvited() != 0",
                   "HireLifecycle::Instance().IsHired(bot->GetGUID())"):
        if needle not in code_host:
            raise AssertionError("the offer facts must carry the decline (%s)" % needle)
    for field in ("inGuild", "invited", "hired"):
        if "f.%s" % field not in src["pure_h"]:
            raise AssertionError("the pure decision must answer the %s decline" % field)

    # ---- 9: the signature goes through the guild seam ----
    if "guild::SignPetition(bot, offer.item, &why)" not in code_host:
        raise AssertionError("an accepted offer must be signed through the guild host seam")

    # ---- 10: the docs ----
    social = src["social"]
    if "charter" not in social.lower() or "pool bot" not in social.lower():
        raise AssertionError("docs/world/social.md must describe the pool-bot charter signature")
    if "hired companion" not in social.lower():
        raise AssertionError("docs/world/social.md must state that a hired companion declines")
    if "Guilds" not in social:
        raise AssertionError("docs/world/social.md must name the guilds key that gates it")
    if "sign a charter" not in src["features"].lower():
        raise AssertionError("docs/play/features.md must list the charter signature")
    if "TbHostCharterSign" not in src["host_api"]:
        raise AssertionError("docs/developers/host-api.md must index the new host service")


class CharterSignWiring(unittest.TestCase):
    def setUp(self):
        self.src = {name: read(path) for name, path in NAMES.items()}

    def test_policy(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_charter_sign_policy"
            build = subprocess.run(
                ["g++", "-std=c++17", "-Wall", "-Wextra", "-I.", str(POLICY_TEST.relative_to(ROOT)), "-o", str(exe)],
                cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            ran = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stderr)
            self.assertIn("charter sign policy:", ran.stdout)

    def test_wiring_intact(self):
        check(self.src)

    def test_pure_header_is_core_free(self):
        includes = re.findall(r'#include\s+([<"])([^>"]+)', self.src["pure_h"])
        for bracket, name in includes:
            self.assertNotEqual(bracket, '"', "TbHostCharterSignPure.h must stay core-free (included %s)" % name)

    def test_mutations_fail(self):
        mutations = [
            ("botmgr", self.src["botmgr"].replace("bot.session->SetCharterOfferSink(_guildsEnabled);",
                                                  "bot.session->SetCharterOfferSink(true);")),
            ("botmgr", self.src["botmgr"].replace("SetCharterOfferSink(!entry.second.owned && _guildsEnabled)",
                                                  "SetCharterOfferSink(entry.second.owned)")),
            ("botmgr", self.src["botmgr"].replace("else if (_guildsEnabled)\n            tbhost::charter::Tick(me);",
                                                  "else\n            tbhost::charter::Tick(me);")),
            ("botmgr", self.src["botmgr"].replace("if (bot.owned)\n            tbhost::altguild::Tick(me);",
                                                  "if (bot.free)\n            tbhost::altguild::Tick(me);")),
            ("session_cpp", self.src["session_cpp"].replace("charterOffers && opcode == SMSG_PETITION_SHOW_SIGNATURES",
                                                            "false")),
            ("session_cpp", self.src["session_cpp"].replace("_charterOfferSink.load(std::memory_order_relaxed)",
                                                            "false")),
            ("alt_cpp", self.src["alt_cpp"].replace("bots.IsBot(target)", "bots.IsOwnedBot(target)")),
            ("alt_cpp", self.src["alt_cpp"].replace("owned ? !g_enabled : !bots.GuildsEnabled()", "!g_enabled")),
            ("alt_cpp", self.src["alt_cpp"].replace("detail::RecordProof(slots.charters[target.GetCounter()], item, offerer->GetGUID(), authorized, NowMs());", "")),
            ("host_cpp", self.src["host_cpp"].replace("altguild::TakePetitionOffer(", "altguild::TakeGuildInvite(")),
            ("host_cpp", self.src["host_cpp"].replace("proof.item == offer.item", "true")),
            ("host_cpp", self.src["host_cpp"].replace("altguild::CharterProofFresh(NowMs(), proof.atMs)", "true")),
            ("host_cpp", self.src["host_cpp"].replace("PLAYERBOT_SECURITY_GUILD", "PLAYERBOT_SECURITY_INVITE")),
            ("host_cpp", self.src["host_cpp"].replace("true, inviter, true)", "true, inviter, false)")),
            ("host_cpp", self.src["host_cpp"].replace("HireLifecycle::Instance().IsHired(bot->GetGUID())", "false")),
            ("host_cpp", self.src["host_cpp"].replace("guild::SignPetition(bot, offer.item, &why)",
                                                      "guild::AcceptInvite(bot, 0, &why)")),
            ("pure_h", self.src["pure_h"].replace("if (f.hired)\n        return OfferVerdict::Hired;", "")),
            ("social", self.src["social"].replace("hired companion", "companion")),
            ("features", self.src["features"].replace("sign a charter", "accept an invite")),
            ("host_api", self.src["host_api"].replace("TbHostCharterSign", "TbHostAltGuild")),
        ]
        for name, mutated in mutations:
            mutated_src = dict(self.src)
            mutated_src[name] = mutated
            with self.assertRaises(AssertionError, msg="mutation not caught: %s" % name):
                check(mutated_src)


def main():
    if MUTATE:
        case = CharterSignWiring("test_mutations_fail")
        case.setUp()
        case.test_mutations_fail()
        print("charter sign wiring mutations: all caught")
        return 0
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(CharterSignWiring)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
